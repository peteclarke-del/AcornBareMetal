#!/usr/bin/env python3
"""Optional parts for the card: things that cannot be shipped with the
emulator, which the installer fetches or builds on the user's machine.

Each part names what it enables, its licence, and either a pinned download
or a local build. Nothing is fetched unless the user asks for the part.
Downloads are checked against a pinned SHA-256 before they are used, kept in
the user's cache folder and never written to the source tree. A part that
fails leaves the card as it would be without it.

Usage: tools/parts.py [--list] [--fetch PART]
"""

from __future__ import annotations

import argparse
import dataclasses
import hashlib
import http.client
import os
import pathlib
import shutil
import subprocess
import sys
import tarfile
import tempfile
import urllib.error
import urllib.request

MAX_DOWNLOAD = 64 * 1024 * 1024

# The Master 128 MasterSD cartridge's driver is in this fork of MMFS; it has
# no licence file, so the source is fetched and built here and never kept in
# this repository.
MMFS_COMMIT = "97927fa932bbc93d2c5ec479fda3fbfa87c73b46"
MMFS_URL = ("https://codeload.github.com/dmcoles/MMFS/tar.gz/" + MMFS_COMMIT)
MMFS_SHA256 = (
    "018fc316e4e55ef3d3e3e38e7f87aa06b95e5f5de0f30be9242c555d83a084e7")
MMFS_TOP = "top_MSD.asm"
ROM_SIZE = 16384
DEVICE_ASM = (
    '_DEVICE_ = "S"\n'
    "MACRO SYSTEM_NAME\n"
    '    EQUS "MMFS"\n'
    "ENDMACRO\n"
    "_MM32_      = FALSE\n")


class PartError(Exception):
    """A problem to report to the user without a traceback."""


@dataclasses.dataclass(frozen=True)
class Part:
    name: str
    title: str
    enables: str
    licence: str
    kind: str            # "source" builds a download, "local" builds here
    url: str = ""
    version: str = ""
    sha256: str = ""
    needs: tuple[str, ...] = ()   # programs the build uses


PARTS = {
    "mastersd-rom": Part(
        name="mastersd-rom",
        title="MasterSD ROM",
        enables="the MasterSD cartridge's MMFS ROM, so its SD card works",
        licence=("MMFS by its contributors; the MasterSD driver is in the "
                 "dmcoles/MMFS fork, which has no licence file, so the "
                 "source is fetched to your machine, built there with "
                 "BeebAsm and not redistributed"),
        kind="source",
        url=MMFS_URL,
        version=MMFS_COMMIT[:12],
        sha256=MMFS_SHA256,
        needs=("beebasm",)),
    "wifi": Part(
        name="wifi",
        title="Wi-Fi kernel",
        enables="Wi-Fi networking in the kernel and its firmware",
        licence=("the Wi-Fi driver derives from Plan 9 code under GPLv2 "
                 "only, so a kernel with it is built on your machine and "
                 "not shared; the chip firmware is fetched under the "
                 "Cypress and Synaptics licences"),
        kind="local",
        needs=("aarch64-none-elf-gcc", "make")),
}


def cache_dir(environ=None) -> pathlib.Path:
    """The user's cache folder for parts (XDG_CACHE_HOME, else ~/.cache)."""
    env = os.environ if environ is None else environ
    base = env.get("XDG_CACHE_HOME") or ""
    root = pathlib.Path(base) if base else pathlib.Path.home() / ".cache"
    return root / "acorn-pi" / "parts"


def sha256_bytes(data: bytes) -> str:
    return hashlib.sha256(data).hexdigest()


def download(url: str) -> bytes:
    """The body at url (http, https or file), at most MAX_DOWNLOAD bytes."""
    try:
        with urllib.request.urlopen(url, timeout=60) as reply:
            data = reply.read(MAX_DOWNLOAD + 1)
    except (urllib.error.URLError, OSError, http.client.HTTPException,
            ValueError) as exc:
        raise PartError(f"cannot download {url}: {exc}") from exc
    if len(data) > MAX_DOWNLOAD:
        raise PartError(f"{url} is larger than {MAX_DOWNLOAD >> 20} MB")
    return data


def fetch(part: Part, cache: pathlib.Path | None = None,
          fetcher=download) -> pathlib.Path:
    """The verified download of a part, from the cache when its checksum
    still matches, else fetched, checked and stored. Raises PartError, and
    leaves nothing partial behind."""
    if not part.url or not part.sha256:
        raise PartError(f"{part.name} has nothing to download")
    folder = (cache or cache_dir()) / f"{part.name}-{part.version}"
    target = folder / (part.url.rstrip("/").rsplit("/", 1)[-1] + ".tar.gz")
    if target.is_file():
        if sha256_bytes(target.read_bytes()) == part.sha256:
            return target
        target.unlink()
    data = fetcher(part.url)
    got = sha256_bytes(data)
    if got != part.sha256:
        raise PartError(
            f"{part.title}: the download from {part.url} has checksum "
            f"{got[:12]}, not the pinned {part.sha256[:12]}; not using it")
    folder.mkdir(parents=True, exist_ok=True)
    fd, partial = tempfile.mkstemp(dir=folder, suffix=".part")
    try:
        with os.fdopen(fd, "wb") as out:
            out.write(data)
        os.replace(partial, target)
    finally:
        if os.path.exists(partial):
            os.unlink(partial)
    return target


def missing_tools(part: Part, which=shutil.which) -> list[str]:
    return [t for t in part.needs if which(t) is None]


def check_rom(data: bytes) -> None:
    """A sideways ROM image: 16 KB, a type byte with the service bit and
    the copyright string the header points at."""
    if len(data) != ROM_SIZE:
        raise PartError(f"a ROM image is {ROM_SIZE} bytes, this is "
                        f"{len(data)}")
    offset = data[7]
    if data[6] & 0x80 == 0 or data[offset:offset + 4] != b"\0(C)":
        raise PartError("the file does not look like a sideways ROM")


def build_mastersd_rom(archive: pathlib.Path, run=subprocess.run) -> bytes:
    """Build the MasterSD R2 ROM from the pinned MMFS source archive."""
    with tempfile.TemporaryDirectory(prefix="mastersd-") as tmp:
        work = pathlib.Path(tmp)
        try:
            with tarfile.open(archive) as tar:
                tar.extractall(work, filter="data")
        except (tarfile.TarError, OSError) as exc:
            raise PartError(f"cannot unpack {archive}: {exc}") from exc
        tops = list(work.glob("*/" + MMFS_TOP))
        if len(tops) != 1:
            raise PartError(f"{MMFS_TOP} not found in the MMFS source")
        # What the project's build script writes before each device build:
        # the MMFS system on the MasterSD (SPI) device, without MM32.
        (tops[0].parent / "DEVICE.asm").write_text(DEVICE_ASM)
        out = work / "mastersd.rom"
        result = run(["beebasm", "-i", MMFS_TOP, "-o", str(out)],
                     cwd=tops[0].parent, capture_output=True, text=True)
        if result.returncode != 0 or not out.is_file():
            tail = (result.stderr or result.stdout or "").strip()[-300:]
            snap = " (a snap BeebAsm reads only visible folders in your " \
                "home, so set TMPDIR to one)" \
                if (shutil.which("beebasm") or "").startswith("/snap/") \
                else ""
            raise PartError(f"beebasm failed: {tail}{snap}")
        data = out.read_bytes()
    data = data[:ROM_SIZE] if len(data) > ROM_SIZE else data
    check_rom(data)
    return data


def list_text() -> str:
    lines = []
    for part in PARTS.values():
        lines.append(f"{part.name}: {part.title}")
        lines.append(f"  enables: {part.enables}")
        lines.append(f"  licence: {part.licence}")
        if part.url:
            lines.append(f"  from:    {part.url}")
            lines.append(f"  pinned:  {part.version}, SHA-256 {part.sha256}")
        lines.append("  needs:   " + (", ".join(part.needs) or "nothing"))
    return "\n".join(lines) + "\n"


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    parser.add_argument("--list", action="store_true")
    parser.add_argument("--fetch", choices=sorted(PARTS))
    args = parser.parse_args()
    if args.fetch:
        try:
            print(fetch(PARTS[args.fetch]))
        except PartError as exc:
            print(f"parts: {exc}", file=sys.stderr)
            return 1
        return 0
    print(list_text(), end="")
    return 0


if __name__ == "__main__":
    sys.exit(main())
