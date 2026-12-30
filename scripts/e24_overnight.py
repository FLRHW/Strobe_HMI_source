#!/usr/bin/env python3
"""E24 isolated logic-only unattended profile soak; never resets a faulted board."""
import argparse
from copy import deepcopy
import json
import os
import struct
import signal
import time
import termios
from datetime import datetime
from pathlib import Path
from e21_validate import Monitor, delta
from e28_report import ReportWriter, atomic_json
from e18_capture import Port, MAIN, USB, MAGIC, check

# (centihertz, microseconds); Main E21 actual bounds, distinct workload corners.
PROFILES = [(100,400000),(500,80000),(5000,8000),(20000,2000),
            (20000,10),(500,10),(50,800000),(5,800000)]
PROFILES_E43 = PROFILES + [(29999,10),(29999,1650)]
START, SET, END, AUTO_ARM, WATCHDOG = 1,3,4,5,6
E40_REASONS=("valid","context","warmup","bad_sample","overflow","epoch","count","negative","empty")

def e40_reason(code):
    return E40_REASONS[code] if code<len(E40_REASONS) else "unknown_"+str(code)

def nv_metadata(s):
    nv=s.get("nv") or {}
    return {k:nv.get(k) for k in ("cap","mask","generation")}

def nv_matches(before,after):
    a,b=nv_metadata(before),nv_metadata(after)
    return all(v is not None for v in a.values()) and a==b

class CalibrationRecord:
    """Assemble complete saved fits and current calibration for one peer/generation."""
    def __init__(self):
        self.parts={};self.fits={};self.current=None
    def feed(self,v):
        op,peer,ident=v[1:4]
        if op==23:
            self.current=(peer,v[4],dict(zip(("izero","ihigh","iref"),v[13:16])))
        elif op==22:
            flags,n,gain,err=v[4:8]
            bit=flags&5;chunk=flags>>5
            if flags&8:return # preview, not persistent data
            count=min(4,max(0,n-4*chunk))
            check(bit in (1,4) and n<=10 and chunk<=2 and not (chunk and not count),"saved fit layout")
            meta=(peer,ident,bool(flags&16),n,gain,err)
            points=[list(v[8+2*j:10+2*j]) for j in range(count)]
            if chunk==0:self.parts[bit]=(meta,points)
            elif bit in self.parts and self.parts[bit][0]==meta and len(self.parts[bit][1])==4*chunk:
                self.parts[bit][1].extend(points)
            else:return
            if len(self.parts[bit][1])==n:
                self.fits[bit]=(meta,self.parts.pop(bit)[1])
    def record(self,nv):
        if not nv:return None
        key=(nv["peer"],nv["generation"])
        if not self.current or self.current[:2]!=key:return None
        fits={}
        for bit,name in ((1,"bus"),(4,"col")):
            if bit not in self.fits:return None
            meta,points=self.fits[bit]
            if meta[:2]!=key or meta[2]!=bool(nv["mask"]&bit):return None
            fits[name]=dict(valid=meta[2],points=points,gain_q20=meta[4],max_residual_mv=meta[5])
        return dict(fits=fits,current=self.current[2],cap=nv["cap"],mask=nv["mask"],generation=nv["generation"])



class BenchPort(Port):
    def start_stream(self):
        # Invalidate any partial command before starting a fresh line.
        self.send("!")
        self.send("STREAM START")

    def close(self):
        # Keep raw mode until residual binary input has drained. Restoring
        # canonical/echo mode immediately can feed binary bytes back to CDC.
        try:
            self.send("!");self.send("STREAM STOP")
            end=time.monotonic()+.35
            while time.monotonic()<end:self.read()
        except (OSError,ValueError):pass
        finally:
            try:termios.tcsetattr(self.fd,termios.TCSANOW,self.old)
            except (OSError,termios.error):pass
            os.close(self.fd)


class BenchMonitor(Monitor):
    def __init__(self):
        super().__init__()
        self.bench = None
        self.wave_next = None
        self.wave_gaps = 0
        self.edge_fault = None
        self.limits = None
        self.hmi_dma = None
        self.usb_flow = None
        self.hmi_detail = self.hmi_overview = self.main_uart = self.nv = None
        self.main_reboot = None
        self.diag_peer = self.diag_uptime = None
        self.first_gap = None
        self.usb_drop_max = 0
        self.max_feed_gap_ms = 0.
        self.diagnostic = False
        self.stream_errors = 0
        self.usb_bytes = 0
        self.last_bytes = 0.
        self.sync_pending = True
        self.measurements = {}
        self.invalid_reports = {}
        self.first_invalid = {}
        self.first_invalid_raw = {}
        self.quantized_zero_reports = 0
        self.next_reason_counts = {}
        self.next_last_valid = None
        self.cal_record=CalibrationRecord()
        self.invalid_reasons={}

    def reconnect(self):
        self.buf.clear();self.at.clear()
        self.seq=self.uptime=self.wave_next=None
        self.sync_pending=True
        self.last_bytes=0.
        self.next_last_valid=None
        self.cal_record=CalibrationRecord()

    def feed(self,data):
        if not data:return
        self.usb_bytes+=len(data)
        now=time.monotonic()
        if self.last_bytes:self.max_feed_gap_ms=max(self.max_feed_gap_ms,(now-self.last_bytes)*1000)
        self.last_bytes=now
        if self.sync_pending:
            # A new fd can start partway through a COBS packet.
            i=data.find(b"\0")
            if i<0:return
            self.sync_pending=False
            data=data[i+1:]
        super().feed(data)

    def frame(self, typ, seq, uptime, boot, p):
        if boot == USB and typ == 0x34:
            v = struct.unpack("<16I",p)
            if v[:2] == (MAGIC,39):
                self.hmi_dma=dict(zip("te empty both phase snapshot ring crc frame type loss gaps timeout".split(),v[4:]),uptime=uptime,peer=v[2],version=v[3])
                self.at[39]=time.monotonic()
            if v[:2] == (MAGIC,40):
                self.usb_flow=dict(zip("capacity used peak offered dropped dropped_bytes accepted busy fail stall_ms blockers denied".split(),v[4:]),version=v[3],peer=v[2])
                self.usb_drop_max=max(self.usb_drop_max,self.usb_flow["dropped"])
                self.at[40]=time.monotonic()
            if v[:2] == (MAGIC,42):
                self.hmi_detail=dict(zip("rx_ok duplicate ore fe ne pe tx_dma reset recovery recovery_ms blocker denied".split(),v[4:]),uptime=uptime,peer=v[2],version=v[3])
                self.at[42]=time.monotonic()
            if v[:2] == (MAGIC,43):
                self.hmi_overview=dict(zip("sessions invalid_bi telemetry_hz rx_age_ms hmi_reason encoder_fresh encoder_width encoder_freq encoder_supply cap generation saved_mask".split(),v[4:]),uptime=uptime,peer=v[2],version=v[3])
                self.at[43]=time.monotonic()
            if v[:2] == (MAGIC,33):
                self.bench = dict(zip("active serial op result freq width age".split(),v[4:11]))
                self.bench["version"],self.bench["arm_stage"]=v[11:13]
                self.bench["denied"]=v[13]
                self.at[33]=time.monotonic()
        if boot==MAIN and typ==0x34:
            v=struct.unpack("<16I",p)
            if v[0]==MAGIC and v[1] in (22,23):self.cal_record.feed(v)
            if v[:2]==(MAGIC,20):
                self.nv=dict(zip("cap mask generation zero_mask preview_mask preview_id scale_mask scaled_bus scaled_col slots save_result pin_bad".split(),v[4:]),peer=v[2],uptime=uptime)
            if v[:2]==(MAGIC,29):
                self.diag_peer,self.diag_uptime=v[2],uptime
            if v[:2]==(MAGIC,41):
                self.main_uart=dict(zip("ore fe ne pe te empty both phase snapshot ring cause_ms arm_blockers".split(),v[4:]),cause=v[3]&65535,first_cause=v[3]>>16,peer=v[2],uptime=uptime)
                self.main_uart["stop_cause"]=self.main_uart["arm_blockers"]>>16
                self.main_uart["arm_blockers"]&=0xffff
                self.at[41]=time.monotonic()
            if v[:2]==(MAGIC,37):
                self.limits=dict(zip("energy_mj power_dw policy storage active latched unknown invalid_active invalid_latched trip".split(),v[4:14]),slots=v[3],peer=v[2],pulse_queue_peak=v[14],control_deferred=v[15])
                self.limits.update(col_dv=(self.limits["policy"]&0x7fffffff)>>3,blank_us=self.limits["storage"]>>2)
                self.limits["policy"]=(self.limits["policy"]&7)|((self.limits["policy"]>>28)&8);self.limits["storage"]&=3
            if v[0]==MAGIC and v[1] in (25,26,28):
                op=v[1]
                row=dict(id=v[3],peer=v[2],uptime=uptime,words=list(v[4:]))
                if op==26:
                    reason=(v[5]>>8)&255
                    if v[5]&128:
                        reason=0
                        self.next_last_valid=dict(peer=v[2],id=v[3],uptime=uptime)
                    elif not reason:
                        reason=255 # pre-E33 or unspecified
                    row["next_reason_code"]=reason
                    # E40 extended op26 bits are diagnostic only. Earlier releases
                    # have zero reserved bits and must not be labelled valid.
                    if self.diag and self.diag["version"]>=0x020014:
                        for name,shift in (("lamp_energy",16),("cap_power",20),("lamp_power",24)):
                            code=(v[5]>>shift)&15
                            label=e40_reason(code)
                            row[name+"_reason"]=label
                            if code:
                                key=name+":"+label
                                self.invalid_reasons[key]=self.invalid_reasons.get(key,0)+1
                    
                    self.next_reason_counts[reason]=self.next_reason_counts.get(reason,0)+1
                    prev=self.next_last_valid
                    row["next_last_valid_age_ms"]=((uptime-prev["uptime"])&0xffffffff) if prev and prev["peer"]==v[2] else None
                if op==28 and v[4]&8:
                    row["vce_on_dv"]=v[4]>>16
                self.measurements[op]=row
                flags=v[5] if op!=28 else v[4]
                if op==25 and v[3] and flags&264==264:self.quantized_zero_reports+=1
                for name,bit in {25:(("cap_energy",8),),26:(("lamp_energy",1),("cap_power",16)),28:(("lamp_power",1),)}[op]:
                    if v[3] and not flags&bit:
                        self.invalid_reports[name]=self.invalid_reports.get(name,0)+1
                        if name=="cap_energy":
                            label=("rising_voltage" if flags&256 else "outside_calibration" if flags&96 else
                                   "config_or_cap" if not flags&16 else "voltage_or_samples")
                            key=name+":"+label
                            self.invalid_reasons[key]=self.invalid_reasons.get(key,0)+1
                        if name not in self.first_invalid:
                            self.first_invalid[name]=row
                # Only correlate raw diagnostics with the same session and pulse ID.
                raw=self.measurements.get(28)
                if raw:
                    for name, first in self.first_invalid.items():
                        if name not in self.first_invalid_raw and (first["peer"],first["id"])==(raw["peer"],raw["id"]):
                            self.first_invalid_raw[name]=raw
            if v[:2]==(MAGIC,34):
                self.edge_fault=dict(zip("width_bad period_bad arr_bad stage_bad overrun scan_count_bad pin_bad max_width_error max_period_error max_entry_cnt max_isr_cycles last_width_ticks".split(),v[4:]),fault=v[3])
        if boot==MAIN and self.seq is not None:
            if seq!=(self.seq+1)&65535 or (uptime-self.uptime)&0xffffffff>=0x80000000:
                if self.first_gap is None:
                    self.first_gap=dict(expected=(self.seq+1)&65535,received=seq,
                        missing=(seq-self.seq-1)&65535,previous_uptime=self.uptime,uptime=uptime,type=typ)
                if self.diagnostic:
                    if (uptime-self.uptime)&0xffffffff>=0x80000000:
                        self.main_reboot=dict(previous_uptime=self.uptime,uptime=uptime)
                        # No previous-boot diagnostic may certify post-reset readiness.
                        self.diag=self.limits=self.main_uart=self.nv=None
                        self.cal_record=CalibrationRecord()
                        self.diag_peer=self.diag_uptime=None
                    self.stream_errors+=1
                    self.seq=self.uptime=self.wave_next=None
                else:
                    raise ValueError("Main sequence gap / uptime rollback: "+str(self.first_gap))
        super().frame(typ,seq,uptime,boot,p)
        if boot==USB and typ==0x34 and struct.unpack_from("<I",p,4)[0]==32:
            self.at[32]=time.monotonic()
            self.usb_drop_max=max(self.usb_drop_max,self.usb["drops"])
        if boot==MAIN and typ==0x38:
            first,step,n=struct.unpack_from("<IHB",p)
            check(step==50 and 1<=n<=16,"waveform layout")
            if self.wave_next is not None and first!=self.wave_next:self.wave_gaps+=1
            self.wave_next=(first+step*n)&0xffffffff
        if boot==MAIN and typ==0x36:
            self.at[36]=time.monotonic()
            valid=struct.unpack_from("<H",p,26)[0]
            self.tele["measured_width"]=struct.unpack_from("<I",p,96)[0] if valid&(1<<11) else None
            self.tele["measured_freq"]=struct.unpack_from("<I",p,100)[0] if valid&(1<<12) else None

    def snapshot(self):
        return deepcopy(dict(super().snapshot(),bench=self.bench,wave_gaps=self.wave_gaps,edge_fault=self.edge_fault,stream_errors=self.stream_errors,usb_bytes=self.usb_bytes,limits=self.limits,hmi_dma=self.hmi_dma,usb_flow=self.usb_flow,hmi_detail=self.hmi_detail,hmi_overview=self.hmi_overview,nv=self.nv,main_uart=self.main_uart,main_reboot=self.main_reboot,diag_peer=self.diag_peer,diag_uptime=self.diag_uptime,first_gap=self.first_gap,usb_drop_max=self.usb_drop_max,max_feed_gap_ms=round(self.max_feed_gap_ms,3),measurements=self.measurements,invalid_reports=self.invalid_reports,first_invalid=self.first_invalid,first_invalid_raw=self.first_invalid_raw,quantized_zero_reports=self.quantized_zero_reports,next_reason_counts=self.next_reason_counts,next_last_valid=self.next_last_valid,calibration_record=self.cal_record.record(self.nv),invalid_reasons=self.invalid_reasons))


HMI_DMA_ERRORS=("te","both","phase","snapshot","ring","crc","frame","type","loss","gaps","timeout")

def hmi_dma_delta(now, old):
    check(now is not None and old is not None,"missing HMI DMA diagnostic")
    check(((now["uptime"]-old["uptime"])&0xffffffff)<0x80000000,"HMI uptime rollback")
    return {k:(now[k]-old[k])&0xffffffff for k in HMI_DMA_ERRORS+("empty",)}

START_BLOCKERS=("HMI not on HOME","parameters locked","bench active","stream off","Main disconnected","link paused","NV not received","calibration busy/open","Main not inhibited","command pending","stale Main status","compatibility contract unavailable")
def blocker_text(mask):
    return ", ".join(name for i,name in enumerate(START_BLOCKERS) if mask&(1<<i)) or "none"

class StartReadiness:
    """Require fresh, same-session readiness after the actual sync ACK.

    E28 op40 is periodic, not an atomic promise to accept the next command.
    Two distinct clear reports after sync prevent the observed boot race.
    Firmware remains authoritative; only explicit command-pending rejection
    is eligible for a limited START retry (never AUTO ARM).
    """
    def __init__(self, peer, require_sync, started, expected_hmi_version):
        self.peer=peer
        self.expected_hmi_version=expected_hmi_version
        self.require_sync=require_sync
        self.started=started
        self.synced_at=None
        self.last_flow=started
        self.clear=0

    def observe(self,m,now):
        status=m.status or {}
        limits=m.limits or {}
        flow=m.usb_flow or {}
        if status.get("peer")!=self.peer:
            raise ValueError("bench precondition: Main session changed")
        if status.get("state")!=1 or not status.get("pin_low") or status.get("fault"):
            raise ValueError("bench precondition: Main not safely inhibited")
        if self.require_sync and (status.get("pulses") or status.get("rises") or status.get("falls")):
            raise ValueError("bench precondition: unexpected pulses after reset")
        status_at=m.at.get(16,0)
        if status.get("op")==38 and status.get("result")==0 and now-status_at<.5:
            if self.synced_at is None:self.synced_at=status_at
        stamp=m.at.get(40,0)
        flow_fresh=flow.get("peer")==self.peer and now-stamp<1.5
        if flow_fresh and flow.get("version")!=self.expected_hmi_version:
            raise ValueError("bench precondition: HMI flow version mismatch (expected %06X, got %s)" % (self.expected_hmi_version, flow.get("version")))
        if flow_fresh and flow.get("blockers",0)&3:
            raise ValueError("bench precondition: "+blocker_text(flow["blockers"]))
        synced=not self.require_sync or self.synced_at is not None
        ready=(flow_fresh and flow.get("version")==self.expected_hmi_version and flow.get("blockers")==0
               and now-status_at<.5 and status.get("configured") and not status.get("pending")
               and status.get("result")==0
               and limits.get("peer")==self.peer and now-m.at.get(37,0)<2
               and limits.get("storage",0)&1 and not limits.get("energy_mj")
               and not limits.get("power_dw") and not limits.get("col_dv") and not limits.get("trip")
               and m.usb and m.usb.get("connected") and not m.usb.get("paused"))
        if not ready or not synced:self.clear=0
        if stamp>self.last_flow:
            self.last_flow=stamp
            if ready and synced and (not self.require_sync or stamp>self.synced_at):
                self.clear+=1
        return self.clear>=2 and ready and synced

def start_retryable(ack):
    return (ack.get("op")==START and ack.get("result")==1
            and ack.get("denied")==512 and ack.get("active")==0
            and ack.get("arm_stage")==0)

def classify_failure(first, latest, error):
    # USB stats arrive asynchronously: later evidence is suggestive, not proof
    # that the first missing frame was lost at precisely that layer.
    if "BENCH START" in error or "bench precondition" in error:
        return "BENCH_PRECONDITION"
    if "sequence gap" not in error and "USB drop" not in error:
        return "OTHER"
    u=latest.get("usb") or {}
    h0=first.get("hmi_dma") or {}
    h1=latest.get("hmi_dma") or {}
    d0=first.get("diag") or {}
    d1=latest.get("diag") or {}
    if any(h1.get(k,0)!=h0.get(k,0) for k in HMI_DMA_ERRORS) or any(d1.get(k,0)!=d0.get(k,0) for k in ("crc","frame","loss","seq_gap","timeout")):
        return "UART_OR_SESSION_CHANGE"
    if u.get("drops",0) or latest.get("usb_drop_max",0) or (latest.get("usb_flow") or {}).get("dropped",0):
        return "USB_FORWARDING_LOSS_EVIDENCE"
    return "UNATTRIBUTED_STREAM_GAP"

def valid_profile(f,w):
    return 5<=f<=29999 and 10<=w<=800000 and w<=50*(1000000//f)


def pulse_progress(count,elapsed,freq):
    expected=elapsed*freq/100
    # Boundary phase, status timestamp uncertainty and a small rate tolerance.
    return abs(count-expected)<=2+expected*.005


def next_reason_summary(now,baseline):
    delta={k:now.get(k,0)-baseline.get(k,0) for k in set(now)|set(baseline)}
    check(all(v>=0 for v in delta.values()),"NEXT E counters rolled back")
    total=sum(delta.values())
    busy=delta.get(2,0)
    return dict(counts=delta,total=total,valid=delta.get(0,0),busy=busy,
                busy_ok=total>0 and busy<=max(2,total//100))

def self_test():
    m=BenchMonitor()
    m.frame(0x34,1,100,USB,struct.pack("<16I",MAGIC,33,7,1,1,2,SET,0,100,400000,200,0,0,0,0,0))
    check(m.bench["active"]==1 and m.bench["freq"]==100 and m.bench["width"]==400000,"USB ack decode")
    check(all(valid_profile(*p) for p in PROFILES_E43),"profile limits")
    check(not valid_profile(30000,10) and not valid_profile(20000,2501),"reject invalid")
    check(pulse_progress(1200,1200,100) and not pulse_progress(0,1200,100),"pulse-rate check")
    check(pulse_progress(3,60,5) and not pulse_progress(0,100,5),"slow pulse check")
    m.frame(0x34,2,101,USB,struct.pack("<16I",MAGIC,33,7,2,1,3,AUTO_ARM,0,100,400000,200,0x020108,2,0,0,0))
    check(m.bench["version"]==0x020108 and m.bench["arm_stage"]==2,"firmware/arm status")
    m.frame(0x34,100,100,MAIN,struct.pack("<16I",MAGIC,34,7,10,1,2,3,4,5,6,7,8,9,10,11,12))
    check(m.edge_fault["width_bad"]==1 and m.edge_fault["fault"]==10,"edge fault decoding")
    m.diagnostic=True
    m.frame(0x34,103,101,MAIN,struct.pack("<16I",MAGIC,34,7,10,*([0]*12)))
    check(m.stream_errors==1 and m.edge_fault["fault"]==10,"diagnostic gap resynchronisation")
    m.reconnect()
    m.feed(b"partial-")
    m.feed(b"frame\0")
    check(not m.sync_pending and not m.buf and not m.errors and m.usb_bytes==14,"initial COBS resync")
    m.feed(b"unframed")
    check(m.buf==b"unframed","no resync after startup")
    m.frame(0x34,104,102,MAIN,struct.pack("<16I",MAGIC,37,7,3,20000,500,3,1,1,1,0,0,0,1,0,0))
    check(m.limits["energy_mj"]==20000 and m.limits["trip"]==1 and m.limits["slots"]==3,"E25 status decode")
    m.frame(0x34,2,100,USB,struct.pack("<16I",MAGIC,39,7,0x02010b,*range(12)))
    check(m.hmi_dma["version"]==0x02010b and m.hmi_dma["te"]==0 and m.hmi_dma["empty"]==1 and m.hmi_dma["timeout"]==11,"E27 DMA status decode")
    before=dict(m.hmi_dma);m.hmi_dma["empty"]+=3
    check(hmi_dma_delta(m.hmi_dma,before)["empty"]==3 and not any(hmi_dma_delta(m.hmi_dma,before)[k] for k in HMI_DMA_ERRORS),"benign empty IRQ")
    m.hmi_dma["phase"]+=1
    check(hmi_dma_delta(m.hmi_dma,before)["phase"]==1,"hard DMA event")
    m.frame(0x34,4,100,USB,struct.pack("<16I",MAGIC,40,7,0x02010c,4096,200,3000,100,2,200,10000,11,0,35,3,1))
    check(m.usb_flow["capacity"]==4096 and m.usb_flow["stall_ms"]==35 and blocker_text(3)=="HMI not on HOME, parameters locked","E28 USB flow/precondition decode")
    check(classify_failure({"hmi_dma":before},{"hmi_dma":before,"usb":{"drops":37}},"Main sequence gap")=="USB_FORWARDING_LOSS_EVIDENCE","gap classification")
    check(classify_failure({"hmi_dma":before},{"hmi_dma":m.hmi_dma},"Main sequence gap")=="UART_OR_SESSION_CHANGE","UART classification")
    m.frame(0x34,105,103,MAIN,struct.pack("<16I",MAGIC,37,7,3,0,0,0x80000000|(200<<3),1|(200<<2),0,0,0,0,0,0,0,0))
    check(m.limits["policy"]==8 and m.limits["col_dv"]==200 and m.limits["blank_us"]==200,"E30 WARN decode")
    m.frame(0x34,106,104,MAIN,struct.pack("<16I",MAGIC,25,7,1,2,259,0,1,0,0,0,0,0,0,0,0))
    check(m.invalid_reports["cap_energy"]==1 and m.first_invalid["cap_energy"]["id"]==1,"E30 invalid report capture")
    saved=m.snapshot()
    m.frame(0x34,107,105,MAIN,struct.pack("<16I",MAGIC,28,7,1,*range(12)))
    check(28 not in saved["measurements"] and not saved["first_invalid_raw"],"E31 snapshots immutable")
    check(m.first_invalid_raw["cap_energy"]["id"]==1,"E31 matching raw diagnostics")
    m.frame(0x34,108,106,MAIN,struct.pack("<16I",MAGIC,25,7,2,2,259,0,1,0,0,0,0,0,0,0,0))
    check(saved["invalid_reports"]["cap_energy"]==1 and m.invalid_reports["cap_energy"]==2,"E31 counter snapshot immutable")
    m.frame(0x34,109,107,MAIN,struct.pack("<16I",MAGIC,25,7,3,2,279|8,0,3,0,0,0,0,0,0,0,0))
    check(m.quantized_zero_reports==1 and saved["quantized_zero_reports"]==0,"E32 corrected report count and snapshot")
    check(acquisition_deadline(False)==76800 and acquisition_deadline(True)==87040,"E34 version-specific acquisition deadline")
    check(next_reason_summary({0:255,2:5},{0:5,2:3})["busy_ok"],"E35 warm-up exclusion")
    check(not next_reason_summary({0:5,2:250},{})["busy_ok"],"E35 busy regression")
    check(next_reason_summary({4:250},{})["busy_ok"],"E35 real invalid data remains distinct")
    safe=dict(state=1,pin_low=1,fault=0,pulses=0,rises=0,falls=0)
    check(watchdog_reset_verified({"reset":0x20},safe),"E36 watchdog-reset proof")
    check(not watchdog_reset_verified({"reset":0x10},safe),"E36 ordinary reset rejected")
    check(not watchdog_reset_verified({"reset":0x20},dict(safe,rises=1)),"E36 post-reset pulse rejected")
    check(not watchdog_reset_verified({"reset":0x20},dict(safe,pin_low=0)),"E36 unsafe pin rejected")
    print("E24/E25/E27/E28/E30/E31/E32/E33/E34/E35/E36 profile monitor self-test PASS")


def watchdog_reset_verified(diag,status):
    # RCC_CSR.IWDGRSTF bit 29 transmitted as CSR >> 24.
    return bool(diag and status and diag.get("reset",0)&0x20
                and status.get("state")==1 and status.get("pin_low")==1
                and not status.get("fault") and status.get("pulses")==0
                and status.get("rises")==0 and status.get("falls")==0)

def watchdog_transition_verified(before,after, main_version=0x020011, hmi_version=0x020116):
    old=before.get("status") or {}
    st=after.get("status") or {}
    d=after.get("diag") or {}
    old_limits=before.get("limits") or {}
    limits=after.get("limits") or {}
    h0=before.get("hmi_detail") or {}
    h1=after.get("hmi_detail") or {}
    reboot=after.get("main_reboot") or {}
    old_nv=before.get("nv") or {}
    nv=after.get("nv") or {}
    ack=after.get("bench") or {}
    old_ack=before.get("bench") or {}
    keys=("energy_mj","power_dw","col_dv","blank_us","policy","slots","storage")
    return bool(reboot and reboot["previous_uptime"]>=old.get("uptime",0)
        and old.get("peer") and st.get("peer") and st["peer"]!=old["peer"]
        and after.get("diag_peer")==st["peer"]==limits.get("peer")==h1.get("peer")==nv.get("peer")
        and ack.get("op")==WATCHDOG and ack.get("result")==0 and not ack.get("active") and ack.get("serial")!=old_ack.get("serial")
        and all(k in old_nv and old_nv[k]==nv.get(k) for k in ("cap","mask","generation","slots"))
        and d.get("version")==main_version and h1.get("version")==hmi_version
        and (main_version<0x020013 or (d.get("contract")==0x3901 and d.get("caps",0)&0xff==0xff))
        and h1.get("uptime",0)>h0.get("uptime",0)
        and after.get("diag_uptime") is not None and after["diag_uptime"]<=st.get("uptime",0)+100
        and limits.get("storage",0)&1 and all(k in old_limits and old_limits[k]==limits.get(k) for k in keys)
        and watchdog_reset_verified(d,st))

def acquisition_deadline(e34):
    return 87040 if e34 else 76800

def run(args):
    print("LOGIC ONLY: HV physically isolated, stored energy discharged, calibration source disconnected.",flush=True)
    check(args.hv_isolated,"--hv-isolated is required (physical isolation, not software HV OFF)")
    m=BenchMonitor()
    block_deadline=acquisition_deadline(args.e34 or args.e35 or args.e36 or args.e37)
    report={"result":"RUNNING","main_clock_hz":170000000 if args.e34 or args.e35 or args.e36 or args.e37 else 150000000,"block_deadline_cycles":block_deadline,"seconds_per_profile":args.seconds_per_profile,"lease_test":args.lease_test,"profiles":[],"requested_profiles":args.profiles,"events":[],"port":args.port,"e25":args.e25,"read_limits":args.read_limits,"started":datetime.now().isoformat()}
    profiles=[(PROFILES_E43 if args.e43 else PROFILES)[i-1] for i in args.profiles] if not args.lease_test else [PROFILES[0]]
    output=Path(args.out)
    check(not output.exists(),"output report already exists")
    # Create the initial durable checkpoint before opening USB.
    atomic_json(output,report)
    writer=ReportWriter(output)
    def save():
        report["writer"]=writer.metrics()
        writer.submit(report)
    p=None
    keep=False
    hmi_base=None
    next_keep=0.
    def event(label, **data):
        report["events"].append(dict(at=datetime.now().isoformat(),event=label,**data))
        save()
    def open_port(deadline):
        while time.monotonic()<deadline:
            try:
                return BenchPort(args.port)
            except OSError as exc:
                event("port unavailable",error=str(exc))
                time.sleep(2)
        raise OSError("USB port unavailable")
    def pump(strict=True):
        nonlocal next_keep
        now=time.monotonic()
        if keep and now>=next_keep:
            p.send("BENCH KEEP")
            next_keep=now+.5
        m.feed(p.read())
        if strict:
            writer.check()
            check(not m.errors,"USB decode error")
            if m.status:check(not m.status["fault"],"Main fault "+str(m.status["fault"]))
            if m.metrics:
                check(m.metrics["block_cycles"]<block_deadline and m.metrics["dma_lag"]<=1,"acquisition deadline/lag")
                check(not any(m.metrics[k] for k in ("edge_errors","tx_errors","dropped")),"Main acquisition error")
            if m.usb:check(not m.usb["drops"] and not m.usb_drop_max,"USB drop")
            if args.e28 and m.usb_flow:check(not m.usb_flow["dropped"],"USB drop (HMI FIFO)")
            if args.e37 and hmi_base is not None and m.main_uart is not None and m.hmi_overview is not None and m.hmi_detail is not None:
                check(now-m.at.get(41,0)<3 and now-m.at.get(42,0)<3 and now-m.at.get(43,0)<3,"E37 diagnostic status stale")
            if hmi_base is not None:
                d=hmi_dma_delta(m.hmi_dma,hmi_base)
                check(not any(d[k] for k in HMI_DMA_ERRORS),"HMI RX regression: "+str(d))
                check(now-m.at.get(39,0)<3,"stale HMI DMA status")
    def wait(pred,secs,label):
        end=time.monotonic()+secs
        while time.monotonic()<end:
            pump()
            if m.status and time.monotonic()-m.at.get(16,0)<.5 and pred():return
        raise ValueError("timeout: "+label)
    def command_ack(op,line):
        prev=m.bench["serial"] if m.bench else None
        stamp=m.at.get(33,0)
        p.send(line)
        wait(lambda:m.bench and m.at.get(33,0)>stamp and m.bench["serial"]!=prev and m.bench["op"]==op,5,line)
        return dict(m.bench)
    def command(op,line,expected=0):
        ack=command_ack(op,line)
        check(ack["result"]==expected,"unexpected HMI command result: "+line+(" ("+blocker_text(ack["denied"])+")" if op==START and args.e28 else ""))
    def start_e28():
        peer=m.status["peer"]
        require_sync=args.fresh_main
        for attempt in range(1,4):
            gate=StartReadiness(peer,require_sync,time.monotonic(),m.hmi_dma["version"])
            deadline=time.monotonic()+12
            while time.monotonic()<deadline:
                pump()
                if gate.observe(m,time.monotonic()):break
            else:
                mask=(m.usb_flow or {}).get("blockers",0)
                raise ValueError("bench precondition: readiness timeout ("+blocker_text(mask)+
                                 ", sync_ack="+str(gate.synced_at is not None)+")")
            event("bench readiness confirmed",attempt=attempt,sync_ack=gate.synced_at is not None,snapshot=m.snapshot())
            ack=command_ack(START,"BENCH START")
            event("bench START reply",attempt=attempt,ack=ack,snapshot=m.snapshot())
            if ack["result"]==0:return
            if not start_retryable(ack) or attempt==3:
                raise ValueError("unexpected HMI command result: BENCH START ("+blocker_text(ack["denied"])+")")
            # The fresh NACK explicitly confirmed no active session or arm.
            # Retry only START, after two further fresh clear flow reports.
            require_sync=False
        raise AssertionError("unreachable START retry state")
    def set_profile(f,w,running):
        prior=m.status["configured"]
        same=bool(m.tele and m.tele["freq"]==f and m.tele["width"]==w and m.tele["accepted"])
        command(SET,f"BENCH SET {f} {w}")
        check(m.bench["active"] and m.bench["freq"]==f and m.bench["width"]==w,"setpoint ack mismatch")
        wait(lambda:m.bench["active"] and m.status["state"]==(3 if running else 1)
             and m.status["configured"] and not m.status["pending"]
             and (same or m.status["configured"]!=prior)
             and m.tele and m.tele["accepted"] and m.tele["freq"]==f and m.tele["width"]==w,
             45,"Main accepted frequency/width")
    def counter_baseline():
        stamp=m.at.get(29,0)
        wait(lambda:m.diag and m.at.get(29,0)>stamp,3,"Main counters")
        return dict(m.diag)
    def inhibited():
        wait(lambda:m.status["state"]==1 and m.status["peer"] and m.status["pin_low"]
             and m.status["rises"]==m.status["falls"] and m.bench and not m.bench["active"],8,"lease ended / output inhibited")
        count=m.status["pulses"];end=time.monotonic()+3
        while time.monotonic()<end:
            pump()
            check(m.status["state"]==1 and m.status["pin_low"] and m.status["pulses"]==count,
                  "unexpected pulse after stop")
    def start_stream():
        nonlocal p
        # Startup retries never issue BENCH START or AUTO ARM. Only retry
        # actual silence, not Main faults, malformed data or link errors.
        for attempt in range(1,4):
            p=open_port(time.monotonic()+10)
            m.reconnect()
            event("stream startup attempt",attempt=attempt)
            start=time.monotonic();next_start=start
            while time.monotonic()-start<5:
                if time.monotonic()>=next_start:
                    p.start_stream();next_start=time.monotonic()+1
                pump()
                if m.last_bytes:break
            if m.last_bytes:
                wait(lambda:m.status["state"]==1 and m.status["peer"] and m.status["pin_low"] and m.diag and m.timing and m.metrics and m.transport and m.usb and m.usb["connected"],15,"E24 Main ready")
                event("stream ready",attempt=attempt,snapshot=m.snapshot())
                return
            event("USB stream silent",attempt=attempt)
            p.close();p=None
            time.sleep(.5)
        raise ValueError("USB stream silent after 3 startup attempts")
    try:
        start_stream()
        if args.e27 or args.e28:
            wait(lambda:m.hmi_dma is not None and time.monotonic()-m.at.get(39,0)<2,5,"E27 HMI DMA status")
            hmi_base=dict(m.hmi_dma)
            check(m.hmi_dma["version"]==(0x02011c if getattr(args,"e43",False) else 0x02011b if args.e42 else 0x02011a if args.e41 else 0x020119 if args.e40 else 0x020118 if args.e39 else 0x020117 if args.e38 else 0x020116 if args.e37 else 0x020115 if args.e36 else 0x020113 if args.e35 else 0x020112 if args.e34 else 0x020111 if args.e33 else 0x020110 if args.e32 else 0x02010f if args.e31 else 0x02010e if args.e30 else 0x02010d if args.e29 else 0x02010c if args.e28 else 0x02010b),"Matching HMI firmware required")
            if args.e28:wait(lambda:m.usb_flow and time.monotonic()-m.at.get(40,0)<2,5,"E28 USB diagnostics")
            report["hmi_dma_baseline"]=hmi_base
        if args.e25:
            check(m.diag["version"]==(0x020016 if getattr(args,"e43",False) else 0x020015 if args.e42 else 0x020015 if args.e41 else 0x020014 if args.e40 else 0x020013 if args.e39 else 0x020012 if args.e38 else 0x020011 if args.e37 else 0x020010 if args.e36 else 0x02000f if args.e35 else 0x02000e if args.e34 else 0x02000d if args.e33 else 0x02000c if args.e32 else 0x02000b if args.e31 else 0x02000a if args.e30 else 0x020009 if args.e29 else 0x020008 if args.e27 or args.e28 else 0x020007 if args.e26 else 0x020006) and m.diag["caps"]&(64 if args.e26 or args.e27 or args.e28 else 32),"Matching Main firmware required")
            if args.e39:check(m.diag.get("contract")==0x3901 and m.diag["caps"]&0xff==0xff,"E39 compatibility contract/capabilities required")
            wait(lambda:m.limits and m.limits["peer"]==m.status["peer"] and time.monotonic()-m.at.get(37,0)<2,5,"E25 limit status")
            if args.e37:
                wait(lambda:m.main_uart and m.hmi_detail and m.hmi_overview and m.nv and m.nv["peer"]==m.status["peer"] and m.main_uart["peer"]==m.status["peer"] and m.hmi_detail["peer"]==m.status["peer"] and time.monotonic()-m.at.get(41,0)<3 and time.monotonic()-m.at.get(42,0)<2,5,"E37 detailed diagnostics")
            if args.e40:
                wait(lambda:m.cal_record.record(m.nv) is not None and m.nv["peer"]==m.status["peer"] and
                     m.hmi_overview and m.hmi_overview["peer"]==m.status["peer"] and
                     time.monotonic()-m.at.get(43,0)<2,10,"complete saved calibration record and current HMI status")
                check(m.nv["peer"]==m.status["peer"] and m.hmi_overview["peer"]==m.status["peer"] and
                      (m.hmi_overview["cap"],m.hmi_overview["generation"],m.hmi_overview["saved_mask"])==
                      (m.nv["cap"],m.nv["generation"],m.nv["mask"]),"Main/HMI calibration metadata mismatch")
                if args.expect_nv_from:
                    previous=json.loads(Path(args.expect_nv_from).read_text())
                    check(previous.get("result")=="PASS","previous report not PASS")
                    prior=previous.get("final",{})
                    check(nv_matches(prior,m.snapshot()),"persistent calibration/capacitance mismatch against prior report")
                    if prior.get("calibration_record") is not None:
                        check(prior["calibration_record"]==m.cal_record.record(m.nv),"saved calibration content changed since prior report")
                    report["prior_nv_verified"]=True
                report["automatic_identity_checks"]="PASS"
            report["limits_preflight"]=m.snapshot()
            if args.watchdog_test:
                # Main authority also checks state, token, calibration, timer and pin.
                # This mode never starts a lease or issues ARM. Do not retry reset.
                gate=StartReadiness(m.status["peer"],False,time.monotonic(),m.hmi_dma["version"])
                deadline=time.monotonic()+12
                while time.monotonic()<deadline:
                    pump()
                    if gate.observe(m,time.monotonic()) and m.hmi_detail and not m.hmi_detail["blocker"]:break
                else:raise ValueError("watchdog test readiness timeout")
                before=m.snapshot()
                check(before["status"]["uptime"]>3000,"Main uptime too short to prove fresh reset")
                check(before["limits"]["storage"]&1,"invalid journal before watchdog test")
                pair=(0x020016,0x02011c) if getattr(args,"e43",False) else (0x020015,0x02011b) if args.e42 else (0x020015,0x02011a) if args.e41 else (0x020014,0x020119) if args.e40 else (0x020013,0x020118) if args.e39 else (0x020012,0x020117) if args.e38 else (0x020011,0x020116)
                event("watchdog preflight",snapshot=before)
                m.diagnostic=True
                hmi_base=None
                p.send("BENCH WATCHDOG")
                # Reset intentionally interrupts sequence; all nonzero post-reset
                # pulse/edge counts or pin faults remain hard failures.
                end=time.monotonic()+15
                while time.monotonic()<end:
                    pump(False)
                    if watchdog_transition_verified(before,m.snapshot(),*pair):
                        break
                else:raise ValueError("fresh IWDG reset/inhibited state not verified")
                event("watchdog reset observed",snapshot=m.snapshot())
                recovered_peer=m.status["peer"]
                end=time.monotonic()+(10 if args.e38 else 3)
                while time.monotonic()<end:
                    pump(False)
                    check(watchdog_transition_verified(before,m.snapshot(),*pair) and m.status["peer"]==recovered_peer,"post-watchdog state changed")
                    now=time.monotonic()
                    check(now-m.at.get(16,0)<1 and now-m.at.get(29,0)<3 and now-m.at.get(41,0)<3 and now-m.at.get(42,0)<3,"post-watchdog telemetry stale")
                if args.e40:
                    after=m.snapshot()
                    check(before["calibration_record"] is not None and
                          before["calibration_record"]==after["calibration_record"],"saved calibration content changed after watchdog")
                    report["calibration_content_retained"]=True
                report["watchdog_reset_verified"]=True
                report["result"]="PASS"
                print("PASS: new IWDG reset, stored limits and calibration metadata retained, output inhibited, zero post-reset pulses.",flush=True)
                return 0
            if args.idle_seconds:
                main_base=counter_baseline()
                report["idle_baseline"]=m.snapshot()
                save()
                start=time.monotonic()
                next_sample=start
                count=m.status["pulses"]
                peer=m.status["peer"]
                while time.monotonic()-start<args.idle_seconds:
                    pump()
                    now=time.monotonic()
                    check(now-m.at.get(16,0)<1 and now-m.at.get(29,0)<3,"stale Main telemetry")
                    check(m.status["state"]==1 and m.status["pin_low"] and m.status["pulses"]==count and m.status["peer"]==peer,"idle state changed")
                    delta(m.diag,main_base,{})
                    if now>=next_sample:
                        event("idle sample",elapsed=round(now-start,1),snapshot=m.snapshot())
                        print("Idle:",round(now-start),"s",hmi_dma_delta(m.hmi_dma,hmi_base),flush=True)
                        next_sample=now+10
                delta(counter_baseline(),main_base,{})
                report["idle_delta"]=hmi_dma_delta(m.hmi_dma,hmi_base)
                report["result"]="PASS"
                return 0
            if args.read_limits:
                report["result"]="PASS" if m.limits["storage"]&1 else "FAIL"
                if report["result"]=="FAIL":report["error"]="Main limit journal invalid"
                print("Stored limits:",m.limits,flush=True)
                print("Main reset flags: %04XH, uptime: %d ms, pulses: %d" %
                      (m.diag["reset"],m.status["uptime"],m.status["pulses"]),flush=True)
                if args.expect_watchdog_reset:
                    report["watchdog_reset_verified"]=watchdog_reset_verified(m.diag,m.status)
                    if not report["watchdog_reset_verified"]:
                        report["result"]="FAIL";report["error"]="IWDG reset / inhibited zero-pulse state not verified"
                    print("Watchdog reset:", "PASS" if report["watchdog_reset_verified"] else "FAIL",flush=True)
                return int(report["result"]!="PASS")
            check(m.limits["storage"]&1 and not m.limits["energy_mj"] and not m.limits["power_dw"] and not m.limits.get("col_dv"),
                  "E25 soak requires verified valid stored energy, power and collector limits OFF")
        else:check(m.diag["version"]==0x020005 and m.diag["caps"]&16,"Main E24 required")
        if args.fresh_main:
            check(m.status["uptime"]<60000 and m.status["pulses"]==0 and m.status["rises"]==0 and m.status["falls"]==0,"Main reset not verified")
        if args.e28:start_e28()
        else:command(START,"BENCH START")
        check(m.bench["active"] and m.bench["version"]==(0x02011c if getattr(args,"e43",False) else 0x02011b if args.e42 else 0x02011a if args.e41 else 0x020119 if args.e40 else 0x020118 if args.e39 else 0x020117 if args.e38 else 0x020116 if args.e37 else 0x020115 if args.e36 else 0x020113 if args.e35 else 0x020112 if args.e34 else 0x020111 if args.e33 else 0x020110 if args.e32 else 0x02010f if args.e31 else 0x02010e if args.e30 else 0x02010d if args.e29 else 0x02010c if args.e28 else 0x02010b if args.e27 else 0x02010a if args.e26 else 0x020109 if args.e25 else 0x020108),"Matching HMI Debug lease required")
        keep=True
        # Reject out-of-range values and excessive duty without altering the tuple.
        old=(m.bench["freq"],m.bench["width"])
        for invalid in ("BENCH SET 30000 10" if args.e43 else "BENCH SET 20001 10","BENCH SET 20000 800000"):
            command(SET,invalid,expected=1)
            check((m.bench["freq"],m.bench["width"])==old,"invalid command altered setpoints")
        report["invalid_commands"]="PASS"
        set_profile(*profiles[0],False)
        command(AUTO_ARM,"BENCH AUTO ARM")
        wait(lambda:m.status["state"]==3 and m.bench and m.bench["active"] and m.bench["arm_stage"]==2,10,"USB challenge/arm")
        event("USB arm verified",snapshot=m.snapshot())
        if args.lease_test:
            print("Withholding USB keepalive to test host-loss disarm.",flush=True)
            keep=False
            hmi_base=None
            inhibited()
            report["lease_expiry"]=m.snapshot()
            print("PASS: lease expired, output inhibited, no automatic restart.",flush=True)
        else:
            initial=counter_baseline()
            peer=m.status["peer"]
            for f,w in profiles:
                set_profile(f,w,True)
                # Do not compare pulses until the new waveform has been confirmed.
                start=time.monotonic();count=m.status["pulses"];start_uptime=m.status["uptime"]
                sample=start+10;measured=False;wave_gaps=m.wave_gaps;next_baseline=None
                record={"freq_chz":f,"width_us":w,"start":m.snapshot(),"result":"RUNNING"}
                report["profiles"].append(record);save()
                print(f"Profile: {f/100:.2f} Hz, {w} us, {args.seconds_per_profile} s",flush=True)
                end=start+args.seconds_per_profile
                while time.monotonic()<end:
                    pump()
                    now=time.monotonic()
                    check(time.monotonic()-m.at.get(16,0)<1,"stale status")
                    check(time.monotonic()-m.at.get(33,0)<2 and m.bench["active"],"lease lost")
                    check(m.wave_gaps==wave_gaps,"unexpected waveform sample gap")
                    check(now-m.at.get(32,0)<2 and m.usb and m.usb["connected"] and not m.usb["paused"],"USB status lost")
                    check(now-m.at.get(36,0)<1,"stale measured telemetry")
                    check(m.status["state"]==3 and m.status["peer"]==peer,"unexpected disarm/session change")
                    check(m.tele["freq"]==f and m.tele["width"]==w and m.tele["accepted"] and not m.status["pending"],"setpoint changed")
                    check(0<=m.status["rises"]-m.status["falls"]<=1,"pulse edge mismatch")
                    if m.status["pulses"]-count>=2 and m.tele["measured_width"] is not None and m.tele["measured_freq"] is not None:
                        check(abs(m.tele["measured_width"]-w)<=2,"measured width mismatch")
                        check(abs(m.tele["measured_freq"]-f)<=max(1,f*.002),"measured frequency mismatch")
                        measured=True
                    if now>=sample:
                        check(pulse_progress(m.status["pulses"]-count,((m.status["uptime"]-start_uptime)&0xffffffff)/1000,f),"pulse frequency mismatch")
                        print(f"  {int(now-start)} s, {m.status['pulses']-count} pulses, block={m.metrics['block_cycles']}",flush=True)
                        for op in (19,29,30,31):
                            check(now-m.at.get(op,0)<5,f"stale Main diagnostic {op}")
                        if args.e25:
                            check(now-m.at.get(37,0)<3 and m.limits["peer"]==peer and m.limits["storage"]&1 and not m.limits["energy_mj"] and not m.limits["power_dw"] and not m.limits.get("col_dv") and not m.limits["trip"],"E25 limits state changed")
                        delta(m.diag,initial,{})
                        if (args.e35 or args.e36 or args.e37) and next_baseline is None:
                            next_baseline=dict(m.next_reason_counts)
                            record["next_steady_baseline"]=next_baseline
                            record["invalid_steady_baseline"]=dict(m.invalid_reasons)
                        record["progress"]=m.snapshot();save();sample=now+10
                check(pulse_progress(m.status["pulses"]-count,((m.status["uptime"]-start_uptime)&0xffffffff)/1000,f),"final pulse frequency mismatch")
                check(measured,"no valid measured width/frequency after transition")
                delta(counter_baseline(),initial,{})
                if args.e35 or args.e36 or args.e37:
                    check(next_baseline is not None,"E35 NEXT E warm-up missing")
                    summary=next_reason_summary(m.next_reason_counts,next_baseline)
                    record["next_steady"]=summary
                    if args.e40:
                        base=record["invalid_steady_baseline"]
                        record["invalid_steady_reasons"]={k:v-base.get(k,0) for k,v in m.invalid_reasons.items() if v>base.get(k,0)}
                    save()
                    print("  NEXT E steady:",summary,flush=True)
                    # Genuine invalid voltage/residual/no-history remain visible.
                    # Require elimination of phase-dependent BUSY, not valid
                    # energy data when measurements cannot support it.
                    check(summary["busy_ok"],"E35 NEXT E busy regression")
                record["result"]="PASS";record["end"]=m.snapshot();save()
            hmi_base=None
            command(END,"BENCH END")
            keep=False
            hmi_base=None
            inhibited()
        report["result"]="PASS"
    except (Exception,KeyboardInterrupt) as exc:
        keep=False
        report["result"]="FAIL";report["error"]=str(exc) or type(exc).__name__
        report["first_failure"]=m.snapshot()
        if report["profiles"] and report["profiles"][-1]["result"]=="RUNNING":
            report["profiles"][-1]["result"]="FAIL"
        print("FAIL:",report["error"],flush=True)
        # Stop before attempting disk I/O; no reset or second ARM on failure.
        if p is not None:
            try:p.send("BENCH END");p.send("BENCH DISARM")
            except (OSError,ValueError):pass
        try:
            save()
        except OSError as exc:
            print("Report write failed:",exc,flush=True)
        m.diagnostic=True
        end=time.monotonic()+args.diagnostic_seconds
        retry_at=time.monotonic()+3
        while time.monotonic()<end:
            try:
                if p is None:
                    p=BenchPort(args.port);m.reconnect()
                    p.start_stream()
                    retry_at=time.monotonic()+3
                    p.send("BENCH END");p.send("BENCH DISARM")
                    event("USB reconnected, read-only diagnosis")
                pump(False)
                if time.monotonic()>=retry_at and (not m.last_bytes or time.monotonic()-m.last_bytes>=3):
                    # Open fd with no input is a failure too; reopen the
                    # same identity even if read() did not raise.
                    event("diagnostic USB silence",usb_bytes=m.usb_bytes)
                    p.close();p=None
                    continue
                if m.status and time.monotonic()-m.at.get(16,0)<1 and m.status["state"] in (0,1,5) and m.status["pin_low"]:
                    report["stop_observed"]=m.snapshot()
                if int(time.monotonic())%5==0 and not report.get("diagnostic_checkpoint")==int(time.monotonic()):
                    report["diagnostic_checkpoint"]=int(time.monotonic());report["diagnostic_latest"]=m.snapshot();save()
            except (OSError,ValueError,struct.error) as err:
                if p is not None:
                    try:p.close()
                    except OSError:pass
                    p=None
                try:event("diagnostic interruption",error=str(err))
                except OSError:pass
                time.sleep(2)
            except KeyboardInterrupt:
                break
        print("No automatic rearm after failure. Keep HV isolated; verify output inhibited.",flush=True)
    finally:
        keep=False
        report["final"]=m.snapshot()
        report["finished"]=datetime.now().isoformat()
        report["untested_profiles"]=args.profiles[len(report["profiles"]):] if not args.lease_test and not args.read_limits and not args.idle_seconds else []
        if p is not None:
            try:p.close()
            except OSError:pass
        if report["result"]=="FAIL":
            report["failure_class"]=classify_failure(report.get("first_failure",report["final"]),report["final"],report.get("error",""))
        report["writer"]=writer.metrics()
        writer.finish(report)
        print("Report:",output,flush=True)
    return 0 if report["result"]=="PASS" else 1


if __name__=="__main__":
    ap=argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--port",default="/dev/ttyACM0")
    ap.add_argument("--seconds-per-profile",type=int,default=3600)
    ap.add_argument("--lease-test",action="store_true")
    ap.add_argument("--profiles",type=lambda s:[int(i) for i in s.split(",")],default=list(range(1,9)),help="comma-separated profile indices 1..8")
    ap.add_argument("--out",default="e24-run-"+datetime.now().strftime("%Y%m%d-%H%M%S")+".json")
    ap.add_argument("--self-test",action="store_true")
    ap.add_argument("--e43",action="store_true",help="Require E43 HMI and Main")
    ap.add_argument("--e42",action="store_true",help="Require E42 HMI with unchanged E41 Main")
    ap.add_argument("--e41",action="store_true",help="Require E41 pair and full stored calibration verification")
    ap.add_argument("--e40",action="store_true",help="Require E40 pair and full stored calibration verification")
    ap.add_argument("--expect-nv-from",help="Prior passing JSON report for retention across firmware update")
    ap.add_argument("--e39",action="store_true",help="Require E39 release and compatibility contract")
    ap.add_argument("--e38",action="store_true",help="Require E38 pair and detailed diagnostics")
    ap.add_argument("--e37",action="store_true",help="Require E37 pair and detailed diagnostics")
    ap.add_argument("--watchdog-test",action="store_true",help="One inhibited debug-only IWDG test; never arms")
    ap.add_argument("--e36",action="store_true",help="Require E36 pair and verify all limits OFF")
    ap.add_argument("--e35",action="store_true",help="Require E35 pair and verify all limits OFF")
    ap.add_argument("--e34",action="store_true",help="Require E34 170 MHz Main / HMI pair and verify all limits OFF")
    ap.add_argument("--e33",action="store_true",help="Require E33 pair and verify all limits OFF")
    ap.add_argument("--e32",action="store_true",help="Require E32 pair and verify all limits OFF")
    ap.add_argument("--e31",action="store_true",help="Require E31 pair and verify all limits OFF")
    ap.add_argument("--e30",action="store_true",help="Require E30 pair and verify all limits OFF")
    ap.add_argument("--e29",action="store_true",help="Require E29 pair and verify all limits OFF")
    ap.add_argument("--e28",action="store_true",help="Require HMI E28 / Main E27 and USB diagnostics")
    ap.add_argument("--e27",action="store_true",help="Require E27 pair and monitor detailed HMI DMA counters")
    ap.add_argument("--e26",action="store_true",help="Require E26 debug pair")
    ap.add_argument("--fresh-main",action="store_true",help="Require freshly reset Main, zero pulses before arm")
    ap.add_argument("--e25",action="store_true",help="Require E25 pair; verify both stored limits OFF before any arm")
    ap.add_argument("--idle-seconds",type=int,default=0,help="E27 inhibited link monitor; never arms")
    ap.add_argument("--expect-watchdog-reset",action="store_true",help="Read-only E36 verification of IWDG flag and inhibited zero-pulse state")
    ap.add_argument("--read-limits",action="store_true",help="Read E25 Main stored limits and exit without arming")
    ap.add_argument("--hv-isolated",action="store_true",help="assert HV source physically disconnected, stored energy discharged and calibration source disconnected")
    ap.add_argument("--diagnostic-seconds",type=int,default=60)
    ap.add_argument("--rehearsal",action="store_true",help="200 Hz profiles first, then the remaining profiles, 60 s each")
    args=ap.parse_args()
    if args.e43:args.e42=True
    if args.e42:args.e41=True
    if args.e41:args.e40=True
    if args.e40:args.e39=True
    if args.e39:args.e38=True
    if args.e38:args.e37=True # inherit detailed diagnostics, with exact E38 versions
    if args.e29 or args.e30 or args.e31 or args.e32 or args.e33 or args.e34 or args.e35 or args.e36 or args.e37:args.e28=True
    if args.self_test:self_test()
    else:
        if args.watchdog_test and not (args.e37 and args.read_limits and not args.lease_test and not args.idle_seconds and not args.rehearsal):ap.error("watchdog test requires --e37 or --e38 with --read-limits, no other mode")
        if args.expect_watchdog_reset and not (args.e36 and args.read_limits):ap.error("watchdog verification requires --e36 --read-limits")
        if args.idle_seconds and (not (args.e27 or args.e28) or args.idle_seconds<10 or args.lease_test or args.read_limits or args.rehearsal):ap.error("idle monitor requires --e27 or --e28 and >=10 seconds, no other test mode")
        if args.read_limits or args.e26 or args.e27 or args.e28:args.e25=True
        if not args.hv_isolated:ap.error("physical HV isolation confirmation required")
        if args.diagnostic_seconds<5:ap.error("minimum diagnostic window 5 seconds")
        if (args.e35 or args.e36 or args.e37) and not (args.lease_test or args.read_limits or args.idle_seconds or args.rehearsal) and args.seconds_per_profile<20:ap.error("E35/E36 profiles require >=20 seconds to measure NEXT E after warm-up")
        if args.rehearsal:
            args.seconds_per_profile=60
            args.profiles=[4,5,1,2,3,6,7,8]
        def stop_signal(signum,frame):
            raise KeyboardInterrupt(f"signal {signum}")
        signal.signal(signal.SIGTERM,stop_signal)
        signal.signal(signal.SIGHUP,stop_signal)
        if not args.profiles or any(i<1 or i>(10 if args.e43 else 8) for i in args.profiles):ap.error("profile indices must be 1..8 (1..10 for E43)")
        if args.seconds_per_profile<60:ap.error("minimum profile duration is 60 s")
        raise SystemExit(run(args))

