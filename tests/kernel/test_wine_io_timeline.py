#!/usr/bin/env python3
import json
import tempfile
import unittest
from pathlib import Path
from wine_io_timeline import StartupIOTimeline

class TimelineTests(unittest.TestCase):
    def test_spacing_and_forced_terminal_sample(self):
        with tempfile.TemporaryDirectory() as tmp:
            path=Path(tmp)/"io.jsonl"
            now=[100.]
            calls=[]
            def capture():
                calls.append(now[0])
                return {"counter": len(calls)}
            t=StartupIOTimeline(path,capture,100.,clock=lambda:now[0])
            t.sample("launch",force=True)
            now[0]=114.
            t.sample("waiting")
            now[0]=115.
            t.sample("waiting")
            now[0]=116.
            t.sample("failure",force=True)
            rows=[json.loads(s) for s in path.read_text().splitlines()]
            self.assertEqual(calls,[100.,115.,116.])
            self.assertEqual([r["stage"] for r in rows],["launch","waiting","failure"])
            self.assertEqual(rows[-1]["host_seconds_since_launch"],16.)

    def test_capture_failure_is_nonfatal(self):
        with tempfile.TemporaryDirectory() as tmp:
            path=Path(tmp)/"io.jsonl"
            def capture(): raise RuntimeError("diagnostic failure")
            StartupIOTimeline(path,capture,0.,clock=lambda:1.).sample("failure",force=True)
            self.assertEqual(json.loads(path.read_text())["capture_error"],"RuntimeError")

    def test_output_failure_is_nonfatal(self):
        with tempfile.TemporaryDirectory() as tmp:
            StartupIOTimeline(Path(tmp)/"missing"/"io",lambda:{},0.,
                              clock=lambda:1.).sample("launch",force=True)

if __name__=="__main__":
    unittest.main()
