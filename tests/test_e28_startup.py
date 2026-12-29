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
gate=StartReadiness(7,True,100.,0x02010c)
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
gate=StartReadiness(7,False,101.5,0x02010c)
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


# Use the actual release's version rather than maintaining another allowlist.
# Replay E40 readiness for both watchdog and profile start.
import re
header=(Path(__file__).resolve().parents[1]/"Core/Inc/hmi_diag_data.h").read_text()
major,minor,patch=[int(re.search(r"#define HMI_FW_"+k+r" (\d+)u",header)[1]) for k in ("MAJOR","MINOR","PATCH")]
version=(major<<16)|(minor<<8)|patch
for require_sync in (False,True):
    m.status.update(peer=7,op=38)
    m.usb_flow.update(version=version,peer=7,blockers=0)
    m.at.update({16:200.,37:200.,40:200.})
    gate=StartReadiness(7,require_sync,200.,version)
    assert not gate.observe(m,200.)
    m.at.update({16:200.5,37:200.5,40:200.5})
    assert not gate.observe(m,200.5)
    m.at.update({16:201.,37:201.,40:201.})
    assert gate.observe(m,201.)
    m.usb_flow["version"]=version-1
    try:gate.observe(m,201.1)
    except ValueError as exc:assert "HMI flow version mismatch" in str(exc)
    else:raise AssertionError("mismatched version accepted")
print("Current release readiness and mismatched flow version rejection PASS")
