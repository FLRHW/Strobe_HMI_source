"""Host proof of fresh reset, actual transport decoding, negative cases."""
from pathlib import Path
import sys, struct, copy
sys.path.insert(0,str(Path(__file__).resolve().parents[1]/"scripts"))
from e24_overnight import BenchMonitor, watchdog_transition_verified, WATCHDOG
from e18_capture import MAIN, USB, MAGIC
m=BenchMonitor()
def pkt(boot,op,peer,ident,words,seq=1,uptime=100):
    m.frame(0x34,seq,uptime,boot,struct.pack("<16I",MAGIC,op,peer,ident,*words))
pkt(MAIN,41,8,0x00400010,list(range(12)))
assert m.main_uart["cause"]==16 and m.main_uart["first_cause"]==64 and m.main_uart["arm_blockers"]==11
pkt(USB,42,8,0x020116,list(range(12)))
pkt(USB,43,8,0x020116,list(range(12)))
assert m.hmi_detail["ore"]==2 and m.hmi_detail["blocker"]==10
assert m.hmi_overview["encoder_fresh"]==5 and m.hmi_overview["invalid_bi"]==1
nv=dict(cap=5,mask=7,generation=2,slots=3)
limits=dict(energy_mj=0,power_dw=0,col_dv=0,blank_us=100,policy=3,slots=4,storage=1)
before=dict(status=dict(peer=7,uptime=10000),nv=nv,limits=limits,hmi_detail=dict(uptime=100000),bench=dict(serial=1))
after=dict(status=dict(peer=8,uptime=1000,state=1,pin_low=1,fault=0,pulses=0,rises=0,falls=0),
    diag=dict(reset=0x20,version=0x020011),diag_peer=8,diag_uptime=900,
    limits=dict(limits,peer=8),nv=dict(nv,peer=8),hmi_detail=dict(peer=8,uptime=102000,version=0x020116),
    main_reboot=dict(previous_uptime=10100,uptime=20),bench=dict(serial=2,op=WATCHDOG,result=0,active=0))
assert watchdog_transition_verified(before,after)
for group,key,value in [("status","pulses",1),("status","rises",1),("status","falls",1),("status","pin_low",0),
    ("status","fault",7),("diag","reset",0x14),("limits","peer",7),("nv","generation",3),
    ("hmi_detail","uptime",5),("bench","result",1),("bench","serial",1)]:
    bad=copy.deepcopy(after);bad[group][key]=value
    assert not watchdog_transition_verified(before,bad),(group,key)
for key in ("main_reboot","diag_peer","diag_uptime","bench","nv"):
    bad=copy.deepcopy(after);del bad[key];assert not watchdog_transition_verified(before,bad)
print("E37 detailed diagnostic decoding, fresh watchdog transition and rejection tests PASS")

# E38 keeps strict matching, not simply accepting any diagnostic-capable pair.
new=copy.deepcopy(after)
new["diag"]["version"]=0x020012
new["hmi_detail"]["version"]=0x020117
assert watchdog_transition_verified(before,new,0x020012,0x020117)
assert not watchdog_transition_verified(before,new)
assert not watchdog_transition_verified(before,after,0x020012,0x020117)
print("E38 exact watchdog pairing PASS")

new["diag"].update(version=0x020013,contract=0x3901,caps=255)
new["hmi_detail"]["version"]=0x020118
assert watchdog_transition_verified(before,new,0x020013,0x020118)
new["diag"]["contract"]=0
assert not watchdog_transition_verified(before,new,0x020013,0x020118)
print("E39 watchdog contract PASS")
