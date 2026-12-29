"""Verify complete saved fit assembly and retention, including stale peer rejection."""
import sys
from pathlib import Path
sys.path.insert(0,str(Path(__file__).resolve().parents[1]/"scripts"))
from e24_overnight import CalibrationRecord,nv_matches,e40_reason, BenchMonitor
from e18_capture import MAGIC,MAIN
import struct

r=CalibrationRecord()
nv=dict(peer=7,generation=2,cap=5,mask=7)
def fit(bit,chunk,points,peer=7,generation=2):
    payload=[MAGIC,22,peer,generation,bit|16|(chunk<<5),5,100,1]
    payload += [v for point in points for v in point]
    return payload+[0]*(16-len(payload))
points=[[i*1000,i*250] for i in range(5)]
r.feed(fit(1,1,points[4:]))
assert r.record(nv) is None
for bit in (1,4):
    r.feed(fit(bit,0,points[:4]))
    r.feed(fit(bit,1,points[4:]))
current=[MAGIC,23,7,0,2]+[0]*8+[12,34,56]
r.feed(current)
a=r.record(nv)
assert a["fits"]["bus"]["points"]==points
assert a["current"]==dict(izero=12,ihigh=34,iref=56)
assert r.record(dict(nv,peer=8)) is None
assert r.record(dict(nv,generation=3)) is None
assert nv_matches({"nv":nv},{"nv":dict(nv,peer=8)})
assert not nv_matches({"nv":nv},{"nv":dict(nv,cap=6)})
assert not nv_matches({"nv":nv},{"nv":dict(nv,mask=3)})
assert not nv_matches({"nv":nv},{"nv":dict(nv,generation=3)})
assert not nv_matches({},{"nv":nv})
assert e40_reason(7)=="negative"
m=BenchMonitor()
def frame(op,id,words,seq):
    m.frame(0x34,seq,100+seq,MAIN,struct.pack("<16I",MAGIC,op,7,id,*words))
frame(29,0,[0]*8+[0xff020014,0x39010014,0,0],1)
# Lamp negative, CAP power warming, lamp power bad sample.
frame(26,1,[2,(7<<16)|(2<<20)|(3<<24)]+[0]*10,2)
assert m.invalid_reasons=={"lamp_energy:negative":1,"cap_power:warmup":1,"lamp_power:bad_sample":1}
assert m.measurements[26]["cap_power_reason"]=="warmup"
print("E40 complete stored fit/current assembly, peer/generation validation, retention and reason decoding PASS")
