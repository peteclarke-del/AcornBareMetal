#!/usr/bin/env python3
"""Measure what a screen view costs the machine.

Compares the field rate and the `health` lateness (`late_ms`, `busiest_ms`)
of a running machine with no client against the same with a client taking
`screen shot frame png` at a given rate, as the VS Code screen panel does.

Usage:
  tools/qa/screen_load.py                       # starts build/ctl-host-server
  tools/qa/screen_load.py --connect HOST:PORT --password PW [--fps 4]
"""

from __future__ import annotations

import argparse
import pathlib
import statistics
import subprocess
import sys
import tempfile
import threading
import time

ROOT = pathlib.Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools"))

import acorn_ctl  # noqa: E402

SERVER = ROOT / "build" / "ctl-host-server"


def windows(client: acorn_ctl.Client, seconds: float,
            step: float = 5.0) -> list[dict[str, float]]:
    """Fields per second over each `step`, with the window's lateness.

    The rate comes from the field counter in `status`, which every target
    has; `late_ms` and `busiest_ms` are from `health` and read 0 on the host
    server."""
    rows = []
    end = time.monotonic() + seconds
    while time.monotonic() < end:
        before = int(acorn_ctl.fields(client.command("status"))["fields"])
        started = time.monotonic()
        time.sleep(step)
        after = int(acorn_ctl.fields(client.command("status"))["fields"])
        health = client.health()
        rows.append({
            "rate": (after - before) / (time.monotonic() - started),
            "late_ms": float(health["late_ms"]),
            "busiest_ms": float(health["busiest_ms"]),
        })
    return rows


def summary(label: str, rows: list[dict[str, float]]) -> dict[str, float]:
    out = {
        "windows": len(rows),
        "rate": statistics.mean(r["rate"] for r in rows) if rows else 0.0,
        "late_ms": max((r["late_ms"] for r in rows), default=0.0),
        "busiest_ms": max((r["busiest_ms"] for r in rows), default=0.0),
    }
    print(f"{label:>8}: {out['windows']:.0f} intervals, "
          f"fields/s {out['rate']:.2f}, "
          f"late_ms max {out['late_ms']:.2f}, "
          f"busiest_ms max {out['busiest_ms']:.2f}")
    return out


def looper(host: str, port: int, password: str | None, fps: float,
           stop: threading.Event, taken: list[float]) -> None:
    with acorn_ctl.Client(host, port) as c:
        if password:
            c.login(password)
        while not stop.is_set():
            started = time.monotonic()
            c.screen_shot("frame", "png")
            taken.append(time.monotonic() - started)
            time.sleep(max(0.0, 1.0 / fps - (time.monotonic() - started)))


def measure(host: str, port: int, password: str | None, fps: float,
            seconds: float) -> dict[str, dict[str, float]]:
    with acorn_ctl.Client(host, port) as c:
        if password:
            c.login(password)
        idle = summary("idle", windows(c, seconds))
        stop = threading.Event()
        taken: list[float] = []
        thread = threading.Thread(
            target=looper, args=(host, port, password, fps, stop, taken))
        thread.start()
        try:
            loaded = summary(f"{fps:g} fps", windows(c, seconds))
        finally:
            stop.set()
            thread.join()
    if taken:
        print(f"capture time: median {statistics.median(taken) * 1000:.0f} ms, "
              f"max {max(taken) * 1000:.0f} ms over {len(taken)} shots")
    return {"idle": idle, "loaded": loaded}


def main(argv: list[str] | None = None) -> int:
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--connect", help="HOST:PORT of a running target")
    ap.add_argument("--password")
    ap.add_argument("--fps", type=float, default=4.0)
    ap.add_argument("--seconds", type=float, default=30.0,
                    help="measuring time for each of the two runs")
    args = ap.parse_args(argv)
    proc = None
    if args.connect:
        host, _, port = args.connect.rpartition(":")
        result = measure(host or "127.0.0.1", int(port), args.password,
                         args.fps, args.seconds)
    else:
        root = tempfile.mkdtemp()
        port = 6531
        proc = subprocess.Popen([str(SERVER), str(port), root],
                                stdout=subprocess.DEVNULL)
        time.sleep(0.5)
        try:
            with acorn_ctl.Client("127.0.0.1", port) as c:
                c.pause_now()
                for reg, val in enumerate((127, 80, 98, 0x28, 38, 0, 32, 34, 1, 7)):
                    c.poke("FE00", bytes([reg]))
                    c.poke("FE01", bytes([val]))
                c.poke("FE20", bytes([0x9C]))
                c.resume_quiet()
            result = measure("127.0.0.1", port, None, args.fps, args.seconds)
        finally:
            proc.kill()
            proc.wait(timeout=5)
    drop = 100.0 * (1.0 - result["loaded"]["rate"] / max(result["idle"]["rate"], 1e-9))
    print(f"fields lost to the view: {drop:.1f}%")
    return 0


if __name__ == "__main__":
    sys.exit(main())
