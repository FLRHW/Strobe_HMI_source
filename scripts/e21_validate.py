#!/usr/bin/env python3
"""E21 logic-only bench soak and bounded link-recovery regression."""
import argparse
import json
import struct
import time
from datetime import datetime
from e18_capture import Port, decode, MAIN, USB, MAGIC, check

STATUS = "state result op configured pending fault scans pulses rises falls pin_low epoch"
COUNTERS = "valid crc frame type_len loss seq_gap dup_order timeout"
TIMING = "stage flags cndtr frontier timer block_cycles last_comm_cycles max_comm_cycles max_entry_lag_scans fault_entry_lag_scans last_comm_stage max_block_cycles"
TRANSPORT = "chain_starts idle_starts dma_done tx_bytes high_peak wave_peak cap_peak dropped_high dropped_pulse dropped_wave dropped_capture pipe_used"
FAULT_DETAIL = "capture_bad edge_overflow edge_order_bad dropped_high dropped_pulse dropped_wave dropped_capture high_peak wave_peak cap_peak block_cycles load_cycles"
METRICS = "adc_status block_cycles process_cycles dma_lag edge_errors rx_losses tx_errors dropped wave_samples capture_edges commits changes"


class Monitor:
    def __init__(self):
        self.buf = bytearray()
        self.seq = self.uptime = None
        self.status = self.diag = self.timing = self.metrics = self.tele = self.usb = None
        self.transport = self.fault_detail = None
        self.at = {}
        self.errors = 0
        self.frames = 0

    def frame(self, typ, seq, uptime, boot, p):
        if boot == USB:
            if typ == 0x34:
                v = struct.unpack("<16I", p)
                if v[:2] == (MAGIC, 32):
                    self.usb = dict(connected=v[4], paused=v[5], drops=v[12])
            return
        if boot != MAIN:
            return
        if self.seq is not None:
            check(seq == (self.seq+1)&65535, "Main sequence gap")
            check((uptime-self.uptime)&0xffffffff < 0x80000000, "Main uptime rollback")
        self.seq, self.uptime = seq, uptime
        self.frames += 1
        if typ == 0x36:
            self.tele = dict(width=struct.unpack_from("<I",p,12)[0],
                             freq=struct.unpack_from("<H",p,16)[0],
                             accepted=bool(p[23]&128))
            return
        if typ != 0x34:
            return
        v = struct.unpack("<16I", p)
        check(v[0] == MAGIC, "Main control magic")
        op, peer, ident = v[1:4]
        if op == 16:
            self.status = dict(zip(STATUS.split(),v[4:]), peer=peer, uptime=uptime)
            if self.status["state"] in (0,1,5):
                check(self.status["pin_low"] == 1, "PA11 high while inhibited")
        elif op == 19:
            self.metrics = dict(zip(METRICS.split(),v[4:]))
        elif op == 27:
            self.fault_detail = dict(zip(FAULT_DETAIL.split(),v[4:]),fault=ident)
        elif op == 29:
            self.diag = dict(zip(COUNTERS.split(),v[4:12]), reason=ident,
                             version=v[12]&0xffffff, caps=v[12]>>24, reset=v[13]&0xffff, contract=v[13]>>16,
                             stop_ms=v[14],stop_pulses=v[15])
        elif op == 30:
            self.timing = dict(zip(TIMING.split(),v[4:]),fault=ident)
        elif op == 31:
            self.transport = dict(zip(TRANSPORT.split(),v[4:]),fault=ident)
        self.at[op] = time.monotonic()

    def feed(self, data):
        self.buf.extend(data)
        while (i := self.buf.find(0)) >= 0:
            frame = bytes(self.buf[:i])
            del self.buf[:i+1]
            if not frame:
                continue
            try:
                decoded = decode(frame)
            except (ValueError, struct.error):
                self.errors += 1
                continue
            self.frame(*decoded)
        check(len(self.buf)<1024,"unframed USB stream")

    def snapshot(self):
        return dict(status=self.status,diag=self.diag,timing=self.timing,
                    metrics=self.metrics,transport=self.transport,fault_detail=self.fault_detail,tele=self.tele,usb=self.usb,
                    decode_errors=self.errors,main_frames=self.frames)


def delta(now, old, expected):
    for k in COUNTERS.split()[1:]:
        check(now[k]-old[k] == expected.get(k,0), f"{k}: expected +{expected.get(k,0)}, got {now[k]-old[k]}")


def self_test():
    m = Monitor()
    def packet(op,ident,words,seq):
        m.frame(0x34,seq,100+seq,MAIN,struct.pack("<16I",MAGIC,op,0,ident,*words))
    packet(16,0,[5,0,0,0,0,7,0,93,94,93,1,0],1)
    packet(29,8,[0]*8+[0x07020003,0,971200,93],2)
    packet(30,7,[3,1,100,200,300,60000,10000,20000,2,1,5,60000],3)
    check(m.status["fault"]==7 and m.diag["reason"]==8 and m.timing["stage"]==3,"fault snapshot")
    delta(dict(zip(COUNTERS.split(),[5,1,0,0,1,2,0,0])),
          dict(zip(COUNTERS.split(),[0]*8)),dict(crc=1,loss=1,seq_gap=2))
    try:
        packet(30,7,[0]*12,5)
    except ValueError:
        pass
    else:
        raise AssertionError("missed Main sequence gap")
    print("E21 monitor and counter validation PASS")


def run(args):
    print("LOGIC ONLY: HV supply isolated, stored energy discharged, external calibration source disconnected.",flush=True)
    check(input("Type HV OFF to confirm: ").strip()=="HV OFF","confirmation required")
    m=Monitor()
    report={"duration_s":args.duration,"tests":{}}
    p=Port(args.port)
    allowed_errors=0
    def pump(fault_ok=False):
        m.feed(p.read())
        if not fault_ok:
            check(m.errors<=allowed_errors,"unexpected USB decode error")
            if m.status:check(not m.status["fault"],"Main fault "+str(m.status["fault"]))
            if m.metrics:
                check(m.metrics["block_cycles"]<76800 and m.metrics["dma_lag"]<=1,"acquisition budget")
                check(not any(m.metrics[k] for k in ("edge_errors","tx_errors","dropped")),"Main hardware/data error")
            if m.usb:check(not m.usb["drops"],"USB dropped records")
    def wait(pred,seconds,label):
        end=time.monotonic()+seconds
        while time.monotonic()<end:
            pump()
            if m.status and time.monotonic()-m.at.get(16,0)<.5 and pred():
                return
        raise ValueError("timeout: "+label)
    def hold(seconds,state=None):
        end=time.monotonic()+seconds
        while time.monotonic()<end:
            pump()
            check(time.monotonic()-m.at.get(16,0)<1,"Main status stale")
            if state is not None:check(m.status["state"]==state,"unexpected Main state")
    def arm():
        print("On HMI set 1.00 Hz, 400.000 ms, leave capacitance unchanged. Enable output ONLY with HV isolated.",flush=True)
        wait(lambda:m.status["state"]==3 and m.status["peer"] and m.tele and
             m.tele["accepted"] and m.tele["freq"]==100 and m.tele["width"]==400000,90,"manually armed stress profile")
    def baseline():
        stamp=m.at.get(29,0)
        wait(lambda:m.at.get(29,0)>stamp and m.diag,3,"fresh Main counters")
        return dict(m.diag)
    def stop_check(reason,old,expected):
        wait(lambda:m.status["state"]==1 and m.status["peer"] and m.diag["reason"]==reason
             and m.diag["loss"]>old["loss"],10,"disarm and session recovery")
        count=m.status["pulses"]
        hold(3,1)
        check(m.status["pulses"]==count and m.status["pin_low"],"unexpected rearm")
        delta(m.diag,old,expected)
    try:
        p.send("STREAM START")
        wait(lambda:m.diag and m.timing and m.metrics and m.status["state"]==1 and m.status["peer"],15,"E21 ready")
        check(m.diag["version"] in (0x020003,0x020004) and m.diag["caps"]&4,"Main E21/E23 required")
        arm()
        old=baseline();count=m.status["pulses"];start=time.monotonic()
        end=start+args.duration
        while time.monotonic()<end:
            hold(min(10,max(0,end-time.monotonic())),3)
            check(m.status["pulses"]>=count+int(time.monotonic()-start)-2,"pulse counter stalled")
            print(f"Soak: {int(time.monotonic()-start)} s, {m.status['pulses']-count} pulses, max block {m.metrics['block_cycles']} cycles",flush=True)
        delta(baseline(),old,{})
        report["tests"]["soak"]=m.snapshot()
        for name,command,expected in (
            ("A","BENCH DROP",dict(seq_gap=1)),
            ("B","BENCH CORRUPT",dict(seq_gap=1,crc=1)),
        ):
            old=baseline();count=m.status["pulses"]
            if name=="B":allowed_errors+=1
            p.send(command)
            wait(lambda:m.diag["seq_gap"]>old["seq_gap"],5,name+" injected")
            hold(3,3)
            check(m.status["pulses"]>count,"pulse stopped after isolated error")
            if name=="B":
                # COBS corruption may classify as CRC or framing, but only one bad frame.
                check(m.diag["crc"]-old["crc"]+m.diag["frame"]-old["frame"]==1,"expected one corrupted frame")
                expected=dict(seq_gap=1,crc=m.diag["crc"]-old["crc"],frame=m.diag["frame"]-old["frame"])
            delta(m.diag,old,expected)
            report["tests"][name]=m.snapshot()
            print("PASS",name,flush=True)
        old=baseline();p.send("BENCH DROP2")
        stop_check(3,old,dict(seq_gap=2,loss=1))
        report["tests"]["C"]=m.snapshot()
        print("PASS C; manually re-enable for D",flush=True)
        arm()
        old=baseline();p.send("BENCH PAUSE")
        hold(3)
        check(m.status["state"]==0 and m.status["pin_low"],"timeout did not inhibit output")
        p.send("BENCH RESUME")
        stop_check(5,old,dict(loss=1,timeout=1))
        report["tests"]["D"]=m.snapshot()
        print("PASS D; leave output disabled",flush=True)
        report["result"]="PASS"
    except (Exception,KeyboardInterrupt) as exc:
        report["result"]="FAIL";report["error"]=str(exc)
        print("FAIL:",exc,flush=True)
        # Explicitly stop transmission as a fail-safe if a disarm command cannot be delivered.
        try:
            p.send("BENCH DISARM")
            p.send("BENCH PAUSE")
            end=time.monotonic()+2
            while time.monotonic()<end:pump(True)
        except Exception:
            pass
        print("Keep HV isolated. Verify output is disabled; HMI reset may be needed to exit bench pause.",flush=True)
    finally:
        report["final"]=m.snapshot()
        p.close()
        with open(args.out,"w") as f:json.dump(report,f,indent=2)
        print("Report:",args.out,flush=True)
    return 0 if report["result"]=="PASS" else 1


if __name__=="__main__":
    ap=argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--port",default="/dev/ttyACM0")
    ap.add_argument("--duration",type=int,default=1200)
    ap.add_argument("--out",default="e21-run-"+datetime.now().strftime("%Y%m%d-%H%M%S")+".json")
    ap.add_argument("--self-test",action="store_true")
    args=ap.parse_args()
    if args.self_test:self_test()
    else:
        if args.duration<10:ap.error("duration must be at least 10 seconds")
        raise SystemExit(run(args))

