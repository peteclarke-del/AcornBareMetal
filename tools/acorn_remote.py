#!/usr/bin/env python3
"""Command line client for the Acorn control port.

The host comes from --host, ACORN_HOST or acorn.local; the password from
--password-file or ACORN_PASSWORD (never the command line). Every command
exits non-zero with the `err N text` line when the Pi refuses it.

  status | regs | pause | resume | step [N] | stepover | finish | wait [MS]
  reg NAME VALUE | eval EXPR | dis ADDR [N] | key NAME 0|1
  peek ADDR LEN [--bin FILE] | poke ADDR HEX | find ADDR LEN HEX|"text"
  trace on|off|get [N]
  mem save ADDR LEN FILE | mem load ADDR FILE
  bp add|del|list ... | watch add|del|list|clear ...
  ls [PATH] | get REMOTE [LOCAL] | put LOCAL REMOTE | rm | mv A B | mkdir D
  df | crc REMOTE | sync LOCALDIR REMOTEDIR
  basic info | basic put FILE [--force] [--run] [--raw] | basic send FILE [--run]
  reset break|power|ctrl|shift | boot | machine info | health | problems
  disc insert DRIVE PATH [ro] [boot] | disc eject DRIVE | disc protect DRIVE on|off
  tape insert PATH | tape eject | tape rewind
  basic get [FILE] [--lines A-B] [--raw] | basic new | basic run
  type TEXT                 type a line, then Return
  health                    the 5-second figures and the build id
  screen shot [frame|display] [ppm|png] [FILE] | screen text
  wait text STRING MS | wait pc ADDR MS | wait fields N [MS] | wait idle [MS]
  menu state | menu open | menu close | menu key NAME...
  config get KEY | config set KEY VALUE | config list [PREFIX] | config apply
"""

from __future__ import annotations

import argparse
import os
import pathlib
import sys
import zlib

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent))

import acorn_ctl  # noqa: E402

SIMPLE = {"status", "pause", "resume", "stepover", "stepout", "finish", "df",
          "regs", "ping", "reboot"}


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
    if sub in ("put", "send") and not files:
        raise SystemExit(f"basic {sub} FILE [--run]")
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
    if args[:1] != ["shot"]:
        raise acorn_ctl.CtlError(2, "screen shot [frame|display] [ppm|png] [FILE]|text")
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
    else:
        raise acorn_ctl.CtlError(2, "config get KEY|set KEY VALUE|list [PREFIX]|apply")


def run(ctl: acorn_ctl.Client, command: str, args: list[str]) -> int:
    if command == "wait" and args[:1] in (["text"], ["pc"], ["fields"], ["idle"]):
        run_wait(ctl, args)
    elif command == "type" and len(args) >= 1:
        ctl.type_text(" ".join(args))
        print("ok")
    elif command == "health":
        for key, value in ctl.health().items():
            print(f"{key}={value}")
    elif command == "screen":
        run_screen(ctl, args)
    elif command == "menu":
        run_menu(ctl, args)
    elif command == "config":
        run_config(ctl, args)
    elif command in SIMPLE:
        print(ctl.command(command, *args))
    elif command in ("step", "wait", "eval", "reg", "key", "poke", "bp",
                     "watch", "mv", "rm", "mkdir", "rmdir", "crc"):
        print(ctl.command(command, *args))
    elif command in ("reset", "disc", "tape", "machine", "boot"):
        run_media(ctl, command, args)
    elif command == "problems":
        print(ctl.problems(), end="")
    elif command == "ls":
        run_ls(ctl, args)
    elif command == "get":
        run_get(ctl, args)
    elif command == "put":
        run_put(ctl, args)
    elif command == "peek":
        run_peek(ctl, args)
    elif command == "find":
        run_find(ctl, args)
    elif command == "mem":
        run_mem(ctl, args)
    elif command == "trace" and args[:1] == ["get"]:
        sys.stdout.write(ctl.payload("trace", *args).decode("latin-1"))
    elif command == "trace":
        print(ctl.command("trace", *args))
    elif command == "dis":
        run_dis(ctl, args)
    elif command == "basic":
        run_basic(ctl, args)
    elif command == "sync":
        print(f"{sync(ctl, pathlib.Path(args[0]), args[1])} files sent")
    else:
        print(f"unknown command {command}", file=sys.stderr)
        return 2
    return 0


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--host", default=os.environ.get("ACORN_HOST",
                                                        "acorn.local"))
    parser.add_argument("--port", type=int, default=acorn_ctl.PORT)
    parser.add_argument("--password-file")
    parser.add_argument("command")
    parser.add_argument("args", nargs=argparse.REMAINDER)
    ns = parser.parse_args(argv)
    try:
        with acorn_ctl.connect(ns.host, ns.port, password(ns)) as ctl:
            return run(ctl, ns.command, ns.args)
    except acorn_ctl.CtlError as error:
        print(error, file=sys.stderr)
        return 1
    except (OSError, EOFError) as error:
        print(f"cannot reach {ns.host}:{ns.port}: {error}", file=sys.stderr)
        return 1


if __name__ == "__main__":
    sys.exit(main())
