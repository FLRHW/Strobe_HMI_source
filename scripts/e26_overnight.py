#!/usr/bin/env python3
"""Isolated logic-only multi-profile endurance supervisor.
All attempts retain their own report and console log. Hardware reset is
external (ST-LINK Main NRST), never a production firmware fault bypass."""
import argparse
import json
import os
import shutil
import signal
import subprocess
import sys
import time
from datetime import datetime
from pathlib import Path

PROFILES = list(range(1, 9))
WORKER = Path(__file__).with_name("e24_overnight.py")

def stamp():
    return datetime.now().isoformat()

def durable_json(path, data):
    tmp = path.with_suffix(".tmp")
    with tmp.open("w") as f:
        json.dump(data, f, indent=2)
        f.flush()
        os.fsync(f.fileno())
    os.replace(tmp, path)
    fd = os.open(path.parent, os.O_RDONLY)
    try:
        os.fsync(fd)
    finally:
        os.close(fd)

def run_process(argv, log, timeout, grace=90):
    """Bound a child; give the worker time to disarm and capture diagnostics."""
    with log.open("w") as out:
        child = subprocess.Popen(argv, stdout=out, stderr=subprocess.STDOUT)
        try:
            try:
                return dict(code=child.wait(timeout=timeout), timeout=False)
            except subprocess.TimeoutExpired:
                child.terminate()
                try:
                    code = child.wait(timeout=grace)
                except subprocess.TimeoutExpired:
                    child.kill()
                    code = child.wait()
                return dict(code=code, timeout=True)
        except BaseException:
            child.terminate()
            try:
                child.wait(timeout=grace)
            except subprocess.TimeoutExpired:
                child.kill()
                child.wait()
            raise
        finally:
            out.flush()
            os.fsync(out.fileno())

def read_report(path):
    try:
        return json.loads(path.read_text())
    except (OSError, ValueError):
        return None

def classify(child, report):
    return (not child["timeout"] and child["code"] == 0 and report is not None
            and report.get("result") == "PASS")

def supervise(profiles, retries, attempt, reset, checkpoint, initial_reset=True):
    """Injectable policy, used unchanged by the offline tests.
    A failed attempt is durably recorded before any reset; a failed reset
    never allows an arm. Continue through profiles even on permanent failure.
    Overall PASS is possible only with no failed attempts or reset failures."""
    results = []
    reset_needed = initial_reset
    for profile in profiles:
        stage = dict(profile=profile, attempts=[], result="RUNNING")
        results.append(stage)
        checkpoint(results)
        for index in range(1, retries + 2):
            record = dict(attempt=index, started=stamp())
            stage["attempts"].append(record)
            checkpoint(results)
            fresh = reset_needed
            if fresh:
                record["reset"] = reset(profile, index)
                checkpoint(results)
                if not record["reset"]["ok"]:
                    record["result"] = "RESET_FAILED"
                    checkpoint(results)
                    continue
            outcome = attempt(profile, index, fresh)
            record.update(outcome)
            record["finished"] = stamp()
            checkpoint(results)
            if record["result"] == "PASS":
                reset_needed = False
                stage["result"] = "PASS" if index == 1 else "RECOVERED"
                break
            reset_needed = True
        else:
            stage["result"] = "FAIL"
        checkpoint(results)
    return results

def run(args):
    print("LOGIC ONLY: physical HV source disconnected, stored energy discharged, external calibration source disconnected.", flush=True)
    folder = Path(args.out).resolve()
    folder.mkdir(parents=False, exist_ok=False)
    manifest = folder / "summary.json"
    report = dict(result="RUNNING", started=stamp(), profiles=[], requested_profiles=args.profiles,
                  retries=args.retries, seconds_per_profile=args.seconds_per_profile,
                  port=args.port, reset_backend=args.programmer, swd_khz=args.swd_khz, e27=args.e27,e28=args.e28,e29=getattr(args,"e29",False),e30=getattr(args,"e30",False),e31=getattr(args,"e31",False),e32=getattr(args,"e32",False),e33=getattr(args,"e33",False),e34=getattr(args,"e34",False),e35=getattr(args,"e35",False),e36=getattr(args,"e36",False),e37=getattr(args,"e37",False),e38=getattr(args,"e38",False),e39=getattr(args,"e39",False),e40=getattr(args,"e40",False))
    def checkpoint(results):
        report["profiles"] = results
        durable_json(manifest, report)
    checkpoint([])
    def reset(profile, index):
        # No worker is running, no lease renewal. Wait out any outstanding
        # lease before resetting. The next worker must verify fresh Main,
        # inhibited pin, valid stored limits OFF, and a new challenge.
        time.sleep(3)
        log = folder / f"p{profile:02}-a{index}-reset.log"
        print(f"Profile {profile}, attempt {index}: resetting Main", flush=True)
        argv = [args.programmer, "-c", "port=SWD", "mode=UR", "reset=HWrst", f"freq={args.swd_khz}", "-hardRst"]
        try:
            r = run_process(argv, log, 30, grace=5)
            return dict(ok=r["code"] == 0 and not r["timeout"], log=log.name, **r)
        except OSError as exc:
            return dict(ok=False, error=str(exc), log=log.name)
    def attempt(profile, index, fresh):
        path = folder / f"p{profile:02}-a{index}.json"
        log = path.with_suffix(".log")
        argv = [sys.executable, "-u", str(WORKER), "--e40" if getattr(args,"e40",False) else "--e39" if getattr(args,"e39",False) else "--e38" if getattr(args,"e38",False) else "--e37" if getattr(args,"e37",False) else "--e36" if getattr(args,"e36",False) else "--e35" if getattr(args,"e35",False) else "--e34" if getattr(args,"e34",False) else "--e33" if getattr(args,"e33",False) else "--e32" if getattr(args,"e32",False) else "--e31" if getattr(args,"e31",False) else "--e30" if getattr(args,"e30",False) else "--e29" if getattr(args,"e29",False) else "--e28" if args.e28 else "--e27" if args.e27 else "--e26", "--hv-isolated",
                "--port", args.port, "--profiles", str(profile),
                "--seconds-per-profile", str(args.seconds_per_profile),
                "--diagnostic-seconds", str(args.diagnostic_seconds), "--out", str(path)]
        if fresh:
            argv.append("--fresh-main")
        print(f"Profile {profile}, attempt {index}: {args.seconds_per_profile}s; log {log}", flush=True)
        try:
            result = run_process(argv, log, args.seconds_per_profile + args.diagnostic_seconds + 180,
                                 grace=args.diagnostic_seconds + 15)
        except OSError as exc:
            result = dict(code=None, timeout=False, error=str(exc))
        detail = read_report(path)
        passed = classify(result, detail)
        outcome = dict(result="PASS" if passed else "FAIL", child=result,
                       report=path.name, log=log.name, report_present=detail is not None, failure_class=(detail or {}).get("failure_class"),
                       error=None if passed else ((detail or {}).get("error") or "Worker failed or timed out"))
        print(f"  {outcome['result']}: {outcome['error'] or 'completed'}", flush=True)
        return outcome
    try:
        results = supervise(args.profiles, args.retries, attempt, reset, checkpoint)
        report["result"] = "PASS" if all(s["result"] == "PASS" for s in results) else "FAIL"
    except KeyboardInterrupt:
        report["result"] = "ABORTED"
    except Exception as exc:
        report["result"] = "ABORTED"
        report["error"] = str(exc)
        print("Supervisor aborted:", exc, flush=True)
    finally:
        report["finished"] = stamp()
        durable_json(manifest, report)
        print("Summary:", manifest, flush=True)
    return 0 if report["result"] == "PASS" else 1

def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--port", required=True, help="stable /dev/serial/by-id/ path")
    ap.add_argument("--programmer", default="STM32_Programmer_CLI", help="CubeProgrammer CLI executable")
    ap.add_argument("--e40",action="store_true",help="Require E40 pair")
    ap.add_argument("--e39",action="store_true",help="Require E39 pair")
    ap.add_argument("--e38",action="store_true",help="Require E38 pair")
    ap.add_argument("--e37",action="store_true",help="Require E37 pair")
    ap.add_argument("--e36",action="store_true",help="Require E36 pair")
    ap.add_argument("--e35",action="store_true",help="Require E35 pair")
    ap.add_argument("--e34",action="store_true",help="Require E34 170 MHz Main / HMI pair")
    ap.add_argument("--e33",action="store_true",help="Require E33 pair")
    ap.add_argument("--e32",action="store_true",help="Require E32 pair")
    ap.add_argument("--e31",action="store_true",help="Require E31 pair")
    ap.add_argument("--e30",action="store_true",help="Require E30 pair")
    ap.add_argument("--e29",action="store_true",help="Require E29 pair")
    ap.add_argument("--e28",action="store_true",help="Require E28 HMI and E27 Main")
    ap.add_argument("--e27",action="store_true",help="Require E27 firmware and HMI DMA diagnostics")
    ap.add_argument("--swd-khz",type=int,default=1000,help="SWD clock in kHz; Main NRST must be wired")
    ap.add_argument("--hv-isolated", action="store_true")
    ap.add_argument("--main-stlink", action="store_true", help="confirm ST-LINK wired to Main including NRST")
    ap.add_argument("--profiles", type=lambda x:[int(i) for i in x.split(",")], default=PROFILES)
    ap.add_argument("--seconds-per-profile", type=int, default=3600)
    ap.add_argument("--diagnostic-seconds", type=int, default=60)
    ap.add_argument("--retries", type=int, default=2)
    ap.add_argument("--rehearsal", action="store_true")
    ap.add_argument("--out", default="e26-run-"+datetime.now().strftime("%Y%m%d-%H%M%S"))
    args=ap.parse_args()
    if not args.hv_isolated or not args.main_stlink:
        ap.error("physical HV isolation and ST-LINK-to-Main confirmations required")
    if not shutil.which(args.programmer):
        ap.error("CubeProgrammer CLI not found; pass --programmer /path/to/STM32_Programmer_CLI")
    if args.rehearsal:
        args.seconds_per_profile=60
        args.profiles=[4,5,1,2,3,6,7,8]
    if (not args.profiles or len(set(args.profiles))!=len(args.profiles)
        or any(i not in PROFILES for i in args.profiles) or args.seconds_per_profile<60
        or args.diagnostic_seconds<5 or not 1<=args.retries<=5 or not 50<=args.swd_khz<=4000):
        ap.error("invalid profile/duration/retry arguments")
    def stop(signum,frame):
        raise KeyboardInterrupt(f"signal {signum}")
    signal.signal(signal.SIGTERM, stop)
    signal.signal(signal.SIGHUP, stop)
    return run(args)

if __name__ == "__main__":
    raise SystemExit(main())
