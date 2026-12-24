from __future__ import annotations

import sys
import threading
import time
import unittest
from unittest import mock

from acorn_installer import job
from acorn_installer.job import Event, Job, parse_line


def python(code: str) -> list[str]:
    return [sys.executable, "-c", code]


def run(code: str):
    events: list[Event] = []
    result = Job(python(code)).run(events.append)
    return result, events


class Parse(unittest.TestCase):
    def test_events_and_log(self) -> None:
        self.assertEqual(parse_line('{"type": "step", "value": "image"}'),
                         Event("step", "image"))
        self.assertEqual(parse_line('{"type": "fraction", "value": 0.5}'),
                         Event("fraction", 0.5))
        self.assertEqual(parse_line('{"type": "fraction", "value": 7}'),
                         Event("fraction", 1.0))
        self.assertEqual(parse_line("running tools/x.sh"),
                         Event("log", "running tools/x.sh"))
        self.assertEqual(parse_line('{"type": "other"}'),
                         Event("log", '{"type": "other"}'))
        self.assertEqual(parse_line("{broken"), Event("log", "{broken"))
        self.assertIsNone(parse_line("  "))


class Running(unittest.TestCase):
    def test_carriage_returns_split_lines_in_order(self) -> None:
        result, events = run(
            "import sys\n"
            "sys.stdout.write('target: x\\n\\rwriting 10%')\n"
            "sys.stdout.write('\\r{\"type\": \"fraction\", \"value\": 0.1}\\n')\n"
            "sys.stdout.write('\\rwriting 100%\\r"
            "{\"type\": \"step\", \"value\": \"verify\"}\\nverifying\\n')\n"
            "sys.stdout.write('written and verified: /dev/x\\n')\n")
        self.assertTrue(result.ok)
        self.assertTrue(result.verified)
        self.assertEqual(
            [e for e in events if e.kind != "log"],
            [Event("fraction", 0.1), Event("step", "verify")])
        self.assertEqual(events[0], Event("log", "target: x"))
        self.assertIn(Event("log", "writing 100%"), events)

    def test_failure_reports_the_error_line(self) -> None:
        result, events = run(
            "import sys\nprint('running a')\n"
            "print('error: kernel build failed', file=sys.stderr)\n"
            "print('trailing text')\nsys.exit(2)\n")
        self.assertFalse(result.ok)
        self.assertEqual(result.code, 2)
        self.assertEqual(result.last_error, "error: kernel build failed")
        self.assertFalse(result.verified)

    def test_failure_without_an_error_line_gives_the_last_line(self) -> None:
        result, _ = run("print('one')\nprint('two')\nraise SystemExit(1)")
        self.assertEqual(result.last_error, "two")

    def test_missing_program(self) -> None:
        result = Job(["/nonexistent/program"]).run(lambda e: None)
        self.assertEqual(result.code, 127)
        self.assertIn("error:", result.last_error)

    def test_cancel_terminates_the_process(self) -> None:
        started = threading.Event()
        runner = Job(python(
            "import time\nprint('started', flush=True)\ntime.sleep(60)"))
        out = []

        def worker() -> None:
            out.append(runner.run(lambda e: started.set()))

        thread = threading.Thread(target=worker)
        thread.start()
        self.assertTrue(started.wait(10))
        began = time.monotonic()
        runner.cancel()
        thread.join(10)
        self.assertFalse(thread.is_alive())
        self.assertLess(time.monotonic() - began, 5)
        self.assertTrue(out[0].cancelled)
        self.assertFalse(out[0].ok)

    def test_cancel_before_start_runs_nothing(self) -> None:
        runner = Job(python("print('no')"))
        runner.cancel()
        events: list[Event] = []
        result = runner.run(events.append)
        self.assertTrue(result.cancelled)
        self.assertEqual(events, [])

    def test_cancel_kills_a_process_that_ignores_sigterm(self) -> None:
        started = threading.Event()
        runner = Job(python(
            "import signal, time\nsignal.signal(signal.SIGTERM, signal.SIG_IGN)\n"
            "print('up', flush=True)\ntime.sleep(60)"))
        out = []
        thread = threading.Thread(
            target=lambda: out.append(runner.run(lambda e: started.set())))
        with mock.patch.object(job, "KILL_AFTER", 0.3):
            thread.start()
            self.assertTrue(started.wait(10))
            runner.cancel()
            thread.join(10)
        self.assertFalse(thread.is_alive())
        self.assertTrue(out[0].cancelled)


class Command(unittest.TestCase):
    def test_build_command_asks_for_events(self) -> None:
        command = job.build_command(["--no-prompt"])
        self.assertEqual(command[1], "-B")
        self.assertTrue(command[2].endswith("tools/make_card.py"))
        self.assertEqual(command[-1], "--progress-json")


if __name__ == "__main__":
    unittest.main()
