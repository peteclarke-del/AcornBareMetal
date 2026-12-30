"""Real field times for the programs the QEMU performance check runs.

`pi_test.py --perf` runs each scenario of tools/qa/qemu_perf.py that needs
nothing but a machine, its settings and a BASIC program, on the board, and
records the 5-second figures the kernel reports while it runs. This is a
measurement, not a gate: the instruction counts of `make qemu-perf` stay the
gate."""

from __future__ import annotations

import pathlib
import sys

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
    samples = list(run.ctl.health_windows(seconds))
    last = samples[-1] if samples else run.ctl.health()
    return {
        "fields": min((int(s["fields"]) for s in samples), default=0),
        "busiest_ms": max((float(s["busiest_ms"]) for s in samples), default=0.0),
        "late_ms": max((float(s["late_ms"]) for s in samples), default=0.0),
        "resyncs": sum(int(s["resyncs"]) for s in samples),
        "underruns": sum(int(s["underruns"]) for s in samples),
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


# Firmware throttle flags: bits 0 to 3 are in force now, 16 to 19 happened
# since boot. A soak fails on any of the first four seen in a window.
THROTTLE_NOW = 0xF
FIELDS_PER_WINDOW = 250
LATE_FIELD_MS = 5.0


def judge_window(h: dict[str, str]) -> list[str]:
    """What is wrong with one 5-second health window, in words."""
    faults = []
    throttled = int(h.get("throttled", "0"), 0)
    if throttled & THROTTLE_NOW:
        faults.append(f"firmware throttle 0x{throttled:X}")
    if int(h["fields"]) < FIELDS_PER_WINDOW - 5:
        faults.append(f"{h['fields']} fields in 5 s, 50 Hz missed")
    if float(h["late_ms"]) > LATE_FIELD_MS:
        faults.append(f"a field {h['late_ms']} ms late")
    if int(h.get("resyncs", "0")) > 0:
        faults.append(f"{h['resyncs']} resyncs")
    return faults


def soak(client: acorn_ctl.Client, minutes: float) -> tuple[bool, str]:
    """MODE 7 scrolling for the given time; fails on throttling, a late
    field or a missed 50 Hz. Returns (passed, report)."""
    run = pi_suite.Run(client, [], False)
    scenario = next(s for s in scenarios() if s.name == "mode7-scroll")
    try:
        measure(run, scenario, seconds=5)
        windows = 0
        peak = 0
        faults: list[str] = []
        for h in client.health_windows(minutes * 60):
            windows += 1
            peak = max(peak, int(h.get("temp_c", "0")))
            faults += [f"window {windows}: {f}" for f in judge_window(h)]
    finally:
        for problem in run.clean():
            print(f"clean-up: {problem}", file=sys.stderr)
    report = f"soak {minutes:g} min: {windows} windows, peak {peak} C"
    if faults:
        report += "\n" + "\n".join(faults[:20])
    return not faults, report
