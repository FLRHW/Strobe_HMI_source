#!/usr/bin/env python3
"""Host-only integration gate; optional --main verifies an actual local peer checkout."""
import argparse
import hashlib
import os
from pathlib import Path
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]
FIX = ROOT / "tests/peer_main"
BLOBS = {
    "strobe_request.h": "e62e213b3e7c38323b8b0e2c86dff13ec61dcf0c",
    "strobe_energy.h": "0956b009b05c90b5a851e4a6083fbf441a866b70",
    "strobe_wire.h": "ec9f8e6e09822db8bf38ccfa4ef6d2dbcbfe982e",
}

def blob(data):
    return hashlib.sha1(b"blob " + str(len(data)).encode() + b"\0" + data).hexdigest()

def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--main", type=Path, help="actual main repository checkout (must match frozen candidate headers)")
    ap.add_argument("--scenario", choices=["transactions","recovery","sessions","provenance","wrap"])
    args = ap.parse_args()
    local = ROOT / "Core/Inc"
    peer = args.main.resolve() / "Core/Inc" if args.main else FIX
    for name, sha in BLOBS.items():
        source = local / name if name == "strobe_wire.h" else FIX / name
        if blob(source.read_bytes()) != sha:
            raise SystemExit(f"{source}: differs from pinned protocol candidate; review and repin deliberately")
        if args.main and (peer/name).read_bytes() != source.read_bytes():
            raise SystemExit(f"{peer/name}: does not match pinned peer snapshot")
    with tempfile.TemporaryDirectory(prefix="strobe-link-") as out:
        exe = Path(out) / "test-link"
        subprocess.run([os.environ.get("CC","gcc"), "-Og","-g","-std=c11","-Wall","-Wextra",
                        "-Werror","-pedantic","-fsanitize=address,undefined","-fno-omit-frame-pointer",
                        "-fno-pie","-no-pie","-I",str(peer),"-I",str(local),
                        str(ROOT/"tests/test_link_integration.c"),"-o",str(exe)],check=True)
        subprocess.run([str(exe)]+([args.scenario] if args.scenario else []),check=True)

if __name__ == "__main__":
    main()
