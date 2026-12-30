#!/usr/bin/env python3
"""Send a kernel to a development card, restart the board and run the checks.

  tools/pi_test.py --host H --password-file F [--kernel PATH] [--suite quick|full]

The card must allow firmware changes (control_firmware = on); anything else
is refused before a byte is sent. `--only a,b` runs just those cases. Without --kernel the kernel for the board is
built with `make pi-kernels`. With --no-kernel nothing is sent and the board
is not restarted. On a failure ACORN.LOG is fetched into ./pi_test_logs/.
Exit status: 0 all passed, 1 a check failed, 2 refused or could not reach
the board.
"""

from __future__ import annotations

import argparse
import os
import pathlib
import subprocess
import sys
import time
import zlib

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent))

import acorn_ctl  # noqa: E402
import pi_perf  # noqa: E402
import pi_suite  # noqa: E402

ROOT = pathlib.Path(__file__).resolve().parents[1]
MARKER = b"ACORNBUILD:"
# Kernel name on the card and where `make pi-kernels` leaves it, by board.
KERNELS = {"zero2w": ("kernel8.img", "pi3"), "pi3": ("kernel8.img", "pi3"),
           "pi4": ("kernel8-rpi4.img", "pi4"), "pi5": ("kernel_2712.img", "pi5")}
RESTART_SECONDS = 150


class Refused(Exception):
    """The board is not one to test on, or cannot be reached."""


def kernel_build_id(image: bytes) -> str:
    """The build id compiled into a kernel image."""
    at = image.find(MARKER)
    if at < 0:
        raise Refused("the kernel has no build id")
    start = at + len(MARKER)
    return image[start:image.index(b"\0", start)].decode()


def kernel_path(board: str, explicit: str | None) -> pathlib.Path:
    if explicit:
        return pathlib.Path(explicit)
    name, directory = KERNELS[board]
    env = dict(os.environ)
    toolchain = pathlib.Path.home() / "aarch64-toolchain" / "bin"
    env["PATH"] = f"{toolchain}:{env['PATH']}"
    subprocess.run(["make", "pi-kernels"], cwd=ROOT, env=env, check=True)
    return ROOT / "build" / f"pi-phase0-{directory}" / name


def open_board(host: str, port: int, password: str | None,
               timeout: float = 30.0) -> acorn_ctl.Client:
    try:
        return acorn_ctl.connect(host, port, password, timeout)
    except acorn_ctl.CtlError as error:
        raise Refused(f"login refused: {error}") from error
    except OSError as error:
        raise Refused(f"cannot reach {host}:{port}: {error}") from error


def require_development_card(client: acorn_ctl.Client) -> dict[str, str]:
    hello = acorn_ctl.fields(client.command("hello"))
    if hello.get("firmware") != "1":
        raise Refused("not a development card: control_firmware is off")
    return hello


def restart(client: acorn_ctl.Client, host: str, port: int,
            password: str | None) -> acorn_ctl.Client:
    """Reboot the board and return a new connection once it is back."""
    before = int(client.health().get("uptime_s", "0"))
    asked = time.monotonic()
    client.command("reboot")
    try:
        client.sock.settimeout(30)
        while client.sock.recv(4096):
            pass
    except OSError:
        pass
    client.close()
    deadline = time.monotonic() + RESTART_SECONDS
    time.sleep(2)
    while time.monotonic() < deadline:
        try:
            fresh = acorn_ctl.connect(host, port, password, 10.0)
            # A board that did not restart has run for at least `before` plus
            # the time since the request; one that did has run for less.
            up = int(fresh.health().get("uptime_s", "0"))
            if up + 2 <= before + (time.monotonic() - asked):
                return fresh
            fresh.close()
        except (OSError, EOFError, acorn_ctl.CtlError):
            pass
        time.sleep(2)
    raise Refused(f"the board did not come back in {RESTART_SECONDS} s")


def send_kernel(client: acorn_ctl.Client, name: str, image: bytes) -> None:
    """Replace the kernel, keeping the old one as NAME.prev. A kernel that does
    not boot leaves no control port, so the card must be fixed by hand: put
    NAME.prev back over NAME."""
    backup = f"{name}.prev"
    kept = False
    try:
        client.command("rm", backup)
    except acorn_ctl.CtlError:
        pass
    try:
        client.command("mv", name, backup)
        kept = True
    except acorn_ctl.CtlError:
        pass
    client.put(name, image)
    if client.crc(name) != zlib.crc32(image) & 0xFFFFFFFF:
        if kept:
            client.command("rm", name)
            client.command("mv", backup, name)
        raise Refused("the kernel on the card does not match what was sent")


def fetch_log(client: acorn_ctl.Client, directory: pathlib.Path) -> str:
    try:
        data = client.get("ACORN.LOG")
    except (acorn_ctl.CtlError, OSError) as error:
        return f"no ACORN.LOG: {error}"
    directory.mkdir(parents=True, exist_ok=True)
    out = directory / time.strftime("ACORN-%Y%m%d-%H%M%S.LOG")
    out.write_bytes(data)
    return str(out)


def password_of(ns: argparse.Namespace) -> str | None:
    if ns.password_file:
        return pathlib.Path(ns.password_file).read_text().strip()
    return os.environ.get("ACORN_PASSWORD")


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--host", default=os.environ.get("ACORN_HOST",
                                                        "acorn.local"))
    parser.add_argument("--port", type=int, default=acorn_ctl.PORT)
    parser.add_argument("--password-file")
    parser.add_argument("--kernel")
    parser.add_argument("--no-kernel", action="store_true",
                        help="run the suite on the kernel already there")
    parser.add_argument("--suite", choices=("quick", "full"), default="quick")
    parser.add_argument("--only", help="run just these cases, comma separated")
    parser.add_argument("--perf", action="store_true",
                        help="record field times for the qemu-perf programs")
    parser.add_argument("--soak", type=float, metavar="MINUTES",
                        help="run MODE 7 scrolling for this long (15 is usual); "
                        "fails on throttling, a late field or a missed 50 Hz")
    parser.add_argument("--out", help="write the --perf table to this file")
    parser.add_argument("--logs", default="pi_test_logs")
    ns = parser.parse_args(argv)
    password = password_of(ns)
    client = None
    try:
        client = open_board(ns.host, ns.port, password)
        hello = require_development_card(client)
        info = client.machine_info()
        if not ns.no_kernel:
            board = info.get("board", "")
            if board not in KERNELS and not ns.kernel:
                raise Refused(f"unknown board {board!r}; give --kernel")
            name = KERNELS.get(board, ("kernel8-rpi4.img", ""))[0]
            image = kernel_path(board, ns.kernel).read_bytes()
            expected = kernel_build_id(image)
            print(f"sending {name} ({len(image)} bytes), build {expected}")
            send_kernel(client, name, image)
            client = restart(client, ns.host, ns.port, password)
            running = client.health().get("build")
            if running != expected:
                raise Refused(f"the board runs build {running}, not {expected}")
            hello = require_development_card(client)
        print(f"board build {hello.get('build')}")
        if ns.soak is not None:
            passed, report = pi_perf.soak(client, ns.soak)
            print(report)
            return 0 if passed else 1
        if ns.perf:
            names = ns.only.split(",") if ns.only else []
            text = pi_perf.run_perf(client, names, info.get("board", "board"))
            print(text)
            if ns.out:
                pathlib.Path(ns.out).write_text(text + "\n")
            return 0
        run = pi_suite.Run(client, machines=[], full=ns.suite == "full")
        cases = pi_suite.full() if run.full else pi_suite.quick()
        if ns.only:
            names = set(ns.only.split(","))
            unknown = names - {name for name, _ in cases}
            if unknown:
                raise Refused(f"no such case: {', '.join(sorted(unknown))}")
            cases = [(n, c) for n, c in cases if n in names]
        try:
            results = pi_suite.run_cases(run, cases)
        finally:
            for problem in run.clean():
                print(f"clean-up: {problem}", file=sys.stderr)
        print(pi_suite.table(results))
        failed = [r for r in results if r.status == "FAIL"]
        if failed:
            print("log:", fetch_log(client, pathlib.Path(ns.logs)))
            return 1
        return 0
    except Refused as error:
        print(f"pi_test: {error}", file=sys.stderr)
        return 2
    finally:
        if client is not None:
            client.close()


if __name__ == "__main__":
    sys.exit(main())
