#!/usr/bin/env python3
"""Read-only E40 static current capture. Never arms or writes calibration."""
import argparse
import json
import select
import statistics
import struct
import time
from datetime import datetime
from pathlib import Path

from e18_capture import Port, decode, MAIN, MAGIC

class Capture:
    def __init__(self):
        self.buf = bytearray()
        self.errors = 0
        self.counts = {}
        self.status = None
        self.samples = []
        self.status_count = 0

    def begin(self):
        self.samples = []
        self.status_count = 0

    def feed(self, data):
        self.buf.extend(data)
        while (i := self.buf.find(0)) >= 0:
            frame = bytes(self.buf[:i])
            del self.buf[:i+1]
            if not frame:
                continue
            try:
                typ, seq, uptime, boot, payload = decode(frame)
                if typ != 0x34 or boot != MAIN:
                    continue
                v = struct.unpack("<16I", payload)
            except (ValueError, struct.error):
                self.errors += 1
                continue
            if v[0] != MAGIC:
                continue
            op = v[1]
            self.counts[op] = self.counts.get(op, 0) + 1
            if op == 16:
                self.status = dict(peer=v[2], uptime=uptime, state=v[4],
                                   fault=v[9], pulses=v[11], pin_low=v[14])
                self.status_count += 1
                if v[4] != 1 or v[9] or v[14] != 1:
                    raise RuntimeError("Main not inhibited or fault: " + str(self.status))
            elif op == 23:
                self.samples.append(dict(peer=v[2], uptime=uptime, serial=v[3],
                    generation=v[4], raw_counts=v[11]/1000, current_A=v[12]/1000,
                    izero=v[13], ihigh=v[14], iref=v[15]))
                # Bound memory even while waiting for operator input.
                if len(self.samples) > 1000:
                    del self.samples[:-1000]
        if len(self.buf) > 4096:
            self.buf.clear()
            self.errors += 1

    def result(self):
        if not self.status_count or len({s["serial"] for s in self.samples}) < 3:
            return None
        if self.status is None or any(s["peer"] != self.status["peer"] for s in self.samples):
            return None
        if len({(s["generation"],s["izero"],s["ihigh"],s["iref"]) for s in self.samples}) != 1:
            return None
        values = [s["current_A"] for s in self.samples]
        return dict(measured_A=statistics.median(values), min_A=min(values),
                    max_A=max(values), samples=list(self.samples))

def run(args):
    path = Path("e40-current-" + datetime.now().strftime("%Y%m%d-%H%M%S") + ".json")
    report = dict(mode="voltage_sweep" if args.voltage_sweep else "current", points=[], complete=False, error=None)
    def save():
        tmp = path.with_suffix(".tmp")
        tmp.write_text(json.dumps(report, indent=2))
        tmp.replace(path)

    c = Capture()
    port = None
    try:
        port = Port(args.port)
        port.send("STREAM START")
        targets = ([0, 0.1, 0.2, 0.5, 1, 2, 3, 4, 5, 0] if args.voltage_sweep else
                   [0, 1, 2, 5] + ([10, 15, 20] if args.max_current == 20 else []) + [0])
        unit = "V" if args.voltage_sweep else "A"
        with open("/dev/tty") as terminal:
            for target in targets:
                print(f"Set approximately {target} {unit}; enter actual reference ({unit}), or q: ",end="",flush=True)
                # Continue draining while waiting for manual reference entry.
                # If the user needs a long time, never accumulate serial backlog.
                while not select.select([terminal],[],[],0)[0]:
                    c.feed(port.read())
                reply = terminal.readline().strip()
                if reply.lower() == "q":
                    report["error"] = "operator ended test"
                    return 1
                value = float(reply)
                if not 0 <= value <= (5.01 if args.voltage_sweep else args.max_current + 0.1):
                    raise ValueError("Reference outside selected range")
                reference = 100 * value if args.voltage_sweep else value
                entry = dict(target_A=100 * target if args.voltage_sweep else target,
                             reference_A=reference, attempts=[])
                if args.voltage_sweep:
                    entry.update(target_V=target, reference_V=value)
                report["points"].append(entry)
                for attempt in range(1,4):
                    c.begin()
                    old_errors = c.errors
                    old_counts = c.counts.copy()
                    deadline = time.monotonic()+args.seconds
                    while time.monotonic() < deadline:
                        c.feed(port.read())
                    result = c.result()
                    entry["attempts"].append(dict(number=attempt, status=c.status,
                        status_frames=c.status_count, scale_frames=len(c.samples),
                        decode_errors=c.errors-old_errors, frame_counts={
                            k:v-old_counts.get(k,0) for k,v in c.counts.items()},
                        result=result))
                    save()
                    if result is not None:
                        entry.update(measured_A=result["measured_A"],
                                     error_A=result["measured_A"]-reference)
                        print(f"Measured {entry['measured_A']:.3f} A; error {entry['error_A']:+.3f} A. Return stimulus to zero before the next point.",flush=True)
                        save()
                        break
                    print(f"Missing telemetry, attempt {attempt}/3.",flush=True)
                    if attempt < 3:
                        port.send("STREAM START")
                else:
                    raise RuntimeError("Missing telemetry after 3 attempts")
        report["complete"] = True
        return 0
    except (Exception, KeyboardInterrupt) as exc:
        report["error"] = str(exc) or type(exc).__name__
        print("FAIL:",report["error"])
        return 1
    finally:
        if port is not None:
            port.close()
        save()
        print("Report:",path)
        print("Turn off external stimulus source. No output-enable commands were issued.")

def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--port", required=True)
    ap.add_argument("--hv-isolated",action="store_true",help="confirm HV disconnected, discharged and gate drive independently inhibited")
    ap.add_argument("--max-current",type=int,choices=(5,20),default=5)
    ap.add_argument("--voltage-sweep",action="store_true",help="isolated R50 input: 0 to 5 V, nominal 10 milliohm equivalent current; never connect to ADC directly")
    ap.add_argument("--seconds",type=float,default=3)
    args = ap.parse_args()
    if not args.hv_isolated or not 1 <= args.seconds <= 10:
        ap.error("requires --hv-isolated and 1–10 s per capture")
    return run(args)

if __name__ == "__main__":
    raise SystemExit(main())
