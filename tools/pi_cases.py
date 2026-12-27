"""The checks pi_test.py runs. Each takes a pi_suite.Run and raises
Failure or SkipCase."""

from __future__ import annotations

import pathlib
import time
import sys

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent))

import acorn_ctl  # noqa: E402
import make_mmb  # noqa: E402
import make_tapes  # noqa: E402
from pi_suite import Case, Failure, Run, SkipCase  # noqa: E402

MACHINES = ("modelb", "bplus", "master128", "electron")
PROMPT_MS = 20000
STEADY_SECONDS = 60
STEADY_FIELDS_PER_5S = 245


def has_system_rom(run: Run, machine: str) -> bool:
    """Whether the card holds the machine's system ROM, by name."""
    wanted = run.ctl.config_get(f"{machine}.system_rom").rsplit("/", 1)[-1].lower()
    if not wanted:
        return False
    folder = run.ctl.config_get("rom_folder") or "roms"
    pending, depth = [folder], 0
    while pending and depth < 3:
        following = []
        for path in pending:
            try:
                entries = run.ctl.ls(path)
            except acorn_ctl.CtlError:
                continue
            for name, _size, is_dir in entries:
                if is_dir:
                    following.append(f"{path}/{name}")
                elif name.lower() == wanted:
                    return True
        pending, depth = following, depth + 1
    return False


def machines_with_roms(run: Run) -> list[str]:
    return [m for m in MACHINES if has_system_rom(run, m)]


def start_machine(run: Run, machine: str) -> None:
    """Switch to a machine and wait for BASIC's prompt."""
    if run.ctl.config_get("machine") != machine:
        run.setting("machine", machine)
    # Applying builds the machine again, so an earlier case's screen is gone.
    run.ctl.config_apply()
    run.ctl.wait_text("BASIC", PROMPT_MS)
    run.ctl.wait_text(">", PROMPT_MS)
    run.ctl.wait_idle(2000)


def boot_case(machine: str) -> Case:
    def case(run: Run) -> None:
        if not has_system_rom(run, machine):
            raise SkipCase("no system ROM on the card")
        start_machine(run, machine)
        text = run.ctl.screen_text()
        run.expect(">" in text, f"no prompt on screen:\n{text}")
    return case


def basic_line(run: Run) -> None:
    run.ctl.wait_text("BASIC", PROMPT_MS)
    run.ctl.type_text("PRINT 6*7+100")
    run.ctl.wait_text("142", 5000)


def pick_bbc(run: Run) -> str:
    """A BBC with a disc filing system: the Model B or the B+."""
    for machine in ("modelb", "bplus"):
        if has_system_rom(run, machine):
            return machine
    raise SkipCase("no Model B or B+ ROMs on the card")


def disc_cat(run: Run) -> None:
    start_machine(run, pick_bbc(run))
    image = make_mmb.dfs_disc("PITEST", [("$.HELLO", 0x1900, 0x1900, b"x" * 300)])
    path = run.send("test.ssd", image)
    run.ctl.disc_insert(0, path, read_only=True)
    run.ctl.type_text("*CAT")
    run.ctl.wait_text("PITEST", 5000)
    run.ctl.wait_text("HELLO", 5000)
    run.ctl.disc_eject(0)


def tape_load(run: Run) -> None:
    start_machine(run, pick_bbc(run))
    program = make_tapes.hello_program("PITEST TAPE")
    blocks = make_tapes.cfs_blocks("HELLO", 0xFFFF1900, 0xFFFF801F, program)
    path = run.send("hello.uef", make_tapes.uef(blocks))
    run.ctl.tape_insert(path)
    run.ctl.type_text("*TAPE")
    run.ctl.type_text('CHAIN "HELLO"')
    run.ctl.wait_text("PITEST TAPE", 60000)
    run.ctl.tape_eject()


def steady(run: Run) -> None:
    """Sixty seconds at 50 Hz: no resyncs, no underruns."""
    first = run.ctl.health()
    for key in ("resyncs", "underruns", "fields"):
        if key not in first:
            raise SkipCase(f"health has no {key}")
    for i, h in enumerate(run.ctl.health_windows(STEADY_SECONDS + 5)):
        if i == 0:
            # The window open at the start may hold the last case's switch.
            continue
        run.expect(int(h["fields"]) >= STEADY_FIELDS_PER_5S,
                   f"only {h['fields']} fields in 5 s")
        run.expect(int(h["resyncs"]) == 0, f"resyncs {h['resyncs']}")
        run.expect(int(h["underruns"]) == 0, f"underruns {h['underruns']}")


def bars(ppm: bytes, run_length: int = 200) -> int:
    """Rows of an image with a long run of one lit colour: the menu's title
    and cursor bars have them, a machine's picture at its prompt does not."""
    _magic, size, _depth, body = ppm.split(b"\n", 3)
    w, h = (int(v) for v in size.split())
    count = 0
    for y in range(h):
        row = body[y * w * 3:(y + 1) * w * 3]
        length = 0
        for x in range(0, len(row), 3):
            lit = max(row[x:x + 3]) > 40
            same = x > 0 and row[x:x + 3] == row[x - 3:x]
            length = length + 1 if lit and same else int(lit)
            if length >= run_length:
                count += 1
                break
    return count


def menu_open_close(run: Run) -> None:
    """The menu opens and closes, and leaves nothing of itself on the display."""
    start_machine(run, run.ctl.config_get("machine") or "modelb")
    before = bars(run.ctl.screen_shot("display", "ppm"))
    run.ctl.menu_open()
    state = run.ctl.menu_state()
    run.expect(state["open"] is True and len(state["rows"]) > 0,  # type: ignore[arg-type]
               "the menu did not open")
    run.ctl.menu_close()
    run.expect(run.ctl.menu_state()["open"] is False, "the menu did not close")
    time.sleep(0.5)
    after = bars(run.ctl.screen_shot("display", "ppm"))
    run.expect(after <= before, f"{after - before} rows of the menu are still on the display")


def screenshot(run: Run) -> None:
    """The prompt as an image: mostly black with some white text."""
    start_machine(run, run.ctl.config_get("machine") or "modelb")
    data = run.ctl.screen_shot("frame", "ppm")
    magic, size, _depth, body = data.split(b"\n", 3)
    run.expect(magic == b"P6", "not a PPM")
    w, h = (int(v) for v in size.split())
    run.expect(len(body) == w * h * 3, "short image")
    pixels = len(body) // 3
    white = sum(1 for i in range(0, len(body), 3 * 7)
                if body[i] > 200 and body[i + 1] > 200 and body[i + 2] > 200)
    sampled = pixels // 7
    run.expect(0 < white < sampled * 0.2, f"{white} of {sampled} sampled pixels are white")
    black = sum(1 for i in range(0, len(body), 3 * 7)
                if body[i] < 40 and body[i + 1] < 40 and body[i + 2] < 40)
    run.expect(black > sampled * 0.7, "the picture is not mostly black")


def quick() -> list[tuple[str, Case]]:
    cases: list[tuple[str, Case]] = [(f"boot_{m}", boot_case(m)) for m in MACHINES]
    cases += [("basic_line", basic_line), ("disc_cat", disc_cat),
              ("tape_load", tape_load), ("screenshot", screenshot),
              ("menu_open_close", menu_open_close), ("steady_60s", steady)]
    return cases


def first_machine(run: Run, wanted: tuple[str, ...]) -> str:
    for machine in wanted:
        if has_system_rom(run, machine):
            return machine
    raise SkipCase(f"no ROMs for {' or '.join(wanted)}")


TUBE_ROMS = ("roms/Tube/6502.rom", "roms/TUBE6502.ROM")


def tube_rom_on_card(run: Run, configured: str) -> str | None:
    """The 6502 client ROM to use: the configured one, else a usual name."""
    for rom in ((configured,) if configured else TUBE_ROMS):
        folder, _, name = rom.rpartition("/")
        try:
            names = {n.lower() for n, _s, _d in run.ctl.ls(folder)}
        except acorn_ctl.CtlError:
            continue
        if name.lower() in names:
            return rom
    return None


def tube_65c02(run: Run) -> None:
    """A 65C02 second processor: BASIC on the Tube starts its PAGE at &800."""
    machine = first_machine(run, ("master128", "modelb", "bplus"))
    rom = tube_rom_on_card(run, run.ctl.config_get(f"{machine}.tube_rom"))
    if rom is None:
        raise SkipCase("no Tube client ROM on the card")
    run.setting(f"{machine}.tube_rom", rom)
    run.setting("machine", machine)
    try:
        run.setting(f"{machine}.tube", "65c02")
    except acorn_ctl.CtlError as error:
        raise SkipCase(f"the Tube is not offered: {error}") from error
    run.ctl.config_apply()
    run.ctl.wait_text("BASIC", PROMPT_MS)
    run.ctl.wait_idle(2000)
    run.ctl.type_text("PRINT ~PAGE")
    run.ctl.wait_text("800", 5000)


def music5000(run: Run) -> None:
    """A write to the synth's register RAM in a JIM page reads back."""
    machine = first_machine(run, ("modelb", "bplus", "master128"))
    run.setting("machine", machine)
    try:
        run.setting(f"{machine}.bus_music5000", "on")
    except acorn_ctl.CtlError as error:
        raise SkipCase(f"the Music 5000 is not offered: {error}") from error
    run.ctl.config_apply()
    run.ctl.wait_text("BASIC", PROMPT_MS)
    run.ctl.pause_now()
    try:
        run.ctl.poke("FCFF", bytes([0x3E]))
        run.ctl.poke("FD10", bytes([0xA5]))
        got = run.ctl.peek("FD10", 1)
        run.expect(got == bytes([0xA5]), f"wrote A5 to &3E10, read {got.hex()}")
    finally:
        run.ctl.resume_quiet()


def picture_modes(run: Run) -> None:
    """Each picture size draws, and none of them costs the 50 Hz."""
    start_machine(run, run.ctl.config_get("machine") or "modelb")
    before = run.ctl.health()
    shots = {}
    for mode in ("4:3", "stretch", "whole"):
        run.setting("picture", mode)
        run.ctl.wait_fields(3, 2000)
        try:
            shots[mode] = run.ctl.screen_shot("display", "ppm")
        except acorn_ctl.CtlError as error:
            raise SkipCase(f"no display capture: {error}") from error
    run.expect(len({hash(v) for v in shots.values()}) > 1,
               "the three picture sizes drew the same image")
    after = run.ctl.health()
    for key in ("resyncs", "underruns"):
        run.expect(after.get(key) == before.get(key),
                   f"{key} went from {before.get(key)} to {after.get(key)}")


def full() -> list[tuple[str, Case]]:
    return quick() + [("tube_65c02", tube_65c02), ("music5000", music5000),
                      ("picture_modes", picture_modes)]
