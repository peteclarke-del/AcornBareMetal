"""The checks pi_test.py runs on a development card, and the runner for them.

A case is a function taking a Run and raising Failure (or SkipCase) when it
does not hold. Everything a case puts on the card goes under TEST_DIR, which
the runner removes afterwards; a setting a case changes goes through
Run.setting, which puts it back."""

from __future__ import annotations

import dataclasses
import time
import typing

import acorn_ctl

TEST_DIR = "pitest"


class Failure(Exception):
    pass


class SkipCase(Exception):
    pass


@dataclasses.dataclass
class Result:
    name: str
    status: str
    seconds: float
    detail: str = ""


class Run:
    """What a case works with: the connection and the clean-up lists."""

    def __init__(self, client: acorn_ctl.Client, machines: list[str],
                 full: bool) -> None:
        self.ctl = client
        self.machines = machines
        self.full = full
        self.saved: dict[str, str] = {}
        self.sent: list[str] = []

    def expect(self, ok: bool, what: str) -> None:
        if not ok:
            raise Failure(what)

    def setting(self, key: str, value: str) -> None:
        """Set a configuration key, remembering what it was."""
        if key not in self.saved:
            self.saved[key] = self.ctl.config_get(key)
        self.ctl.config_set(key, value)

    def restore(self, key: str, value: str) -> None:
        """Put a setting back. One that read empty was at its default, which
        a switch takes as off, a choice as none and a path as empty."""
        if value:
            self.ctl.config_set(key, value)
            return
        for default in ("off", "none"):
            try:
                self.ctl.config_set(key, default)
                return
            except acorn_ctl.CtlError:
                pass
        self.ctl.config_set(key, "")

    def send(self, name: str, data: bytes) -> str:
        """Put a file under the test folder; returns its card path."""
        path = f"{TEST_DIR}/{name}"
        if not self.sent:
            self.sweep()
            self.ctl.command("mkdir", TEST_DIR)
        self.ctl.put(path, data)
        self.sent.append(path)
        return path

    def sweep(self) -> None:
        """Remove what an earlier run that died left in the test folder."""
        try:
            names = self.ctl.ls(TEST_DIR)
        except acorn_ctl.CtlError:
            return
        self.release_media()
        for name, _size, is_dir in names:
            self.ctl.command("rmdir" if is_dir else "rm", f"{TEST_DIR}/{name}")
        self.ctl.command("rmdir", TEST_DIR)

    def release_media(self) -> None:
        """Eject the discs and tape so their files can be removed."""
        for eject in (lambda: self.ctl.disc_eject(0),
                      lambda: self.ctl.disc_eject(1), self.ctl.tape_eject):
            try:
                eject()
            except acorn_ctl.CtlError:
                pass

    def clean(self) -> list[str]:
        """Remove what the run put on the card and restore its settings."""
        problems = []
        if self.sent:
            self.release_media()
        for path in reversed(self.sent):
            try:
                self.ctl.command("rm", path)
            except (acorn_ctl.CtlError, OSError) as error:
                problems.append(f"rm {path}: {error}")
        try:
            if self.sent:
                self.ctl.command("rmdir", TEST_DIR)
        except (acorn_ctl.CtlError, OSError) as error:
            problems.append(f"rmdir {TEST_DIR}: {error}")
        for key, value in self.saved.items():
            try:
                self.restore(key, value)
            except (acorn_ctl.CtlError, OSError) as error:
                problems.append(f"restore {key}: {error}")
        if self.saved:
            try:
                self.ctl.config_apply()
            except (acorn_ctl.CtlError, OSError) as error:
                problems.append(f"apply: {error}")
        return problems


Case = typing.Callable[[Run], None]


def run_cases(run: Run, cases: list[tuple[str, Case]]) -> list[Result]:
    results = []
    for name, case in cases:
        started = time.monotonic()
        status, detail = "PASS", ""
        try:
            case(run)
        except SkipCase as skip:
            status, detail = "SKIP", str(skip)
        except Failure as failure:
            status, detail = "FAIL", str(failure)
        except (acorn_ctl.CtlError, OSError, EOFError) as error:
            status, detail = "FAIL", f"{type(error).__name__}: {error}"
        host = host_figures(run)
        if host:
            detail = f"{detail} [{host}]" if detail else f"[{host}]"
        results.append(Result(name, status, time.monotonic() - started, detail))
    return results


def host_figures(run: Run) -> str:
    """The board's temperature and firmware throttle flags after a case."""
    try:
        h = run.ctl.health()
    except (acorn_ctl.CtlError, OSError, EOFError, ValueError):
        return ""
    return f"{h.get('temp_c', '?')} C throttled={h.get('throttled', '?')}"


def table(results: list[Result]) -> str:
    width = max((len(r.name) for r in results), default=4)
    lines = [f"{'name':<{width}}  status  seconds  detail"]
    for r in results:
        lines.append(f"{r.name:<{width}}  {r.status:<6}  {r.seconds:7.1f}  "
                     f"{r.detail}")
    return "\n".join(lines)


def quick() -> list[tuple[str, Case]]:
    import pi_cases
    return pi_cases.quick()


def full() -> list[tuple[str, Case]]:
    import pi_cases
    return pi_cases.full()
