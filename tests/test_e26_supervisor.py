import sys
import tempfile
from pathlib import Path
sys.path.insert(0, str(Path(__file__).resolve().parents[1]/"scripts"))
from e26_overnight import supervise, classify, durable_json, read_report, run_process

events=[]
def persist(results):
    events.append(("save", [(r["profile"], r["result"], [a.get("result") for a in r["attempts"]]) for r in results]))
def reset(p,i):
    events.append(("reset",p,i))
    return {"ok":p!=4}
def attempt(p,i,fresh):
    events.append(("attempt",p,i,fresh))
    return {"result":"FAIL" if p==2 or (p==1 and i==1) else "PASS"}
r=supervise([1,2,3,4,5],2,attempt,reset,persist)
# stage 3 passes after stage 2 exhausts all retries; stage 4 needs initial
# reset only if preceding stage failed, so test reset failure separately.
assert [s["result"] for s in r[:3]]==["RECOVERED","FAIL","PASS"]
assert len(r[1]["attempts"])==3
assert ("attempt",3,1,True) in events
idx=events.index(("reset",1,2))
assert any(e[0]=="save" and e[1][0][2]==["FAIL",None] for e in events[:idx])
r=supervise([4,5],2,attempt,reset,persist)
assert r[0]["result"]=="FAIL" and all(a["result"]=="RESET_FAILED" for a in r[0]["attempts"])
assert not any(e[:2]==("attempt",4) for e in events[events.index(("reset",4,1)):])
assert r[1]["result"]=="PASS"
assert classify({"timeout":False,"code":0},{"result":"PASS"})
assert not classify({"timeout":True,"code":0},{"result":"PASS"})
assert not classify({"timeout":False,"code":0},None)
with tempfile.TemporaryDirectory() as d:
    p=Path(d)/"summary.json"
    durable_json(p,{"state":"FAIL"});assert read_report(p)=={"state":"FAIL"}
    result=run_process([sys.executable,"-c","print('diagnostic')"],Path(d)/"worker.log",5)
    assert result=={"code":0,"timeout":False}
    result=run_process([sys.executable,"-c","import time;time.sleep(20)"],Path(d)/"timeout.log",.1,.2)
    assert result["timeout"]
print("E26 supervisor offline retry, persistent failure, reset failure, report and timeout PASS")
