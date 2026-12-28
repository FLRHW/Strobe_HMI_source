#!/usr/bin/env python3
"""Print linked symbol inventory and compiler per-function stack estimates (not peak stack)."""
import argparse
import os
from pathlib import Path
import subprocess

def main():
    ap=argparse.ArgumentParser(description=__doc__)
    ap.add_argument("build",type=Path)
    args=ap.parse_args()
    elf,=args.build.glob("*.elf")
    output=subprocess.check_output(["arm-none-eabi-nm","-S","--size-sort","--radix=d",str(elf)],text=True)
    symbols=[]
    for line in output.splitlines():
        fields=line.split(maxsplit=3)
        if len(fields)==4 and fields[1].isdigit():
            symbols.append((int(fields[1]),fields[2],fields[3]))
    lines=["### Linked symbol and stack inventory"]
    for title,kinds in (("Flash code / read-only symbols","tTrR"),("RAM data / BSS symbols","bBdD")):
        lines.extend(["",title,"","| Bytes | Symbol |","|---:|---|"])
        for size,kind,name in sorted((item for item in symbols if item[1] in kinds),reverse=True)[:12]:
            lines.append(f"| {size} | `{name}` |")
    frames=[]
    files=list(args.build.rglob("*.su"))
    if not files:raise SystemExit("No compiler stack-usage files found")
    for path in files:
        for line in path.read_text().splitlines():
            fields=line.rsplit("\t",2)
            if len(fields)==3 and fields[1].isdigit():
                frames.append((int(fields[1]),fields[2],fields[0].split("/")[-1]))
    if not frames:raise SystemExit("No stack-usage estimates parsed")
    lines.extend(["","Largest compiler-reported frames (includes unlinked functions; no call-chain total):","","| Bytes | Type | Function |","|---:|---|---|"])
    for size,kind,name in sorted(frames,reverse=True)[:20]:
        lines.append(f"| {size} | {kind} | `{name}` |")
    unknown=[(size,kind,name) for size,kind,name in frames if "dynamic" in kind and "bounded" not in kind]
    lines.extend(["",f"Stack records: {len(frames)}; unbounded dynamic records: {len(unknown)}.",
                  "Not a runtime high-water mark or a call/IRQ nesting bound; compiler and library frames, exception frames and interrupt preemption require separate analysis."])
    for size,kind,name in unknown:lines.append(f"- {name}: {size} B {kind}")
    summary="\n".join(lines)+"\n"
    print(summary)
    if os.environ.get("GITHUB_STEP_SUMMARY"):
        with open(os.environ["GITHUB_STEP_SUMMARY"],"a") as stream:stream.write(summary)
if __name__=="__main__":main()
