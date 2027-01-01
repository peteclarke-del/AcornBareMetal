#!/usr/bin/env python3
"""Drive the Pi image in QEMU through its control port.

Boots the live Model B with the control port on and a password, on QEMU's
user network with the Pi's port 6500 forwarded to the host. A client checks
that a wrong password is refused, logs in, reads registers and memory,
stops the machine, steps it, sets a breakpoint that is hit, and resumes it.
The card has a disc with a !BOOT in drive 0 and autoboot on, so the machine
must reach the disc's program with no key pressed. It then runs the command
line client (card files and BASIC) and the VS Code adapter's test over the
same port.

Usage: tools/qa/qemu_ctl.py [--headless]
"""

from __future__ import annotations

import argparse
import os
import pathlib
import subprocess
import sys
import tempfile
import time
import zlib

ROOT = pathlib.Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools"))
sys.path.insert(0, str(ROOT / "tools" / "qa"))

import acorn_ctl  # noqa: E402
import qemu_common  # noqa: E402
import qemu_vnc  # noqa: E402
import run  # noqa: E402

BUILD = ROOT / "build"
CARD = BUILD / "ctl-sd.img"
PASSWORD = "correct-horse"
BOOT_DISC = "dfs_boot_opt3_80t_disc"
BOOT_MARKER = "AUTOBOOT-OK"


def login(ctl: acorn_ctl.Client, password: str) -> str:
    """Log in; the reply line, `err 11 ...` for a wrong password."""
    try:
        ctl.login(password)
    except acorn_ctl.CtlError as error:
        return f"err {error.code} {error.text}"
    return "ok"


def connect(port: int, timeout: float = 60.0) -> acorn_ctl.Client:
    """Connect, retrying while the Pi's TCP stack still refuses."""
    deadline = time.monotonic() + 60
    while True:
        try:
            ctl = acorn_ctl.Client("127.0.0.1", port, timeout=timeout)
            if ctl.ask("ping") == "ok":
                return ctl
        except (OSError, EOFError):
            if time.monotonic() > deadline:
                raise
        time.sleep(1)


def make_card(scratch: pathlib.Path) -> None:
    disc = run.resolve_assets(argparse.Namespace(
        asset_root=None, asset_index=None)).get(BOOT_DISC)
    if disc is None:
        raise RuntimeError(f"no {BOOT_DISC} in the asset index; run make "
                           "fixtures")
    qemu_common.make_card(
        CARD, scratch, args=("--drive0", disc[0]),
        config="machine = modelb\nremote = off\ncontrol = on\nfan_pin = 4\n"
               f"control_password = {PASSWORD}\n"
               "statusbar = off\npicture = stretch\n"
               "drive0 = DRIVE0.SSD\nautoboot = on\n")


def expect(what: str, ok: bool, got: str = "") -> None:
    if not ok:
        raise RuntimeError(f"{what}: {got}" if got else what)
    print(f"ok: {what}")


def files(ctl: acorn_ctl.Client) -> None:
    data = bytes((i * 7 + 1) & 0xFF for i in range(20000))
    crc = "%08X" % (zlib.crc32(data) & 0xFFFFFFFF)
    expect("mkdir", ctl.ask("mkdir SCRATCH") == "ok")
    ctl.sock.sendall(b"put SCRATCH/DATA.BIN %d %s\n" % (len(data), crc.encode()))
    expect("put accepted", ctl.line() == "ok go")
    ctl.sock.sendall(data)
    reply = ctl.line()
    expect("put checked", reply == f"ok size={len(data)} crc={crc}", reply)
    expect("stat", ctl.ask("stat SCRATCH/DATA.BIN") ==
           f"ok size={len(data)} type=f")
    reply = ctl.ask("crc SCRATCH/DATA.BIN")
    expect("crc", reply == f"ok crc={crc} size={len(data)}", reply)
    head = ctl.ask("get SCRATCH/DATA.BIN")
    expect("get header", head == f"data {len(data)}", head)
    expect("get bytes", ctl.exact(len(data) + 1) == data + b"\n")
    expect("refused path", ctl.ask("get ../x").startswith("err 10"))
    expect("rm", ctl.ask("rm SCRATCH/DATA.BIN") == "ok")
    expect("rmdir", ctl.ask("rmdir SCRATCH") == "ok")


def speed(ctl: acorn_ctl.Client) -> dict[str, str]:
    head = ctl.ask("speed")
    expect("speed header", head.startswith("data "), head)
    size = int(head.split()[1])
    text = ctl.exact(size + 1)[:size].decode()
    return dict(f.split("=", 1) for f in text.split())


def fast_forward(ctl: acorn_ctl.Client) -> None:
    """Fast forward runs more than 100% of real time and then stops.

    A host that cannot hold 50 Hz has no time to spare, so the check applies
    only when the machine ran at full speed beforehand."""
    time.sleep(1.5)
    base = int(speed(ctl)["pct"])
    expect("fast forward 4x", ctl.ask("speed fastfwd 4x") == "ok")
    best = 0
    for _ in range(20):
        time.sleep(0.5)
        best = max(best, int(speed(ctl)["pct"]))
        if best > 100:
            break
    if base >= 95:
        expect("fast forward passes real time", best > 100, str(best))
    else:
        print(f"skip: host at {base}% has no time to fast forward")
    expect("fast forward off", ctl.ask("speed fastfwd off") == "ok")
    expect("fast forward mode off", speed(ctl)["fastfwd"] == "off")


def cli(port: int, *args: str) -> str:
    """Run the command line client against the forwarded port."""
    env = dict(os.environ, ACORN_PASSWORD=PASSWORD)
    done = subprocess.run(
        [sys.executable, str(ROOT / "tools" / "acorn_remote.py"),
         "--host", "127.0.0.1", "--port", str(port), *args],
        env=env, capture_output=True, text=True, timeout=120)
    if done.returncode != 0:
        raise RuntimeError(f"acorn_remote {' '.join(args)}: "
                           f"{done.stderr.strip() or done.stdout.strip()}")
    return done.stdout


def image(ctl: acorn_ctl.Client, what: str) -> tuple[dict[str, str], bytes]:
    """One screen capture: the head's key=value words and the file."""
    head = ctl.ask(f"screen shot {what}")
    expect(f"screen shot {what}", head.startswith("data "), head)
    words = dict(w.split("=", 1) for w in head.split() if "=" in w)
    body = ctl.exact(int(head.split()[1]))
    expect(f"{what} image ends", ctl.exact(1) == b"\n")
    return words, body


def observe(ctl: acorn_ctl.Client) -> None:
    """Health, build id and screen capture of the running kernel."""
    marker = b"ACORNBUILD:"
    kernel = (qemu_vnc.BUILD / "pi-phase0-qemu" / "kernel8.img").read_bytes()
    start = kernel.index(marker) + len(marker)
    build = kernel[start:kernel.index(b"\0", start)].decode()
    health = dict(w.split("=", 1) for w in ctl.ask("health").split()[1:])
    for key in ("fields", "busiest_ms", "late_ms", "resyncs", "underruns",
                "clock_mhz", "temp_c", "throttled", "free_kb", "uptime_s", "window"):
        expect(f"health has {key}", key in health, str(health))
    expect("the build id is the kernel's", health.get("build") == build,
           f"{health.get('build')} != {build}")
    expect("hello carries the build", f"build={build} " in ctl.ask("hello"))
    words, body = image(ctl, "frame png")
    expect("a PNG frame", body[:8] == b"\x89PNG\r\n\x1a\n" and words["fmt"] == "png")
    words, body = image(ctl, "display ppm")
    expect("a display PPM", body.startswith(b"P6\n%s %s\n255\n" % (
        words["w"].encode(), words["h"].encode())))
    expect("the display is whole", len(body) == len(
        b"P6\n%s %s\n255\n" % (words["w"].encode(), words["h"].encode())) +
        int(words["w"]) * int(words["h"]) * 3)
    expect("a capture leaves the port working", ctl.ask("ping") == "ok")
    burst = ctl.screen_burst(3)
    stamps = [f for f, _ in burst]
    expect("a burst of three frames", len(burst) == 3 and
           all(b.startswith(b"P6\n") for _, b in burst), str(stamps))
    expect("a burst steps through fields", stamps == sorted(set(stamps)), str(stamps))
    expect("a burst takes consecutive fields", stamps[-1] - stamps[0] <= 6, str(stamps))
    shots = ctl.screen_burst(2, "ppm", "display")
    expect("a display burst", len(shots) == 2 and
           all(b.startswith(b"P6\n") for _, b in shots), str([f for f, _ in shots]))
    head, text = data(ctl, "log get 5")
    expect("log get answers lines", head.startswith("data ") and
           0 < len(text.splitlines()) <= 5, head)
    expect("log last has no record", ctl.ask("log last").startswith("err 7"))
    expect("hello offers log-crash", "log-crash" in ctl.ask("hello"))
    expect("hello offers screen-burst", "screen-burst" in ctl.ask("hello"))
    expect("health counts changed fields", "changed_fields=" in ctl.ask("health"))


def data(ctl: acorn_ctl.Client, command: str) -> tuple[str, str]:
    """A command that answers `data N ...`: its head and its payload."""
    head = ctl.ask(command)
    if not head.startswith("data "):
        return head, ""
    body = ctl.exact(int(head.split()[1]))
    ctl.exact(1)
    return head, body.decode("latin-1")


def log_column(ctl: acorn_ctl.Client, what: str, before: int = 0) -> int:
    """The log column is drawn, and still is after the earlier count. The
    picture is a copy of one field, so it waits for the column to be redrawn
    after the menu has closed: a band every field, a pass every ten."""
    expect("fields run before the picture", ctl.ask("wait fields 25 8000") == "ok")
    _, body = image(ctl, "display ppm")
    found = qemu_common.log_column_pixels(body)
    expect(f"the log column is drawn {what}",
           qemu_common.log_column_intact(before, found),
           f"{found} px, {before} px before")
    return found


def pages_after_apply(ctl: acorn_ctl.Client) -> None:
    """An apply that rebuilds the machine puts a note up over it, on one
    page of the display. A program that prints every field makes each field
    swap pages, so a burst sees both: neither may keep the note's last line,
    which sits under the picture and clear of the margins."""
    machine = data(ctl, "config get machine")[1].strip()
    was = data(ctl, f"config get {machine}.user_port")[1].strip() or "none"
    key = f"config set {machine}.user_port "
    expect("a staged change", ctl.ask(
        key + ("none" if was == "amx_mouse" else "amx_mouse")) == "ok")
    expect("apply rebuilds the machine", ctl.ask("config apply") == "ok")
    expect("the rebuilt machine reaches its prompt",
           ctl.ask("wait text BASIC 20000") == "ok")
    # Keys typed while the reset still runs are lost.
    expect("the prompt settles", ctl.ask("wait fields 100 20000") == "ok")
    ctl.type_text('REPEAT PRINT"A";:UNTIL 0')
    got = ctl.ask("wait text AAAAAAAA 20000")
    expect("the program fills the screen", got == "ok", got)
    bands = []
    for _, shot in ctl.screen_burst(4, "ppm", "display"):
        _, size, _, pixels = shot.split(b"\n", 3)
        w, h = (int(n) for n in size.split())
        bands.append(b"".join(
            pixels[3 * (y * w + w // 4):3 * (y * w + 3 * w // 4)]
            for y in range(h * 86 // 100, h * 92 // 100)))
    expect("no page keeps the apply note", all(b == bands[0] for b in bands),
           str([sum(1 for x in b if x) for b in bands]))
    ctl.ask("key ESCAPE 1")
    ctl.ask("key ESCAPE 0")
    expect("the change is taken back", ctl.ask(key + was) == "ok")
    expect("apply restores the machine", ctl.ask("config apply") == "ok")
    expect("the machine is back at its prompt again",
           ctl.ask("wait text BASIC 20000") == "ok")


def tooling(ctl: acorn_ctl.Client) -> None:
    """Screen text, waits, the menu and settings of the running kernel."""
    expect("hello says whether firmware files are allowed",
           " firmware=" in ctl.ask("hello"))
    head, text = data(ctl, "screen text")
    expect("screen text answers", head.startswith("data "), head)
    expect("wait fields", ctl.ask("wait fields 3 5000") == "ok")
    reply = ctl.ask("wait text ZZZZNOTHERE 300")
    expect("a wait for text that is not there times out",
           reply == "err 14 timeout", reply)
    expect("wait idle", ctl.ask("wait idle 2000") == "ok")
    head, _ = data(ctl, "menu state")
    expect("the menu starts closed", head == "data 0 open=0", head)
    expect("menu key is refused while closed",
           ctl.ask("menu key down").startswith("err 10"))
    shown = log_column(ctl, "after the login")
    expect("menu open", ctl.ask("menu open") == "ok")
    head, body = data(ctl, "menu state")
    expect("the menu is open", " open=1 " in head, head)
    expect("it starts on the main menu", body.startswith("main menu\n"), body)
    before = int(head.split("cursor=")[1].split()[0])
    expect("menu key", ctl.ask("menu key down") == "ok")
    head, _ = data(ctl, "menu state")
    expect("the cursor moved", int(head.split("cursor=")[1].split()[0]) !=
           before, head)
    expect("menu close", ctl.ask("menu close") == "ok")
    head, _ = data(ctl, "menu state")
    expect("the menu is closed again", head == "data 0 open=0", head)
    log_column(ctl, "after the menu has opened and closed", shown)
    head, picture = data(ctl, "config get picture")
    expect("config get", head.startswith("data "), head)
    expect("config set", ctl.ask("config set picture whole") == "ok")
    expect("it reads back", data(ctl, "config get picture")[1] == "whole")
    expect("config restore", ctl.ask(f"config set picture {picture}") == "ok")
    expect("config save", ctl.ask("config save") == "ok")
    time.sleep(2)
    expect("config defaults", ctl.ask("config defaults") == "ok")
    expect("config load brings the saved file back", ctl.ask("config load") == "ok")
    expect("the saved picture is back", data(ctl, "config get picture")[1] == picture)
    expect("a password is not offered",
           ctl.ask("config set control_password x").startswith("err 2"))
    expect("a bad value is refused",
           ctl.ask("config set machine zx81").startswith("err 2"))
    expect("apply with nothing changed", ctl.ask("config apply") == "ok")
    expect("the machine is back at its prompt",
           ctl.ask("wait text BASIC 20000") == "ok")
    pages_after_apply(ctl)
    head, body = data(ctl, "hw via")
    expect("hw reads both VIAs", "sysvia.ier=" in body and "uservia.acr=" in body, head)
    head, body = data(ctl, "hw paging")
    expect("hw reads the ROM select", "paging.romsel=" in body, head)
    expect("hello offers hw", "hw" in ctl.ask("hello").split("caps=")[1].split()[0].split(","))
    expect("tooling leaves the port working", ctl.ask("ping") == "ok")


def command_line(port: int, scratch: pathlib.Path) -> None:
    expect("cli status", "state=" in cli(port, "status"))
    expect("cli registers", len(cli(port, "regs").split()) >= 5)
    local = scratch / "up.bin"
    local.write_bytes(bytes(range(256)) * 20)
    cli(port, "put", str(local), "UP.DSK")
    back = scratch / "down.bin"
    cli(port, "get", "UP.DSK", str(back))
    expect("cli put and get", back.read_bytes() == local.read_bytes())
    cli(port, "rm", "UP.DSK")
    cli(port, "pause")
    listing = scratch / "hello.bas"
    listing.write_text('10 PRINT "HELLO"\n20 GOTO 10\n')
    cli(port, "basic", "put", str(listing), "--force")
    text = cli(port, "basic", "get")
    expect("cli basic round trip", 'PRINT "HELLO"' in text and "GOTO 10" in text,
           text)
    cli(port, "resume")


def autoboot(port: int) -> None:
    """The card boots its disc by itself: the program's text is on the
    Mode 7 screen, found without any key being pressed."""
    expect("autoboot is on", "autoboot=on" in cli(port, "machine", "info"))
    pattern = BOOT_MARKER.encode().hex()
    for _ in range(40):
        cli(port, "pause")
        hits = cli(port, "find", "7C00", "1000", pattern).split()
        cli(port, "resume")
        if hits:
            break
        time.sleep(1)
    expect("the disc booted with no key pressed", bool(hits))


def media(port: int, scratch: pathlib.Path) -> None:
    """Reset, a disc from the card, the trace ring and memory search."""
    image = scratch / "T.SSD"
    image.write_bytes(bytes(100 * 1024))
    cli(port, "put", str(image), "T.SSD")
    cli(port, "disc", "insert", "0", "T.SSD")
    info = cli(port, "machine", "info")
    expect("the disc is mounted", "disc0=T.SSD" in info)
    expect("the options are listed", all(k in info for k in ("picture=", "display_type=", "statusbar=", "slots=")))
    # QEMU's board is a Pi 3B at 1200 MHz, which cannot hold a stretched
    # picture: the report says what runs and what was asked, and the log says
    # why.
    expect("a refused picture reports what runs and what was asked",
           "picture=4:3" in info and "picture_wanted=stretch" in info)
    saved = scratch / "acorn.log"
    deadline = time.monotonic() + 90
    text = ""
    while time.monotonic() < deadline and "picture stretch needs" not in text:
        time.sleep(5)
        try:
            cli(port, "get", "ACORN.LOG", str(saved))
            text = saved.read_text(errors="replace")
        except (RuntimeError, OSError):
            pass
    expect("the dropped picture is in ACORN.LOG", "picture stretch needs" in text, text[-300:])
    expect("the clock and temperature are listed",
           all(k in info for k in ("clock_mhz=", "temp_c=", "throttled=0"))
           and ("fan=on" in info or "fan=off" in info))
    cli(port, "reset", "break")
    cli(port, "reset", "power")
    time.sleep(2)
    expect("the machine runs after a power reset",
           "state=running" in cli(port, "status"))
    cli(port, "disc", "eject", "0")
    expect("the disc is ejected", "disc0=T.SSD" not in cli(port, "machine", "info"))
    cli(port, "rm", "T.SSD")
    cli(port, "pause")
    cli(port, "trace", "on")
    cli(port, "resume")
    time.sleep(1)
    cli(port, "pause")
    rows = cli(port, "trace", "get", "16").split("\n")
    cli(port, "trace", "off")
    expect("the trace ring fills", len([r for r in rows if r]) == 16, str(rows))
    hits = cli(port, "find", "C000", "16384", "4C").split()
    expect("memory search finds a JMP in the OS ROM", len(hits) > 0)
    debug_tools(port)


def debug_tools(port: int) -> None:
    """The sized and filtered trace, the profile and a conditional watch, run
    on the Pi image. The machine is paused on entry and left running."""
    expect("trace size", cli(port, "trace", "size", "64").strip() == "ok")
    expect("trace range", cli(port, "trace", "range", "C000", "FFFF").strip() == "ok")
    cli(port, "trace", "on")
    cli(port, "profile", "on")
    cli(port, "resume")
    time.sleep(1)
    cli(port, "pause")
    rows = [r.split() for r in cli(port, "trace", "get", "64").split("\n") if r]
    expect("the trace keeps only the range", rows and all(int(r[0], 16) >= 0xC000 for r in rows), str(rows[:3]))
    cli(port, "trace", "off")
    cli(port, "trace", "range", "off")
    cli(port, "profile", "off")
    table = cli(port, "profile", "get", "4").strip().split("\n")
    expect("the profile counts", int(table[0].split()[0]) > 0 and len(table) == 5, str(table))
    expect("profile free", cli(port, "profile", "free").strip() == "ok")
    expect("the profile is empty after free", cli(port, "profile", "get").startswith("0 instructions"))
    cli(port, "watch", "add", "0000", "256", "rw", "if", "V>&FF")
    cli(port, "resume")
    time.sleep(1)
    expect("a watch whose condition is false never stops", "state=running" in cli(port, "status"))
    cli(port, "watch", "clear")
    cli(port, "watch", "add", "0000", "256", "rw", "if", "V<=&FF")
    for _ in range(40):
        if "state=paused" in cli(port, "status"):
            break
        time.sleep(0.25)
    expect("a watch whose condition is true stops", "state=paused" in cli(port, "status"))
    cli(port, "watch", "clear")
    expect("trace dev on", cli(port, "trace", "dev", "via", "on").strip() == "ok")
    cli(port, "resume")
    time.sleep(1)
    cli(port, "pause")
    events = [r.split() for r in cli(port, "trace", "dev", "get", "32").split("\n") if r]
    expect("device trace sees VIA writes",
           events and all(e[1] == "via" for e in events), str(events[:3]))
    expect("device trace stamps rise", [int(e[0]) for e in events] == sorted(int(e[0]) for e in events))
    expect("trace dev off", cli(port, "trace", "dev", "all", "off").strip() == "ok")
    cli(port, "resume")


def joystick(ctl: acorn_ctl.Client) -> None:
    """A stick given to the control port reads back through ADVAL."""
    expect("joy", ctl.ask("joy 1 32767 -32768 1") == "ok")
    expect("typing", ctl.ask("basic type PRINT ADVAL(1);\":\";ADVAL(2);\":\";ADVAL(0)AND3") == "ok")
    seen = ""
    for _ in range(20):
        time.sleep(1)
        text = ctl.ask("peek 7C00 1000").replace(" ", "")
        seen = bytes.fromhex(text).decode("latin-1")
        if "65520:0:1" in seen:
            break
    expect("ADVAL reads the stick", "65520:0:1" in seen, seen)
    expect("joy off", ctl.ask("joy 1 off") == "ok")


def adapter(port: int) -> None:
    """The VS Code adapter's headless test, against this machine."""
    folder = ROOT / "tools" / "vscode-debug"
    if not (folder / "node_modules").is_dir():
        print("skip: the adapter test needs `make vscode-deps`")
        return
    env = dict(os.environ, ACORN_CTL_PORT=str(port),
               ACORN_CTL_PASSWORD=PASSWORD)
    subprocess.run(["npx", "tsc", "-p", "."], cwd=folder, check=True,
                   timeout=300)
    done = subprocess.run(
        ["node", "--test", "out/test/qemu.test.js"], cwd=folder, env=env,
        capture_output=True, text=True, timeout=300)
    expect("adapter attach, step, read, disconnect", done.returncode == 0,
           done.stdout[-800:])


def drive(machine: qemu_vnc.Machine, port: int,
          scratch: pathlib.Path) -> None:
    machine.wait_for("fan: on at boot (GPIO 4)", timeout=600)
    machine.wait_for("live: BBC Model B running", timeout=600)
    machine.wait_for("control: listening", timeout=120)

    bad = connect(port)
    reply = login(bad, "wrong-password")
    expect("a wrong password is refused", reply.startswith("err 11"))
    try:
        shut = bad.ask("regs").startswith("err 11")
    except EOFError:
        shut = True  # the Pi dropped the unauthenticated connection
    expect("the machine data stays shut", shut)
    bad.close()

    ctl = connect(port)
    try:
        expect("login", login(ctl, PASSWORD) == "ok")
        expect("events on", ctl.ask("events on") == "ok")
        text = ctl.ask("regs")
        expect("registers read", len(text.split()) == 5, text)
        expect("the OS ROM is in the CPU view",
               ctl.ask("peek C000 2") not in ("", "err 3 bad address or space"))
        expect("pause", ctl.ask("pause") == "ok")
        stopped = ctl.event(60)
        expect("a stop event", stopped.startswith("! stopped reason=pause"))
        first = ctl.ask("regs")
        time.sleep(1)
        expect("the machine stays stopped", ctl.ask("regs") == first)
        expect("step", ctl.ask("step") == "ok")
        got = ctl.event(60)
        if got == "! resumed":
            got = ctl.event(60)
        expect("the step stops", got.startswith("! stopped reason=step"), got)
        expect("the registers moved", ctl.ask("regs") != first)
        expect("resume", ctl.ask("resume") == "ok")
        got = ctl.event(60)
        expect("a resume event", got == "! resumed", got)
        time.sleep(1)
        expect("the machine runs again", "state=running" in ctl.ask("status"))
        fast_forward(ctl)
        files(ctl)
        observe(ctl)
        tooling(ctl)
        joystick(ctl)
        expect("quit", ctl.ask("quit") == "ok")
    finally:
        ctl.close()
    # A paused machine runs again when the last client leaves, so one stays
    # attached while these commands pause it between command line calls.
    keep = connect(port)
    try:
        expect("keepalive login", login(keep, PASSWORD) == "ok")
        autoboot(port)
        command_line(port, scratch)
        media(port, scratch)
    finally:
        keep.close()
    adapter(port)
    machine.wait_for("gone")


def headless(args: argparse.Namespace) -> None:
    """A Pi with no display: the kernel runs on, says so, and the control
    port and the remote display work. QEMU's board always has a frame buffer,
    so `nofb=1` on the kernel command line stands in for the missing one."""
    port = qemu_vnc.free_port()
    vnc_port = qemu_vnc.free_port()
    os.environ["QEMU_CTL_PORT"] = str(port)
    os.environ["QEMU_EXTRA"] = "-append nofb=1"
    qemu_vnc.CARD = CARD
    qemu_vnc.SERIAL = BUILD / "ctl-serial.log"
    with tempfile.TemporaryDirectory() as scratch:
        qemu_common.make_card(
            CARD, pathlib.Path(scratch),
            config="machine = modelb\nremote = on\ncontrol = on\n"
                   f"remote_password = {qemu_vnc.PASSWORD}\n"
                   f"control_password = {PASSWORD}\nstatusbar = off\n")
        machine = qemu_vnc.Machine(args.headless, vnc_port,
                                   pathlib.Path(scratch) / "monitor")
        try:
            machine.wait_for("screen: no frame buffer; running headless",
                             timeout=600)
            machine.wait_for("live: BBC Model B running, headless", timeout=600)
            machine.wait_for("control: listening", timeout=120)
            ctl = connect(port)
            try:
                expect("login", login(ctl, PASSWORD) == "ok")
                expect("ping", ctl.ask("ping") == "ok")
                def window() -> int:
                    return int(dict(w.split("=", 1) for w in
                                    ctl.ask("health").split()[1:])["window"])

                first = window()
                deadline = time.monotonic() + 300
                while window() == first and time.monotonic() < deadline:
                    time.sleep(2)
                expect("the machine runs with no screen", window() > first,
                       f"window stays at {first}")
                expect("a frame is still captured",
                       image(ctl, "frame png")[1][:4] == b"\x89PNG")
            finally:
                ctl.close()
            viewer = qemu_vnc.login(vnc_port, qemu_vnc.PASSWORD)
            try:
                qemu_vnc.wait_screen(viewer, "the MOS banner",
                                     lambda c: qemu_vnc.share(c, 0xFFFFFF) > 0.002)
            finally:
                viewer.close()
        finally:
            machine.stop()
            os.environ.pop("QEMU_EXTRA", None)
    print("ctl headless: PASS")


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--headless", action="store_true",
                        help="run QEMU without a window")
    args = parser.parse_args(argv)

    port = qemu_vnc.free_port()
    os.environ["QEMU_CTL_PORT"] = str(port)
    qemu_vnc.CARD = CARD
    qemu_vnc.SERIAL = BUILD / "ctl-serial.log"
    with tempfile.TemporaryDirectory() as scratch:
        make_card(pathlib.Path(scratch))
        machine = qemu_vnc.Machine(args.headless, qemu_vnc.free_port(),
                                   pathlib.Path(scratch) / "monitor")
        try:
            drive(machine, port, pathlib.Path(scratch))
        except (RuntimeError, OSError, EOFError) as error:
            print(f"FAIL: {error}")
            return 1
        finally:
            machine.stop()
    print("ctl: PASS")
    try:
        headless(args)
    except (RuntimeError, OSError, EOFError) as error:
        print(f"FAIL: {error}")
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
