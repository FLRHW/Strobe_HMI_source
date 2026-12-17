#!/usr/bin/env python3
"""E12 measurement-only calibration and cap retention, one USB terminal."""
import argparse
import json
import os
import select
import struct
import termios
import time
import tty
from datetime import datetime
from pathlib import Path

import e11_capture as e11

e11.MAIN, e11.USB, e11.MAGIC = 0xe1200001, 0xe1200002, 0x32314c45
MAIN, USB, MAGIC = e11.MAIN, e11.USB, e11.MAGIC
RECORD_KEYS = ("generation", "saved_mask", "cap", "bus_zero", "bus_high",
               "bus_ref", "col_zero", "col_high", "col_ref")


def check(condition, message):
    if not condition:
        raise ValueError(message)


class Analyzer(e11.Analyzer):
    def __init__(self):
        super().__init__()
        self.tele = None
        self.usb_at = self.status_at = self.info_at = self.nv_at = self.metrics_at = 0
        self.first_usb_uptime = self.usb_uptime = self.first_main_uptime = None
        self.cal_events = []
        self.last_cal_key = None

    def frame(self, typ, seq, uptime, boot, p):
        if boot == MAIN:
            if self.first_main_uptime is None:
                self.first_main_uptime = uptime
            check(typ not in (0x37, 0x39), "unexpected pulse or edge capture")
            if typ == 0x36:
                check(p[22] == 3, "reported output not inhibited")
        before = self.reboots
        super().frame(typ, seq, uptime, boot, p)
        now = time.monotonic()
        if self.reboots != before:
            self.tele = None
            self.usb_at = self.info_at = self.nv_at = self.status_at = self.metrics_at = 0
        if boot == USB:
            if self.first_usb_uptime is None:
                self.first_usb_uptime = uptime
            self.usb_uptime = uptime
            self.usb_at = now
        elif boot == MAIN:
            if typ == 0x36:
                peer, _, config = struct.unpack_from("<III", p)
                self.tele = dict(peer=peer, configured=config,
                                 cap=struct.unpack_from("<H", p, 108)[0],
                                 accepted=bool(p[23] & 128))
            elif typ == 0x34:
                op = struct.unpack_from("<I", p, 4)[0]
                if op == e11.STATUS:
                    s = self.status
                    check(s["state"] in (e11.WAIT, e11.INHIBITED, e11.STOPPING)
                          and s["pin_low"] == 1 and not (s["pulses"] or s["rises"] or s["falls"]),
                          "unexpected output activity")
                    self.status_at = now
                elif op == e11.CAL_INFO:
                    self.info_at = now
                    check(not (self.cal_info["pin_high_count"] or self.cal_info["pin_low_count"]),
                          "unexpected pin edges")
                elif op == e11.NV:
                    self.nv_at = now
                elif op == e11.METRICS:
                    self.metrics_at = now
                elif op == e11.CAL:
                    c = self.cal
                    key = (c["peer"], c["id"])
                    if key != self.last_cal_key:
                        self.cal_events.append(dict(c))
                        self.last_cal_key = key

    def settled(self):
        now = time.monotonic()
        s, u, nv, ci, t = self.status, self.usb, self.nv, self.cal_info, self.tele
        return (all((s, u, nv, ci, t, self.raw)) and
                now-self.usb_at < 1.5 and now-self.status_at < .5 and
                now-self.info_at < 1 and now-self.nv_at < 1 and
                s["state"] == e11.INHIBITED and s["peer"] and s["configured"] and not s["pending"]
                and u["connected"] == 1 and not u["paused"]
                and s["peer"] == u["session"] == nv["peer"] == ci["peer"] == t["peer"]
                and t["accepted"] and t["configured"] == s["configured"]
                and nv["generation"] == ci["generation"] and nv["cap"] == ci["cap"])

    def record(self):
        return {k: self.cal_info[k] for k in RECORD_KEYS}

    def summary(self):
        return dict(super().summary(), telemetry=self.tele, cal_events=self.cal_events,
                    first_usb_uptime=self.first_usb_uptime, last_usb_uptime=self.usb_uptime,
                    first_main_uptime=self.first_main_uptime)


class Fit:
    def __init__(self):
        self.zero = {}
        self.high = {}
        self.peer = None

    def update(self, c):
        if self.peer != c["peer"]:
            self.zero.clear()
            self.high.clear()
            self.peer = c["peer"]
        if c["result"] != 0 or c["scans"] != 50176:
            return
        for bit, name in ((1, "bus"), (4, "col")):
            if not c["mask"] & bit:
                continue
            self.high.pop(name, None)
            if not c["reference_mv"]:
                self.zero.pop(name, None)
                if c["zero_mask"] & bit:
                    self.zero[name] = c[name+"_mean_milli"]
            elif c["preview_mask"] & bit and name in self.zero:
                self.high[name] = (c[name+"_mean_milli"], c["reference_mv"])

    def expected(self, before, cap, cap_only):
        result = dict(before, generation=before["generation"]+1, cap=cap)
        if not cap_only:
            if set(self.high) != {"bus", "col"}:
                return None
            result["saved_mask"] |= 5
            for name in ("bus", "col"):
                result[name+"_zero"] = self.zero[name]
                result[name+"_high"], result[name+"_ref"] = self.high[name]
        return result


class Port:
    def __init__(self, path):
        self.fd = os.open(path, os.O_RDWR | os.O_NOCTTY | os.O_NONBLOCK)
        self.old = termios.tcgetattr(self.fd)
        tty.setraw(self.fd)
        termios.tcflush(self.fd, termios.TCIFLUSH)

    def send(self, command):
        data = (command+"\n").encode("ascii")
        check(os.write(self.fd, data) == len(data), "short USB command")

    def read(self):
        if not select.select([self.fd], [], [], .1)[0]:
            return b""
        try:
            data = os.read(self.fd, 65536)
        except BlockingIOError:
            return b""
        if not data:
            raise OSError("USB disconnected unexpectedly")
        return data

    def close(self):
        try:
            self.send("STREAM STOP")
        except (OSError, ValueError):
            pass
        try:
            termios.tcsetattr(self.fd, termios.TCSANOW, self.old)
        except (OSError, termios.error):
            pass
        os.close(self.fd)


def read_only_ready(a):
    """Wait for fresh complete reports from the same active session."""
    return (a.settled() and a.metrics and time.monotonic()-a.metrics_at < 1
            and a.metrics["peer"] == a.status["peer"]
            and a.raw["peer"] == a.status["peer"] and a.raw["scans"] == 50176)


def read_only_snapshot(a):
    record = a.record()
    check(record["generation"] > 0 and record["saved_mask"] == 5,
          "expected stored BUS and COL calibration")
    check(a.nv["saved_mask"] == record["saved_mask"], "inconsistent saved fit mask")
    check(a.nv["slots_used"] > 0, "missing flash record")
    check(a.nv["save_result"] == 0 and not (a.nv["zero_mask"] or a.nv["preview_mask"])
          and not a.cal_events and a.status["cmd_op"] == 1,
          "unexpected calibration/save activity in read-only test")
    check(a.tele["cap"] == record["cap"], "configured cap not adopted")
    return dict(record, slots_used=a.nv["slots_used"])


def collect(args, raw, report, cycle, before=None, expected=None):
    a = Analyzer()
    report["cycle"+str(cycle)] = {}
    port = Port(args.port)
    phase = "USB preflight"
    start = phase_at = time.monotonic()
    last_hello = start-2
    stable_at = None
    seen = 0
    fit = Fit()
    arm_id = None
    announced = None
    a.expect_reset = cycle == 1 and not args.read_only
    try:
        while time.monotonic()-start < args.timeout:
            now = time.monotonic()
            check(not a.errors, "frame validation failed")
            if phase == "USB preflight":
                if now-last_hello >= 1:
                    port.send("STREAM START")
                    last_hello = now
                if a.usb:
                    print("Ready: switch Main logic power ON; leave HMI running.", flush=True)
                    phase = "connect"
                    phase_at = now
            elif phase == "connect" and (read_only_ready(a) if args.read_only else a.settled()):
                if args.read_only:
                    check(a.first_main_uptime is not None and a.first_main_uptime <= 2000,
                          "Main appears already running; start with Main logic OFF")
                    actual = read_only_snapshot(a)
                    if cycle == 1:
                        expected = actual
                        report["before"] = dict(actual)
                        print(f"Stored cap {actual['cap']} uF; generation {actual['generation']}; "
                              f"journal slots {actual['slots_used']}. Both fits stored.", flush=True)
                    else:
                        check(actual == expected, "stored record differs after power cycle")
                        check(a.first_main_uptime < report["cycle1"]["status"]["uptime"],
                              "Main uptime did not restart")
                    phase = "hold"
                    phase_at = now
                elif cycle == 1:
                    before = a.record()
                    report["before"] = before
                    report["initial_configured_cap"] = a.tele["cap"]
                    check(a.tele["cap"] == before["cap"], "initial cap not adopted")
                    check(a.nv["slots_used"] < 32, "flash journal full; no save possible")
                    arm_id = a.status["cmd_id"]
                    port.send("BENCH ARM")
                    phase = "reject ARM"
                    phase_at = now
                else:
                    check(a.record() == expected and a.tele["cap"] == expected["cap"],
                          "record or configured cap differs after power cycle")
                    phase = "hold"
                    phase_at = now
            elif phase == "reject ARM" and a.status and a.status["cmd_op"] == 2 and a.status["cmd_id"] != arm_id:
                check(a.status["cmd_result"] == 1, "ARM not denied")
                report["arm_denied"] = True
                print(f"ARM denied. Stored cap {before['cap']} uF, generation {before['generation']}.", flush=True)
                print("On HMI SET, enter a different, non-400 uF capacitance and wait for acknowledgement.", flush=True)
                if args.cap_only:
                    print("Wait for terminal confirmation before tapping SAVE CAP + RESTART.", flush=True)
                else:
                    print("With verified zero voltage, open CALIBRATE VOLTAGE and capture ZERO on BUS + COL.", flush=True)
                    print("Enter independently measured reference(s) on the HMI; use BUS and COL separately if needed.", flush=True)
                    print("Wait for terminal confirmation of BOTH valid fits before saving.", flush=True)
                phase = "operator"
                phase_at = now
            elif phase == "operator":
                # Capture evidence even if multiple results arrived in one USB read.
                for c in a.cal_events[seen:]:
                    fit.update(c)
                    print(f"Capture mask={c['mask']}, ref={c['reference_mv']/1000:g} V, "
                          f"BUS={c['bus_mean_milli']/1000:g}, COL={c['col_mean_milli']/1000:g} counts, "
                          f"zero mask={c['zero_mask']}, valid fit mask={c['preview_mask']}", flush=True)
                seen = len(a.cal_events)
                if a.reboots:
                    check(expected is not None, "saved before validated cap and fits")
                    pre = a.pre_save
                    check(pre["status"]["cmd_op"] == (6 if args.cap_only else 5) and
                          pre["status"]["cmd_result"] == 0 and pre["nv"]["generation"] == expected["generation"],
                          "unexpected save command or generation")
                    phase = "hold"
                    phase_at = now
                elif a.nv and a.nv["save_result"] == 2:
                    raise ValueError("flash save failed")
                elif a.status and a.status["cmd_op"] in (5, 6) and a.status["cmd_result"] == 0:
                    check(expected is not None, "save requested before verified evidence")
                elif a.settled():
                    cap = a.tele["cap"]
                    if cap != before["cap"] and cap != 400:
                        next_expected = fit.expected(before, cap, args.cap_only)
                        if not args.cap_only and (fit.peer != a.status["peer"] or a.nv["preview_mask"] != 5):
                            next_expected = None
                        expected = next_expected
                        if expected is not None and expected != announced:
                            announced = dict(expected)
                            print(f"Ready to save: cap {cap} uF."
                                  + (" Tap SAVE CAP + RESTART." if args.cap_only else " Both fits valid. Remove applied stimulus, verify zero, select BUS + COL and tap SAVE CAL + CAP."),
                                  flush=True)
                    else:
                        expected = None
            elif phase == "hold":
                ready = read_only_ready(a) if args.read_only else a.settled()
                if ready:
                    if args.read_only:
                        check(read_only_snapshot(a) == expected,
                              "stored record changed during read-only test")
                    else:
                        check(a.record() == expected and a.tele["cap"] == expected["cap"],
                              "wrong saved record or configured capacitance")
                    check(a.metrics and a.metrics["dma_lag"] <= 1 and
                          all(a.metrics[k] == 0 for k in ("edge_errors", "tx_errors", "dropped")),
                          "Main acquisition/transport errors")
                    check(not (a.usb["tx_bad"] or a.usb["usb_drops"] or a.usb["usb_fail"]),
                          "HMI USB/transport errors")
                    if stable_at is None:
                        stable_at = now
                    if now-stable_at >= 3:
                        report["cycle"+str(cycle)+"_verified"] = True
                        report["expected"] = expected
                        return expected
                else:
                    stable_at = None
            if phase in ("USB preflight", "connect", "reject ARM", "hold") and now-phase_at > 30:
                raise ValueError("timeout: "+phase)
            data = port.read()
            if data:
                raw.write(data)
                a.feed(data)
        raise ValueError("timeout: "+phase)
    finally:
        port.close()
        report["cycle"+str(cycle)] = a.summary()
        report["phase"] = phase


def self_test():
    a = Analyzer()
    def status(seq, uptime, state, pin=1):
        a.frame(0x34, seq, uptime, MAIN, struct.pack("<16I", MAGIC, 16, 7, 1, state,
                0, 1, 1, 0, 0, 0, 0, 0, 0, pin, 1))
    status(65535, 100, 1)
    status(0, 150, 1)
    try:
        status(1, 200, 3)
    except ValueError:
        pass
    else:
        raise AssertionError("RUNNING accepted")
    f = Fit()
    c = dict(peer=7, id=1, result=0, mask=5, reference_mv=0, scans=50176,
             zero_mask=5, preview_mask=0, bus_mean_milli=100, col_mean_milli=200)
    f.update(c)
    f.update(dict(c, id=2, reference_mv=600000, preview_mask=5,
                  bus_mean_milli=2000100, col_mean_milli=2100200))
    old = dict.fromkeys(RECORD_KEYS, 0)
    old.update(cap=400, generation=1)
    expected = f.expected(old, 470, False)
    assert expected["generation"] == 2 and expected["cap"] == 470
    assert expected["bus_zero"] == 100 and expected["col_high"] == 2100200
    assert expected["bus_ref"] == expected["col_ref"] == 600000
    f.update(dict(c, peer=8))
    assert f.expected(old, 470, False) is None
    assert f.expected(old, 470, True)["saved_mask"] == 0
    print("E12 measurement invariant, fit evidence, cap-only and session invalidation PASS")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--port", default="/dev/ttyACM0")
    parser.add_argument("--out", default="e12-run-"+datetime.now().strftime("%Y%m%d-%H%M%S"))
    parser.add_argument("--timeout", type=float, default=900, help="seconds per running stage")
    modes = parser.add_mutually_exclusive_group()
    modes.add_argument("--cap-only", action="store_true", help="skip actual analog calibration")
    modes.add_argument("--read-only", action="store_true",
                       help="verify existing saved BUS/COL calibration and cap across power cycle; no writes")
    parser.add_argument("--self-test", action="store_true")
    args = parser.parse_args()
    if args.self_test:
        self_test()
        return 0
    paths = [Path(args.out+s) for s in (".json", ".wire.bin", ".power-cycle.wire.bin")]
    if any(p.exists() for p in paths):
        parser.error("output exists; choose another --out")
    report = dict(pass_all=False, mode="read-only" if args.read_only else
                  "cap-only" if args.cap_only else "calibration+cap", errors=[])
    try:
        if args.read_only:
            print("E12 READ-ONLY: keep HV off and leave HMI settings untouched.", flush=True)
        else:
            print("E12 measurement-only: keep HV stimulus absent until intentional calibration.", flush=True)
        print("Checking HMI USB. Main logic OFF.", flush=True)
        with paths[1].open("xb") as raw:
            expected = collect(args, raw, report, 1)
        if args.read_only:
            print("Existing flash record and HMI settings verified. No calibration or save requested.", flush=True)
        else:
            print("Software restart and HMI reconnect verified.", flush=True)
        print("Switch Main logic OFF. Fully power-cycle HMI (including its ST-LINK power); allow USB to reappear.", flush=True)
        input("Leave Main OFF, HMI running. Press Enter here when ready: ")
        report["operator_confirmed_power_cycle"] = True
        with paths[2].open("xb") as raw:
            collect(args, raw, report, 2, expected=expected)
        report["pass_all"] = True
        if args.read_only:
            report["main_uptime_restart_observed"] = True
            report["hmi_uptime_decreased"] = (report["cycle2"]["first_usb_uptime"] <
                                              report["cycle1"]["last_usb_uptime"])
            print("PASS: identical saved record, slot count and acknowledged capacitance after power cycle.", flush=True)
        else:
            print("PASS: saved record and configured capacitance recovered after both restarts.", flush=True)
    except (ValueError, OSError, termios.error, EOFError, KeyboardInterrupt) as exc:
        report["errors"].append(str(exc) or "interrupted")
        print("FAIL:", report["errors"][-1], flush=True)
    finally:
        paths[0].write_text(json.dumps(report, indent=2)+"\n")
        print("Report:", paths[0], flush=True)
    return 0 if report["pass_all"] else 1


if __name__ == "__main__":
    raise SystemExit(main())
