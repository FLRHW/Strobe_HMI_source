"""Replay the recorded startup race and prove readiness needs new samples."""
from pathlib import Path
import sys
sys.path.insert(0,str(Path(__file__).resolve().parents[1]/"scripts"))
from e24_overnight import StartReadiness, start_retryable, BenchMonitor, START

m=BenchMonitor()
m.status=dict(peer=7,state=1,pin_low=1,fault=0,pulses=0,rises=0,falls=0,
              configured=1,pending=0,result=0,op=1)
m.limits=dict(peer=7,storage=1,energy_mj=0,power_dw=0,trip=0)
m.usb=dict(connected=1,paused=0)
m.usb_flow=dict(peer=7,version=0x02010c,blockers=0)
m.at={16:100.0,37:100.0,40:100.0}
gate=StartReadiness(7,True,100.)
assert not gate.observe(m,100.05) # same stale clear report that fooled E28
m.at[16]=100.2
m.status["op"]=38 # actual E25_SYNC ACK arrives, old flow still cached
assert not gate.observe(m,100.2)
m.at.update({16:100.5,40:100.5})
m.usb_flow["blockers"]=512
assert not gate.observe(m,100.5)
m.at.update({16:101.,40:101.})
m.usb_flow["blockers"]=0
assert not gate.observe(m,101.)
assert not gate.observe(m,101.1) # cannot count the same packet twice
m.at.update({16:101.5,37:101.5,40:101.5})
assert gate.observe(m,101.5)
# Explicit denied START only; never retry ambiguous reply or active/armed session.
ack=dict(op=START,result=1,denied=512,active=0,arm_stage=0)
assert start_retryable(ack)
for key,value in (("op",5),("result",0),("denied",513),("active",1),("arm_stage",1)):
    assert not start_retryable(dict(ack,**{key:value}))
# A new gate never counts a cached previous clean packet.
gate=StartReadiness(7,False,101.5)
assert not gate.observe(m,101.5)
m.at.update({16:102.,40:102.})
assert not gate.observe(m,102.)
m.at.update({16:102.5,40:102.5})
assert gate.observe(m,102.5)
m.status["peer"]=8
try:gate.observe(m,102.6)
except ValueError:pass
else:raise AssertionError("session change not rejected")
print("E28 startup race, sync ACK, distinct reports and explicit NACK retry PASS")
