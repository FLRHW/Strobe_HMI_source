"""Bounded asynchronous checkpoint writer. Never wait for disk while armed."""
import copy
import json
import os
import threading
import time

def atomic_json(path, report):
    tmp = path.with_suffix(path.suffix + ".tmp")
    with tmp.open("w") as f:
        json.dump(report, f, indent=2)
        f.flush()
        os.fsync(f.fileno())
    os.replace(tmp, path)
    fd = os.open(path.parent, os.O_RDONLY)
    try:
        os.fsync(fd)
    finally:
        os.close(fd)

class ReportWriter:
    def __init__(self, path, write=atomic_json):
        self.path, self.write = path, write
        self.cv = threading.Condition()
        self.pending = None
        self.closing = False
        self.error = None
        self.written = self.coalesced = 0
        self.max_write_ms = self.max_submit_ms = 0.
        self.thread = threading.Thread(target=self._worker, daemon=True)
        self.thread.start()

    def metrics(self):
        with self.cv:
            return dict(written=self.written, coalesced=self.coalesced,
                        max_write_ms=round(self.max_write_ms, 3),
                        max_submit_ms=round(self.max_submit_ms, 3),
                        error=self.error)

    def check(self):
        with self.cv:
            if self.error:
                raise OSError("Report writer failed: " + self.error)

    def submit(self, report):
        start = time.monotonic()
        # Snapshot before publishing: the producer mutates the live report.
        snapshot = copy.deepcopy(report)
        with self.cv:
            if self.error:
                raise OSError("Report writer failed: " + self.error)
            if self.closing:
                raise RuntimeError("Report writer closed")
            if self.pending is not None:
                self.coalesced += 1
            self.pending = snapshot
            self.max_submit_ms = max(self.max_submit_ms, (time.monotonic()-start)*1000)
            self.cv.notify()

    def _worker(self):
        while True:
            with self.cv:
                self.cv.wait_for(lambda: self.pending is not None or self.closing)
                if self.pending is None:
                    return
                snapshot, self.pending = self.pending, None
            start = time.monotonic()
            try:
                self.write(self.path, snapshot)
            except Exception as exc:
                with self.cv:
                    self.error = str(exc) or type(exc).__name__
                    self.pending = None
                return
            with self.cv:
                self.written += 1
                self.max_write_ms = max(self.max_write_ms, (time.monotonic()-start)*1000)

    def finish(self, report, timeout=15):
        # Only call after the output has been inhibited or the lease dropped.
        self.submit(report)
        with self.cv:
            self.closing = True
            self.cv.notify()
        self.thread.join(timeout)
        if self.thread.is_alive():
            raise TimeoutError("Report writer did not flush; last checkpoint preserved")
        self.check()
