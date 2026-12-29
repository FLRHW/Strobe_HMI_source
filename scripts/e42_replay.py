#!/usr/bin/env python3
"""Offline approximate E41 ADC replay; never opens a port or controls hardware."""
import argparse
import json
from collections import defaultdict
from pathlib import Path
from statistics import median, mean

MASK = 0xffffffff

def voltage(raw, fit):
    if raw >= 4095 or not fit["valid"]:
        raise ValueError("invalid voltage sample")
    x = raw * 1000
    pts = fit["points"]
    if len(pts) < 2 or x > pts[-1][0]:
        raise ValueError("outside fitted voltage range")
    if x <= pts[0][0]:
        return 0.
    for (lo, a), (hi, b) in zip(pts, pts[1:]):
        if lo < x <= hi:
            return (a + (b-a)*(x-lo)/(hi-lo))/1000
    raise ValueError("malformed voltage fit")

def current(raw, fit):
    if raw >= 4095:
        raise ValueError("saturated current")
    x = max(0, raw*1000-fit["izero"])
    if fit["iref"]:
        span = fit["ihigh"]-fit["izero"]
        if span <= 0:
            raise ValueError("invalid current calibration")
        return x*fit["iref"]/span/1000
    return x*44/273/1000

def replay(report):
    final = report.get("final") or {}
    cal = final.get("calibration_record")
    if not cal or cal["mask"] != 7 or not 1 <= cal["cap"] <= 60000:
        return {"rows": [], "reason": "complete calibration unavailable"}
    baseline = (report.get("baseline") or {}).get("calibration_record")
    if baseline is not None and baseline != cal:
        return {"rows": [], "reason": "calibration changed during recording"}
    # Associated by peer, pulse ID, generation and individual edge capture ID.
    pairs = defaultdict(lambda: defaultdict(dict))
    messages = defaultdict(dict)
    rejected = defaultdict(int)
    for m in report.get("measurements", []):
        w = m["words"]
        if m["op"] in (25, 26) and w[4] == cal["generation"]:
            messages[w[2], w[3]][m["op"]] = w
    for c in report.get("capture_chunks", []):
        key = c["peer"], c["pulse_id"]
        pairs[key][bool(c["rising"])].setdefault(c["capture_id"], []).append(c)
    rows = []
    for key, edges in pairs.items():
        try:
            if len(edges) != 2 or any(len(x)!=1 for x in edges.values()):
                raise ValueError("missing or ambiguous edge capture")
            d, anchors = {}, {}
            for edge, groups in edges.items():
                chunks = next(iter(groups.values()))
                start = chunks[0]["anchor_scan"]
                anchors[edge] = start
                indices = set()
                for c in chunks:
                    if c["anchor_scan"]!=start or c["pre_scans"]!=32 or c["total_scans"]!=128:
                        raise ValueError("inconsistent capture metadata")
                    for i, row in enumerate(c["samples"], c["offset"]):
                        if i in indices or not 0<=i<128:
                            raise ValueError("duplicate or invalid capture index")
                        indices.add(i)
                        k = (start-32+i)&MASK
                        if k in d and d[k]!=row:
                            raise ValueError("overlapping samples disagree")
                        d[k]=row
                if len(indices)!=128:
                    raise ValueError("incomplete capture")
            rise, fall = anchors[True], anchors[False]
            width = (fall-rise)&MASK
            if not 4<=width<=256:
                raise ValueError("pulse interior not fully covered by edge captures")
            read = lambda k: d[(rise+k)&MASK]
            # Guarded start +1, falling boundary -2; 52 post-boundary scans.
            pre = voltage(read(-2)[0],cal["fits"]["bus"])
            end=width-2
            samples=[read(i) for i in range(1,end+52)]
            n=end-1
            if n<=0:
                raise ValueError("empty guarded pulse")
            tail = [current(v[1],cal["current"]) for v in samples[n:]]
            stop=next((i for i in range(2,50) if all(int(x*10+.5)<=5 for x in tail[i:i+3])),None)
            if stop is None:
                raise ValueError("current tail not confirmed")
            medians=[median(v[0] for v in samples[i-2:i+1]) for i in range(n+5,len(samples))
                     if all(v[0]<4095 for v in samples[i-2:i+1])]
            if not medians:
                raise ValueError("no valid BUS residual")
            post=voltage(min(medians),cal["fits"]["bus"])
            if post>pre:
                raise ValueError("BUS voltage rose")
            samples=samples[:n+stop]
            peak=max(current(v[1],cal["current"]) for v in samples)
            integral=sum((voltage(v[0],cal["fits"]["bus"])-voltage(v[2],cal["fits"]["col"]))*current(v[1],cal["current"]) for v in samples)*.002
            if integral<0:
                raise ValueError("negative integral")
            w25,w26=messages[key].get(25),messages[key].get(26)
            if not w25 or not w26 or w25[5]&7!=7 or not w25[5]&8 or not w26[5]&1:
                raise ValueError("matching valid firmware summary missing")
            cap=cal["cap"]*(pre*pre-post*post)/2000
            row=dict(peer=key[0],pulse_id=key[1],width_us=width*2,tail_us=(stop-2)*2,
                     pre_v=pre,post_v=post,peak_a=peak,cap_mj=cap,lamp_mj=integral,
                     fw_pre_v=w25[6]/10,fw_post_v=w25[7]/10,fw_peak_a=w25[8]/10,
                     fw_cap_mj=w25[9],fw_lamp_mj=w26[6])
            rows.append(row)
        except (KeyError, ValueError, TypeError) as exc:
            rejected[str(exc) if not isinstance(exc,KeyError) else "missing sample window"]+=1
    stats={}
    for x in ("pre_v","post_v","peak_a","cap_mj","lamp_mj"):
        if rows:
            errors=[r[x]-r["fw_"+x] for r in rows]
            stats[x]={"mean_replay":mean(r[x] for r in rows),"mean_fw":mean(r["fw_"+x] for r in rows),
                      "mean_signed_difference":mean(errors),"max_abs_difference":max(map(abs,errors))}
    return dict(method="floating-point approximate E41; full short-pulse sample window only; diagnostic, not calibration",
                nominal_current=not bool(cal["current"]["iref"]),rows=rows,stats=stats,rejected=dict(rejected))

if __name__=="__main__":
    ap=argparse.ArgumentParser(description=__doc__)
    ap.add_argument("report",type=Path)
    args=ap.parse_args()
    print(json.dumps(replay(json.loads(args.report.read_text())),indent=2))
