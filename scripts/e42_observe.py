#!/usr/bin/env python3
"""E42 verified capture; operator sets/arms; optional monotonic reduction; verified disarm.
Not an independent hardware interlock. First qualification with HV isolated.
"""
import argparse
import json
import secrets
import struct
import time
from datetime import datetime
from pathlib import Path

from e18_capture import MAIN, USB, MAGIC, decode
from e24_overnight import BenchMonitor, BenchPort
from e40_observe import capture_chunk
from e42_replay import replay

HMI_VERSION=0x02011b
MAIN_VERSION=0x020015
DENIALS={1:"HMI/Main not ready or configuration pending",
         2:"HOME not displayed, parameters locked or local edit rejected",
         3:"invalid or increasing requested profile"}

def profile(f,w):
    return 5<=f<=29999 and 10<=w<=800000 and w<=50*(1000000//f)

def nonincrease(old,new):
    return profile(*new) and all(a<=b for a,b in zip(new,old)) and new!=old

def reduction_timeout(old,new=None):
    # A running configuration may not be applied until the next old-period boundary.
    return max(8.0,100.0/min(old[0],new[0] if new else old[0])+4.0)

def fresh(m,ops,now):
    return all(0<=now-m.at.get(op,-1e9)<2.5 for op in ops)

def matches(m,target,cap,now):
    s,t=m.status or {},m.tele or {}
    return bool(fresh(m,(16,36,29,39),now) and s.get("configured") and not s.get("pending")
                and t.get("accepted") and (t.get("freq"),t.get("width"))==target
                and m.nv and m.nv["cap"]==cap and m.nv["peer"]==s.get("peer")
                and m.diag_peer==s.get("peer") and m.hmi_dma and m.hmi_dma["peer"]==s.get("peer")
                and m.diag and m.hmi_dma and m.diag["version"]==MAIN_VERSION and m.diag["caps"]==255
                and m.hmi_dma["version"]==HMI_VERSION)

class Recorder:
    def __init__(self,args):
        self.args=args
        self.start=time.monotonic()
        self.monitor=BenchMonitor()
        self.monitor.diagnostic=True
        self.report=dict(complete=False,note=args.note,expected_profile=list(args.expect),
                         expected_cap_uf=args.cap_uf,snapshots=[],measurements=[],capture_chunks=[],
                         errors=[],decode_errors=0,capture_decode_errors=0,phases=[],commands=[],
                         capture_format=dict(scan_period_us=2,channels=["bus","current","collector"]))
        self.path=Path("e42-observe-"+datetime.now().strftime("%Y%m%d-%H%M%S-%f")+".json")
        self.port=None
        self.buf=bytearray()
        self.last={}
        self.ack=None
        self.ack_at=0
        self.next_snapshot=0
        self.peer=None
        self.epoch=None
        self.authorized=False
        self.synchronized=False
        self.error_baseline=(0,0,0)
    def save(self):
        self.report["final"]=self.monitor.snapshot()
        tmp=self.path.with_suffix(".tmp")
        tmp.write_text(json.dumps(self.report,indent=2))
        tmp.replace(self.path)
    def pump(self):
        data=self.port.read()
        if data:
            now=time.monotonic()
            self.monitor.usb_bytes+=len(data)
            if self.monitor.last_bytes:self.monitor.max_feed_gap_ms=max(self.monitor.max_feed_gap_ms,(now-self.monitor.last_bytes)*1000)
            self.monitor.last_bytes=now
        if not self.synchronized:
            i=data.find(0)
            if i<0:return
            self.synchronized=True
            data=data[i+1:]
        self.buf.extend(data)
        while (i:=self.buf.find(0))>=0:
            packet=bytes(self.buf[:i])
            del self.buf[:i+1]
            if not packet:
                continue
            try:
                typ,seq,uptime,boot,p=decode(packet)
                if typ==0x34:
                    w=struct.unpack("<16I",p)
                    if boot==USB and w[:2]==(MAGIC,45):
                        self.ack=dict(peer=w[2],tag=w[4],op=w[5],result=w[6],f=w[7],w=w[8])
                        self.ack_at=time.monotonic()
                    if boot==MAIN and w[0]==MAGIC and w[1] in (25,26,28):
                        if self.last.get(w[1])!=w:
                            self.last[w[1]]=w
                            self.report["measurements"].append(dict(op=w[1],uptime_ms=uptime,
                                host_s=time.monotonic()-self.start,words=list(w)))
                if boot==MAIN and typ==0x39:
                    try:
                        c=capture_chunk(p)
                        c.update(peer=(self.monitor.status or {}).get("peer"),uptime_ms=uptime,
                                 sequence=seq,host_s=time.monotonic()-self.start)
                        self.report["capture_chunks"].append(c)
                    except (ValueError,struct.error):
                        self.report["capture_decode_errors"]+=1
                self.monitor.frame(typ,seq,uptime,boot,p)
            except (ValueError,struct.error,RuntimeError) as exc:
                self.report["decode_errors"]+=1
                if len(self.report["errors"])<100:self.report["errors"].append(str(exc))
        if len(self.buf)>4096:
            self.buf.clear()
            self.report["decode_errors"]+=1
        now=time.monotonic()
        if now>=self.next_snapshot:
            self.report["snapshots"].append(dict(host_s=now-self.start,telemetry=self.monitor.snapshot()))
            self.next_snapshot=now+1
            self.save()
    def wait(self,predicate,seconds,label,guard=None):
        deadline=time.monotonic()+seconds
        while time.monotonic()<deadline:
            self.pump()
            if guard:guard()
            if predicate():return
        raise RuntimeError(label)
    def identity(self):
        s=self.monitor.status or {}
        return s.get("peer")==self.peer and (s.get("epoch",0)&0x3fffffff)==self.epoch and not self.monitor.main_reboot
    def healthy(self):
        m=self.monitor
        if not self.identity() or m.status.get("fault") or not fresh(m,(16,36),time.monotonic()):
            raise RuntimeError("Main session, fault or telemetry freshness changed")
        if (m.stream_errors,self.report["decode_errors"],self.report["capture_decode_errors"])!=self.error_baseline:
            raise RuntimeError("stream/decode error")
    def reduction_guard(self,old,new):
        self.healthy()
        m=self.monitor
        if m.status["state"]!=3:
            raise RuntimeError("output stopped while confirming reduction")
        actual=(m.tele.get("freq"),m.tele.get("width"))
        if actual not in (old,new):
            raise RuntimeError("unexpected running profile while confirming reduction")
    def command(self,op,target=None):
        # One command, no automatic retry, enable, restoration or increase.
        tag=secrets.randbelow(65535)+1
        while self.ack and self.ack["tag"]==tag:tag=secrets.randbelow(65535)+1
        line=f"D42 {tag}" if op==2 else f"R42 {tag} {target[0]} {target[1]}"
        event=dict(line=line,host_s=time.monotonic()-self.start)
        self.report["commands"].append(event)
        stamp=time.monotonic()
        self.port.send(line)
        def acknowledged():
            a=self.ack
            return self.ack_at>=stamp and a and a["tag"]==tag and a["op"]==op and a["peer"]==self.peer
        self.wait(acknowledged,4,"USB command acknowledgement timeout")
        event["ack"]=self.ack
        if self.ack["result"]:raise RuntimeError(DENIALS.get(self.ack["result"],"command rejected"))
        if target and (self.ack["f"],self.ack["w"])!=target:raise RuntimeError("acknowledged target mismatch")
        return stamp
    def phase(self,target):
        self.healthy()
        m=self.monitor
        entry=dict(target=list(target),start=m.snapshot(),host_s=time.monotonic()-self.start)
        self.report["phases"].append(entry)
        deadline=time.monotonic()+self.args.seconds
        while time.monotonic()<deadline:
            self.pump()
            self.healthy()
            if not matches(m,target,self.args.cap_uf,time.monotonic()) or m.status["state"]!=3:
                raise RuntimeError("running profile changed or output stopped")
        entry["end"]=m.snapshot()
        entry["elapsed_s"]=time.monotonic()-self.start-entry["host_s"]
        entry["pulse_delta"]=(entry["end"]["status"]["pulses"]-entry["start"]["status"]["pulses"])&0xffffffff
        if not entry["pulse_delta"]:raise RuntimeError("no fresh pulses during capture")
        self.save()
    def run(self):
        a=self.args
        m=self.monitor
        try:
            self.port=BenchPort(a.port)
            self.port.start_stream()
            deadline=time.monotonic()+15
            retry=time.monotonic()+2
            while time.monotonic()<deadline:
                self.pump()
                now=time.monotonic()
                if fresh(m,(16,36,29,39,20),now) and m.nv and m.cal_record.record(m.nv):
                    break
                if now>=retry:
                    self.port.start_stream()
                    retry=now+2
            else:raise RuntimeError("complete fresh telemetry/calibration not received")
            if not matches(m,a.expect,a.cap_uf,time.monotonic()):
                raise RuntimeError(f"profile/version/capacitance mismatch: actual {m.tele}, cap={m.nv['cap']}, Main={m.diag['version']:06x}, HMI={m.hmi_dma['version']:06x}")
            if m.status["state"]!=1 or m.status["pin_low"]!=1 or m.status["fault"] or m.status["epoch"]&0xc0000000:
                raise RuntimeError("initial output not confirmed inhibited and fault-free")
            if m.bench and m.bench["active"]:raise RuntimeError("debug bench lease is active")
            self.peer=m.status["peer"];self.epoch=m.status["epoch"]&0x3fffffff
            self.report["baseline"]=m.snapshot()
            self.report["capture_chunks"].clear()
            self.report["measurements"].clear()
            self.last.clear()
            self.error_baseline=(m.stream_errors,self.report["decode_errors"],self.report["capture_decode_errors"])
            self.authorized=True
            print(f"READY: confirmed {a.expect[0]/100:.2f} Hz, {a.expect[1]} us, {a.cap_uf} uF. Manually enable output on HOME.",flush=True)
            def wait_for_manual():
                self.healthy()
                if not matches(m,a.expect,a.cap_uf,time.monotonic()):
                    raise RuntimeError("profile changed while waiting for manual enable")
            self.wait(lambda: m.status["state"]==3,60,"manual enable timeout",wait_for_manual)
            self.phase(a.expect)
            if a.reduce_to:
                self.healthy()
                if not matches(m,a.expect,a.cap_uf,time.monotonic()) or m.status["state"]!=3:
                    raise RuntimeError("cannot confirm pre-reduction profile")
                timeout=reduction_timeout(a.expect,a.reduce_to)
                stamp=self.command(1,a.reduce_to)
                self.report["reduction_confirmation_timeout_s"]=timeout
                self.wait(lambda: m.at.get(36,0)>=stamp and m.at.get(16,0)>=stamp and
                          matches(m,a.reduce_to,a.cap_uf,time.monotonic()) and m.status["state"]==3,
                          timeout,"Main did not confirm reduced profile",
                          lambda: self.reduction_guard(a.expect,a.reduce_to))
                self.phase(a.reduce_to)
            self.report["acquisition_complete"]=True
        except (Exception,KeyboardInterrupt) as exc:
            self.report["error"]=str(exc) or type(exc).__name__
            print("FAIL:",self.report["error"],flush=True)
        finally:
            if self.port is not None:
                if self.authorized:
                    self.report["pre_disable"]=m.snapshot()
                    try:
                        # Attempt even on acquisition failure. No reopen, rearm, or repeat.
                        stamp=self.command(2)
                        self.wait(lambda: self.identity() and m.at.get(16,0)>=stamp and
                                  m.status["state"]==1 and m.status["pin_low"]==1,
                                  8,"Main inhibition not confirmed")
                        count=m.status["pulses"]
                        deadline=time.monotonic()+1
                        while time.monotonic()<deadline:
                            self.pump()
                            if not fresh(m,(16,),time.monotonic()) or not self.identity() or m.status["state"]!=1 or m.status["pin_low"]!=1 or m.status["pulses"]!=count:
                                raise RuntimeError("inhibited state or pulse count changed")
                        if m.at.get(16,0)<=stamp:raise RuntimeError("no fresh inhibited status")
                        self.report["disable_verified"]=True
                    except (Exception,KeyboardInterrupt) as exc:
                        self.report["disable_error"]=str(exc) or type(exc).__name__
                        print("OUTPUT NOT VERIFIED DISABLED: verify manually.",flush=True)
                self.port.close()
            self.report["final"]=m.snapshot()
            try:self.report["raw_comparison"]=replay(self.report)
            except (ValueError,KeyError,TypeError) as exc:self.report["raw_comparison"]={"reason":str(exc)}
            self.report["complete"]=bool(self.report.get("acquisition_complete") and self.report.get("disable_verified"))
            self.save()
            print("Report:",self.path,flush=True)
        return 0 if self.report["complete"] else 1

def parse_profile(s):
    try:
        a,b=map(int,s.split(","))
        if profile(a,b):return a,b
    except ValueError:pass
    raise argparse.ArgumentTypeError("expected centihertz,microseconds within Main bounds")

def main():
    global MAIN_VERSION,HMI_VERSION
    ap=argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--port",required=True)
    ap.add_argument("--e43",action="store_true",help="Require E43 Main and HMI")
    ap.add_argument("--expect",type=parse_profile,required=True,help="manually set frequency in centihertz,width in us")
    ap.add_argument("--cap-uf",type=int,required=True)
    ap.add_argument("--reduce-to",type=parse_profile,help="optional lower profile, after first capture")
    ap.add_argument("--seconds",type=int,choices=range(5,121),metavar="5..120",default=25,help="seconds per profile")
    ap.add_argument("--note",default="")
    a=ap.parse_args()
    MAIN_VERSION=0x020016 if a.e43 else 0x020015
    HMI_VERSION=0x02011c if a.e43 else 0x02011b
    if not a.e43 and (a.expect[0]>20000 or (a.reduce_to and a.reduce_to[0]>20000)):ap.error("E42 maximum is 200 Hz; use --e43 for the E43 pair")
    if not 1<=a.cap_uf<=60000:ap.error("invalid capacitance")
    if a.reduce_to and not nonincrease(a.expect,a.reduce_to):ap.error("reduction must not increase either parameter")
    return Recorder(a).run()

if __name__=="__main__":
    raise SystemExit(main())

