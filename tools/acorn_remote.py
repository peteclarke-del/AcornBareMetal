#!/usr/bin/env python3
"""Command line client for the Acorn control port.

The host comes from --host, ACORN_HOST or acorn.local; the password from
--password-file or ACORN_PASSWORD (never the command line). Every command
exits non-zero with the `err N text` line when the Pi refuses it.

--symbols FILE (repeatable) or ACORN_SYMBOLS loads labels: addresses in bp,
watch, dis, peek, poke, find, run, mem, wait pc, reg PC and eval may be names
(name+4), and dis, trace, regs, status, bp list, watch list, find and watched
print <label+N> after addresses.

  status | regs | pause | resume | step [N] | stepover | finish | wait [MS]
  reg NAME VALUE | eval EXPR | dis ADDR [N] | key NAME 0|1
  peek ADDR LEN [--bin FILE] | poke ADDR HEX | find ADDR LEN HEX|"text"
  trace on|off|get [N] | trace size N | trace range LO HI|off
  trace dev fdc|via|tape|acia|all on|off | trace dev get [N]
  profile on|off|clear|free|get [N] [bank=B]
  mem save ADDR LEN FILE | mem load ADDR FILE
  bp add|del|list ... | watch add|del|list|clear ...
  ls [PATH] | get REMOTE [LOCAL] | put LOCAL REMOTE | rm | mv A B | mkdir D
  df | crc REMOTE | stat PATH | sync | syncdir LOCALDIR REMOTEDIR | reboot
  basic info | basic put FILE [--force] [--run] [--raw] [--no-check] | basic send FILE [--run]
  basic check FILE          report listing problems without sending
  reset break|power|ctrl|shift | boot | machine info | health | problems
  disc insert DRIVE PATH [ro] [boot] | disc eject DRIVE | disc protect DRIVE on|off
  tape insert PATH | tape eject | tape rewind
  rtc | rtc set YYYY-MM-DD HH:MM:SS
  basic get [FILE] [--lines A-B] [--raw] | basic new | basic run
  type TEXT                 type a line, then Return
  health                    the 5-second figures and the build id
  log get [N] | log last [clear]
  screen shot [frame|display] [ppm|png] [FILE] | screen burst N [frame|display] [ppm|png] PREFIX
  | screen text
  wait text STRING MS | wait pc ADDR MS | wait fields N [MS] | wait idle [MS]
  menu state | menu open | menu close | menu key NAME...
  config get KEY | config set KEY VALUE | config list [PREFIX] | config apply
  config save | config load | config defaults
"""

from __future__ import annotations

import argparse
import contextlib
import io
import os
import pathlib
import re
import sys
import zlib

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent))

import acorn_ctl  # noqa: E402
import acorn_syms  # noqa: E402
import basic_check  # noqa: E402

def password(args: argparse.Namespace) -> str | None:
    if args.password_file:
        return pathlib.Path(args.password_file).read_text().strip()
    return os.environ.get("ACORN_PASSWORD")


def run_ls(ctl: acorn_ctl.Client, args: list[str]) -> None:
    for name, size, is_dir in ctl.ls(args[0] if args else ""):
        print(f"{'d' if is_dir else '-'} {size:9d} {name}")


def run_get(ctl: acorn_ctl.Client, args: list[str]) -> None:
    remote = args[0]
    data = ctl.get(remote)
    local = args[1] if len(args) > 1 else pathlib.PurePosixPath(remote).name
    if local == "-":
        sys.stdout.buffer.write(data)
    else:
        pathlib.Path(local).write_bytes(data)


def run_put(ctl: acorn_ctl.Client, args: list[str]) -> None:
    data = pathlib.Path(args[0]).read_bytes()
    ctl.put(args[1], data)
    print(f"{len(data)} bytes, crc {zlib.crc32(data) & 0xFFFFFFFF:08X}")


def run_peek(ctl: acorn_ctl.Client, args: list[str]) -> None:
    if "--bin" in args:
        at = args.index("--bin")
        out = pathlib.Path(args[at + 1])
        del args[at:at + 2]
        out.write_bytes(ctl.peek(args[0], int(args[1], 0)))
        return
    print(ctl.command("peek", *args))


def run_find(ctl: acorn_ctl.Client, args: list[str]) -> None:
    if len(args) != 3:
        raise SystemExit("find ADDR LEN HEX|text|text:WORD")
    word = args[2]
    if word.startswith("text:"):
        pattern = word[5:].encode("latin-1")
    else:
        try:
            pattern = bytes.fromhex(word)
        except ValueError:
            pattern = word.encode("latin-1")
    print(" ".join(f"{a:04X}" for a in ctl.find(args[0], int(args[1], 0), pattern)))


def run_mem(ctl: acorn_ctl.Client, args: list[str]) -> None:
    if len(args) == 4 and args[0] == "save":
        data = ctl.mem_save(args[1], int(args[2], 0))
        pathlib.Path(args[3]).write_bytes(data)
        print(f"{len(data)} bytes")
    elif len(args) == 3 and args[0] == "load":
        data = pathlib.Path(args[2]).read_bytes()
        ctl.mem_load(args[1], data)
        print(f"{len(data)} bytes")
    else:
        raise SystemExit("mem save ADDR LEN FILE | mem load ADDR FILE")


def run_dis(ctl: acorn_ctl.Client, args: list[str]) -> None:
    sys.stdout.write(ctl.payload("dis", *args).decode("latin-1"))


def sync(ctl: acorn_ctl.Client, local: pathlib.Path, remote: str) -> int:
    """Send files that differ in size or CRC; returns how many were sent."""
    sent = 0
    for path in sorted(p for p in local.rglob("*") if p.is_file()):
        name = remote.rstrip("/") + "/" + path.relative_to(local).as_posix()
        data = path.read_bytes()
        try:
            same = ctl.crc(name) == zlib.crc32(data) & 0xFFFFFFFF
        except acorn_ctl.CtlError:
            same = False
        if same:
            continue
        parent = name.rsplit("/", 1)[0]
        for at in range(len(parent.split("/"))):
            try:
                ctl.command("mkdir", "/".join(parent.split("/")[:at + 1]))
            except acorn_ctl.CtlError:
                pass
        ctl.put(name, data)
        print(f"sent {name}")
        sent += 1
    return sent


def check_basic(path: str) -> bool:
    """Print the problems in a listing to stderr; False when one is an error."""
    problems = basic_check.check_file(pathlib.Path(path))
    for line, level, text in problems:
        print(f"{path}:{line}: {level}: {text}", file=sys.stderr)
    return not any(level == "error" for _, level, _ in problems)


def run_basic(ctl: acorn_ctl.Client, args: list[str]) -> None:
    sub = args[0] if args else ""
    rest = args[1:]
    flags = {a for a in rest if a.startswith("--") and a != "--lines"}
    if "--lines" in rest:
        at = rest.index("--lines")
        lines = rest[at + 1]
        rest = rest[:at] + rest[at + 2:]
    else:
        lines = None
    files = [a for a in rest if not a.startswith("--")]
    if sub in ("put", "send", "check") and not files:
        raise SystemExit(f"basic {sub} FILE [--run]")
    if sub in ("put", "send", "check") and "--no-check" not in flags:
        ok = check_basic(files[0])
        if sub == "check":
            raise SystemExit(0 if ok else 1)
        if not ok:
            raise SystemExit(f"basic {sub}: fix the listing, or use --no-check")
    if sub == "info":
        print(" ".join(f"{k}={v}" for k, v in ctl.basic_info().items()))
    elif sub == "put":
        text = pathlib.Path(files[0]).read_bytes()
        if "--force" in flags:
            done = ctl.basic_put(text, force=True, run="--run" in flags,
                                 raw="--raw" in flags)
        else:
            done = ctl.basic_put_running(text, run="--run" in flags,
                                         raw="--raw" in flags)
        print(f"{done['bytes']} bytes at {done['page']}")
    elif sub == "send":
        ctl.basic_send(pathlib.Path(files[0]).read_bytes(), run="--run" in flags)
    elif sub == "get":
        text = ctl.basic_get(lines, raw="--raw" in flags)
        if files and files[0] != "-":
            pathlib.Path(files[0]).write_bytes(text)
        else:
            sys.stdout.buffer.write(text)
    elif sub in ("new", "run"):
        print(ctl.command("basic", sub))
    else:
        raise acorn_ctl.CtlError(2, "basic info|put|send|get|new|run")


def run_media(ctl: acorn_ctl.Client, command: str, args: list[str]) -> None:
    words = args
    if command == "machine":
        for key, value in ctl.machine_info().items():
            print(f"{key}={value}")
        return
    elif command == "disc" and args[:1] == ["insert"] and len(args) >= 3:
        words = ["insert", args[1], acorn_ctl.quote(args[2]), *args[3:]]
    elif command == "tape" and args[:1] == ["insert"] and len(args) == 2:
        words = ["insert", acorn_ctl.quote(args[1])]
    print(ctl.command(command, *words))


def run_wait(ctl: acorn_ctl.Client, args: list[str]) -> None:
    kind = args[0] if args else ""
    if kind == "text" and len(args) == 3:
        ctl.wait_text(args[1], int(args[2]))
    elif kind == "pc" and len(args) == 3:
        ctl.wait_pc(int(args[1], 16), int(args[2]))
    elif kind == "fields" and len(args) in (2, 3):
        ctl.wait_fields(int(args[1]), int(args[2]) if len(args) == 3 else 5000)
    elif kind == "idle" and len(args) in (1, 2):
        ctl.wait_idle(int(args[1]) if len(args) == 2 else 5000)
    else:
        raise acorn_ctl.CtlError(2, "wait text S MS|pc ADDR MS|fields N [MS]|idle [MS]")
    print("ok")


def run_screen(ctl: acorn_ctl.Client, args: list[str]) -> None:
    if args[:1] == ["text"]:
        sys.stdout.write(ctl.screen_text() + "\n")
        return
    if args[:1] == ["burst"]:
        words = args[2:-1]
        if len(args) < 3 or not args[1].isdigit() or \
                any(w not in ("frame", "display", "ppm", "png") for w in words):
            raise acorn_ctl.CtlError(2, "screen burst N [frame|display] [ppm|png] PREFIX")
        fmt = "png" if "png" in words else "ppm"
        which = "display" if "display" in words else "frame"
        for i, (field, image) in enumerate(ctl.screen_burst(int(args[1]), fmt, which)):
            name = f"{args[-1]}{i:02}.{fmt}"
            pathlib.Path(name).write_bytes(image)
            print(f"{name} field={field}")
        return
    if args[:1] != ["shot"]:
        raise acorn_ctl.CtlError(2, "screen shot [frame|display] [ppm|png] [FILE]|burst N [frame|display] [ppm|png] PREFIX|text")
    words = [a for a in args[1:] if a in ("frame", "display", "ppm", "png")]
    files = [a for a in args[1:] if a not in words]
    which = next((w for w in words if w in ("frame", "display")), "frame")
    fmt = next((w for w in words if w in ("ppm", "png")), "ppm")
    if len(files) > 1:
        raise acorn_ctl.CtlError(2, "screen shot [frame|display] [ppm|png] [FILE]")
    image = ctl.screen_shot(which, fmt)
    if files:
        pathlib.Path(files[0]).write_bytes(image)
    else:
        sys.stdout.buffer.write(image)


def run_menu(ctl: acorn_ctl.Client, args: list[str]) -> None:
    if args[:1] != ["state"]:
        print(ctl.command("menu", *args))
        return
    state = ctl.menu_state()
    if not state["open"]:
        print("menu closed")
        return
    print(f"{state['title']}  (row {state['cursor']} of {state['count']})")
    for index, flags, label, value in state["rows"]:  # type: ignore[misc]
        print(f"{index:3} {flags:3} {label}  {value}")


def run_config(ctl: acorn_ctl.Client, args: list[str]) -> None:
    sub = args[0] if args else ""
    if sub == "get" and len(args) == 2:
        print(ctl.config_get(args[1]))
    elif sub == "set" and len(args) == 3:
        ctl.config_set(args[1], args[2])
        print("ok")
    elif sub == "list" and len(args) <= 2:
        for key, value in ctl.config_list(*args[1:]).items():
            print(f"{key}={value}")
    elif sub == "apply" and len(args) == 1:
        ctl.config_apply()
        print("ok")
    elif sub in ("save", "load", "defaults") and len(args) == 1:
        getattr(ctl, "config_" + sub)()
        print("ok")
    else:
        raise acorn_ctl.CtlError(2, "config get KEY|set KEY VALUE|list [PREFIX]|apply|save|load|defaults")


def run_raw(ctl: acorn_ctl.Client, command: str, args: list[str]) -> None:
    """Send the command as typed; print the reply, and the payload of a `data N` one."""
    head, body = ctl.request(command, *args)
    print(head if body is None else body.decode("latin-1"))


def run_sync(ctl: acorn_ctl.Client, command: str, args: list[str]) -> None:
    if command == "sync" and not args:
        run_raw(ctl, command, args)
    elif len(args) == 2:
        print(f"{sync(ctl, pathlib.Path(args[0]), args[1])} files sent")
    else:
        raise SystemExit(USAGE["syncdir"])


def run_type(ctl: acorn_ctl.Client, command: str, args: list[str]) -> None:
    if not args:
        raise SystemExit(USAGE["type"])
    ctl.type_text(" ".join(args))
    print("ok")


def run_health(ctl: acorn_ctl.Client, command: str, args: list[str]) -> None:
    for key, value in ctl.health().items():
        print(f"{key}={value}")


def run_problems(ctl: acorn_ctl.Client, command: str, args: list[str]) -> None:
    print(ctl.problems(), end="")


def run_trace(ctl: acorn_ctl.Client, command: str, args: list[str]) -> None:
    if args[:1] == ["get"] or args[:2] == ["dev", "get"]:
        sys.stdout.write(ctl.payload("trace", *args).decode("latin-1"))
    else:
        print(ctl.command("trace", *args))


def format_profile(text: str, symbols) -> str:  # type: ignore[no-untyped-def]
    """The reply of `profile get` as `COUNT PCT ADDR[/BANK] label+off` rows."""
    lines = text.split("\n")
    head = lines[0].split()
    total = int(head[0].partition("=")[2] or 0) if head and head[0].startswith("total=") else 0
    rows = [f"{total} instructions counted" + (" (a counter saturated)" if "saturated" in head else "")]
    for line in lines[1:]:
        addr, bank, count = line.split()
        where = addr if bank == "-" else f"{addr}/{bank}"
        # Label files carry no bank, so only the flat map is named.
        label = symbols.name(int(addr, 16)) if symbols and bank == "-" else ""
        pct = 100.0 * int(count) / total if total else 0.0
        rows.append(f"{int(count):>10} {pct:5.1f}% {where:<7} {label or ''}".rstrip())
    return "\n".join(rows)


def run_profile(ctl: acorn_ctl.Client, command: str, args: list[str]) -> None:
    if args[:1] == ["get"]:
        body = ctl.payload("profile", *args).decode("latin-1")
        print(format_profile(body, ctl.symbols))
    else:
        print(ctl.command("profile", *args))


def run_log(ctl: acorn_ctl.Client, command: str, args: list[str]) -> None:
    if args[:1] in (["get"], ["last"]):
        sys.stdout.write(ctl.payload("log", *args).decode("latin-1") + "\n")
    else:
        raise acorn_ctl.CtlError(2, "log get [N] | log last [clear]")


def run_wait_any(ctl: acorn_ctl.Client, command: str, args: list[str]) -> None:
    if args[:1] in (["text"], ["pc"], ["fields"], ["idle"]):
        run_wait(ctl, args)
    else:
        print(ctl.command("wait", *args))


def _with(handler):  # type: ignore[no-untyped-def]
    return lambda ctl, command, args: handler(ctl, args)


# Every command of the control port, with its handler. A name here that the
# port does not know, or a port command missing here, fails
# test/qa/test_cli_coverage.py.
COMMANDS = {
    "case": run_raw,
    "hello": run_raw, "version": run_raw, "ping": run_raw,
    "quit": run_raw, "events": run_raw, "status": run_raw, "health": run_health,
    "log": run_log, "screen": _with(run_screen), "shot": run_raw, "menu": _with(run_menu),
    "config": _with(run_config), "regs": run_raw, "reg": run_raw,
    "eval": run_raw, "peek": _with(run_peek), "poke": run_raw,
    "find": _with(run_find), "mem": _with(run_mem), "hw": run_raw,
    "trace": run_trace, "profile": run_profile, "dis": _with(run_dis), "pause": run_raw,
    "resume": run_raw, "step": run_raw, "stepover": run_raw,
    "stepout": run_raw, "finish": run_raw, "run": run_raw,
    "wait": run_wait_any, "bp": run_raw, "watch": run_raw, "watched": run_raw,
    "key": run_raw, "joy": run_raw, "mouse": run_raw, "reset": _with(lambda c, a: run_media(c, "reset", a)),
    "boot": _with(lambda c, a: run_media(c, "boot", a)),
    "disc": _with(lambda c, a: run_media(c, "disc", a)),
    "tape": _with(lambda c, a: run_media(c, "tape", a)),
    "machine": _with(lambda c, a: run_media(c, "machine", a)),
    "rtc": run_raw, "speed": run_raw, "problems": run_problems, "ls": _with(run_ls),
    "stat": run_raw, "get": _with(run_get), "put": _with(run_put),
    "rm": run_raw, "rmdir": run_raw, "mv": run_raw, "mkdir": run_raw,
    "crc": run_raw, "df": run_raw, "sync": run_sync, "syncdir": run_sync,
    "reboot": run_raw, "basic": _with(run_basic), "type": run_type,
}

# Commands whose text replies get `<label+N>` after each address.
ANNOTATED = {"dis", "trace", "regs", "status", "bp", "watch", "find", "watched"}

USAGE = {
    "type": "type TEXT",
    "syncdir": "syncdir LOCALDIR REMOTEDIR   (sync with two arguments does the same)",
    "sync": "sync                  wait for pending card writes",
}


def usage(command: str) -> str:
    """The usage lines for a command, from USAGE or the module's help text."""
    if command in USAGE:
        return USAGE[command]
    pattern = re.compile(rf"(^|[\s|]){re.escape(command)}\b")
    lines = [line.strip() for line in (__doc__ or "").splitlines()
             if line.startswith("  ") and pattern.search(line)]
    return "\n".join(lines) or f"{command}: send it to the port as typed"


def run(ctl: acorn_ctl.Client, command: str, args: list[str]) -> int:
    handler = COMMANDS.get(command)
    if handler is None:
        print(f"unknown command {command}; known: {' '.join(sorted(COMMANDS))}", file=sys.stderr)
        return 2
    if ctl.symbols and command in ANNOTATED:
        out = io.StringIO()
        with contextlib.redirect_stdout(out):
            handler(ctl, command, args)
        sys.stdout.write(ctl.symbols.annotate(command, args, out.getvalue()))
    else:
        handler(ctl, command, args)
    return 0


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--host", default=os.environ.get("ACORN_HOST",
                                                        "acorn.local"))
    parser.add_argument("--port", type=int, default=acorn_ctl.PORT)
    parser.add_argument("--password-file")
    parser.add_argument("--symbols", action="append", metavar="FILE",
                        help="label file (BeebAsm, ld65 or name = &ADDR); repeatable, "
                        "or ACORN_SYMBOLS as a path list")
    parser.add_argument("command")
    parser.add_argument("args", nargs=argparse.REMAINDER)
    ns = parser.parse_args(argv)
    if ns.command == "help" or ns.args[:1] == ["--help"]:
        target = ns.args[0] if ns.command == "help" and ns.args else ns.command
        print(usage(target) if target in COMMANDS else "commands: " + " ".join(sorted(COMMANDS)))
        return 0
    try:
        files = ns.symbols or [f for f in os.environ.get("ACORN_SYMBOLS", "").split(os.pathsep) if f]
        try:
            symbols = acorn_syms.load_files(files)
        except OSError as error:
            print(f"cannot read symbols: {error}", file=sys.stderr)
            return 1
        with acorn_ctl.connect(ns.host, ns.port, password(ns)) as ctl:
            ctl.symbols = symbols
            return run(ctl, ns.command, ns.args)
    except acorn_syms.SymbolError as error:
        print(error, file=sys.stderr)
        return 1
    except acorn_ctl.CtlError as error:
        print(error, file=sys.stderr)
        return 1
    except (OSError, EOFError) as error:
        print(f"cannot reach {ns.host}:{ns.port}: {error}", file=sys.stderr)
        return 1


if __name__ == "__main__":
    sys.exit(main())
