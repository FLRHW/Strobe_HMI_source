#!/usr/bin/env python3
"""Logic-only USB controlled profile soak. Main E21, HMI E22 Debug."""
import argparse
import json
import os
import struct
import time
from datetime import datetime
from pathlib import Path
from e21_validate import Monitor, delta
from e18_capture import Port, MAIN, USB, MAGIC, check

# (centihertz, microseconds); Main E21 actual bounds, distinct workload corners.
PROFILES = [(100,400000),(500,80000),(5000,8000),(20000,2000),
            (20000,10),(500,10),(50,800000),(5,800000)]
START, SET, END = 1,3,4


class BenchMonitor(Monitor):
    def __init__(self):
        super().__init__()
        self.bench = None
        self.wave_next = None
        self.wave_gaps = 0

    def frame(self, typ, seq, uptime, boot, p):
        if boot == USB and typ == 0x34:
            v = struct.unpack("<16I",p)
            if v[:2] == (MAGIC,33):
                self.bench = dict(zip("active serial op result freq width age".split(),v[4:11]))
                self.at[33]=time.monotonic()
        super().frame(typ,seq,uptime,boot,p)
        if boot==MAIN and typ==0x38:
            first,step,n=struct.unpack_from("<IHB",p)
            check(step==50 and 1<=n<=16,"waveform layout")
            if self.wave_next is not None and first!=self.wave_next:self.wave_gaps+=1
            self.wave_next=(first+step*n)&0xffffffff
        if boot==MAIN and typ==0x36:
            valid=struct.unpack_from("<H",p,26)[0]
            self.tele["measured_width"]=struct.unpack_from("<I",p,96)[0] if valid&(1<<11) else None
            self.tele["measured_freq"]=struct.unpack_from("<I",p,100)[0] if valid&(1<<12) else None

    def snapshot(self):
        return dict(super().snapshot(),bench=self.bench,wave_gaps=self.wave_gaps)


def valid_profile(f,w):
    return 5<=f<=20000 and 10<=w<=800000 and w<=50*(1000000//f)


def pulse_progress(count,elapsed,freq):
    expected=elapsed*freq/100
    # Boundary phase, status timestamp uncertainty and a small rate tolerance.
    return abs(count-expected)<=2+expected*.005


def self_test():
    m=BenchMonitor()
    m.frame(0x34,1,100,USB,struct.pack("<16I",MAGIC,33,7,1,1,2,SET,0,100,400000,200,0,0,0,0,0))
    check(m.bench["active"]==1 and m.bench["freq"]==100 and m.bench["width"]==400000,"USB ack decode")
    check(all(valid_profile(*p) for p in PROFILES),"profile limits")
    check(not valid_profile(20001,10) and not valid_profile(20000,2501),"reject invalid")
    check(pulse_progress(1200,1200,100) and not pulse_progress(0,1200,100),"pulse-rate check")
    check(pulse_progress(3,60,5) and not pulse_progress(0,100,5),"slow pulse check")
    print("E22 profile monitor self-test PASS")


def run(args):
    print("LOGIC ONLY: HV physically isolated, stored energy discharged, calibration source disconnected.",flush=True)
    check(input("Type HV OFF to confirm: ").strip()=="HV OFF","confirmation required")
    m=BenchMonitor()
    report={"result":"RUNNING","seconds_per_profile":args.seconds_per_profile,"lease_test":args.lease_test,"profiles":[]}
    profiles=[PROFILES[i-1] for i in args.profiles] if not args.lease_test else [PROFILES[0]]
    output=Path(args.out)
    def save():
        tmp=output.with_suffix(output.suffix+".tmp")
        tmp.write_text(json.dumps(report,indent=2))
        os.replace(tmp,output)
    save()
    p=Port(args.port)
    keep=False
    next_keep=0.
    def pump(strict=True):
        nonlocal next_keep
        now=time.monotonic()
        if keep and now>=next_keep:
            p.send("BENCH KEEP")
            next_keep=now+.5
        m.feed(p.read())
        if strict:
            check(not m.errors,"USB decode error")
            if m.status:check(not m.status["fault"],"Main fault "+str(m.status["fault"]))
            if m.metrics:
                check(m.metrics["block_cycles"]<76800 and m.metrics["dma_lag"]<=1,"acquisition deadline/lag")
                check(not any(m.metrics[k] for k in ("edge_errors","tx_errors","dropped")),"Main acquisition error")
            if m.usb:check(not m.usb["drops"],"USB drop")
    def wait(pred,secs,label):
        end=time.monotonic()+secs
        while time.monotonic()<end:
            pump()
            if m.status and time.monotonic()-m.at.get(16,0)<.5 and pred():return
        raise ValueError("timeout: "+label)
    def command(op,line,expected=0):
        prev=m.bench["serial"] if m.bench else None
        stamp=m.at.get(33,0)
        p.send(line)
        wait(lambda:m.bench and m.at.get(33,0)>stamp and m.bench["serial"]!=prev and m.bench["op"]==op,5,line)
        check(m.bench["result"]==expected,"unexpected HMI command result: "+line)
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
    try:
        p.send("STREAM START")
        wait(lambda:m.status["state"]==1 and m.status["peer"] and m.diag and m.timing and m.metrics and m.usb and m.usb["connected"],15,"E21 Main ready")
        check(m.diag["version"] in (0x020003,0x020004) and m.diag["caps"]&4,"Main E21/E23 required")
        command(START,"BENCH START")
        check(m.bench["active"],"lease not active")
        keep=True
        # Reject out-of-range values and excessive duty without altering the tuple.
        old=(m.bench["freq"],m.bench["width"])
        for invalid in ("BENCH SET 20001 10","BENCH SET 20000 800000"):
            command(SET,invalid,expected=1)
            check((m.bench["freq"],m.bench["width"])==old,"invalid command altered setpoints")
        report["invalid_commands"]="PASS"
        set_profile(*profiles[0],False)
        print(f"On HMI HOME confirm {profiles[0][0]/100:.2f} Hz / {profiles[0][1]} us. Manually ENABLE OUTPUT and confirm ONCE (HV isolated).",flush=True)
        wait(lambda:m.status["state"]==3 and m.bench and m.bench["active"],90,"manual enable")
        if args.lease_test:
            print("Withholding USB keepalive to test host-loss disarm.",flush=True)
            keep=False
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
                sample=start+10;measured=False;wave_gaps=m.wave_gaps
                record={"freq_chz":f,"width_us":w,"start":m.snapshot()}
                report["profiles"].append(record);save()
                print(f"Profile: {f/100:.2f} Hz, {w} us, {args.seconds_per_profile} s",flush=True)
                end=start+args.seconds_per_profile
                while time.monotonic()<end:
                    pump()
                    now=time.monotonic()
                    check(time.monotonic()-m.at.get(16,0)<1,"stale status")
                    check(time.monotonic()-m.at.get(33,0)<2 and m.bench["active"],"lease lost")
                    check(m.wave_gaps==wave_gaps,"unexpected waveform sample gap")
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
                        record["progress"]=m.snapshot();save();sample=now+10
                check(pulse_progress(m.status["pulses"]-count,((m.status["uptime"]-start_uptime)&0xffffffff)/1000,f),"final pulse frequency mismatch")
                check(measured,"no valid measured width/frequency after transition")
                delta(counter_baseline(),initial,{})
                record["result"]="PASS";record["end"]=m.snapshot();save()
            command(END,"BENCH END")
            keep=False
            inhibited()
        report["result"]="PASS"
    except (Exception,KeyboardInterrupt) as exc:
        keep=False
        report["result"]="FAIL";report["error"]=str(exc)
        print("FAIL:",exc,flush=True)
        try:
            p.send("BENCH END");p.send("BENCH DISARM")
            end=time.monotonic()+4
            while time.monotonic()<end:pump(False)
        except Exception:
            pass
        print("Keep HV isolated; verify output inhibited. USB lease expiry is the independent fallback.",flush=True)
    finally:
        report["final"]=m.snapshot()
        p.close();save()
        print("Report:",output,flush=True)
    return 0 if report["result"]=="PASS" else 1


if __name__=="__main__":
    ap=argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--port",default="/dev/ttyACM0")
    ap.add_argument("--seconds-per-profile",type=int,default=3600)
    ap.add_argument("--lease-test",action="store_true")
    ap.add_argument("--profiles",type=lambda s:[int(i) for i in s.split(",")],default=list(range(1,9)),help="comma-separated profile indices 1..8")
    ap.add_argument("--out",default="e22-run-"+datetime.now().strftime("%Y%m%d-%H%M%S")+".json")
    ap.add_argument("--self-test",action="store_true")
    args=ap.parse_args()
    if args.self_test:self_test()
    else:
        if not args.profiles or any(i<1 or i>8 for i in args.profiles):ap.error("profile indices must be 1..8")
        if args.seconds_per_profile<60:ap.error("minimum profile duration is 60 s")
        raise SystemExit(run(args))
