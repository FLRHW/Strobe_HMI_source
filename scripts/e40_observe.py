#!/usr/bin/env python3
"""E40 passive telemetry recorder. Only STREAM START/STOP are sent.
Does not arm, disarm, reset, change settings or implement protection.
"""
import argparse
import json
import struct
import time
from datetime import datetime
from pathlib import Path

from e18_capture import Port, MAIN, USB, MAGIC, decode
from e24_overnight import BenchMonitor


def run(args):
    path = Path("e40-observe-" + datetime.now().strftime("%Y%m%d-%H%M%S-%f") + ".json")
    report = dict(duration_s=args.seconds, note=args.note, complete=False,
                  snapshots=[], measurements=[], errors=[], decode_errors=0)
    monitor = BenchMonitor()
    monitor.diagnostic = True
    pending = bytearray()
    last = {}
    port = None
    start = time.monotonic()
    next_snapshot = 0.0

    def save():
        tmp = path.with_suffix(".tmp")
        tmp.write_text(json.dumps(report, indent=2))
        tmp.replace(path)

    def frame(data):
        try:
            typ, seq, uptime, boot, payload = decode(data)
        except (ValueError, struct.error):
            report["decode_errors"] += 1
            return
        if boot == MAIN and typ == 0x34:
            v = struct.unpack("<16I", payload)
            if v[0] == MAGIC and v[1] in (25, 26, 28):
                # Include changed reports for the same pulse (e.g. late power
                # update); preserve flags and raw integer units.
                op = v[1]
                if last.get(op) != v:
                    last[op] = v
                    report["measurements"].append(dict(op=op, uptime_ms=uptime,
                        host_s=round(time.monotonic()-start, 3), words=list(v)))
        try:
            monitor.frame(typ, seq, uptime, boot, payload)
        except (ValueError, struct.error) as exc:
            if len(report["errors"]) < 100:
                report["errors"].append(dict(uptime=uptime, seq=seq, error=str(exc)))

    try:
        port = Port(args.port)
        port.send("STREAM START")
        print("Recording only; this script never controls output.", flush=True)
        while time.monotonic()-start < args.seconds:
            pending.extend(port.read())
            while (i := pending.find(0)) >= 0:
                packet = bytes(pending[:i])
                del pending[:i+1]
                if packet:
                    frame(packet)
            if len(pending) > 4096:
                pending.clear()
                report["decode_errors"] += 1
            elapsed = time.monotonic()-start
            if elapsed >= next_snapshot:
                report["snapshots"].append(dict(host_s=round(elapsed, 3),
                    telemetry=monitor.snapshot()))
                next_snapshot = elapsed+1
                if int(elapsed) % 10 == 0:
                    status = monitor.status or {}
                    print(f"{elapsed:.0f}s: pulses={status.get('pulses')}, fault={status.get('fault')}", flush=True)
                    save()
        report["complete"] = bool(monitor.status and monitor.diag)
    except KeyboardInterrupt:
        report["interrupted"] = True
    except Exception as exc:
        report["error"] = str(exc)
    finally:
        if port is not None:
            port.close()
        report["final"] = monitor.snapshot()
        save()
        print("Report:", path)
        print("End of recording. Output state was NOT changed by the script.")
    return 0 if report["complete"] else 1


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--port", required=True)
    ap.add_argument("--seconds", type=int, default=60, choices=range(5,121), metavar="5..120")
    ap.add_argument("--note", default="")
    return run(ap.parse_args())


if __name__ == "__main__":
    raise SystemExit(main())
