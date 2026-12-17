#!/usr/bin/env python3
"""One-command E10 continuous ADC, inhibit/reconnect and calibration preview test."""
import argparse, json, os, select, struct, termios, time, tty
from datetime import datetime
from pathlib import Path
from e09_capture import decode, LENS
LENS[0x34]=64
MAIN=0xe1000001; USB=0xe1000002; MAGIC=0x30314c45
WAIT,INHIBITED,ARMED,RUNNING,STOPPING,FAULT=range(6)
STATUS,RAW,CAL,METRICS,USB_STATUS=16,17,18,19,32

class Analyzer:
    def __init__(self):
        self.pending=bytearray();self.errors=[];self.discard=False
        self.status=None;self.raw=None;self.cal=None;self.metrics=None;self.usb=None
        self.main_seq=None;self.last_uptime=None;self.wave_next=None;self.wave_gap_allowed=False
        self.wave_gaps=0;self.wave_samples=0;self.pulses=0;self.last_pulse=None
        self.captures=0;self.cap_offset=0;self.cap_id=None;self.cap_meta=None
        self.frames=0;self.reverse=0;self.events=[];self.prev_state=None;self.max_backlog=0
        self.metrics_worst={};self.status_count=0
    def feed(self,data):
        for b in data:
            if b:
                if not self.discard:
                    if len(self.pending)>=127:self.errors.append("overlength");self.pending.clear();self.discard=True
                    else:self.pending.append(b)
            else:
                if self.pending and not self.discard:
                    try:self.frame(*decode(self.pending))
                    except (ValueError,struct.error) as e:self.errors.append(str(e))
                self.pending.clear();self.discard=False
    def frame(self,typ,seq,uptime,boot,p):
        self.frames+=1
        if boot==USB:
            if typ!=0x34:raise ValueError("USB type")
            v=struct.unpack("<16I",p)
            if v[:2]!=(MAGIC,USB_STATUS):raise ValueError("USB version")
            self.usb=dict(zip("session serial connected paused rx_bad seq_bad tx_bad backlog poll_cycles app_cycles usb_drops usb_peak usb_fail probe_missed".split(),v[2:]))
            self.max_backlog=max(self.max_backlog,self.usb["backlog"])
            return
        if boot!=MAIN:
            if typ not in (0x34,0x35):raise ValueError("unknown reverse frame")
            self.reverse+=1;return
        if self.main_seq is not None and seq!=(self.main_seq+1)&65535:raise ValueError("Main sequence gap")
        self.main_seq=seq
        if self.last_uptime is not None and (uptime-self.last_uptime)&0xffffffff>=0x80000000:raise ValueError("Main uptime rollback")
        self.last_uptime=uptime
        if typ==0x34:
            v=struct.unpack("<16I",p)
            if v[0]!=MAGIC:raise ValueError("control magic")
            op=v[1]
            if op==STATUS:
                d=dict(zip("peer cmd_id state cmd_result cmd_op configured pending fault scans pulses rises falls pin_low epoch".split(),v[2:]))
                d["uptime"]=uptime;self.status_count+=1
                if d["pin_low"]!=1:raise ValueError("PA11 not reported low")
                if d["fault"]:raise ValueError("Main fault "+str(d["fault"]))
                state=(d["peer"],d["state"])
                if state!=self.prev_state:
                    if self.prev_state is not None and d["peer"]!=self.prev_state[0] and self.wave_next is not None:self.wave_gap_allowed=True
                    self.events.append(dict(state=d["state"],peer=d["peer"],uptime=uptime,pulses=d["pulses"],scans=d["scans"]))
                    self.prev_state=state
                self.status=d
            elif op==RAW:
                self.raw=dict(zip("peer serial scans mean_bus_milli mean_i_milli mean_col_milli bus_range i_range col_range width_ticks period_ticks ipeak bus_last col_peak".split(),v[2:]))
                if any(self.raw[k]>4095000 for k in ("mean_bus_milli","mean_i_milli","mean_col_milli")):raise ValueError("raw ADC mean")
            elif op==CAL:
                self.cal=dict(zip("peer id result mask reference_mv raw_serial scans bus_mean_milli col_mean_milli bus_range col_range r0 r1 r2".split(),v[2:]))
            elif op==METRICS:
                self.metrics=dict(zip("peer serial adc_status block_cycles process_cycles dma_lag edge_errors rx_losses tx_errors dropped wave_samples capture_edges commits changes".split(),v[2:]))
                for k in ("block_cycles","process_cycles","dma_lag","edge_errors","tx_errors","dropped","rx_losses"):
                    self.metrics_worst[k]=max(self.metrics_worst.get(k,0),self.metrics[k])
            else:raise ValueError("unexpected Main control op")
        elif typ==0x38:
            first,step,n=struct.unpack_from("<IHB",p)
            if step!=50 or not 1<=n<=16 or p[7] or any(p[8+6*n:]):raise ValueError("wave layout")
            if any(x>4095 for x in struct.unpack_from("<"+"H"*(3*n),p,8)):raise ValueError("wave ADC range")
            if self.wave_next is not None and first!=self.wave_next:
                if not self.wave_gap_allowed:raise ValueError("unaccounted wave gap")
                self.wave_gap_allowed=False;self.wave_gaps+=1
            self.wave_next=(first+step*n)&0xffffffff;self.wave_samples+=n
        elif typ==0x37:
            if not 1<=p[0]<=3:raise ValueError("pulse count")
            for i in range(p[0]):
                ident,first,n=struct.unpack_from("<III",p,4+i*32)
                if not n or (self.last_pulse is not None and ident!=(self.last_pulse+1)&0xffffffff):raise ValueError("pulse record order")
                self.last_pulse=ident;self.pulses+=1
        elif typ==0x39:
            cid,pid,anchor,off,n,rise=struct.unpack_from("<IIIHBB",p)
            if not 1<=n<=15 or rise>1 or off>=128 or off+n>128:raise ValueError("capture layout")
            if off==0:
                if self.cap_offset:raise ValueError("capture interrupted")
                self.cap_id=cid;self.cap_meta=(pid,anchor,rise)
            if self.cap_id!=cid or self.cap_meta!=(pid,anchor,rise) or off!=self.cap_offset:raise ValueError("capture parts")
            self.cap_offset+=n
            if self.cap_offset==128:self.cap_offset=0;self.captures+=1
        elif typ==0x36:
            # Engineering-unit voltage, current, energy and power remain invalid.
            valid=struct.unpack_from("<H",p,26)[0]
            if valid & ~0x1800 or p[22]!=1 or not p[23]&8:raise ValueError("unexpected engineering validity/output")
        else:raise ValueError("unexpected Main frame")
    def summary(self):
        return dict(errors=self.errors,status=self.status,raw=self.raw,calibration=self.cal,metrics=self.metrics,
                    metrics_worst=self.metrics_worst,hmi=self.usb,max_hmi_backlog=self.max_backlog,
                    frames=self.frames,reverse_frames=self.reverse,wave_samples=self.wave_samples,
                    intentional_wave_gaps=self.wave_gaps,pulse_records=self.pulses,captures=self.captures,events=self.events)

def main():
    ap=argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--port",default="/dev/ttyACM0")
    ap.add_argument("--out",default="e10-run-"+datetime.now().strftime("%Y%m%d-%H%M%S"))
    ap.add_argument("--timeout",type=float,default=150)
    ap.add_argument("--self-test",action="store_true")
    args=ap.parse_args()
    if args.self_test:
        a=Analyzer()
        def stat(seq,up,peer,state):
            a.frame(0x34,seq,up,MAIN,struct.pack("<16I",MAGIC,STATUS,peer,1,state,0,1,1,0,0,up*500,0,0,0,1,1))
        stat(65535,100,7,1);stat(0,150,7,3)
        assert not a.errors and a.status["state"]==3
        try:stat(1,149,7,1)
        except ValueError:pass
        else:raise AssertionError("uptime rollback accepted")
        print("E10 status/sequence wrap, uptime rollback rejection PASS")
        return 0
    paths=[Path(args.out+".wire.bin"),Path(args.out+".json")]
    if any(p.exists() for p in paths):ap.error("output exists; choose a new --out")
    a=Analyzer();fd=None;old=None;phase="preflight";passed=False;checks={};wire_bytes=0
    start=time.monotonic();phase_at=start;last_hello=start-2;baseline=None;stop_pulses=None;first_peer=None;baseline_usb=None
    phase_notes=[]
    def advance(name):
        nonlocal phase,phase_at
        phase=name;phase_at=time.monotonic();phase_notes.append(name)
    def send(line):
        b=(line+"\n").encode("ascii")
        if os.write(fd,b)!=len(b):raise OSError("short USB command")
    def require(ok,name):
        checks[name]=bool(ok)
        if not ok:raise ValueError(name)
    with paths[0].open("xb") as rawfile:
        try:
            fd=os.open(args.port,os.O_RDWR|os.O_NOCTTY|os.O_NONBLOCK)
            old=termios.tcgetattr(fd);tty.setraw(fd);termios.tcflush(fd,termios.TCIFLUSH)
            print("Checking HMI USB; keep Main OFF and HV isolated.",flush=True)
            while time.monotonic()-start<args.timeout:
                now=time.monotonic();elapsed=now-phase_at;s=a.status
                if a.errors:raise ValueError("frame validation failed")
                if phase=="preflight":
                    if now-last_hello>=1:send("STREAM START");last_hello=now
                    if a.usb:
                        print("Ready. Power Main ON now; leave HMI running. All remaining steps automatic.",flush=True)
                        advance("startup")
                elif phase=="startup" and s and s["peer"] and s["state"]==INHIBITED and s["configured"] and not s["pending"] and a.raw and a.raw["scans"]:
                    require(s["rises"]==s["falls"]==0,"startup_inhibited")
                    first_peer=s["peer"];baseline_usb=dict(a.usb)
                    send("CAL ZERO");advance("calibration")
                elif phase=="calibration" and a.cal:
                    c=a.cal;require(c["result"]==0 and c["mask"]==5 and c["reference_mv"]==0 and c["scans"]==50176,"calibration_preview_valid")
                    print("Raw zero-reference preview received. Arming dummy output only.",flush=True)
                    send("BENCH ARM");advance("arm1")
                elif phase=="arm1" and s and s["state"]==RUNNING:
                    baseline=dict(s);advance("continuous")
                    print("Continuous acquisition for 35 seconds (crosses the cycle-counter wrap).",flush=True)
                elif phase=="continuous" and elapsed>=35 and s:
                    dt=(s["uptime"]-baseline["uptime"])&0xffffffff
                    scans=(s["scans"]-baseline["scans"])&0xffffffff
                    require(dt>=34000 and 495000<=1000*scans/dt<=505000 and s["pulses"]>baseline["pulses"] and s["state"]==RUNNING,"continuous_acquisition")
                    checks["scan_rate"]=round(1000*scans/dt)
                    print("Simulating lost HMI heartbeat.",flush=True);send("BENCH PAUSE");advance("loss")
                elif phase=="loss" and s and s["state"]==WAIT and not s["peer"]:
                    stop_pulses=s["rises"];advance("lost_hold")
                elif phase=="lost_hold" and elapsed>=2 and s:
                    require(s["state"]==WAIT and s["rises"]==stop_pulses,"heartbeat_loss_inhibits")
                    send("BENCH RESUME");advance("reconnect")
                elif phase=="reconnect" and s and s["peer"] and s["peer"]!=first_peer and s["state"]==INHIBITED and s["configured"] and not s["pending"]:
                    stop_pulses=s["rises"];advance("reconnected_hold")
                elif phase=="reconnected_hold" and elapsed>=2 and s:
                    require(s["state"]==INHIBITED and s["rises"]==stop_pulses,"reconnect_no_auto_arm")
                    send("BENCH ARM");advance("arm2")
                elif phase=="arm2" and s and s["state"]==RUNNING:
                    stop_pulses=s["rises"];advance("rearmed")
                elif phase=="rearmed" and elapsed>=4 and s:
                    require(s["rises"]>stop_pulses,"explicit_rearm")
                    send("BENCH DISARM");advance("disarm")
                elif phase=="disarm" and s and s["state"]==INHIBITED:
                    stop_pulses=s["rises"];advance("disarmed_hold")
                elif phase=="disarmed_hold" and elapsed>=2 and s:
                    require(s["rises"]==s["falls"]==stop_pulses and s["state"]==INHIBITED,"explicit_disarm")
                    m=a.metrics_worst;u=a.usb
                    require(m.get("edge_errors")==m.get("tx_errors")==m.get("dropped")==0 and m.get("dma_lag",99)<=1,"Main_acquisition_and_transport")
                    require(u and baseline_usb and u["rx_bad"]==baseline_usb["rx_bad"] and u["seq_bad"]==baseline_usb["seq_bad"] and u["tx_bad"]==baseline_usb["tx_bad"] and not u["usb_drops"] and not u["usb_fail"],"HMI_USB_transport")
                    require(a.wave_samples>=330000 and a.pulses>=30 and a.captures>=50 and a.cap_offset==0,"stream_evidence")
                    passed=True;advance("done");break
                if phase not in ("preflight","startup","continuous","done") and time.monotonic()-phase_at>8:raise ValueError("timeout in "+phase)
                if select.select([fd],[],[],0.1)[0]:
                    try:data=os.read(fd,65536)
                    except BlockingIOError:continue
                    if not data:raise OSError("USB disconnected")
                    rawfile.write(data);wire_bytes+=len(data);a.feed(data)
            if not passed and not a.errors:raise ValueError("test timeout in "+phase)
        except (OSError,ValueError,termios.error,KeyboardInterrupt) as e:a.errors.append(str(e) or "interrupted")
        finally:
            if fd is not None:
                for command in ("BENCH DISARM","STREAM STOP"):
                    try:send(command)
                    except OSError:pass
                if old is not None:
                    try:termios.tcsetattr(fd,termios.TCSANOW,old)
                    except (OSError,termios.error):pass
                os.close(fd)
    report=dict(pass_all=passed and not a.errors,phase=phase,checks=checks,phases=phase_notes,wire_bytes=wire_bytes,**a.summary())
    paths[1].write_text(json.dumps(report,indent=2)+"\n")
    print(json.dumps(report,indent=2))
    return 0 if report["pass_all"] else 1
if __name__=="__main__":raise SystemExit(main())
