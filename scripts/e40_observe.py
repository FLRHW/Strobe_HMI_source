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


def capture_chunk(payload):
    cid, pid, anchor, off, n, rise, pre, count = struct.unpack_from("<IIIHBBHH", payload)
    if (not cid or not pid or count != 128 or pre != 32 or rise > 1 or
            off >= count or off % 15 or n != min(15, count-off)):
        raise ValueError("invalid capture metadata")
    samples = list(struct.iter_unpack("<3H", payload[20:20+6*n]))
    if len(samples) != n or any(v > 4095 for row in samples for v in row):
        raise ValueError("invalid capture samples")
    return dict(capture_id=cid, pulse_id=pid, anchor_scan=anchor,
                offset=off, rising=bool(rise), pre_scans=pre,
                total_scans=count, samples=samples)


def run(args):
    path = Path("e40-observe-" + datetime.now().strftime("%Y%m%d-%H%M%S-%f") + ".json")
    report = dict(duration_s=args.seconds, note=args.note, complete=False,
                  snapshots=[], measurements=[], errors=[], decode_errors=0)
    monitor = BenchMonitor()
    monitor.diagnostic = True
    report["startup_attempts"] = 0
    if args.raw_captures:
        report["capture_chunks"] = []
        report["capture_format"] = dict(scan_period_us=2, channels=["bus","current","collector"])
        report["capture_decode_errors"] = 0
    pending = bytearray()
    last = {}
    port = None
    start = time.monotonic()
    next_snapshot = 0.0
    next_progress = 0.0
    ready_at = None
    last_main_at = None
    next_start = start

    def save():
        tmp = path.with_suffix(".tmp")
        tmp.write_text(json.dumps(report, indent=2))
        tmp.replace(path)

    def frame(data):
        nonlocal last_main_at
        try:
            typ, seq, uptime, boot, payload = decode(data)
        except (ValueError, struct.error):
            report["decode_errors"] += 1
            return
        if boot == MAIN:
            last_main_at = time.monotonic()
        if args.raw_captures and boot == MAIN and typ == 0x39:
            try:
                chunk = capture_chunk(payload)
                chunk.update(uptime_ms=uptime, sequence=seq,
                             host_s=round(time.monotonic()-start,3),
                             peer=(monitor.status or {}).get("peer"))
                report["capture_chunks"].append(chunk)
            except (ValueError, struct.error):
                report["capture_decode_errors"] += 1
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
        print("Waiting for telemetry; leave output disabled until READY.", flush=True)
        while ready_at is None or time.monotonic()-ready_at < args.seconds:
            now = time.monotonic()
            if ready_at is None:
                if now-start >= 10:
                    raise RuntimeError("No complete Main telemetry after 10 s; check USB and Main link")
                if now >= next_start:
                    port.send("STREAM START")
                    report["startup_attempts"] += 1
                    next_start = now+2
            elif now-last_main_at > 5:
                raise RuntimeError("Main telemetry stopped for 5 s")
            data = port.read()
            if data:
                now = time.monotonic()
                monitor.usb_bytes += len(data)
                if monitor.last_bytes:
                    monitor.max_feed_gap_ms = max(monitor.max_feed_gap_ms,(now-monitor.last_bytes)*1000)
                monitor.last_bytes = now
            pending.extend(data)
            while (i := pending.find(0)) >= 0:
                packet = bytes(pending[:i])
                del pending[:i+1]
                if packet:
                    frame(packet)
            if len(pending) > 4096:
                pending.clear()
                report["decode_errors"] += 1
            now = time.monotonic()
            if ready_at is None and monitor.status and monitor.diag:
                ready_at = now
                report["ready_host_s"] = round(now-start,3)
                print("READY: recording only; this script never controls output.", flush=True)
            elapsed = now-start
            if elapsed >= next_snapshot:
                report["snapshots"].append(dict(host_s=round(elapsed, 3),
                    telemetry=monitor.snapshot()))
                next_snapshot = elapsed+1
                if elapsed >= next_progress:
                    next_progress = elapsed+10
                    status = monitor.status or {}
                    print(f"{elapsed:.0f}s: pulses={status.get('pulses')}, fault={status.get('fault')}", flush=True)
                    save()
        report["complete"] = ready_at is not None
    except KeyboardInterrupt:
        report["interrupted"] = True
    except Exception as exc:
        report["error"] = str(exc)
        print("FAIL:", report["error"], flush=True)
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
    ap.add_argument("--raw-captures", action="store_true", help="record existing 500 kscan/s ADC edge captures")
    return run(ap.parse_args())


if __name__ == "__main__":
    raise SystemExit(main())
