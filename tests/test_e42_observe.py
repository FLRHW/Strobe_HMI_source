from pathlib import Path
from types import SimpleNamespace
import sys
import time
sys.path.insert(0,str(Path(__file__).resolve().parents[1]/"scripts"))
from e42_observe import matches, nonincrease, Recorder, reduction_timeout
from e42_replay import replay

assert nonincrease((100,20),(50,10))
for target in ((101,10),(50,21),(100,20),(0,10),(50,9)):
    assert not nonincrease((100,20),target)
# 0.05 Hz has a 20-second old period: do not time out before its boundary.
assert reduction_timeout((5,100))==24.0
assert reduction_timeout((25,100))==8.0
assert reduction_timeout((100,100))==8.0
# Simulate a confirmation arriving at 19 s, beyond the old 8 s deadline.
from unittest.mock import patch
clock=[0.0]
r=Recorder(SimpleNamespace(note="test",expect=(5,100),cap_uf=400))
r.healthy=lambda:None
r.monitor.status={"state":3}
r.monitor.tele={"freq":5,"width":100}
def pump():
    clock[0]+=1
    if clock[0]>=19:r.monitor.tele["width"]=20
r.pump=pump
with patch("e42_observe.time.monotonic",side_effect=lambda:clock[0]):
    r.wait(lambda:r.monitor.tele["width"]==20,reduction_timeout((5,100)),
           "timeout",lambda:r.reduction_guard((5,100),(5,20)))
assert clock[0]==19
for state,width in ((1,20),(3,99)):
    r.monitor.status["state"]=state
    r.monitor.tele["width"]=width
    try:r.reduction_guard((5,100),(5,20))
    except RuntimeError:pass
    else:raise AssertionError("unexpected reduction state accepted")
now=time.monotonic()
m=SimpleNamespace(at={i:now for i in (16,36,29,39)},status={"configured":3,"pending":0,"peer":8},
    tele={"freq":100,"width":20,"accepted":True},nv={"cap":2,"peer":8},
    diag_peer=8,diag={"version":0x020015,"caps":255},hmi_dma={"version":0x02011b,"peer":8})
assert matches(m,(100,20),2,now)
assert not matches(m,(200,20),2,now)
assert not matches(m,(100,20),3,now)
assert not matches(m,(100,20),2,now+3)
m.status["pending"]=4
assert not matches(m,(100,20),2,now)
m.status["pending"]=0
m.hmi_dma["version"]=0x02011a
assert not matches(m,(100,20),2,now)
# Synthetic full short pulse, linear voltage scale and nominal current.
cal={"mask":7,"cap":2,"generation":2,"fits":{k:{"valid":True,"points":[[0,0],[4000000,400000]]} for k in ("bus","col")},
     "current":{"izero":0,"ihigh":0,"iref":0}}
r={"final":{"calibration_record":cal},"measurements":[],"capture_chunks":[]}
rise,fall=1000,1010
def row(k):
    return [1000 if k<rise else 900,100 if rise<k<fall+5 else 0,0]
for edge,anchor in ((True,rise),(False,fall)):
    for off in range(0,128,15):
        r["capture_chunks"].append(dict(peer=8,pulse_id=7,capture_id=1+int(edge),rising=edge,anchor_scan=anchor,
          pre_scans=32,total_scans=128,offset=off,samples=[row(anchor-32+i) for i in range(off,min(off+15,128))]))
for op in (25,26):
    w=[0,op,8,7,2,15]+[0]*10
    r["measurements"].append({"op":op,"words":w})
out=replay(r)
assert len(out["rows"])==1 and not out["rejected"],out
assert abs(out["rows"][0]["cap_mj"]-1.9)<1e-9
assert out["rows"][0]["tail_us"]==10
r["capture_chunks"].pop()
assert not replay(r)["rows"]
# No fake comparison using a different calibration generation.
r["baseline"]={"calibration_record":dict(cal,generation=3)}
assert not replay(r)["rows"]
print("E42 profile checks and offline raw replay PASS")
