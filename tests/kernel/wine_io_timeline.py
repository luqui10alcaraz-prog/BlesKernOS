"""Best-effort JSONL startup resource snapshots; diagnostic, not a benchmark."""
import json
import time

class StartupIOTimeline:
    def __init__(self, path, capture, start, interval=15.0, clock=time.monotonic):
        self.path = path
        self.capture = capture
        self.start = start
        self.interval = interval
        self.clock = clock
        self.next_sample = start

    def sample(self, stage, *, force=False):
        now = self.clock()
        if not force and now < self.next_sample:
            return
        self.next_sample = now + self.interval
        row = {"stage": stage, "host_seconds_since_launch": round(now-self.start, 3)}
        try:
            row["resources"] = self.capture()
        except Exception as exc:
            row["capture_error"] = type(exc).__name__
        try:
            with self.path.open("a", encoding="utf-8") as output:
                output.write(json.dumps(row)+"\n")
        except OSError:
            # Never replace the original workload failure with diagnostic I/O.
            return
