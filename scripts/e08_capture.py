#!/usr/bin/env python3
"""E08 automated disabled-output timer-application test collector. Linux stdlib only."""
import argparse
import binascii
import json
import os
from pathlib import Path
import select
import struct
import termios
import time
from datetime import datetime
import tty

FNV0 = 2166136261
MAIN_BYTES = 7728
CHUNK = 84
KINDS = {0x36: 0, 0x33: 0, 0x37: 1, 0x38: 2, 0x39: 3}
LENS = {0x36: 110, 0x33: 40, 0x37: 100, 0x38: 104, 0x39: 110, 0x3A: 80, 0x3C: 104}

def u32(buf, off):
    return struct.unpack_from("<I", buf, off)[0]

def fnv(h, data):
    for b in data:
        h = ((h ^ b) * 16777619) & 0xFFFFFFFF
    return h

def decode(encoded):
    raw = bytearray()
    i = 0
    while i < len(encoded):
        code = encoded[i]
        i += 1
        if not code or i + code - 1 > len(encoded):
            raise ValueError("COBS")
        raw.extend(encoded[i:i + code - 1])
        i += code - 1
        if i < len(encoded) and code != 255:
            raw.append(0)
    if len(raw) < 14:
        raise ValueError("short frame")
    typ, n, seq, uptime, boot = struct.unpack_from("<BBHII", raw)
    if LENS.get(typ) != n or len(raw) != n + 14:
        raise ValueError("length/type")
    if binascii.crc_hqx(raw[:-2], 0xFFFF) != struct.unpack_from("<H", raw, len(raw)-2)[0]:
        raise ValueError("CRC")
    return typ, seq, uptime, boot, bytes(raw[12:-2])

def decode_main_profiles(data):
    """Decode the fixed, checked E05C/E08 Cortex-M4 ABI without GDB."""
    if len(data)!=MAIN_BYTES: raise ValueError("Main diagnostic size")
    results=[];work=[]
    rnames="status adc_on chz us pulses high_arr low_arr period_ticks width_ticks scans measured_hz max_block_cycles max_process_cycles max_trigger_lead max_dma_lag window_count windows_complete windows_lost".split()
    enames="rises falls period_min period_max width_min width_max max_isr_cycles max_entry_cnt max_write_bracket overrun phase_clear phase_ambiguous scan_count_bad phase_bracket_max".split()
    wnames=("baud wave_hz rx_hz pulse_stream expect_drop elapsed_ticks pulses_measured pulses_empty pulse_samples_min pulse_samples_max pulse_samples_total edge_queue_peak edge_queue_overflow edge_order_bad wave_samples pulse_records wave_samples_drop").split()
    wtail="tx_bytes tx_bytes_active high_peak wave_peak tx_irq_count tx_errors drain_ticks rx_frames rx_errors rx_gaps schedule_missed max_comm_cycles max_load_cycles phase_ambiguous".split()
    wlast="last_pulse_samples last_ipeak last_bus_first last_bus_last last_bus_min last_col_peak capture_hz capture_requested capture_pairs capture_skipped capture_edges capture_samples capture_chunks capture_bad cap_peak packet_bad link_hash link_ready link_report link_remote_status link_remote_errors link_probes link_rx_peak link_dma_bad link_hw_bad link_overruns link_snap_bad link_ack_timeout".split()
    for i in range(5):
        off=24+i*240
        v=struct.unpack_from("<24I6Q24I",data,off)
        r=dict(zip(rnames,v[:18]))
        r.update(min=v[18:21],max=v[21:24],sum=v[24:27],sumsq=v[27:30],
                 edges=dict(zip(enames,v[30:44]),phase_bins=v[44:54]))
        results.append(r)
        off=24+5*240+i*320
        v=struct.unpack_from("<47I4x2Q28I",data,off)
        w=dict(zip(wnames,v[:17]))
        for k,name in enumerate(("offered","queued","dropped","sent")):
            w[name]=v[17+k*4:21+k*4]
        w.update(zip(wtail,v[33:47]))
        w.update(sum_current=v[47],sum_raw_product=v[48])
        w.update(zip(wlast,v[49:]))
        work.append(w)
    # Raw edge windows and capture samples remain in the verified .main.bin.
    names="applied_mask commits timing_changes width_checked period_checked width_bad period_bad arr_bad max_width_error max_period_error base_pulses alternate_pulses last_high last_low last_id stage_bad".split()
    apply=[dict(zip(names,struct.unpack_from("<16I",data,7408+64*i))) for i in range(5)]
    return dict(results=results,work=work,anchors=struct.unpack_from("<2I",data,5864),apply=apply)

def ack_mask(p, peer, idx):
    if u32(p,0)!=peer or p[22]!=0 or p[23]!=0xc7 or any(p[24:108]):
        return 0
    ident,configured=u32(p,4),u32(p,8)
    t=(u32(p,12),*struct.unpack_from("<HH",p,16),struct.unpack_from("<H",p,108)[0])
    key=(ident,configured,p[20],p[21],t)
    base=(800000,50,600,400) if idx==4 else (2475 if idx>=2 else 10,20000,600,400)
    second=(800000,50,650,800) if idx==4 else (2500,19900 if idx==1 else 20000,600,400)
    third=(*base[:2],650,800)
    fourth=(*base[:2],700,1000)
    limited=int(idx!=4)
    cases=[(1,1,2,0,base),(1,1,6,0,base),
           (2,2,2+limited,limited,second),(3,2,4,limited,second),
           (3,3,2,0,third),(2,3,6,0,third),(4,4,2,0,fourth)]
    return sum(1<<i for i,k in enumerate(cases) if key==k)

def timing_valid(decoded):
    for i,a in enumerate(decoded["apply"]):
        r=decoded["results"][i]
        w,f=(800000,50) if i==4 else (2475 if i>=2 else 10,20000)
        pulses=[400,400,600,600,3][i]
        if (r["status"]!=2 or r["pulses"]!=pulses or
                r["edges"]["rises"]!=pulses or r["edges"]["falls"]!=pulses or
                a["width_checked"]!=pulses or a["period_checked"]!=pulses-1 or
                any(a[k] for k in ("width_bad","period_bad","arr_bad","stage_bad")) or
                a["max_width_error"]>300 or a["max_period_error"]>300 or
                a["base_pulses"]+a["alternate_pulses"]!=pulses):
            return False
        if i:
            high=375*w//10+15
            if not (a["applied_mask"]==15 and a["commits"]==4 and a["last_id"]==4
                    and a["last_high"]==high and a["last_low"]==3750000000//f-high):
                return False
            if i==4:
                if a["timing_changes"]!=1 or a["alternate_pulses"]: return False
            elif a["timing_changes"]!=3 or not a["base_pulses"] or not a["alternate_pulses"]:
                return False
        elif any(a[k] for k in ("applied_mask","commits","timing_changes","alternate_pulses")):
            return False
    return True

class Analyzer:
    def __init__(self):
        self.profiles = {}
        self.errors = []
        self.pending = bytearray()
        self.discard = False
        self.dump = bytearray()
        self.want = None
        self.dump_valid = False
        self.ready = False
        self.hmi_profiles = {}
        self.hmi = None
        self.forward_wire_bytes = self.forward_frames = 0

    def feed(self, data):
        for b in data:
            if b:
                if not self.discard:
                    if len(self.pending) >= 127:
                        self.errors.append("overlength frame")
                        self.pending.clear()
                        self.discard = True
                    else:
                        self.pending.append(b)
            else:
                if self.pending and not self.discard:
                    try:
                        self.frame(*decode(self.pending), len(self.pending)+1)
                    except (ValueError, struct.error) as exc:
                        self.errors.append(str(exc))
                self.pending.clear()
                self.discard = False

    def frame(self, typ, seq, uptime, boot, p, wire_n):
        if typ == 0x3C and boot == 0xE0800000:
            words=struct.unpack("<26I",p)
            if words[0]!=0x38304D48:
                raise ValueError("HMI report magic")
            op=words[1]
            if op==1:
                if words[2]!=5 or any(words[3:]): raise ValueError("HMI preflight version")
                self.ready=True
            elif op==2:
                names=("index","status","baud","tele","pulse_frames","wave_frames","capture_frames",
                       "bytes","pulses","wave","gaps","captures","capture","hash","error_bits","backlog",
                       "poll_cycles","service_cycles","app_cycles","usb_cycles","usb_drops","ack_mask","probes","auto_pages")
                i=words[2]
                if i>=5 or i in self.hmi_profiles: raise ValueError("duplicate/invalid HMI profile")
                self.hmi_profiles[i]=dict(zip(names,words[2:]))
            elif op==3:
                names=("version","app_ready","done","fatal","index","dump_status","dump_bytes","dump_errors",
                       "dump_hash","capture_match","usb_status","offered_frames","offered_bytes","dropped_frames",
                       "dropped_bytes","accepted_bytes","peak","remaining","attempts","busy","fail","success",
                       "main_version","main_fatal")
                if self.hmi is not None: raise ValueError("duplicate HMI final")
                self.hmi=dict(zip(names,words[2:]))
            else: raise ValueError("HMI report op")
            return
        self.forward_wire_bytes+=wire_n
        self.forward_frames+=1
        if typ == 0x3C:
            if boot != 0xE05C0000 or u32(p, 0) != 0x35434C4B:
                raise ValueError("dump envelope")
            op, off, n, want = struct.unpack_from("<IIII", p, 4)
            if op == 3:
                if off or n != MAIN_BYTES or (self.want is not None and self.want != want):
                    raise ValueError("dump START")
                self.want = want
            elif self.want is None or want != self.want:
                raise ValueError("dump session")
            elif op == 5:
                if off % CHUNK or off >= MAIN_BYTES or n != min(CHUNK, MAIN_BYTES-off) or any(p[20+n:]):
                    raise ValueError("dump chunk layout")
                if off == len(self.dump):
                    self.dump.extend(p[20:20+n])
                elif off+n <= len(self.dump) and self.dump[off:off+n] == p[20:20+n]:
                    pass  # ACK retry
                else:
                    raise ValueError("dump chunk order/data")
            elif op == 6:
                if off != MAIN_BYTES or n or len(self.dump) != MAIN_BYTES or fnv(FNV0, self.dump) != want:
                    raise ValueError("dump digest/length")
                self.dump_valid = True
            else:
                raise ValueError("unexpected dump operation")
            return
        idx = boot - 0xE05B0000
        if not 0 <= idx < 5:
            raise ValueError("profile session")
        if typ == 0x3A and p[4] == 1:
            if idx in self.profiles or seq != 0 or u32(p, 0) != 0x35424C4B or p[5] != idx:
                raise ValueError("BEGIN")
            self.profiles[idx] = dict(baud=u32(p, 8), next_seq=1, frames=[0]*4, bytes=0,
                                      pulses=0, wave=0, capture=0, hash=FNV0, done=False, ack_mask=0)
            return
        r = self.profiles.get(idx)
        if r is None or r["done"]:
            raise ValueError("data without active profile")
        if seq != r["next_seq"]:
            self.errors.append("profile %d sequence: expected %d got %d" % (idx, r["next_seq"], seq))
        r["next_seq"] = (seq+1)&0xFFFF
        if typ in KINDS:
            r["frames"][KINDS[typ]] += 1
            r["bytes"] += wire_n
            r["hash"] = fnv(fnv(r["hash"], [typ]), p)
            if typ == 0x36 and idx:
                r['ack_mask'] |= ack_mask(p,0xE05B0100+idx,idx)
            if typ == 0x37:
                r["pulses"] += p[0]
            elif typ == 0x38:
                r["wave"] += p[6]
            elif typ == 0x39:
                r["capture"] += p[14]
        elif typ == 0x3A and p[4] == 2 and p[5] == idx:
            r["generated"] = u32(p, 56)
            r["source_drops"] = u32(p, 60)
            r["done"] = True
            r["match"] = (r["frames"] == list(struct.unpack_from("<IIII", p, 32))
                          and r["bytes"] == u32(p, 48) and r["pulses"] == u32(p, 52)
                          and r["wave"] == r["generated"]-r["source_drops"]
                          and r["capture"] == u32(p, 64) and r["hash"] == u32(p, 68))
            if not r["match"]:
                self.errors.append("profile %d END counters/hash mismatch" % idx)
        else:
            raise ValueError("unexpected frame")

    def report(self):
        main = None
        if self.dump_valid:
            version, done, fatal, index, attempts, sync = struct.unpack_from("<6I", self.dump)
            main = dict(version=version, done=done, fatal=fatal, index=index, sync_attempts=attempts, sync_ok=sync)
        ok = (not self.errors and self.dump_valid and main is not None
              and main["version"] == 7 and main["done"] == 1 and main["fatal"] == 0
              and main["index"] == 5 and main["sync_ok"] == 1
              and len(self.profiles) == 5
              and all(p.get("match") and p.get("done") for p in self.profiles.values()))
        h=self.hmi
        hmi_ok=bool(self.ready and h and h["version"]==5 and h["app_ready"]==1 and h["done"]==1
            and h["fatal"]==0 and h["index"]==5 and h["dump_status"]==2 and h["dump_bytes"]==MAIN_BYTES
            and h["dump_errors"]==0 and h["dump_hash"]==fnv(FNV0,self.dump) and h["capture_match"]==1
            and h["usb_status"]==2 and h["offered_frames"]==self.forward_frames
            and h["offered_bytes"]==h["accepted_bytes"]==self.forward_wire_bytes
            and h["dropped_frames"]==h["dropped_bytes"]==h["remaining"]==0
            and h["main_version"]==7 and h["main_fatal"]==0 and len(self.hmi_profiles)==5)
        profiles_ok=True
        for i,r in self.profiles.items():
            hp=self.hmi_profiles.get(i)
            mask=127 if i else 0
            frames=([hp[k] for k in ("tele","pulse_frames","wave_frames","capture_frames")] if hp else [])
            if not (hp and hp["status"]==2 and hp["error_bits"]==0 and hp["usb_drops"]==0
                    and hp["ack_mask"]==r["ack_mask"]==mask and hp["baud"]==r["baud"]
                    and frames==r["frames"] and all(hp[k]==r[k] for k in ("bytes","pulses","wave","capture","hash"))
                    and hp["captures"]*128==r["capture"] and hp["gaps"]==r.get("source_drops")
                    and hp["probes"]>0 and hp["auto_pages"]>0):
                profiles_ok=False
        decoded=decode_main_profiles(self.dump) if self.dump_valid else None
        timer_ok=bool(decoded and timing_valid(decoded))
        return dict(pass_all=bool(ok and hmi_ok and profiles_ok and timer_ok),timer_application_valid=timer_ok, errors=self.errors, profiles=self.profiles,
                    hmi_ready=self.ready,hmi_summary_valid=hmi_ok,hmi_profiles_valid=profiles_ok,
                    hmi_profiles=self.hmi_profiles,hmi=h,forward_wire_bytes=self.forward_wire_bytes,
                    main_dump_bytes=len(self.dump), main_dump_valid=self.dump_valid,
                    main_dump_hash=fnv(FNV0, self.dump), main=main,
                    main_profiles=decoded)

def self_test():
    a = Analyzer()
    data = bytes((i*31)&255 for i in range(MAIN_BYTES))
    h = fnv(FNV0, data)
    def pkt(op, off, n, payload=b""):
        p = struct.pack("<5I",0x35434C4B,op,off,n,h)+payload
        return p.ljust(104,b"\0")
    def send(p):
        raw = struct.pack("<BBHII",0x3C,104,0,0,0xE05C0000)+p
        raw += struct.pack("<H",binascii.crc_hqx(raw,0xFFFF))
        enc = bytearray([0]); start=0; code=1
        for b in raw:
            if not b:
                enc[start]=code;start=len(enc);enc.append(0);code=1
            else:
                enc.append(b);code+=1
        enc[start]=code;enc.append(0)
        a.feed(enc[:17]);a.feed(enc[17:])
    send(pkt(3,0,MAIN_BYTES))
    for off in range(0,MAIN_BYTES,CHUNK):
        n=min(CHUNK,MAIN_BYTES-off);p=pkt(5,off,n,data[off:off+n]);send(p);send(p)
    send(pkt(6,MAIN_BYTES,0))
    assert a.dump_valid and a.dump==data and not a.errors
    a.feed(b"\x02\x01\x00")
    assert a.errors
    print("E08 USB host fragmented dump, duplicate chunks, CRC/digest and invalid input PASS")
    # Exercise the automatic summary acceptance gates independent of hardware.
    b=Analyzer()
    def report_words(words):
        b.frame(0x3C,0,0,0xE0800000,struct.pack("<26I",*words),120)
    report_words([0x38304D48,1,5]+[0]*23)
    b.dump=bytearray(MAIN_BYTES)
    struct.pack_into("<6I",b.dump,0,7,1,0,5,1,1)
    b.dump_valid=True
    for i in range(5):
        n=[400,400,600,600,3][i]
        w,f=(800000,50) if i==4 else (2475 if i>=2 else 10,20000)
        high=375*w//10+15
        off=24+240*i
        struct.pack_into("<5I",b.dump,off,2,1,f,w,n)
        struct.pack_into("<2I",b.dump,off+144,n,n)
        alt=100 if 1<=i<=3 else 0
        struct.pack_into("<16I",b.dump,7408+64*i,15 if i else 0,4 if i else 0,
                         3 if alt else 1 if i else 0,n,n-1,0,0,0,25,25,n-alt,alt,
                         high if i else 0,3750000000//f-high if i else 0,4 if i else 0,0)
    for i in range(5):
        mask=127 if i else 0
        b.profiles[i]=dict(baud=1000000,frames=[1,2,3,4],bytes=100,pulses=2,wave=3,capture=128,
                           hash=42,source_drops=0,match=True,done=True,ack_mask=mask)
        report_words([0x38304D48,2,i,2,1000000,1,2,3,4,100,2,3,0,1,128,42,0,
                      100,100,100,100,100,0,mask,10,1])
    b.forward_wire_bytes=500;b.forward_frames=50
    report_words([0x38304D48,3,5,1,1,0,5,2,MAIN_BYTES,0,fnv(FNV0,b.dump),1,
                  2,50,500,0,0,500,20,0,10,0,0,10,7,0])
    assert b.report()["pass_all"]
    assert len(b.report()["main_profiles"]["results"])==5 and len(b.report()["main_profiles"]["work"])==5
    struct.pack_into("<I",b.dump,7408+64+5*4,1)
    assert not b.report()["timer_application_valid"]
    struct.pack_into("<I",b.dump,7408+64+5*4,0)
    b.hmi_profiles[1]["ack_mask"]=63
    assert not b.report()["pass_all"]
    b.hmi_profiles[1]["ack_mask"]=127
    b.hmi["dropped_frames"]=1
    assert not b.report()["pass_all"]
    print("E08 HMI/PC summary gates and missing timer application/ACK/USB-drop rejection PASS")

def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--port", default="/dev/ttyACM0")
    ap.add_argument("--out", default="e08-run-"+datetime.now().strftime("%Y%m%d-%H%M%S"))
    ap.add_argument("--timeout", type=float, default=120)
    ap.add_argument("--self-test", action="store_true")
    ap.add_argument("--replay", type=Path, help="analyze a saved .wire.bin without opening USB or writing files")
    args=ap.parse_args()
    if args.self_test:
        self_test()
        return 0
    a=Analyzer()
    if args.replay is not None:
        try:
            with args.replay.open("rb") as rawfile:
                wire_bytes=0
                for data in iter(lambda: rawfile.read(65536), b""):
                    wire_bytes+=len(data)
                    a.feed(data)
        except OSError as exc:
            ap.error(str(exc))
        report=a.report()
        report.update(wire_bytes=wire_bytes, pending_bytes=len(a.pending))
        print(json.dumps(report,indent=2))
        return 0 if report["pass_all"] else 1
    paths=[Path(args.out+s) for s in (".wire.bin",".main.bin",".json")]
    if any(p.exists() for p in paths):
        ap.error("output exists; choose another --out prefix (previous capture preserved)")
    fd=None
    old=None
    wire_bytes=0
    cleanup_warnings=[]
    with paths[0].open("xb") as rawfile:
        try:
            fd=os.open(args.port,os.O_RDWR|os.O_NOCTTY|os.O_NONBLOCK)
            old=termios.tcgetattr(fd)
            tty.setraw(fd)
            termios.tcflush(fd,termios.TCIFLUSH)
            print("Checking HMI USB round trip; keep Main OFF.",flush=True)
            start=time.monotonic();done_at=None;last_hello=start-2;announced=False
            while time.monotonic()-start<args.timeout:
                now=time.monotonic()
                if not a.ready and now-last_hello>=1:
                    if os.write(fd,b'STREAM START\n')!=13: raise OSError('short preflight write')
                    last_hello=now
                if a.ready and not announced:
                    announced=True
                    print('Ready. Power Main ON now; leave HMI running.',flush=True)
                if a.hmi is not None and done_at is None:
                    done_at=now
                if done_at is not None and now-done_at>=1:
                    break
                if select.select([fd],[],[],0.25)[0]:
                    try:
                        data=os.read(fd,65536)
                    except BlockingIOError:
                        continue
                    if not data:
                        a.errors.append("USB disconnected (EOF)")
                        break
                    rawfile.write(data)
                    wire_bytes+=len(data)
                    a.feed(data)
            if a.hmi is None and not a.errors:
                a.errors.append("timeout before HMI summary" if a.ready else "USB round trip failed; do not power Main ON")
        except KeyboardInterrupt:
            a.errors.append("stopped by operator")
        except (OSError, termios.error) as exc:
            a.errors.append("USB I/O: "+str(exc))
        finally:
            if fd is not None:
                try:
                    if old is not None:
                        termios.tcsetattr(fd,termios.TCSANOW,old)
                except (OSError, termios.error) as exc:
                    cleanup_warnings.append("restore tty: "+str(exc))
                finally:
                    os.close(fd)
    if a.dump_valid:
        paths[1].write_bytes(a.dump)
    report=a.report()
    report.update(port=args.port, wire_bytes=wire_bytes, pending_bytes=len(a.pending),
                  cleanup_warnings=cleanup_warnings)
    paths[2].write_text(json.dumps(report,indent=2)+"\n")
    print(json.dumps(report,indent=2))
    return 0 if report["pass_all"] else 1

if __name__ == "__main__":
    raise SystemExit(main())
