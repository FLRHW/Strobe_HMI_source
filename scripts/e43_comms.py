#!/usr/bin/env python3
"""Passive communications observation (E42/E43 wire contract).
Start/stop USB telemetry only. No arm, setpoint, reset or protection commands.
Use with HV isolated for initial regression. No test fixture qualification is implied.
"""
import argparse
import json
import struct
import time
from datetime import datetime
from pathlib import Path
from e18_capture import decode, MAIN
from e24_overnight import BenchMonitor, BenchPort

GROUPS = {
    "main_uart": (41, "ore fe ne pe te both phase snapshot ring"),
    "hmi_detail": (42, "ore fe ne pe tx_dma reset recovery"),
    "hmi_dma": (39, "te both phase snapshot ring crc frame type loss gaps timeout"),
    "diag": (29, "crc frame type_len loss seq_gap dup_order timeout"),
    "usb_flow": (40, "dropped dropped_bytes busy fail"),
}
STATUS_KEYS = ("state", "fault", "peer", "uptime", "epoch", "pulses", "rises", "falls", "pin_low")

def counter_delta(old, new):
    # A rollback is not a counter increment. Even a wrap is reported separately.
    if old is None or new is None or new < old:
        return None
    return new - old

def group_delta(old, new):
    if not old or not new or old.get("peer") != new.get("peer"):
        return None
    if old.get("uptime") is not None and (new.get("uptime") is None or new["uptime"] < old["uptime"]):
        return None
    return {k: counter_delta(old.get(k), new.get(k))
            for k in new if k not in ("peer", "uptime", "version")}

class Observer:
    def __init__(self, clock=time.monotonic):
        self.clock = clock
        self.started = clock()
        self.monitor = BenchMonitor()
        self.monitor.diagnostic = True
        self.packet = bytearray()
        self.sync = self.discard = False
        self.decode_errors = self.semantic_errors = 0
        self.last_frame = None
        self.max_main_gap_s = 0.
        self.events = []
        self.event_overflow = 0
        self.last = None
        self.samples = []
        self.baseline = None

    def snapshot(self):
        m = self.monitor
        now = self.clock()
        status = m.status or {}
        diag = m.diag or {}
        compatible = (diag.get("contract")==0x3901 and diag.get("version") in (0x020015,0x020016)
                      and diag.get("caps")==255 and (diag.get("version"),(m.hmi_dma or {}).get("version"))
                      in ((0x020015,0x02011b),(0x020016,0x02011c)))
        out = dict(host_s=round(now-self.started, 6),
                   status={k: status.get(k) for k in STATUS_KEYS},
                   compatible=compatible, main_version=diag.get("version"),
                   hmi_version=(m.hmi_dma or {}).get("version"),
                   profile=m.tele, hmi_overview=m.hmi_overview,
                   main_uart_cause=m.main_uart,
                   hmi_last_recovery_uptime_ms=(m.hmi_detail or {}).get("recovery_ms"),
                   decode_errors=self.decode_errors, semantic_errors=self.semantic_errors,
                   stream_errors=m.stream_errors, main_frames=m.frames,
                   max_main_arrival_gap_s=round(self.max_main_gap_s, 6),
                   last_main_age_s=None if self.last_frame is None else round(now-self.last_frame, 6),
                   first_gap=m.first_gap, main_reboot=m.main_reboot)
        for name, (op, keys) in GROUPS.items():
            g = getattr(m, name)
            age = time.monotonic()-m.at.get(op, -1e9)
            # Do not compare stale or previous-peer counters. DIAG carries peer separately.
            peer = (g or {}).get("peer", m.diag_peer if name=="diag" else None)
            if not g or status.get("peer") is None or not 0 <= age < 3 or peer != status.get("peer"):
                out[name] = None
            else:
                out[name] = dict({k:g.get(k) for k in keys.split()},
                                 peer=peer, uptime=g.get("uptime", m.diag_uptime if name=="diag" else None),
                                 version=g.get("version"))
        return out

    def event(self, reason, detail=None):
        if len(self.events) < 10000:
            self.events.append(dict(reason=reason, detail=detail, **self.snapshot()))
        else:
            self.event_overflow += 1

    def frame(self, packet):
        try:
            typ, seq, uptime, boot, p = decode(packet)
        except (ValueError, struct.error) as exc:
            self.decode_errors += 1
            self.event("decode_error", str(exc))
            return
        old_gap = self.monitor.stream_errors
        try:
            self.monitor.frame(typ, seq, uptime, boot, p)
        except (ValueError, struct.error, RuntimeError) as exc:
            self.semantic_errors += 1
            self.event("semantic_error", str(exc))
            return
        if boot == MAIN:
            now = self.clock()
            if self.last_frame is not None:
                self.max_main_gap_s = max(self.max_main_gap_s, now-self.last_frame)
            self.last_frame = now
        if self.monitor.stream_errors != old_gap:
            self.event("stream_gap")
        if typ != 0x34 or len(p)!=64 or struct.unpack_from("<I",p,4)[0] not in (16,29,39,40,41,42):
            return
        now = self.snapshot()
        old = self.last
        if old:
            if any(old["status"][k] != now["status"][k] for k in ("state", "fault", "peer", "epoch")):
                self.event("status_transition")
            for name in GROUPS:
                d = group_delta(old[name], now[name])
                if d and any(v is not None and v > 0 for v in d.values()):
                    self.event(name, d)
        self.last = now

    def feed(self, data):
        # Delimiter resync after connection, invalid packet or bounded overflow.
        for b in data:
            if b == 0:
                if self.sync and not self.discard and self.packet:
                    self.frame(bytes(self.packet))
                self.packet.clear()
                self.sync, self.discard = True, False
            elif self.sync and not self.discard:
                if len(self.packet) >= 512:
                    self.packet.clear()
                    self.discard = True
                    self.decode_errors += 1
                    self.event("oversize_packet")
                else:
                    self.packet.append(b)

    def sample(self):
        s = self.snapshot()
        self.samples.append(s)
        if self.baseline is None and s["compatible"] and all(s[k] is not None for k in GROUPS):
            self.baseline = s
        return s

    def report(self):
        end = self.snapshot()
        before = self.baseline
        deltas = {k:group_delta(before[k], end[k]) if before else None for k in GROUPS}
        pulses = None
        if before and before["status"]["peer"] == end["status"]["peer"]:
            pulses = counter_delta(before["status"]["rises"], end["status"]["rises"])
        # Rates are for the entire observed baseline-to-final interval, not a
        # claim of exactly timed UART events; the counter reports are periodic.
        elapsed = end["host_s"]-before["host_s"] if before else None
        rates = {k: {n: dict(per_s=v/elapsed if elapsed and v is not None else None,
                             per_rise=v/pulses if pulses and v is not None else None)
                     for n,v in d.items()} if d else None for k,d in deltas.items()}
        return dict(baseline=before, final=end, samples=self.samples, events=self.events,
                    event_overflow=self.event_overflow, deltas=deltas, rates=rates,
                    observed_rises=pulses, elapsed_s=elapsed,
                    recovery_note="HMI recovery_ms is the HMI uptime at last recovery, not a duration. Host arrival gap is not physical UART outage duration.")

def main():
    ap=argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--port", required=True)
    ap.add_argument("--seconds", type=int, default=60, choices=range(5,301), metavar="5..300")
    ap.add_argument("--note", default="")
    args=ap.parse_args()
    path=Path("e43-comms-"+datetime.now().strftime("%Y%m%d-%H%M%S-%f")+".json")
    ob=Observer()
    port=None
    complete=False
    error=None
    def save():
        tmp=path.with_suffix(".tmp")
        tmp.write_text(json.dumps(dict(complete=complete,error=error,note=args.note,**ob.report()),indent=2))
        tmp.replace(path)
    try:
        save()
        port=BenchPort(args.port)
        port.start_stream()
        end=time.monotonic()+args.seconds
        next_sample=0.
        print("Recording diagnostics only; no output commands will be sent.", flush=True)
        while time.monotonic()<end:
            ob.feed(port.read())
            if time.monotonic()>=next_sample:
                ob.sample()
                save()
                next_sample=time.monotonic()+1.
        complete=ob.baseline is not None
        if not complete:error="No complete compatible diagnostic baseline"
    except (OSError, ValueError, RuntimeError, KeyboardInterrupt) as exc:
        error=str(exc) or type(exc).__name__
    finally:
        if port:
            port.close()
        save()
        print("Report:",path,flush=True)
    return 0 if complete and not error else 1

if __name__=="__main__":
    raise SystemExit(main())
