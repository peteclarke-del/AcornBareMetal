#!/usr/bin/env python3
"""Run the synthetic sideways RAM ROM in Elkulator and compare the bytes it
leaves at &A8 and &A9 with what test/scenarios/electron/sideways_ram.scn
expects of this emulator.

Elkulator is the test-control build (branch test-control): it takes -ram and
-rom for any bank and answers peek commands through ELKULATOR_CONTROL. The
check skips when that build or the fixture ROM is missing. It opens a window
on a private Xvfb display, so it takes the shared emulator lock.
"""
import os
import pathlib
import shutil
import signal
import subprocess
import sys
import tempfile
import time

ROOT = pathlib.Path(__file__).resolve().parents[2]
ROM = ROOT / "build" / "fixtures" / "roms" / "synthetic_elk_ram_rom.rom"
EXPECT = "55aa"


def control(directory: pathlib.Path, command: str, timeout: float) -> str:
    """Send one control command and return its reply."""
    out = directory / "out"
    out.unlink(missing_ok=True)
    tmp = directory / "cmd.tmp"
    tmp.write_text(command + "\n")
    os.rename(tmp, directory / "cmd")
    end = time.monotonic() + timeout
    while time.monotonic() < end:
        if out.exists():
            return out.read_text().strip()
        time.sleep(0.2)
    raise TimeoutError(f"no reply to {command!r}")


def main() -> int:
    exe = os.environ.get("ELKULATOR")
    if not exe or not pathlib.Path(exe).is_file():
        print("elkulator-check: set ELKULATOR to the test-control build; skipped")
        return 0
    if not ROM.is_file():
        print("elkulator-check: run make fixtures first; skipped")
        return 0
    if shutil.which("xvfb-run") is None:
        print("elkulator-check: xvfb-run not found; skipped")
        return 0
    src = pathlib.Path(exe).resolve().parent
    lock = os.environ.get(
        "EMU_LOCK", os.path.join(tempfile.gettempdir(), "emu.lock"))
    with tempfile.TemporaryDirectory(prefix="elkcheck-") as tmp:
        work = pathlib.Path(tmp) / "elk"
        ctl = pathlib.Path(tmp) / "ctl"
        work.mkdir()
        ctl.mkdir()
        shutil.copy(exe, work / "elkulator")
        shutil.copytree(src / "roms", work / "roms")
        if (src / "elk.cfg").is_file():
            shutil.copy(src / "elk.cfg", work / "elk.cfg")
        env = dict(os.environ, ELKULATOR_CONTROL=str(ctl))
        cmd = ["flock", lock, "xvfb-run", "-a", str(work / "elkulator"),
               "-ram", "2", "-rom", "13", str(ROM)]
        proc = subprocess.Popen(cmd, cwd=work, env=env,
                                stdout=subprocess.DEVNULL,
                                stderr=subprocess.DEVNULL,
                                start_new_session=True)
        got = ""
        try:
            for _ in range(40):
                try:
                    got = control(ctl, "peek a8 2", 5)
                except TimeoutError:
                    continue
                if got == EXPECT:
                    break
                time.sleep(1)
        finally:
            os.killpg(proc.pid, signal.SIGTERM)
            try:
                proc.wait(10)
            except subprocess.TimeoutExpired:
                os.killpg(proc.pid, signal.SIGKILL)
    print(f"elkulator-check: &A8 = {got or 'no reply'}, expected {EXPECT}")
    return 0 if got == EXPECT else 1


if __name__ == "__main__":
    sys.exit(main())
