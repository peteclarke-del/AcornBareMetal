#!/usr/bin/env python3
"""Build a bootable SD card for the Pi and optionally write it to a device.

The card boots a Pi 3B+, Pi 4 and Pi 5 or 500. It holds the Raspberry Pi
firmware for all three, the emulator kernel for each (kernel8.img,
kernel8-rpi4.img, kernel_2712.img), the Pi 4 ARM stub, config.txt with a
section per board, cmdline.txt, the ROMs (from the asset index, a folder, or
NAME=PATH pairs), an optional config/acorn.ini and any disc images. The result is a partitioned
FAT32 image; with --device it is also written to an SD card.

The MMB container mmc/BEEB.MMB is added by default (--mmb FILE names another,
--no-mmb leaves it out) as software/mmc/BEEB.MMB, with the MMFS ROMs and a
configuration that mounts it. It writes a ROM section for each machine whose
MMFS ROM is present, and those sections replace the default ROM set of that
machine: the sideways slots hold only what the section names.

The firmware comes from --firmware DIR, else from build/firmware/, which is
filled once from the raspberrypi/firmware repository at the revision pinned
in external/circle/boot/Makefile; the ARM stub is built from Circle's source.
A board's kernel is built only when it is missing or older than what it is
built from (src/, the build script, that board's Circle libraries);
--rebuild builds it anyway, and --no-build uses the images already built.
--kernel, --kernel-pi4 or --kernel-pi5 name kernels to use instead; a card
then boots only the boards whose kernel was named.

With --device, the questions and the confirmation come first and the build
after, so nothing long runs before the card is agreed.

Usage:
  tools/make_card.py [--image build/acorn-card.img] [--size-mb 512]
      [--firmware DIR] [--no-build | --rebuild]
      [--kernel FILE] [--kernel-pi4 FILE] [--kernel-pi5 FILE]
      [--roms DIR] [--rom OS12.ROM=PATH] [--rom-tree DIR | --no-rom-tree]
      [--asset-index FILE]
      [--machine modelb|bplus|master128|electron] [--remote on|off]
      [--status-bar off|on|activity] [--fan-pin GPIO [--fan-on C --fan-off C]]
      [--pi-clock standard|mild|medium|high [--pi-clock-risk-accepted]]


      [--case NAME]
      [--remote-password PW | --remote-password-file FILE] [--hostname NAME] [--no-prompt]
      [--ip A.B.C.D --netmask A.B.C.D --gateway A.B.C.D --dns A.B.C.D]
      [--link auto|ethernet|wifi] [--net-wait [SECONDS]]
      [--ntp on|off] [--ntp-server NAME[:PORT]] [--timezone=MINUTES|uk]
      [--control-password-file FILE [--control-firmware]
       [--control-evict-seconds N]]
      [--wifi-ssid NAME --wifi-country CC
       (--wifi-pass PASSPHRASE | --wifi-pass-file FILE) --wifi-firmware DIR]
      [--config FILE] [--disc PATH]... [--drive0 PATH] [--drive1 PATH]
      [--boot-disc PATH] [--mmb FILE | --no-mmb]
      [--with PART]... [--with-file PART=PATH]...
  tools/make_card.py --list-parts
  tools/make_card.py --list
  tools/make_card.py --device /dev/sdX [--yes] [--force-large]
      (builds as you, then runs sudo for the write alone)
  tools/make_card.py --write-image IMAGE --device /dev/sdX   (as root)
"""

from __future__ import annotations

import argparse
import atexit
import getpass
import hashlib
import http.client
import json
import os
import pathlib
import re
import shutil
import signal
import subprocess
import sys
import tempfile
import urllib.error
import urllib.request
import zipfile

ROOT = pathlib.Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / "tools"))
sys.path.insert(0, str(ROOT / "tools" / "qa"))

import case_presets  # noqa: E402
import fat_image  # noqa: E402
import gen_romcat  # noqa: E402
import make_sd  # noqa: E402
import parts  # noqa: E402
import run  # noqa: E402
import wifi_firmware  # noqa: E402

CIRCLE_MAKEFILE = ROOT / "external" / "circle" / "boot" / "Makefile"
DEFAULT_REVISION = "0641c5bf25d185d5bf25d8dcafd1da6dc8fdbf68"
FIRMWARE_URL = "https://github.com/raspberrypi/firmware/raw/{rev}/boot/{name}"
# Boot files by board: the Pi 3 and earlier use bootcode.bin, start.elf and
# fixup.dat, the Pi 4 start4.elf and fixup4.dat with its device trees, and the
# Pi 5 and 500 boot from the EEPROM and need only their device trees and the
# overlay Circle's own card uses.
FIRMWARE_FILES = ["bootcode.bin", "start.elf", "fixup.dat",
                  "start4.elf", "fixup4.dat",
                  "bcm2711-rpi-4-b.dtb", "bcm2711-rpi-400.dtb",
                  "bcm2712-rpi-5-b.dtb", "bcm2712d0-rpi-5-b.dtb",
                  "bcm2712-rpi-500.dtb", "overlays/bcm2712d0.dtbo"]
# Not in the firmware repository; built from Circle's armstub8.S.
ARMSTUB = "armstub8-rpi4.bin"
ARMSTUB_SOURCE = ROOT / "external" / "circle" / "boot" / "armstub" / "armstub8.S"
FIRMWARE_CACHE = ROOT / "build" / "firmware"
ROM_TREE = ROOT / "roms"
SOFTWARE = "software"
DISC_FOLDER = f"{SOFTWARE}/discs"
TAPE_FOLDER = f"{SOFTWARE}/tapes"
MMB_CARD_PATH = f"{SOFTWARE}/mmc/BEEB.MMB"
CARD_README = ROOT / "tools" / "card_readme.txt"
PLAN9_LICENCE = ROOT / "tools" / "licence_plan9.txt"
MMB_DEFAULT = ROOT / "mmc" / "BEEB.MMB"
# Board, image name on the card, where the build leaves it.
KERNELS = {
    "pi3": "kernel8.img",
    "pi4": "kernel8-rpi4.img",
    "pi5": "kernel_2712.img",
}
KERNEL_BUILT = {b: ROOT / "build" / f"pi-phase0-{b}" / n
                for b, n in KERNELS.items()}
TOOLCHAIN = pathlib.Path.home() / "aarch64-toolchain" / "bin"

# Modelled on Circle's boot/config64.txt, with the picture mode added. HDMI is
# driven whether or not a display answers: the kernel stops without a frame
# buffer, and a board behind an HDMI switch or with no display must still boot
# for the remote viewer and the control port. The
# firmware reads the section for the board it runs on; a Pi 500 matches [pi5].
CONFIG_HEAD = """arm_64bit=1
kernel_address=0x80000
initial_turbo=0
hdmi_force_hotplug=1
hdmi_group=1
hdmi_mode=19
disable_overscan=1
"""
CONFIG_SECTIONS = {
    "pi3": """
[pi3]
kernel=kernel8.img

[pi3+]
kernel=kernel8.img
# The firmware holds a 3B+ at 1.2 GHz from 60 C; the kernel's own limit is
# socmaxtemp in cmdline.txt.
temp_soft_limit=70
""",
    "pi4": """
[pi4]
armstub=armstub8-rpi4.bin
kernel=kernel8-rpi4.img
""",
    "pi5": """
[pi5]
kernel=kernel_2712.img

[pi500]
kernel=kernel_2712.img
""",
}


# Pi clock: the board's ARM clock, raised in config.txt. Each step lists the
# lines for one firmware section; a board with no entry for a step uses its
# highest defined one. No step sets force_turbo or touches the thermal limit.
# A Pi 400 also matches [pi4], so its section comes after and overrides it.
PI_CLOCK_STEPS = ("standard", "mild", "medium", "high")
PI_CLOCK = {
    "pi3+": {
        "mild": ["arm_freq=1450", "over_voltage=2"],
        "medium": ["arm_freq=1500", "over_voltage=4"],
    },
    "pi4": {
        "mild": ["arm_boost=1"],
        "medium": ["arm_freq=1900", "over_voltage_delta=25000"],
        "high": ["arm_freq=2000", "over_voltage_delta=50000"],
    },
    "pi400": {
        "mild": ["arm_freq=1900", "over_voltage_delta=25000"],
        "medium": ["arm_freq=2000", "over_voltage_delta=50000"],
        "high": ["arm_freq=2100", "over_voltage_delta=75000"],
    },
    "pi5": {
        "mild": ["arm_freq=2600", "over_voltage_delta=30000"],
        "medium": ["arm_freq=2800", "over_voltage_delta=50000"],
    },
}
PI_CLOCK["pi500"] = PI_CLOCK["pi5"]
# Firmware sections written for each kernel board.
PI_CLOCK_SECTIONS = {
    "pi3": ("pi3+",), "pi4": ("pi4", "pi400"), "pi5": ("pi5", "pi500"),
}


def pi_clock_lines(section: str, step: str) -> list[str]:
    """Lines for a section at a step, clamped to its highest defined step."""
    steps = PI_CLOCK.get(section, {})
    for name in reversed(PI_CLOCK_STEPS[:PI_CLOCK_STEPS.index(step) + 1]):
        if name in steps:
            return steps[name]
    return []


def clock_block(section: str, step: str) -> list[str]:
    lines = pi_clock_lines(section, step)
    return [f"# Pi clock step: {step}"] + lines if lines else []


def with_pi_clock(block: str, board: str, step: str) -> str:
    """Add the step's lines to the end of each of the board's sections."""
    if step == "standard":
        return block
    chunks = [c.strip("\n") for c in block.split("\n\n") if c.strip()]
    done = set()
    for i, chunk in enumerate(chunks):
        section = chunk.splitlines()[0].strip("[]")
        if section in PI_CLOCK_SECTIONS[board]:
            done.add(section)
            chunks[i] = "\n".join([chunk] + clock_block(section, step))
    for section in PI_CLOCK_SECTIONS[board]:
        extra = clock_block(section, step)
        if section not in done and extra:
            chunks.append("\n".join([f"[{section}]"] + extra))
    return "\n" + "\n\n".join(chunks) + "\n"


def config_txt(boards: list[str], step: str = "standard",
               case: str | None = None) -> str:
    if step not in PI_CLOCK_STEPS:
        raise ValueError(f"unknown Pi clock step {step!r}")
    hold = case_presets.BOOT_HOLD.get(case or "")
    held = f"gpio={hold}=op,dh\n" if hold is not None else ""
    return (CONFIG_HEAD + "".join(with_pi_clock(CONFIG_SECTIONS[b], b, step)
                                  for b in KERNELS if b in boards)
            + "\n[all]\n" + held)


# socmaxtemp is the SoC temperature above which Circle drops the ARM to its
# minimum clock, which it leaves at 3 C below. The default is 60 C and Circle
# allows 40 to 78. The firmware itself throttles from 80 C on a Pi 4 and Pi 5
# (the hard limit is 85), so 78 keeps Circle's step ahead of it, and a
# sleeping core 0 keeps a board well under it with an ordinary machine.
CMDLINE_TXT = "width=1280 height=720 socmaxtemp=78\n"

MACHINE_ROM = {"modelb": "OS12.ROM", "bplus": "BPOS2.ROM",
               "master128": "MOS320.ROM", "electron": "ELECTRON.ROM"}
MAX_DEVICE_BYTES = 256 * 1000 ** 3
BLOCK = 4 * 1024 * 1024


class CardError(Exception):
    """A problem to report to the user without a traceback."""


# Firmware

PROGRESS_JSON = False


def emit(kind: str, value: object) -> None:
    """One JSON event line for a front end, when --progress-json is given.
    The leading carriage return ends any percentage printed without a
    newline, so a reader splits lines on either."""
    if PROGRESS_JSON:
        print("\r" + json.dumps({"type": kind, "value": value}), flush=True)


def run_step(command: list[str], **kwargs) -> int:
    """Run a build command; with --progress-json its output is passed on
    through our stdout so a front end can show it."""
    if not PROGRESS_JSON:
        return subprocess.run(command, **kwargs).returncode
    proc = subprocess.Popen(command, stdout=subprocess.PIPE,
                            stderr=subprocess.STDOUT, text=True, **kwargs)
    try:
        for line in proc.stdout:
            print(line, end="", flush=True)
    finally:
        proc.stdout.close()
        if proc.poll() is None:
            proc.terminate()
        proc.wait()
    return proc.returncode


def firmware_revision() -> str:
    try:
        text = CIRCLE_MAKEFILE.read_text(encoding="utf-8")
    except OSError:
        return DEFAULT_REVISION
    match = re.search(r"^FIRMWARE\s*\?=\s*([0-9a-f]{40})\s*$", text, re.M)
    return match.group(1) if match else DEFAULT_REVISION


def fetch_firmware(cache: pathlib.Path) -> None:
    """Download the boot files into cache, again when the pinned revision
    has changed."""
    revision = firmware_revision()
    cache.mkdir(parents=True, exist_ok=True)
    stamp = cache / "REVISION"
    current = stamp.read_text().strip() if stamp.is_file() else ""
    for name in FIRMWARE_FILES:
        target = cache / name
        if (current == revision and target.is_file()
                and target.stat().st_size > 0):
            continue
        url = FIRMWARE_URL.format(rev=revision, name=name)
        print(f"fetching {url}")
        try:
            with urllib.request.urlopen(url, timeout=60) as reply:
                data = reply.read()
        except (urllib.error.URLError, OSError,
                http.client.HTTPException) as exc:
            raise CardError(
                f"cannot download {name}: {exc}\nGet bootcode.bin, start.elf "
                "and fixup.dat from github.com/raspberrypi/firmware (boot/) "
                "and pass the folder with --firmware") from exc
        if not data:
            raise CardError(f"{url}: empty reply")
        target.parent.mkdir(parents=True, exist_ok=True)
        partial = target.with_suffix(target.suffix + ".part")
        partial.write_bytes(data)
        partial.replace(target)
    stamp.write_text(revision + "\n")


def build_armstub(target: pathlib.Path) -> None:
    """Assemble Circle's Pi 4 ARM stub into target."""
    env = dict(os.environ)
    if TOOLCHAIN.is_dir():
        env["PATH"] = f"{TOOLCHAIN}{os.pathsep}{env.get('PATH', '')}"
    prefix = env.get("PREFIX64", "aarch64-none-elf-")
    if shutil.which(f"{prefix}gcc", path=env["PATH"]) is None:
        raise CardError(f"{prefix}gcc not found; cannot build {ARMSTUB}. "
                        f"Put a built {ARMSTUB} in the --firmware folder")
    with tempfile.TemporaryDirectory() as work:
        obj = pathlib.Path(work) / "armstub.o"
        elf = pathlib.Path(work) / "armstub.elf"
        steps = [[f"{prefix}gcc", "-DGIC=1", "-o", str(obj), "-c",
                  str(ARMSTUB_SOURCE)],
                 [f"{prefix}ld", "--section-start=.text=0", "-o", str(elf),
                  str(obj)],
                 [f"{prefix}objcopy", str(elf), "-O", "binary", str(target)]]
        for step in steps:
            if subprocess.run(step, env=env).returncode != 0:
                raise CardError(f"{step[0]} failed building {ARMSTUB}")


def firmware_files(folder: pathlib.Path | None) -> list[tuple[str, pathlib.Path]]:
    if folder is None:
        fetch_firmware(FIRMWARE_CACHE)
        folder = FIRMWARE_CACHE
    found = []
    for name in FIRMWARE_FILES:
        path = folder / name
        if not path.is_file():
            raise CardError(f"{folder}: {name} not found")
        found.append((name, path))
    stub = folder / ARMSTUB
    if not stub.is_file():
        if folder != FIRMWARE_CACHE:
            raise CardError(f"{folder}: {ARMSTUB} not found")
        build_armstub(stub)
    found.append((ARMSTUB, stub))
    return found


# Kernels



# What a board kernel is built from, besides that board's Circle tree.
KERNEL_INPUTS = ("src", "test/cpu/klaus2m5", "tools/build_pi_phase0.sh")
CIRCLE_INPUTS = ("Config.mk", "lib/libcircle.a", "addon/wlan/libwlan.a",
                 "addon/wlan/hostap/wpa_supplicant/libwpa_supplicant.a")


def newest_input(board: str) -> float:
    newest = 0.0
    for name in KERNEL_INPUTS:
        path = ROOT / name
        paths = path.rglob("*") if path.is_dir() else [path]
        for item in paths:
            if item.is_file():
                newest = max(newest, item.stat().st_mtime)
    circle = ROOT / "build" / f"circle-{board}"
    for name in CIRCLE_INPUTS:
        item = circle / name
        if item.is_file():
            newest = max(newest, item.stat().st_mtime)
    return newest


def kernel_current(board: str) -> bool:
    """Whether the board's built kernel is newer than everything it is
    built from."""
    built = KERNEL_BUILT[board]
    return built.is_file() and built.stat().st_mtime >= newest_input(board)


def build_kernel(board: str) -> pathlib.Path:
    emit("step", f"kernel {board}")
    env = dict(os.environ)
    if TOOLCHAIN.is_dir():
        env["PATH"] = f"{TOOLCHAIN}{os.pathsep}{env.get('PATH', '')}"
    circle = ROOT / "build" / f"circle-{board}"
    steps = []
    if not (circle / "lib" / "libcircle.a").is_file():
        steps.append(["tools/build_circle.sh", board])
    steps.append(["tools/build_pi_phase0.sh", f"build/circle-{board}"])
    for step in steps:
        print("running", " ".join(step))
        if run_step(step, cwd=ROOT, env=env) != 0:
            raise CardError(f"{' '.join(step)} failed")
    built = KERNEL_BUILT[board]
    if not built.is_file():
        raise CardError(f"{built} was not produced")
    return built


def choose_kernels(args: argparse.Namespace) -> dict[str, pathlib.Path]:
    """Board -> kernel image. Kernels named on the command line are the only
    ones used; otherwise there is one for each board, built unless
    --no-build."""
    given = {"pi3": args.kernel, "pi4": args.kernel_pi4,
             "pi5": args.kernel_pi5}
    chosen = {b: k for b, k in given.items() if k}
    if not chosen:
        for board in KERNELS:
            built = KERNEL_BUILT[board]
            if args.no_build:
                chosen[board] = built
            elif not args.rebuild and kernel_current(board):
                print(f"{board} kernel is up to date: {built}")
                chosen[board] = built
            else:
                chosen[board] = build_kernel(board)
    for board, kernel in chosen.items():
        if not kernel.is_file():
            raise CardError(f"{kernel}: {board} kernel not found")
    return chosen


# ROMs and discs

def find_roms(args: argparse.Namespace) -> dict[str, pathlib.Path]:
    """Return card name -> source for every ROM available."""
    roms: dict[str, pathlib.Path] = {}
    if args.roms:
        folder = pathlib.Path(args.roms)
        if not folder.is_dir():
            raise CardError(f"{folder}: not a folder")
        names = {p.name.upper(): p for p in folder.iterdir() if p.is_file()}
        for _, card_name, _ in make_sd.CARD_ROMS:
            if card_name in names:
                roms[card_name] = names[card_name]
    else:
        assets = run.resolve_assets(args)
        for asset, card_name, _ in make_sd.CARD_ROMS:
            if asset in assets and pathlib.Path(assets[asset][0]).is_file():
                roms[card_name] = pathlib.Path(assets[asset][0])
    for spec in args.rom:
        name, sep, path = spec.partition("=")
        if not sep or not name or not path:
            raise CardError(f"--rom {spec}: expected NAME=PATH")
        source = pathlib.Path(path)
        if not source.is_file():
            raise CardError(f"--rom {spec}: no such file")
        fat_image.short_name(name)
        roms[name.upper()] = source
    return roms


TUBE_ZIP = re.compile(r"bbc_tube_[a-z0-9_]+\.zip", re.IGNORECASE)


def tube_zip_roms(archive: pathlib.Path,
                  scratch: pathlib.Path) -> list[pathlib.Path]:
    """The ROM members of a MAME Tube set, written flat into scratch/<set>/
    and returned. Members the menu cannot index and unsafe names are left out."""
    target = scratch / archive.stem
    out = []
    with zipfile.ZipFile(archive) as zf:
        for info in zf.infolist():
            leaf = pathlib.PurePosixPath(info.filename).name
            if (info.is_dir() or not leaf or leaf.startswith(".")
                    or info.file_size not in gen_romcat.SIZES
                    or not gen_romcat.rom_name(leaf)):
                continue
            target.mkdir(parents=True, exist_ok=True)
            (target / leaf).write_bytes(zf.read(info))
            out.append(target / leaf)
    return out


def tree_roms(tree: pathlib.Path, boot: dict[str, pathlib.Path],
              scratch: pathlib.Path | None = None
              ) -> list[tuple[str, pathlib.Path]]:
    """ROM images in a tree sorted into the menu's machine folders ("BBC B",
    "Electron", "ALL" and so on), as (card path, source). They are laid out
    under roms/ with the same folders, which is how the menu tells which
    machine a ROM is for. Images the card already holds as boot ROMs are
    left out, so the menu does not list them twice. With a scratch folder,
    the Tube ROM sets (bbc_tube_*.zip) are unpacked there and laid out under
    a folder named for the set, beside the zip."""
    if not tree.is_dir():
        raise CardError(f"{tree}: not a folder")
    held = {hashlib.sha256(p.read_bytes()).digest() for p in boot.values()}
    found = []
    unpacked = set(held)
    for path in sorted(tree.rglob("*")):
        rel = path.relative_to(tree)
        if (scratch is not None and path.is_file() and len(rel.parts) >= 2
                and rel.parts[0].lower() in gen_romcat.FOLDERS
                and TUBE_ZIP.fullmatch(path.name)):
            for member in tube_zip_roms(path, scratch):
                digest = hashlib.sha256(member.read_bytes()).digest()
                if digest not in unpacked:
                    unpacked.add(digest)
                    folder = "/".join(rel.parts[:-1])
                    found.append((f"roms/{folder}/{path.stem}/{member.name}",
                                  member))
            continue
        if (not path.is_file() or len(rel.parts) < 2
                or rel.parts[0].lower() not in gen_romcat.FOLDERS
                or any(part.startswith(".") for part in rel.parts)
                or not gen_romcat.rom_name(path.name)
                or path.stat().st_size not in gen_romcat.SIZES):
            continue
        if hashlib.sha256(path.read_bytes()).digest() in held:
            continue
        found.append(("roms/" + "/".join(rel.parts), path))
    return found


# Optional parts the user asked for with --with. A part that cannot be made
# is skipped with a message and the card is built without it.
MASTERSD_CARD_PATH = "roms/BBC Master/MASTERSD.ROM"


def mastersd_rom(given: pathlib.Path | None) -> bytes:
    """The MasterSD ROM image: the file the user points at, else built from
    the pinned MMFS source with BeebAsm."""
    part = parts.PARTS["mastersd-rom"]
    if given is not None:
        data = given.read_bytes()
        parts.check_rom(data)
        return data
    missing = parts.missing_tools(part)
    if missing:
        raise parts.PartError(
            f"{', '.join(missing)} is not installed; install it, or give "
            "the ROM with --with-file mastersd-rom=PATH")
    print(f"fetching {part.url}")
    return parts.build_mastersd_rom(parts.fetch(part))


def optional_roms(args: argparse.Namespace,
                  scratch: pathlib.Path) -> list[tuple[str, pathlib.Path]]:
    """Card path and source file of each ROM the --with parts make."""
    found = []
    if "mastersd-rom" in args.with_part:
        given = dict(spec.partition("=")[::2] for spec in args.with_file)
        path = given.get("mastersd-rom")
        try:
            data = mastersd_rom(pathlib.Path(path) if path else None)
        except (parts.PartError, OSError) as exc:
            print(f"note: no MasterSD ROM on the card: {exc}",
                  file=sys.stderr)
        else:
            target = scratch / "MASTERSD.ROM"
            target.write_bytes(data)
            found.append((MASTERSD_CARD_PATH, target))
    return found


ROMINDEX = ROOT / "build" / "romindex"
ROM_INDEX_FILE = "roms/INDEX.TXT"


def rom_index(sources: list[tuple[str, pathlib.Path]]) -> bytes | None:
    """The text index of the ROMs the card holds, which the menu reads
    instead of opening every file. The same C code that reads the ROMs on the
    Pi builds it. None if it cannot be built here: the Pi then makes its own
    on first use."""
    if not sources:
        return None
    if subprocess.run(["make", "-s", str(ROMINDEX.relative_to(ROOT))],
                      cwd=ROOT, stdout=subprocess.DEVNULL,
                      stderr=subprocess.DEVNULL).returncode != 0:
        print("note: could not build the ROM index tool; the Pi will index "
              "the ROMs when it first looks for them", file=sys.stderr)
        return None
    with tempfile.TemporaryDirectory() as tmp:
        manifest = pathlib.Path(tmp) / "manifest"
        manifest.write_text("".join(f"{n}\t{p}\n" for n, p in sources),
                            encoding="utf-8")
        done = subprocess.run([str(ROMINDEX), str(manifest)],
                              capture_output=True)
    if done.returncode != 0:
        raise CardError("romindex: " + done.stderr.decode(errors="replace"))
    return done.stdout


def bootable_machines(roms: dict[str, pathlib.Path]) -> list[str]:
    return [m for m, rom in MACHINE_ROM.items() if rom in roms]


def plus3_warning(roms: dict[str, pathlib.Path]) -> str | None:
    """The Plus 3 brings its ADFS ROM: say so when the Electron goes on the
    card without it."""
    if MACHINE_ROM["electron"] in roms and "ELKADFS.ROM" not in roms:
        return ("warning: the Electron's Plus 3 ADFS ROM was not found "
                "(ELKADFS.ROM); the Plus 3 will report it missing")
    return None


def available_machines(args: argparse.Namespace) -> list[str]:
    """Machines whose boot ROM is present, as the prompt offers them."""
    return bootable_machines(find_roms(args))


def disc_card_name(path: pathlib.Path, taken: set[str]) -> str:
    """An 8.3 name under software/discs for a disc image, unique among taken."""
    ext = path.suffix.upper().lstrip(".")[:3]
    stem = re.sub(r"[^A-Z0-9_\-]", "", path.stem.upper().replace(" ", "_"))
    stem = stem[:8] or "DISC"
    name = f"{stem}.{ext}" if ext else stem
    counter = 1
    while name in taken:
        tag = str(counter)
        name = f"{stem[:8 - len(tag)]}{tag}" + (f".{ext}" if ext else "")
        counter += 1
    taken.add(name)
    return name


NTP_SERVER = re.compile(
    r"(?=.{1,63}$)[A-Za-z0-9](?:[A-Za-z0-9-]*[A-Za-z0-9])?"
    r"(?:\.[A-Za-z0-9](?:[A-Za-z0-9-]*[A-Za-z0-9])?)*(?::([0-9]{1,5}))?")


def check_clock(args: argparse.Namespace) -> None:
    """Reject an NTP server or time zone the firmware would refuse."""
    if args.ntp_server is not None:
        m = NTP_SERVER.fullmatch(args.ntp_server)
        if not m or (m.group(1) and not 1 <= int(m.group(1)) <= 65535):
            raise CardError("--ntp-server must be a host name or address, "
                            "with an optional :port")
    tz = args.timezone
    if tz is not None and tz.lower() != "uk":
        if not re.fullmatch(r"[+-]?[0-9]{1,4}", tz) or not -720 <= int(tz) <= 840:
            raise CardError("--timezone must be minutes from -720 to 840, "
                            "or uk")


QUAD = re.compile(r"^(25[0-5]|2[0-4]\d|1\d\d|[1-9]?\d)"
                  r"(\.(25[0-5]|2[0-4]\d|1\d\d|[1-9]?\d)){3}$")


def check_settings(args: argparse.Namespace) -> None:
    """Refuse values the machine would ignore, which could leave the
    remote display open without its password."""
    if args.remote_password_file is not None:
        if args.remote_password is not None:
            raise CardError("give --remote-password or "
                            "--remote-password-file, not both")
        try:
            text = args.remote_password_file.read_text(encoding="utf-8")
        except (OSError, UnicodeDecodeError) as exc:
            raise CardError(f"{args.remote_password_file}: {exc}") from exc
        args.remote_password = text.rstrip("\r\n")
        args.remote_password_file = None
    password = args.remote_password
    if password is not None and not re.fullmatch(r"[!-~]{1,8}", password):
        raise CardError("--remote-password must be 1 to 8 printable "
                        "characters without spaces")
    args.control_password = None
    if args.control_password_file is not None:
        try:
            text = args.control_password_file.read_text(encoding="utf-8")
        except (OSError, UnicodeDecodeError) as exc:
            raise CardError(f"{args.control_password_file}: {exc}") from exc
        args.control_password = text.rstrip("\r\n")
        if not re.fullmatch(r"[!-~]{8,32}", args.control_password):
            raise CardError("the control password must be 8 to 32 printable "
                            "characters without spaces")
    elif args.control_firmware:
        raise CardError("--control-firmware needs --control-password-file")
    if args.control_evict_seconds is not None:
        if args.control_password_file is None:
            raise CardError(
                "--control-evict-seconds needs --control-password-file")
        if not 5 <= args.control_evict_seconds <= 3600:
            raise CardError("--control-evict-seconds must be 5 to 3600")
    if args.net_wait is not None and not 1 <= args.net_wait <= 120:
        raise CardError("--net-wait must be 1 to 120 seconds")
    check_fan(args)
    check_pi_clock(args)


    check_case(args)
    if args.hostname is not None and not re.fullmatch(
            r"[A-Za-z0-9](?:[A-Za-z0-9-]{0,30})", args.hostname):
        raise CardError("--hostname must be letters, digits and hyphens, "
                        "at most 31")
    check_clock(args)
    for key in ("ip", "netmask", "gateway", "dns"):
        value = getattr(args, key)
        if value is not None and not QUAD.match(value):
            raise CardError(f"--{key} must be a dotted quad such as "
                            "192.168.0.7")
    if bool(args.ip) != bool(args.netmask):
        raise CardError("--ip and --netmask go together")
    check_wifi(args)
    for spec in args.with_file:
        name, sep, path = spec.partition("=")
        if not sep or name not in parts.PARTS or not path:
            raise CardError(f"--with-file {spec}: expected PART=PATH with "
                            "a part from --list-parts")
        if not pathlib.Path(path).is_file():
            raise CardError(f"--with-file {spec}: no such file")
        if name not in args.with_part:
            raise CardError(f"--with-file {spec}: add --with {name}")


# Header pins a fan may use on a Pi 3 or Pi 4, and the Pi 5 fan header. The
# firmware's own list is in src/frontend/bbc_fan.c.
FAN_PINS = (4, 5, 6, 12, 13, 14, 16, 17, 18, 19, 20, 21, 22, 23, 24, 25, 26, 27,
            45)


def check_fan(args: argparse.Namespace) -> None:
    """Refuse a fan pin or temperatures the machine would ignore."""
    if args.fan_pin is None:
        if args.fan_on is not None or args.fan_off is not None:
            raise CardError("--fan-on and --fan-off need --fan-pin")
        return
    if args.fan_pin not in FAN_PINS:
        raise CardError("--fan-pin must be one of "
                        + ", ".join(str(p) for p in FAN_PINS)
                        + " (GPIO numbers, not header positions)")
    on = 60 if args.fan_on is None else args.fan_on
    off = 50 if args.fan_off is None else args.fan_off
    if not 30 <= off < on <= 85:
        raise CardError("--fan-off must be below --fan-on, both 30 to 85 C")


PI_CLOCK_WORD = "OVERCLOCK"
PI_CLOCK_WARNING = f"""\
WARNING: RAISING THE PI CLOCK IS AT YOUR OWN RISK

This runs the board faster than its rated speed. It can make the board crash,
corrupt the card, shorten the life of the board or damage it. It needs
adequate cooling and a good power supply. Any damage or loss is your own
responsibility; this project accepts none. Raspberry Pi may treat a raised
clock as a change that affects the warranty."""
PI_CLOCK_COOLING = (
    "warning: Pi clock step {step} needs a fan with real airflow, and the "
    "card has no fan pin set (--fan-pin). Without active cooling the board "
    "will throttle, and may be damaged.")


def pi_clock_banner() -> str:
    rule = "#" * 72
    return f"{rule}\n{PI_CLOCK_WARNING}\n{rule}"


def check_pi_clock(args: argparse.Namespace) -> None:
    """Refuse an unknown step, or a raised one nobody has accepted."""
    if args.pi_clock not in PI_CLOCK_STEPS:
        raise CardError("--pi-clock must be one of "
                        + ", ".join(PI_CLOCK_STEPS))
    if (args.pi_clock != "standard" and args.no_prompt
            and not args.pi_clock_risk_accepted):
        raise CardError(
            "--pi-clock above standard needs --pi-clock-risk-accepted: "
            "you accept that any damage is your own responsibility")


def confirm_pi_clock(args: argparse.Namespace, ask_input=input) -> None:
    """Show the warning and require the word typed, unless the risk was
    accepted on the command line. --yes is about the device, not this."""
    if args.pi_clock == "standard" or args.pi_clock_risk_accepted:
        return
    print(pi_clock_banner(), file=sys.stderr)
    try:
        answer = ask_input(f"Type {PI_CLOCK_WORD} to accept: ")
    except EOFError:
        answer = ""
    if answer.strip() != PI_CLOCK_WORD:
        raise CardError("Pi clock not accepted; nothing was built")
    args.pi_clock_risk_accepted = True


def pi_clock_cooling_warning(args: argparse.Namespace) -> str | None:
    if (PI_CLOCK_STEPS.index(args.pi_clock) > 1 and args.fan_pin is None):
        return PI_CLOCK_COOLING.format(step=args.pi_clock)
    return None


def check_case(args: argparse.Namespace) -> None:
    """Refuse a case name the firmware does not know; store its preset name."""
    if args.case is None:
        return
    try:
        args.case = case_presets.canonical(args.case)
    except ValueError as err:
        raise CardError(f"--case: {err}") from None
    if args.case == "fan" and args.fan_pin is None:
        raise CardError("--case fan needs --fan-pin")


def check_wifi(args: argparse.Namespace) -> None:
    """Validate the Wi-Fi options and read the passphrase file into
    wifi_pass."""
    if args.wifi_pass_file is not None:
        if args.wifi_pass is not None:
            raise CardError("give --wifi-pass or --wifi-pass-file, not both")
        try:
            text = args.wifi_pass_file.read_text(encoding="utf-8")
        except (OSError, UnicodeDecodeError) as exc:
            raise CardError(f"{args.wifi_pass_file}: {exc}") from exc
        args.wifi_pass = text.rstrip("\r\n")
        args.wifi_pass_file = None
    ssid, passphrase, country = (args.wifi_ssid, args.wifi_pass,
                                 args.wifi_country)
    if country is not None:
        if not re.fullmatch(r"[A-Za-z]{2}", country):
            raise CardError("--wifi-country must be two letters, such as GB")
        args.wifi_country = country.upper()
    if ssid is not None and not 1 <= len(ssid.encode("utf-8")) <= 32:
        raise CardError("--wifi-ssid must be 1 to 32 bytes")
    if passphrase is not None and not re.fullmatch(r"[ -~]{8,63}", passphrase):
        raise CardError("the Wi-Fi passphrase must be 8 to 63 printable "
                        "ASCII characters")
    if ssid is None and (passphrase is not None or country is not None):
        raise CardError("--wifi-ssid is needed with the other Wi-Fi options")
    if ssid is not None and (passphrase is None or country is None):
        raise CardError("--wifi-ssid needs --wifi-country and "
                        "--wifi-pass or --wifi-pass-file")


def wifi_psk(passphrase: str, ssid: str) -> str:
    """The 256-bit WPA2 key as 64 hex digits, as wpa_passphrase makes it."""
    return hashlib.pbkdf2_hmac("sha1", passphrase.encode("ascii"),
                               ssid.encode("utf-8"), 4096, 32).hex()


def wifi_conf(ssid: str, passphrase: str, country: str) -> str:
    """The supplicant configuration. The passphrase is stored only as its
    hash, and the name in hex so that it needs no quoting."""
    return ("country=" + country + "\nnetwork={\n"
            "\tssid=" + ssid.encode("utf-8").hex() + "\n"
            "\tpsk=" + wifi_psk(passphrase, ssid) + "\n"
            "\tscan_ssid=1\n\tproto=WPA2\n\tkey_mgmt=WPA-PSK\n}\n")


def should_prompt(args: argparse.Namespace) -> bool:
    """Ask about the defaults only at a terminal, and only when no option or
    configuration file already settles them."""
    if args.no_prompt or args.machine or args.remote or args.config:
        return False
    if args.wifi_ssid or args.wifi_pass or args.wifi_pass_file:
        return False
    if (args.remote_password or args.remote_password_file or args.hostname
            or args.ip or args.netmask
            or args.gateway or args.dns or args.net_wait is not None
            or args.ntp or args.ntp_server or args.timezone is not None
            or args.control_password_file is not None):
        return False
    return sys.stdin.isatty() and sys.stdout.isatty()


def ask(prompt: str, default: str, ask_input=input) -> str:
    answer = ask_input(f"{prompt} [{default}] " if default else f"{prompt} ")
    return answer.strip() or default


def prompt_settings(args: argparse.Namespace, machines: list[str],
                    ask_input=input, ask_secret=getpass.getpass) -> None:
    """Fill in the machine, remote display, password, hostname and Wi-Fi
    network from the user's answers, asking again after a bad one."""
    if machines:
        default = "modelb" if "modelb" in machines else machines[0]
        while True:
            answer = ask("Default machine (" + ", ".join(machines) + ")?",
                         default, ask_input).lower()
            if answer in machines:
                args.machine = answer
                break
            print(f"  choose one of: {', '.join(machines)}")
    while True:
        answer = ask("Start the VNC remote display at boot (yes/no)?", "yes",
                     ask_input).lower()
        if answer in ("y", "yes", "on"):
            args.remote = "on"
            break
        if answer in ("n", "no", "off"):
            args.remote = "off"
            return
        print("  answer yes or no")
    while True:
        args.remote_password = ask(
            "VNC password (1 to 8 characters, empty for none)?", "",
            ask_input) or None
        try:
            check_settings(args)
            break
        except CardError as exc:
            args.remote_password = None
            print(f"  {exc}")
    while True:
        args.hostname = ask("Hostname for the network?", "acorn", ask_input)
        try:
            check_settings(args)
            break
        except CardError as exc:
            args.hostname = None
            print(f"  {exc}")
    prompt_wifi(args, ask_input, ask_secret)


def prompt_wifi(args: argparse.Namespace, ask_input=input,
                ask_secret=getpass.getpass) -> None:
    """Ask for a Wi-Fi network; the passphrase is read without echo."""
    while True:
        answer = ask("Use Wi-Fi for the remote display (yes/no)?", "no",
                     ask_input).lower()
        if answer in ("n", "no", "off"):
            return
        if answer in ("y", "yes", "on"):
            break
        print("  answer yes or no")
    while True:
        args.wifi_ssid = ask("Wi-Fi network name?", "", ask_input) or None
        args.wifi_pass = ask_secret(
            "Wi-Fi passphrase (8 to 63 characters, not shown): ") or None
        args.wifi_country = ask(
            "Wi-Fi country, two letters (such as GB or US)?", "",
            ask_input) or None
        try:
            check_settings(args)
            return
        except CardError as exc:
            args.wifi_ssid = args.wifi_pass = args.wifi_country = None
            print(f"  {exc}")


def open_remote(args: argparse.Namespace) -> bool:
    """True when the card will serve the remote display without a password."""
    return (not args.config and args.remote != "off"
            and not args.remote_password)


def generate_config(args: argparse.Namespace, drives: dict[int, str],
                    roms: dict[str, pathlib.Path] | None = None) -> str:
    """The configuration for the options given. With --mmb, roms says which
    ROMs are on the card, so MMFS can be put in the machines' slots."""
    lines = ["# Acorn machine configuration"]
    if args.machine:
        lines.append(f"machine = {args.machine}")
    if args.mmb:
        lines.append(f"mmb = {MMB_CARD_PATH}")
    for number in sorted(drives):
        lines.append(f"drive{number} = {drives[number]}")
    if args.boot_disc:
        lines.append("autoboot = on")
    if args.remote:
        lines.append(f"remote = {args.remote}")
    if args.remote_password:
        lines.append(f"remote_password = {args.remote_password}")
    if args.status_bar:
        lines.append(f"statusbar = {args.status_bar}")
    if args.case and args.case != "none":
        lines.append(f"case = {args.case}")
    if args.fan_pin is not None:
        lines.append(f"fan_pin = {args.fan_pin}")
        if args.fan_on is not None:
            lines.append(f"fan_on = {args.fan_on}")
        if args.fan_off is not None:
            lines.append(f"fan_off = {args.fan_off}")
    if args.hostname:
        lines.append(f"hostname = {args.hostname}")
    if args.link:
        lines.append(f"link = {args.link}")
    if args.ntp:
        lines.append(f"ntp = {args.ntp}")
    if args.ntp_server:
        lines.append(f"ntp_server = {args.ntp_server}")
    if args.timezone is not None:
        lines.append(f"timezone = {args.timezone.lower()}")
    if args.net_wait is not None:
        lines.append("net_wait = on")
        if args.net_wait != 20:
            lines.append(f"net_wait_timeout = {args.net_wait}")
    for key in ("ip", "netmask", "gateway", "dns"):
        value = getattr(args, key)
        if value:
            lines.append(f"{key} = {value}")
    if getattr(args, "control_password", None):
        lines.append("control = on")
        lines.append(f"control_password = {args.control_password}")
        if args.control_firmware:
            lines.append("control_firmware = on")
        if args.control_evict_seconds not in (None, 30):
            lines.append(
                f"control_evict_seconds = {args.control_evict_seconds}")
    if args.mmb:
        # The sections follow the global keys.
        lines += make_sd.mmb_sections(set(roms or {}))
    return "\n".join(lines) + "\n"


def wants_config(args: argparse.Namespace, drives: dict[int, str]) -> bool:
    return bool(drives or args.mmb or args.machine or args.remote or args.remote_password
                or args.status_bar or args.fan_pin is not None or (args.case not in (None, "none")) or args.hostname or args.link or args.ip or args.netmask or args.gateway
                or args.dns or args.net_wait is not None
                or args.ntp or args.ntp_server or args.timezone is not None
                or args.control_password_file is not None)


# Image

def wifi_card_files(args: argparse.Namespace) -> list[tuple[str, bytes]]:
    """The supplicant configuration when a network was given, then the chip
    firmware with its licences. Raises CardError when the firmware cannot be
    had; the caller keeps the configuration it was handed first."""
    cache = args.wifi_firmware or wifi_firmware.CACHE
    try:
        wifi_firmware.fetch(cache)
        blobs = wifi_firmware.card_files(cache)
    except (wifi_firmware.FirmwareError, OSError) as exc:
        raise CardError(
            f"{exc}\nThe Wi-Fi firmware is in debian/config/brcm80211/ of "
            f"github.com/{wifi_firmware.REPOSITORY} at commit "
            f"{wifi_firmware.REVISION}; run tools/wifi_firmware.py --cache "
            "DIR and pass DIR with --wifi-firmware") from exc
    return [(f"firmware/{n}", d) for n, d in sorted(blobs.items())]


BOOT_DISC_SUFFIXES = (".SSD", ".DSD", ".ADF", ".ADL", ".ADM", ".HFE", ".FSD")
DRIVE_DISC_SUFFIXES = (".SSD", ".DSD", ".HFE", ".FSD")


def use_boot_disc(args: argparse.Namespace) -> None:
    """--boot-disc is drive 0 with autoboot on."""
    disc = args.boot_disc
    if disc is None:
        return
    if disc.suffix.upper() not in BOOT_DISC_SUFFIXES:
        raise CardError(f"{disc}: not a disc image the machines can boot "
                        "(.ssd, .dsd, .adf, .adl, .adm, .hfe or .fsd)")
    if args.drive0 and args.drive0 != disc:
        raise CardError("--boot-disc is drive 0; drop --drive0")
    if args.config:
        raise CardError("--boot-disc writes the configuration; drop --config")
    args.drive0 = disc


def build_image(args: argparse.Namespace) -> pathlib.Path:
    use_boot_disc(args)
    for disc in (args.drive0, args.drive1):
        if (disc and disc != args.boot_disc
                and disc.suffix.upper() not in DRIVE_DISC_SUFFIXES):
            raise CardError(f"{disc}: not an .ssd, .dsd, .hfe or .fsd image")
    emit("step", "firmware")
    firmware = firmware_files(args.firmware)
    roms = find_roms(args)
    note = plus3_warning(roms)
    if note:
        print(note, file=sys.stderr)
    if should_prompt(args):
        prompt_settings(args, bootable_machines(roms))
    confirm_pi_clock(args)
    if args.device and not args.yes:
        node = find_device(args.device, args.force_large)[1]
        confirm_device(node)
        args.yes = True
    kernels = choose_kernels(args)
    cooling = pi_clock_cooling_warning(args)
    if cooling:
        print(cooling, file=sys.stderr)
    if open_remote(args):
        print("warning: the remote display is on without a password; "
              "anyone on the network can connect (--remote-password sets "
              "one, --remote off disables it)", file=sys.stderr)
    if args.mmb is None and not args.no_mmb and MMB_DEFAULT.is_file():
        args.mmb = MMB_DEFAULT
    if args.mmb:
        if not args.mmb.is_file():
            raise CardError(f"{args.mmb}: no such file")
        size = args.mmb.stat().st_size
        if size < 512 or size > make_sd.MMB_MAX_BYTES:
            raise CardError(f"{args.mmb}: not a usable MMB size")

    files: list[tuple[str, bytes]] = [(n, p.read_bytes()) for n, p in firmware]
    for board, kernel in kernels.items():
        files.append((KERNELS[board], kernel.read_bytes()))
    files.append(("config.txt", config_txt(list(kernels), args.pi_clock,
                                           args.case).encode()))
    files.append(("cmdline.txt", CMDLINE_TXT.encode()))
    on_card = [(f"roms/{n}", p) for n, p in sorted(roms.items())]
    parts_dir = pathlib.Path(tempfile.mkdtemp(prefix="card-parts-"))
    atexit.register(shutil.rmtree, parts_dir, ignore_errors=True)
    on_card += optional_roms(args, parts_dir)
    files += [(n, p.read_bytes()) for n, p in on_card]
    tree = args.rom_tree
    if tree is None and not args.no_rom_tree and ROM_TREE.is_dir():
        tree = ROM_TREE
        print(f"ROM tree: {tree}")
    if tree:
        scratch = pathlib.Path(tempfile.mkdtemp(prefix="card-tube-"))
        atexit.register(shutil.rmtree, scratch, ignore_errors=True)
        found = tree_roms(tree, roms, scratch)
        files += [(n, p.read_bytes()) for n, p in found]
        on_card += found
    index = rom_index(on_card)
    if index is not None:
        files.append((ROM_INDEX_FILE, index))

    files.append(("README.txt", CARD_README.read_bytes()))
    files.append(("firmware/LICENCE.plan9", PLAN9_LICENCE.read_bytes()))
    for folder, what in ((DISC_FOLDER, "disc images"), (TAPE_FOLDER, "tapes")):
        files.append((f"{folder}/README.TXT",
                      f"Put your {what} here.\r\n".encode()))
    taken: set[str] = set()
    drives: dict[int, str] = {}
    discs = [(None, d) for d in args.disc]
    discs += [(n, d) for n, d in ((0, args.drive0), (1, args.drive1)) if d]
    for number, disc in discs:
        if not disc.is_file():
            raise CardError(f"{disc}: no such disc image")
        try:
            name = disc_card_name(disc, taken)
            fat_image.short_name(name)
        except ValueError as exc:
            raise CardError(str(exc)) from exc
        files.append((f"{DISC_FOLDER}/{name}", disc.read_bytes()))
        if number is not None:
            drives[number] = f"{DISC_FOLDER}/{name}"

    if args.mmb:
        files.append((MMB_CARD_PATH, args.mmb.read_bytes()))
        if not {"MMFS.ROM", "MAMMFS.ROM"} & set(roms):
            print("note: no MMFS ROM found; the card has the MMB but no ROM "
                  "to read it")

    if args.wifi_ssid and args.remote == "off":
        print("note: the remote display is off, so Wi-Fi is not set up")
    elif args.wifi_ssid:
        files.append(("config/wpa_supplicant.conf", wifi_conf(
            args.wifi_ssid, args.wifi_pass, args.wifi_country).encode()))
        try:
            files += wifi_card_files(args)
        except CardError as exc:
            print(f"note: no Wi-Fi firmware on the card, Wi-Fi will not "
                  f"work: {exc}", file=sys.stderr)

    if args.config:
        files.append(("config/acorn.ini", args.config.read_bytes()))
    elif wants_config(args, drives):
        files.append(("config/acorn.ini", generate_config(args, drives, roms).encode()))

    emit("step", "image")
    image = args.image
    image.parent.mkdir(parents=True, exist_ok=True)
    size_mb = args.size_mb or 512
    if args.mmb and args.size_mb is None:
        size_mb += args.mmb.stat().st_size // (1 << 20) + 1
    try:
        fat_image.create_image(image, size_mb)
        volume = fat_image.FatVolume(image)
        try:
            for name, data in files:
                volume.add_file(name, data)
        finally:
            volume.close()
    except BaseException:
        # An interrupted build leaves no half-made card image behind.
        image.unlink(missing_ok=True)
        raise

    print(f"card image: {image} ({size_mb} MB)")
    for _, card_name, _ in make_sd.CARD_ROMS:
        print(f"  {card_name:12} {'found' if card_name in roms else 'missing'}")
    machines = bootable_machines(roms)
    print("machines that can boot: " + (", ".join(machines) or "none"))
    return image


# Devices

def _flag(value: object) -> bool:
    return value in (True, 1, "1", "true")


def mountpoints(node: dict) -> list[str]:
    found = [m for m in node.get("mountpoints") or [] if m]
    if node.get("mountpoint"):
        found.append(node["mountpoint"])
    for child in node.get("children") or []:
        found += mountpoints(child)
    return found


def mounted_nodes(node: dict) -> list[str]:
    """Device paths of the node and its children that are mounted."""
    found = [node["path"]] if node.get("path") and (
        [m for m in node.get("mountpoints") or [] if m]
        or node.get("mountpoint")) else []
    for child in node.get("children") or []:
        found += mounted_nodes(child)
    return found


def check_device(node: dict, force_large: bool = False) -> list[str]:
    """Return the reasons the lsblk node must not be written; empty if safe."""
    reasons = []
    if node.get("type") != "disk":
        reasons.append(f"{node.get('path')} is a {node.get('type')}, "
                       "not a whole disk")
    mounts = mountpoints(node)
    system = [m for m in mounts if m == "/" or m == "/boot"
              or m.startswith("/boot/")]
    if system:
        reasons.append("it holds the running system (" + ", ".join(system) + ")")
    elif mounts:
        unmount = "; ".join(f"udisksctl unmount -b {p}"
                            for p in mounted_nodes(node))
        reasons.append("it has mounted partitions (" + ", ".join(mounts)
                       + "); unmount them first, with: " + unmount)
    if not (_flag(node.get("rm")) or node.get("tran") == "usb"
            or str(node.get("name", "")).startswith("mmcblk")):
        reasons.append("it is not removable, USB or an MMC card")
    size = int(node.get("size") or 0)
    if size == 0:
        reasons.append("it has no medium (an empty card reader)")
    if size > MAX_DEVICE_BYTES and not force_large:
        reasons.append(f"it is {size / 1e9:.0f} GB, over 256 GB "
                       "(--force-large to override)")
    return reasons


def lsblk_devices() -> list[dict]:
    try:
        out = subprocess.run(
            ["lsblk", "-J", "-b", "-o",
             "NAME,PATH,SIZE,RM,TRAN,TYPE,MOUNTPOINTS,MODEL"],
            check=True, capture_output=True, text=True).stdout
    except (OSError, subprocess.CalledProcessError) as exc:
        raise CardError(f"lsblk failed: {exc}") from exc
    return json.loads(out).get("blockdevices", [])


def describe(node: dict) -> str:
    size = int(node.get("size") or 0) / 1e9
    model = (node.get("model") or "").strip() or "unknown model"
    return f"{node.get('path')}  {size:.1f} GB  {model}"


def disks(devices: list[dict] | None = None) -> list[tuple[dict, list[str]]]:
    """Every whole disk with the reasons it is refused (none when it may be
    written)."""
    nodes = devices if devices is not None else lsblk_devices()
    return [(node, check_device(node)) for node in nodes
            if node.get("type") == "disk"]


def list_devices() -> int:
    for node, reasons in disks():
        status = "ok" if not reasons else "refused: " + "; ".join(reasons)
        print(f"{describe(node)}  [{status}]")
    return 0


def find_device(device: str, force_large: bool,
                devices: list[dict] | None = None) -> tuple[pathlib.Path, dict]:
    """The resolved path and lsblk node of a device that may be written;
    raises CardError for anything else."""
    path = pathlib.Path(device)
    if not device.startswith("/dev/"):
        raise CardError(f"{device}: not a device path under /dev")
    resolved = path.resolve()
    if not str(resolved).startswith("/dev/") or not resolved.is_block_device():
        raise CardError(f"{device}: not a block device")
    nodes = devices if devices is not None else lsblk_devices()
    node = next((n for n in nodes if pathlib.Path(n.get("path", "")) == resolved),
                None)
    if node is None:
        raise CardError(f"{device}: not a whole disk known to lsblk")
    reasons = check_device(node, force_large)
    if reasons:
        raise CardError(f"refusing {device}: " + "; ".join(reasons))
    return resolved, node


def confirm_device(node: dict) -> None:
    """Ask before the card is erased. "yes" or the device path agrees;
    anything else asks again, three times at most."""
    path = str(node.get("path", ""))
    print(f"target: {describe(node)}")
    print("everything on it will be erased")
    for _ in range(3):
        typed = input(f"erase {path}? type yes to go on, no to stop: ")
        typed = typed.strip()
        if typed.lower() in ("yes", "y") or typed == path:
            return
        if typed.lower() in ("no", "n", ""):
            break
        print(f"'{typed}' is not yes or no")
    raise CardError("not confirmed; nothing was written")


def write_device(image: pathlib.Path, device: str, yes: bool,
                 force_large: bool, devices: list[dict] | None = None) -> None:
    if not image.is_file():
        raise CardError(f"{image}: no such image")
    resolved, node = find_device(device, force_large, devices)
    checked = os.stat(resolved).st_rdev
    size = image.stat().st_size
    if size > int(node.get("size") or 0):
        raise CardError(f"{device} is smaller than the image")
    emit("step", "write")
    if not yes:
        confirm_device(node)
    else:
        print(f"target: {describe(node)}")
    # The card may have been swapped or mounted while the prompt waited:
    # check it again, open it exclusively (which fails while anything has
    # it mounted) and make sure it is still the same device.
    if devices is None:
        node = next((n for n in lsblk_devices()
                     if pathlib.Path(n.get("path", "")) == resolved), None)
        reasons = (["it has gone"] if node is None
                   else check_device(node, force_large))
        if reasons:
            raise CardError(f"refusing {device}: " + "; ".join(reasons))
    try:
        fd = os.open(resolved, os.O_RDWR | os.O_EXCL)
    except PermissionError as exc:
        raise CardError(f"no permission to write {resolved}; "
                        "rerun with sudo") from exc
    except OSError as exc:
        raise CardError(f"cannot open {resolved} exclusively: {exc}") from exc
    if os.fstat(fd).st_rdev != checked:
        os.close(fd)
        raise CardError(f"{resolved} changed after it was checked")
    target = os.fdopen(fd, "r+b", buffering=0)
    digest = hashlib.sha256()
    done = 0
    with target, open(image, "rb") as source:
        while True:
            block = source.read(BLOCK)
            if not block:
                break
            digest.update(block)
            view = memoryview(block)
            while view:
                view = view[target.write(view):]
            done += len(block)
            print(f"\rwriting {done * 100 // size}%", end="", flush=True)
            emit("fraction", done / size)
        target.flush()
        os.fsync(target.fileno())
        # Read back from the card, not from the page cache.
        os.posix_fadvise(target.fileno(), 0, 0, os.POSIX_FADV_DONTNEED)
    print("\nverifying")
    emit("step", "verify")
    check = hashlib.sha256()
    left = size
    with open(resolved, "rb") as readback:
        while left:
            block = readback.read(min(BLOCK, left))
            if not block:
                break
            check.update(block)
            left -= len(block)
            emit("fraction", (size - left) / size)
    if left or check.digest() != digest.digest():
        raise CardError("verification failed: the card does not match the image")
    print(f"written and verified: {resolved}\n"
          "Eject the card from the desktop before pulling it; the desktop "
          "may have mounted it again.")


def write_with_sudo(args: argparse.Namespace) -> int:
    """Write the built image with sudo, which only the write needs."""
    command = ["sudo", sys.executable, "-B", str(pathlib.Path(__file__).resolve()),
               "--write-image", str(args.image), "--device", args.device]
    if args.yes:
        command.append("--yes")
    if args.force_large:
        command.append("--force-large")
    try:
        return subprocess.run(command).returncode
    except OSError as exc:
        raise CardError(f"cannot run sudo: {exc}") from exc


def print_hint(image: pathlib.Path) -> None:
    print(f"On another OS, write {image} with Raspberry Pi Imager "
          "(Use custom) or balenaEtcher.")


def parse_args(argv: list[str] | None) -> argparse.Namespace:
    p = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    p.add_argument("--image", type=pathlib.Path,
                   default=ROOT / "build" / "acorn-card.img")
    p.add_argument("--size-mb", type=int,
                   help="image size (default: 512, plus the MMB)")
    p.add_argument("--mmb", type=pathlib.Path,
                   help="MMB container for the MMC card (MMFS); default: "
                   "mmc/BEEB.MMB when it exists")
    p.add_argument("--no-mmb", action="store_true",
                   help="leave the MMB container off the card")
    p.add_argument("--firmware", type=pathlib.Path,
                   help="folder with the boot files (overlays/ inside it) and "
                   f"{ARMSTUB}")
    p.add_argument("--kernel", type=pathlib.Path,
                   help="Pi 3 kernel8.img to use; with --kernel-pi4 and "
                   "--kernel-pi5, only the kernels named go on the card")
    p.add_argument("--kernel-pi4", type=pathlib.Path,
                   help="Pi 4 kernel8-rpi4.img to use")
    p.add_argument("--kernel-pi5", type=pathlib.Path,
                   help="Pi 5 and 500 kernel_2712.img to use")
    p.add_argument("--no-build", action="store_true",
                   help="use the images already under build/pi-phase0-*")
    p.add_argument("--rebuild", action="store_true",
                   help="build the kernels even when they are up to date")
    p.add_argument("--roms", help="folder holding the ROMs by card name")
    p.add_argument("--rom", action="append", default=[], metavar="NAME=PATH",
                   help="one ROM under an 8.3 card name")
    p.add_argument("--rom-tree", type=pathlib.Path,
                   help="folder of ROMs sorted into BBC B, BBC B+, BBC Master, "
                   "BBC Master Compact, Electron, BBC B+ and Master, BBC "
                   "Shared, ALL and Atom folders, copied to roms/ on the card "
                   "(default: roms/ in the repository, when it exists)")
    p.add_argument("--no-rom-tree", action="store_true",
                   help="leave out the roms/ folder of the repository, which "
                   "is used when --rom-tree is not given")
    p.add_argument("--asset-index")
    p.add_argument("--asset-root")
    p.add_argument("--machine", choices=sorted(MACHINE_ROM))
    p.add_argument("--remote", choices=["on", "off"])
    p.add_argument("--status-bar", choices=["off", "on", "activity"],
                   help="the status bar along the bottom of the screen "
                   "(default on): off, or only while a drive, the tape or "
                   "the card is busy")
    p.add_argument("--remote-password", help="password for the remote "
                   "display (visible in ps; --remote-password-file is safer)")
    p.add_argument("--remote-password-file", type=pathlib.Path,
                   help="file holding the remote display password")
    p.add_argument("--hostname")
    p.add_argument("--ntp", choices=["on", "off"],
                   help="set the clock from the network (default: on when "
                   "the network is on)")
    p.add_argument("--ntp-server", metavar="NAME[:PORT]",
                   help="SNTP server (default pool.ntp.org)")
    p.add_argument("--timezone", metavar="MINUTES|uk",
                   help="minutes east of UTC for the Master 128 clock, or "
                   "uk for GMT and British Summer Time (default 0)")
    p.add_argument("--link", choices=["auto", "ethernet", "wifi"],
                   help="network for the remote display (default auto: "
                   "Wi-Fi when a network is on the card, else Ethernet)")
    p.add_argument("--control-password-file", type=pathlib.Path,
                   help="switch the control port on, with the password in "
                   "this file (8 to 32 characters)")
    p.add_argument("--control-firmware", action="store_true",
                   help="let the control port replace the kernels and boot "
                   "files and restart the board, for a development card")
    p.add_argument("--control-evict-seconds", type=int, metavar="N",
                   help="with all four control slots held, a new client may "
                   "make a connection quiet this long leave (5 to 3600, "
                   "default 30)")
    p.add_argument("--fan-pin", type=int, metavar="GPIO",
                   help="switch a cooling fan with this GPIO pin (BCM "
                   "number; 14 is the official Pi 4 case fan and turns the "
                   "serial log off; 45 on a Pi 5)")
    p.add_argument("--case", metavar="NAME",
                   help="a case with its own buttons, LED or fan: "
                   + ", ".join(case_presets.CARD_PRESETS)
                   + " (also megapi, nespi, superpi, gpi, naspi, argon)")
    p.add_argument("--fan-on", type=int, metavar="C",
                   help="fan starts at this SoC temperature (default 60)")
    p.add_argument("--fan-off", type=int, metavar="C",
                   help="fan stops at this temperature (default 50)")
    p.add_argument("--pi-clock", default="standard", metavar="STEP",
                   help="raise the board's own clock: standard (default), "
                   "mild, medium or high. Each board gets its own step, "
                   "and the risk is yours (see the warning)")
    p.add_argument("--pi-clock-risk-accepted", action="store_true",
                   help="accept that any damage from a raised Pi clock is "
                   "your own responsibility, without being asked")
    p.add_argument("--net-wait", nargs="?", const=20, type=int,
                   metavar="SECONDS", help="hold the machine's start until "
                   "the network is up, or give up after SECONDS (1 to 120, "
                   "default 20); a key press skips the wait")
    p.add_argument("--wifi-ssid", help="Wi-Fi network name for the remote "
                   "display")
    p.add_argument("--wifi-pass", help="Wi-Fi passphrase (visible in ps; "
                   "--wifi-pass-file is safer)")
    p.add_argument("--wifi-pass-file", type=pathlib.Path,
                   help="file holding the Wi-Fi passphrase")
    p.add_argument("--wifi-country", help="two-letter Wi-Fi country code")
    p.add_argument("--wifi-firmware", type=pathlib.Path,
                   help="folder for the Wi-Fi firmware (default: "
                   "build/firmware/wifi, fetched when empty)")
    p.add_argument("--list-parts", action="store_true",
                   help="show the optional parts, what each needs and where "
                   "it comes from, then stop")
    p.add_argument("--with", dest="with_part", action="append", default=[],
                   choices=sorted(parts.PARTS), metavar="PART",
                   help="fetch or build an optional part for the card "
                   "(see --list-parts); nothing is fetched without it")
    p.add_argument("--with-file", action="append", default=[],
                   metavar="PART=PATH",
                   help="use this file for a part instead of fetching it")
    p.add_argument("--no-prompt", action="store_true",
                   help="do not ask about the machine and remote display")
    for key in ("ip", "netmask", "gateway", "dns"):
        p.add_argument(f"--{key}")
    p.add_argument("--config", type=pathlib.Path,
                   help="acorn.ini to copy to config/")
    p.add_argument("--disc", type=pathlib.Path, action="append", default=[],
                   help="disc image to put in software/discs")
    p.add_argument("--drive0", type=pathlib.Path)
    p.add_argument("--drive1", type=pathlib.Path)
    p.add_argument("--boot-disc", type=pathlib.Path,
                   help="disc image (.ssd, .dsd, .adf, .adl, .adm, .hfe or .fsd) to put "
                        "on the card, in drive 0, and boot at power-on")
    p.add_argument("--list", action="store_true",
                   help="list devices that can be written")
    p.add_argument("--device", help="write the image to this SD card device")
    p.add_argument("--write-image", type=pathlib.Path, metavar="IMAGE",
                   help="write an image already built to --device, without "
                   "building (what the build runs under sudo)")
    p.add_argument("--progress-json", action="store_true",
                   help="also print one JSON event per line (step, fraction) "
                   "for a front end, and pass build output through")
    p.add_argument("--yes", action="store_true", help="skip the confirmation")
    p.add_argument("--force-large", action="store_true",
                   help="allow devices over 256 GB")
    return p.parse_args(argv)


def main(argv: list[str] | None = None) -> int:
    global PROGRESS_JSON
    args = parse_args(argv)
    PROGRESS_JSON = args.progress_json
    if PROGRESS_JSON:
        # A front end cancels with SIGTERM: unwind like Ctrl-C.
        signal.signal(signal.SIGTERM, signal.default_int_handler)
    try:
        if args.list_parts:
            print(parts.list_text(), end="")
            return 0
        if args.list:
            return list_devices()
        if args.write_image:
            if not args.device:
                raise CardError("--write-image needs --device")
            write_device(args.write_image, args.device, args.yes,
                         args.force_large)
            return 0
        check_settings(args)
        if args.device:
            # Refuse bad targets before spending time on a build.
            find_device(args.device, args.force_large)
            if os.geteuid() == 0 and os.environ.get("SUDO_USER"):
                raise CardError(
                    "run without sudo: the build belongs to your own user, "
                    "and sudo is asked for when the card is written")
        build_image(args)
        if args.device:
            if os.geteuid() == 0:
                write_device(args.image, args.device, args.yes,
                             args.force_large)
            else:
                return write_with_sudo(args)
        else:
            print_hint(args.image)
    except CardError as exc:
        print(f"error: {exc}", file=sys.stderr)
        return 2
    except EOFError:
        print("error: input closed before the questions were answered",
              file=sys.stderr)
        return 2
    except KeyboardInterrupt:
        return 130
    return 0


if __name__ == "__main__":
    sys.exit(main())
