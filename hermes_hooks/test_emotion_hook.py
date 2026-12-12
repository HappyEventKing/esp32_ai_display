#!/usr/bin/env python3
"""Small standard-library regression test for the hook event mapping."""

import json
import subprocess
import sys
import unittest
from pathlib import Path


SCRIPT = Path(__file__).with_name("esp32_emotion_hook.py")


class MappingTest(unittest.TestCase):
    def run_event(self, event: str) -> list[tuple[str, str]]:
        proc = subprocess.run(
            [sys.executable, str(SCRIPT), "--dry-run"],
            input=json.dumps({"hook_event_name": event}) + "\n",
            capture_output=True,
            check=True,
            text=True,
        )
        return [
            (json.loads(line)["topic"].rsplit("/", 1)[-1], json.loads(line)["payload"])
            for line in proc.stdout.splitlines()
        ]

    def test_primary_events(self) -> None:
        self.assertEqual(self.run_event("pre_llm_call"), [("state", "thinking")])
        self.assertEqual(
            self.run_event("on_tool_start"),
            [("intensity", "55"), ("expression", "curiosity")],
        )
        self.assertEqual(
            self.run_event("post_llm_call"),
            [("intensity", "35"), ("expression", "joy")],
        )
        self.assertEqual(self.run_event("on_session_end"), [("state", "auto")])

    def test_unwired_events_do_nothing(self) -> None:
        self.assertEqual(self.run_event("on_stream_delta"), [])
        self.assertEqual(self.run_event("unknown_event"), [])

    def test_bad_input_does_not_fail_hook(self) -> None:
        proc = subprocess.run(
            [sys.executable, str(SCRIPT), "--dry-run"],
            input="not-json\n",
            capture_output=True,
            text=True,
        )
        self.assertEqual(proc.returncode, 0)
        self.assertEqual(proc.stdout, "")


if __name__ == "__main__":
    unittest.main()
