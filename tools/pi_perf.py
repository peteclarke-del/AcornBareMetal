"""Real field times for the programs the QEMU performance check runs.

`pi_test.py --perf` runs each scenario of tools/qa/qemu_perf.py that needs
nothing but a machine, its settings and a BASIC program, on the board, and
records the 5-second figures the kernel reports while it runs. This is a
measurement, not a gate: the instruction counts of `make qemu-perf` stay the
gate."""

from __future__ import annotations

import pathlib
import sys
import time

ROOT = pathlib.Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools"))
sys.path.insert(0, str(ROOT / "tools" / "qa"))

import acorn_ctl  # noqa: E402
import pi_suite  # noqa: E402

SAMPLE_SECONDS = 20
WARM_FIELDS = 250


def scenarios() -> list:
    import qemu_perf
    return [s for s in qemu_perf.SCENARIOS if not s.client and not s.assets]


def settings_of(text: str) -> list[tuple[str, str]]:
    """The key and value lines of a scenario's acorn.ini text."""
    out = []
    for line in text.splitlines():
        if "=" in line:
            key, value = (part.strip() for part in line.split("=", 1))
            out.append((key, value))
    return out


def measure(run: pi_suite.Run, scenario, seconds: int = SAMPLE_SECONDS) -> dict:
    """Set the scenario up on the board and sample its health."""
    import qemu_perf
    if scenario.machine:
        run.setting("machine", scenario.machine)
    skipped = []
    for key, value in settings_of(scenario.settings):
        try:
            run.setting(key, value)
        except acorn_ctl.CtlError:
            skipped.append(key)
    run.ctl.config_apply()
    run.ctl.wait_text("BASIC", 30000)
    if scenario.program is not None:
        path = run.send("perf.ssd", qemu_perf.boot_disc(scenario.program))
        run.ctl.disc_insert(0, path, read_only=True)
        run.ctl.reset("shift")
        run.ctl.wait_fields(scenario.warm, 30000)
    else:
        run.ctl.wait_fields(WARM_FIELDS, 30000)
    first = run.ctl.health()
    samples = []
    end = time.monotonic() + seconds
    while True:
        time.sleep(5)
        samples.append(run.ctl.health())
        if time.monotonic() >= end:
            break
    last = samples[-1]
    return {
        "fields": min(int(s["fields"]) for s in samples),
        "busiest_ms": max(float(s["busiest_ms"]) for s in samples),
        "late_ms": max(float(s["late_ms"]) for s in samples),
        "resyncs": int(last["resyncs"]) - int(first["resyncs"]),
        "underruns": int(last["underruns"]) - int(first["underruns"]),
        "temp_c": last.get("temp_c", "?"),
        "skipped": ",".join(skipped),
    }


def table(rows: dict[str, dict], board: str) -> str:
    lines = [f"Field times on {board}, worst of {SAMPLE_SECONDS} s of 5-second figures.",
             "", "| scenario | fields/5 s | busiest ms | late ms | resyncs "
             "| underruns | temp C |", "| --- | ---: | ---: | ---: | ---: "
             "| ---: | ---: |"]
    for name, r in rows.items():
        lines.append(f"| {name} | {r['fields']} | {r['busiest_ms']:.2f} "
                     f"| {r['late_ms']:.2f} | {r['resyncs']} | {r['underruns']} "
                     f"| {r['temp_c']} |")
    return "\n".join(lines)


def run_perf(client: acorn_ctl.Client, only: list[str], board: str) -> str:
    rows: dict[str, dict] = {}
    run = pi_suite.Run(client, [], False)
    for scenario in scenarios():
        if only and scenario.name not in only:
            continue
        try:
            rows[scenario.name] = measure(run, scenario)
        except (acorn_ctl.CtlError, OSError, KeyError, ValueError) as error:
            print(f"{scenario.name}: {error}", file=sys.stderr)
        finally:
            for problem in run.clean():
                print(f"clean-up: {problem}", file=sys.stderr)
            run.sent.clear()
            run.saved.clear()
    return table(rows, board)
