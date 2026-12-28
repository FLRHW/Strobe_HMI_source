import json
import sys
import tempfile
import threading
from pathlib import Path
sys.path.insert(0, str(Path(__file__).resolve().parents[1]/"scripts"))
from e28_report import ReportWriter, atomic_json

with tempfile.TemporaryDirectory() as d:
    p=Path(d)/"report.json"
    blocked,release=threading.Event(),threading.Event()
    def slow(path, report):
        blocked.set()
        assert release.wait(5)
        atomic_json(path,report)
    w=ReportWriter(p, slow)
    w.submit({"sample":0})
    assert blocked.wait(2)
    # Writer deliberately stalls while producer keeps submitting; latest only.
    for i in range(1,101):
        report={"sample":i,"payload":[i]}
        w.submit(report)
        report["payload"][0]=-1
    assert w.metrics()["coalesced"]>=99
    release.set()
    w.finish({"sample":101,"payload":[101]})
    assert json.loads(p.read_text())=={"sample":101,"payload":[101]}
    def broken(path, report):
        raise OSError("simulated full disk")
    bad=ReportWriter(p,broken)
    bad.submit({"sample":102})
    bad.thread.join(2)
    try:bad.check()
    except OSError:pass
    else:raise AssertionError("disk error not surfaced")
    assert json.loads(p.read_text())["sample"]==101
print("E28 report writer blocked disk, coalescing, final flush, and error PASS")
