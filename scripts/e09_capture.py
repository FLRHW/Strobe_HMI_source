#!/usr/bin/env python3
"""E09 live settings and disabled-output test collector. Linux stdlib only."""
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
MAIN_BYTES = 680
CHUNK = 84
KINDS = {0x36: 0, 0x33: 0, 0x37: 1, 0x38: 2, 0x39: 3}
LENS = {0x35:18,0x36: 110, 0x33: 40, 0x37: 100, 0x38: 104, 0x39: 110, 0x3A: 80, 0x3C: 104}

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
    for i in range(1):
        off=32+i*240
        v=struct.unpack_from("<24I6Q24I",data,off)
        r=dict(zip(rnames,v[:18]))
        r.update(min=v[18:21],max=v[21:24],sum=v[24:27],sumsq=v[27:30],
                 edges=dict(zip(enames,v[30:44]),phase_bins=v[44:54]))
        results.append(r)
        off=272+i*320
        v=struct.unpack_from("<47I4x2Q28I",data,off)
        w=dict(zip(wnames,v[:17]))
        for k,name in enumerate(("offered","queued","dropped","sent")):
            w[name]=v[17+k*4:21+k*4]
        w.update(zip(wtail,v[33:47]))
        w.update(sum_current=v[47],sum_raw_product=v[48])
        w.update(zip(wlast,v[49:]))
        work.append(w)
    names="requests accepted commits changes superseded rejected heartbeats width_checked period_checked width_bad period_bad arr_bad max_width_error max_period_error last_id stage_bad".split()
    apply=dict(zip(names,struct.unpack_from("<16I",data,592)))
    meta=dict(zip("version done fatal state sync_attempts sync_ok physical_pin_low session_ms".split(),struct.unpack_from("<8I",data)))
    return dict(**meta,result=results[0],work=work[0],apply=apply,
                configured=struct.unpack_from("<4I",data,656),pending_id=u32(data,672))

class Analyzer:
    def __init__(self):
        self.live = None
        self.requests = {}
        self.acks = {}
        self.reverse_seq = 1
        self.reverse_count = 0
        self.errors = []
        self.pending = bytearray()
        self.discard = False
        self.dump = bytearray()
        self.want = None
        self.dump_valid = False
        self.ready = False
        self.hmi_profile = None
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
        if typ == 0x3C and boot == 0xE0900201:
            words=struct.unpack("<26I",p)
            if words[0]!=0x39304D48: raise ValueError("HMI report magic")
            op=words[1]
            if op==1:
                if words[2]!=6 or any(words[3:]): raise ValueError("HMI preflight version")
                self.ready=True
            elif op==2:
                names="status baud tele pulse_frames wave_frames capture_frames bytes pulses wave gaps captures capture hash error_bits backlog poll_cycles service_cycles app_cycles usb_cycles probes request_id touch_taps adc_scans reserved".split()
                if self.hmi_profile is not None: raise ValueError("duplicate HMI profile")
                self.hmi_profile=dict(zip(names,words[2:]))
            elif op==3:
                names="version app_ready done fatal phase_done dump_status dump_bytes dump_errors dump_hash link_hash usb_status offered_frames offered_bytes dropped_frames dropped_bytes accepted_bytes peak remaining attempts busy fail success probes main_fatal".split()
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
                if off or n != MAIN_BYTES or any(p[20:]) or (self.want is not None and self.want != want):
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
                if off != MAIN_BYTES or n or any(p[20:]) or len(self.dump) != MAIN_BYTES or fnv(FNV0, self.dump) != want:
                    raise ValueError("dump digest/length")
                self.dump_valid = True
            else:
                raise ValueError("unexpected dump operation")
            return
        if typ==0x35 and boot==0xE0900101:
            if self.live is None or seq!=self.reverse_seq:
                raise ValueError("reverse settings sequence")
            self.reverse_seq=(seq+1)&0xffff;self.reverse_count+=1
            ident,target,width,freq,volt,cap=struct.unpack("<IIIHHH",p)
            tup=(width,freq,volt,cap)
            if not ident or target!=0xE0900001: raise ValueError("settings identity")
            if ident in self.requests and self.requests[ident]!=tup: raise ValueError("settings ID reused")
            if ident not in self.requests and ident!=len(self.requests)+1: raise ValueError("settings ID gap")
            self.requests[ident]=tup
            return
        if boot!=0xE0900001: raise ValueError("Main session")
        if typ==0x3A and p[4]==1:
            if (self.live is not None or seq or u32(p,0)!=0x394c4956 or any(p[5:8]) or
                struct.unpack_from("<6I",p,8)!=(1000000,24000,50,2,0,20) or any(p[32:])):
                raise ValueError("BEGIN")
            self.live=dict(next_seq=1,frames=[0]*4,bytes=0,pulses=0,wave=0,capture=0,
                           hash=FNV0,done=False,next_wave=0,captures=0,cap_offset=0)
            return
        r=self.live
        if r is None or r["done"]: raise ValueError("data outside live session")
        if seq!=r["next_seq"]: self.errors.append("Main sequence mismatch")
        r["next_seq"]=(seq+1)&0xffff
        if typ in KINDS:
            r["frames"][KINDS[typ]]+=1;r["bytes"]+=wire_n
            r["hash"]=fnv(fnv(r["hash"],[typ]),p)
            if typ==0x36 and p[20] in (2,3):
                ident=u32(p,4)
                if (u32(p,0)!=0xE0900101 or u32(p,8)!=ident or p[22] or p[23]!=0xc7 or any(p[24:108])):
                    raise ValueError("confirmed ACK format")
                t=(u32(p,12),*struct.unpack_from("<HH",p,16),struct.unpack_from("<H",p,108)[0])
                value=(p[20],p[21],t)
                if ident in self.acks and self.acks[ident]!=value: raise ValueError("ACK changed")
                self.acks[ident]=value
            elif typ==0x37:
                if not 1<=p[0]<=3: raise ValueError("pulse record count")
                for k in range(p[0]):
                    r["pulses"]+=1
                    if u32(p,4+32*k)!=r["pulses"]: raise ValueError("pulse ID")
            elif typ==0x38:
                first,step,n=struct.unpack_from("<IHB",p)
                if step!=50 or first!=r["next_wave"] or not 1<=n<=16: raise ValueError("wave continuity")
                r["wave"]+=n;r["next_wave"]=first+step*n
            elif typ==0x39:
                cid,pid,anchor,off,n,rise=struct.unpack_from("<IIIHBB",p)
                if cid!=r["captures"]+1 or off!=r["cap_offset"] or not 1<=n<=15 or rise!=int(cid%2==1):
                    raise ValueError("capture order")
                if off==0:
                    if rise:r["pair_pulse"]=pid;r["pair_anchor"]=anchor
                    elif pid!=r.get("pair_pulse") or anchor<r.get("pair_anchor",0):raise ValueError("capture pair")
                    r["cap_meta"]=(pid,anchor)
                if r["cap_meta"]!=(pid,anchor):raise ValueError("capture identity")
                r["cap_offset"]+=n;r["capture"]+=n
                if r["cap_offset"]==128:r["captures"]+=1;r["cap_offset"]=0
                elif r["cap_offset"]>128:raise ValueError("capture length")
        elif typ==0x3A and p[4]==2:
            r["generated"]=u32(p,56);r["source_drops"]=u32(p,60);r["done"]=True
            r["match"]=(u32(p,0)==0x394c4956 and not any(p[5:8]) and
                        struct.unpack_from("<6I",p,8)==(1000000,24000,50,2,0,20) and
                        r["frames"]==list(struct.unpack_from("<4I",p,32)) and r["bytes"]==u32(p,48)
                        and r["pulses"]==u32(p,52) and r["wave"]==r["generated"] and not r["source_drops"]
                        and r["capture"]==u32(p,64) and r["hash"]==u32(p,68) and not any(p[72:])
                        and not r["cap_offset"] and r["captures"]%2==0)
            if not r["match"]:self.errors.append("END mismatch")
        else: raise ValueError("unexpected Main frame")

    def report(self):
        m=decode_main_profiles(self.dump) if self.dump_valid else None
        r,h,hp=self.live,self.hmi,self.hmi_profile
        confirmed={}
        ack_ok=True
        for ident,(status,limited,t) in self.acks.items():
            orig=self.requests.get(ident)
            if not orig or not orig[1]:ack_ok=False;continue
            width=min(orig[0],50*(1000000//orig[1]))
            if t!=(width,*orig[1:]) or limited!=int(width!=orig[0]) or status!=2+limited:ack_ok=False
            else:confirmed[ident]=t
        live_ok=bool(r and r.get("done") and r.get("match") and r["wave"]>=239000 and r["pulses"]>=2)
        hmi_ok=bool(self.ready and h and hp and r and h["version"]==6 and h["app_ready"]==1 and
            h["done"]==1 and not h["fatal"] and h["phase_done"]==1 and h["dump_status"]==2 and
            h["dump_bytes"]==MAIN_BYTES and not h["dump_errors"] and h["dump_hash"]==fnv(FNV0,self.dump) and
            h["link_hash"]==r["hash"] and h["usb_status"]==2 and h["offered_frames"]==self.forward_frames and
            h["offered_bytes"]==h["accepted_bytes"]==self.forward_wire_bytes and
            h["dropped_frames"]==h["dropped_bytes"]==h["remaining"]==h["main_fatal"]==0 and
            hp["status"]==2 and hp["baud"]==1000000 and not hp["error_bits"] and not hp["gaps"] and
            [hp[k] for k in ("tele","pulse_frames","wave_frames","capture_frames")]==r["frames"] and
            all(hp[k]==r[k] for k in ("bytes","pulses","wave","capture","captures","hash")) and
            hp["probes"]==h["probes"]==self.reverse_count and hp["request_id"]==len(self.requests))
        main_ok=False;timing_ok=False;edit_ok=False
        if m and r:
            a,w,v=m["apply"],m["work"],m["result"];e=v["edges"]
            main_ok=bool(m["version"]==8 and m["done"]==1 and m["fatal"]==0 and m["state"]==2 and
                m["sync_ok"]==m["physical_pin_low"]==1 and 24000<=m["session_ms"]<=25100 and
                v["status"]==2 and 495000<=v["measured_hz"]<=505000 and
                w["sent"]==tuple(r["frames"]) and w["tx_bytes"]==r["bytes"] and w["link_hash"]==r["hash"] and
                w["wave_samples"]==r["wave"] and w["capture_samples"]==r["capture"] and
                w["pulse_records"]==w["pulses_measured"]==r["pulses"] and
                w["rx_frames"]==w["link_probes"]==self.reverse_count and
                w["link_ready"]==w["link_report"]==1 and not any(w["dropped"]) and
                not any(w[k] for k in ("tx_errors","rx_errors","rx_gaps","edge_order_bad","edge_queue_overflow","capture_bad",
                                       "packet_bad","link_remote_errors","link_dma_bad","link_hw_bad","link_overruns","link_snap_bad")) and
                w["capture_pairs"]*2==r["captures"] and w["capture_requested"]==w["capture_pairs"]+w["capture_skipped"])
            timing_ok=bool(e["rises"]==e["falls"]==a["width_checked"]==r["pulses"] and
                a["period_checked"]==r["pulses"]-1 and not any(a[k] for k in ("width_bad","period_bad","arr_bad","stage_bad")) and
                a["max_width_error"]<=300 and a["max_period_error"]<=300 and not e["overrun"] and
                not e["scan_count_bad"] and m["pending_id"]==0 and a["last_id"] in confirmed and
                m["configured"]==confirmed[a["last_id"]] and a["last_id"]==len(self.requests))
            edit_ok=bool(a["commits"]>=2 and a["changes"]>=2 and len({t[:2] for t in confirmed.values()})>=2)
        return dict(pass_all=bool(not self.errors and not self.pending and live_ok and hmi_ok and main_ok and timing_ok and edit_ok and ack_ok),
                    errors=self.errors,live_valid=live_ok,hmi_valid=hmi_ok,main_valid=main_ok,
                    timer_application_valid=timing_ok,operator_edit_valid=edit_ok,ack_valid=ack_ok,
                    requests=self.requests,confirmed=confirmed,reverse_frames=self.reverse_count,live=r,
                    hmi_ready=self.ready,hmi_profile=hp,hmi=h,forward_wire_bytes=self.forward_wire_bytes,
                    main_dump_bytes=len(self.dump),main_dump_valid=self.dump_valid,main_dump_hash=fnv(FNV0,self.dump),main=m)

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
    print("E09 USB host fragmented dump, duplicate chunks, CRC/digest and invalid input PASS")
    assert not a.report()["pass_all"]
    b=Analyzer()
    marker=struct.pack("<I4B6I",0x394c4956,1,0,0,0,1000000,24000,50,2,0,20).ljust(80,b"\0")
    b.frame(0x3a,0,0,0xe0900001,marker,96)
    p=struct.pack("<IIIHHH",1,0xe0900001,20,100,600,400)
    b.frame(0x35,1,0,0xe0900101,p,34)
    b.frame(0x35,2,0,0xe0900101,p,34)
    assert b.requests=={1:(20,100,600,400)}
    try:b.frame(0x35,3,0,0xe0900101,struct.pack("<IIIHHH",1,0xe0900001,100,100,600,400),34)
    except ValueError:pass
    else:raise AssertionError("reused ID accepted")
    assert not b.report()["pass_all"]
    print("E09 real request IDs, heartbeats, conflicting ID and incomplete-test rejection PASS")

def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--port", default="/dev/ttyACM0")
    ap.add_argument("--out", default="e09-run-"+datetime.now().strftime("%Y%m%d-%H%M%S"))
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
            start=time.monotonic();done_at=None;last_hello=start-2;announced=False;live_announced=False
            while time.monotonic()-start<args.timeout:
                now=time.monotonic()
                if not a.ready and now-last_hello>=1:
                    if os.write(fd,b'STREAM START\n')!=13: raise OSError('short preflight write')
                    last_hello=now
                if a.ready and not announced:
                    announced=True
                    print('Ready. Power Main ON now; leave HMI running.',flush=True)
                if a.live is not None and not live_announced:
                    live_announced=True
                    print("LIVE (24 s): wait 2 seconds, then change WIDTH once (e.g. 20 to 100 us). Leave settings stable afterwards.",flush=True)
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

