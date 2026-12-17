#!/usr/bin/env python3
"""E06 read-only binary USB CDC collector. Linux stdlib only; no device commands."""
import argparse
import binascii
import json
import os
from pathlib import Path
import select
import struct
import termios
import time
import tty

FNV0 = 2166136261
MAIN_BYTES = 7408
CHUNK = 84
KINDS = {0x36: 0, 0x33: 0, 0x37: 1, 0x38: 2, 0x39: 3}
LENS = {0x36: 110, 0x33: 40, 0x37: 100, 0x38: 104, 0x39: 110, 0x3A: 80, 0x3C: 104}

def u32(buf, off):
    return struct.unpack_from("<I", buf, off)[0]

def fnv(h, data):
    for b in data:
        h = ((h ^ b) * 16777619) & 0xFFFFFFFF
    return h

def decode(encoded):
    raw = bytearray()
    i = 0
    while i < len(encoded):
        code = encoded[i]
        i += 1
        if not code or i + code - 1 > len(encoded):
            raise ValueError("COBS")
        raw.extend(encoded[i:i + code - 1])
        i += code - 1
        if i < len(encoded) and code != 255:
            raw.append(0)
    if len(raw) < 14:
        raise ValueError("short frame")
    typ, n, seq, uptime, boot = struct.unpack_from("<BBHII", raw)
    if LENS.get(typ) != n or len(raw) != n + 14:
        raise ValueError("length/type")
    if binascii.crc_hqx(raw[:-2], 0xFFFF) != struct.unpack_from("<H", raw, len(raw)-2)[0]:
        raise ValueError("CRC")
    return typ, seq, uptime, boot, bytes(raw[12:-2])

class Analyzer:
    def __init__(self):
        self.profiles = {}
        self.errors = []
        self.pending = bytearray()
        self.discard = False
        self.dump = bytearray()
        self.want = None
        self.dump_valid = False

    def feed(self, data):
        for b in data:
            if b:
                if not self.discard:
                    if len(self.pending) >= 127:
                        self.errors.append("overlength frame")
                        self.pending.clear()
                        self.discard = True
                    else:
                        self.pending.append(b)
            else:
                if self.pending and not self.discard:
                    try:
                        self.frame(*decode(self.pending), len(self.pending)+1)
                    except (ValueError, struct.error) as exc:
                        self.errors.append(str(exc))
                self.pending.clear()
                self.discard = False

    def frame(self, typ, seq, uptime, boot, p, wire_n):
        if typ == 0x3C:
            if boot != 0xE05C0000 or u32(p, 0) != 0x35434C4B:
                raise ValueError("dump envelope")
            op, off, n, want = struct.unpack_from("<IIII", p, 4)
            if op == 3:
                if off or n != MAIN_BYTES or (self.want is not None and self.want != want):
                    raise ValueError("dump START")
                self.want = want
            elif self.want is None or want != self.want:
                raise ValueError("dump session")
            elif op == 5:
                if off % CHUNK or off >= MAIN_BYTES or n != min(CHUNK, MAIN_BYTES-off) or any(p[20+n:]):
                    raise ValueError("dump chunk layout")
                if off == len(self.dump):
                    self.dump.extend(p[20:20+n])
                elif off+n <= len(self.dump) and self.dump[off:off+n] == p[20:20+n]:
                    pass  # ACK retry
                else:
                    raise ValueError("dump chunk order/data")
            elif op == 6:
                if off != MAIN_BYTES or n or len(self.dump) != MAIN_BYTES or fnv(FNV0, self.dump) != want:
                    raise ValueError("dump digest/length")
                self.dump_valid = True
            else:
                raise ValueError("unexpected dump operation")
            return
        idx = boot - 0xE05B0000
        if not 0 <= idx < 5:
            raise ValueError("profile session")
        if typ == 0x3A and p[4] == 1:
            if idx in self.profiles or seq != 0 or u32(p, 0) != 0x35424C4B or p[5] != idx:
                raise ValueError("BEGIN")
            self.profiles[idx] = dict(baud=u32(p, 8), next_seq=1, frames=[0]*4, bytes=0,
                                      pulses=0, wave=0, capture=0, hash=FNV0, done=False)
            return
        r = self.profiles.get(idx)
        if r is None or r["done"]:
            raise ValueError("data without active profile")
        if seq != r["next_seq"]:
            self.errors.append("profile %d sequence: expected %d got %d" % (idx, r["next_seq"], seq))
        r["next_seq"] = (seq+1)&0xFFFF
        if typ in KINDS:
            r["frames"][KINDS[typ]] += 1
            r["bytes"] += wire_n
            r["hash"] = fnv(fnv(r["hash"], [typ]), p)
            if typ == 0x37:
                r["pulses"] += p[0]
            elif typ == 0x38:
                r["wave"] += p[6]
            elif typ == 0x39:
                r["capture"] += p[14]
        elif typ == 0x3A and p[4] == 2 and p[5] == idx:
            r["generated"] = u32(p, 56)
            r["source_drops"] = u32(p, 60)
            r["done"] = True
            r["match"] = (r["frames"] == list(struct.unpack_from("<IIII", p, 32))
                          and r["bytes"] == u32(p, 48) and r["pulses"] == u32(p, 52)
                          and r["wave"] == r["generated"]-r["source_drops"]
                          and r["capture"] == u32(p, 64) and r["hash"] == u32(p, 68))
            if not r["match"]:
                self.errors.append("profile %d END counters/hash mismatch" % idx)
        else:
            raise ValueError("unexpected frame")

    def report(self):
        main = None
        if self.dump_valid:
            version, done, fatal, index, attempts, sync = struct.unpack_from("<6I", self.dump)
            main = dict(version=version, done=done, fatal=fatal, index=index, sync_attempts=attempts, sync_ok=sync)
        ok = (not self.errors and self.dump_valid and main is not None
              and main["version"] == 5 and main["done"] == 1 and main["fatal"] == 0
              and main["index"] == 5 and main["sync_ok"] == 1
              and len(self.profiles) == 5
              and all(p.get("match") and p.get("done") for p in self.profiles.values()))
        return dict(pass_all=bool(ok), errors=self.errors, profiles=self.profiles,
                    main_dump_bytes=len(self.dump), main_dump_valid=self.dump_valid,
                    main_dump_hash=fnv(FNV0, self.dump), main=main)

def self_test():
    a = Analyzer()
    data = bytes((i*31)&255 for i in range(MAIN_BYTES))
    h = fnv(FNV0, data)
    def pkt(op, off, n, payload=b""):
        p = struct.pack("<5I",0x35434C4B,op,off,n,h)+payload
        return p.ljust(104,b"\0")
    def send(p):
        raw = struct.pack("<BBHII",0x3C,104,0,0,0xE05C0000)+p
        raw += struct.pack("<H",binascii.crc_hqx(raw,0xFFFF))
        enc = bytearray([0]); start=0; code=1
        for b in raw:
            if not b:
                enc[start]=code;start=len(enc);enc.append(0);code=1
            else:
                enc.append(b);code+=1
        enc[start]=code;enc.append(0)
        a.feed(enc[:17]);a.feed(enc[17:])
    send(pkt(3,0,MAIN_BYTES))
    for off in range(0,MAIN_BYTES,CHUNK):
        n=min(CHUNK,MAIN_BYTES-off);p=pkt(5,off,n,data[off:off+n]);send(p);send(p)
    send(pkt(6,MAIN_BYTES,0))
    assert a.dump_valid and a.dump==data and not a.errors
    a.feed(b"\x02\x01\x00")
    assert a.errors
    print("E06 USB host fragmented stream, duplicate chunks, CRC/digest and invalid input PASS")

def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--port", default="/dev/ttyACM0")
    ap.add_argument("--out", default="e06-run")
    ap.add_argument("--timeout", type=float, default=120)
    ap.add_argument("--self-test", action="store_true")
    ap.add_argument("--replay", type=Path, help="analyze a saved .wire.bin without opening USB or writing files")
    args=ap.parse_args()
    if args.self_test:
        self_test()
        return 0
    a=Analyzer()
    if args.replay is not None:
        try:
            with args.replay.open("rb") as rawfile:
                wire_bytes=0
                for data in iter(lambda: rawfile.read(65536), b""):
                    wire_bytes+=len(data)
                    a.feed(data)
        except OSError as exc:
            ap.error(str(exc))
        report=a.report()
        report.update(wire_bytes=wire_bytes, pending_bytes=len(a.pending))
        print(json.dumps(report,indent=2))
        return 0 if report["pass_all"] else 1
    paths=[Path(args.out+s) for s in (".wire.bin",".main.bin",".json")]
    if any(p.exists() for p in paths):
        ap.error("output exists; choose another --out prefix (previous capture preserved)")
    fd=None
    old=None
    wire_bytes=0
    cleanup_warnings=[]
    with paths[0].open("xb") as rawfile:
        try:
            fd=os.open(args.port,os.O_RDWR|os.O_NOCTTY|os.O_NONBLOCK)
            old=termios.tcgetattr(fd)
            tty.setraw(fd)
            termios.tcflush(fd,termios.TCIFLUSH)
            print("Ready. Power Main ON now; leave HMI running.",flush=True)
            start=time.monotonic();done_at=None
            while time.monotonic()-start<args.timeout:
                if a.dump_valid and done_at is None:
                    done_at=time.monotonic()
                if done_at is not None and time.monotonic()-done_at>=3:
                    break
                if select.select([fd],[],[],0.25)[0]:
                    try:
                        data=os.read(fd,65536)
                    except BlockingIOError:
                        continue
                    if not data:
                        a.errors.append("USB disconnected (EOF)")
                        break
                    rawfile.write(data)
                    wire_bytes+=len(data)
                    a.feed(data)
            if not a.dump_valid and not a.errors:
                a.errors.append("timeout before complete Main dump")
        except KeyboardInterrupt:
            a.errors.append("stopped by operator")
        except (OSError, termios.error) as exc:
            a.errors.append("USB I/O: "+str(exc))
        finally:
            if fd is not None:
                try:
                    if old is not None:
                        termios.tcsetattr(fd,termios.TCSANOW,old)
                except (OSError, termios.error) as exc:
                    cleanup_warnings.append("restore tty: "+str(exc))
                finally:
                    os.close(fd)
    if a.dump_valid:
        paths[1].write_bytes(a.dump)
    report=a.report()
    report.update(port=args.port, wire_bytes=wire_bytes, pending_bytes=len(a.pending),
                  cleanup_warnings=cleanup_warnings)
    paths[2].write_text(json.dumps(report,indent=2)+"\n")
    print(json.dumps(report,indent=2))
    return 0 if report["pass_all"] else 1

if __name__ == "__main__":
    raise SystemExit(main())
