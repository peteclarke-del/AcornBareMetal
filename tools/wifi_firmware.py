#!/usr/bin/env python3
"""Fetch the Wi-Fi chip firmware for the card.

The blobs come from RPi-Distro/firmware-nonfree at a pinned commit, the same
set and commit as Circle's addon/wlan/firmware/Makefile, and are checked
against pinned SHA-256 sums. They are cached in build/firmware/wifi/ along
with the two licence texts that cover them (cut out of debian/copyright) and
a SOURCE note. make_card.py copies the result to firmware/ on the card.

None of this is committed; the blobs are not free software.

Usage: tools/wifi_firmware.py [--cache DIR]
"""

from __future__ import annotations

import argparse
import hashlib
import http.client
import pathlib
import sys
import urllib.error
import urllib.request

ROOT = pathlib.Path(__file__).resolve().parent.parent
CACHE = ROOT / "build" / "firmware" / "wifi"

REPOSITORY = "RPi-Distro/firmware-nonfree"
REVISION = "c9d3ae6584ab79d19a4f94ccf701e888f9f87a53"
BASE_URL = ("https://github.com/" + REPOSITORY +
            "/raw/{rev}/debian/{path}")
CONFIG = "config/brcm80211/"
COPYRIGHT = "copyright"
COPYRIGHT_SHA256 = (
    "8d392dd71477a3ccb700a38b0ab7faf96b62b0c5a83fce45ab855fd8a2caa387")

# Name on the card -> (path in the repository, SHA-256).
BLOBS = {
    "brcmfmac43430-sdio.bin": (
        CONFIG + "cypress/cyfmac43430-sdio.bin",
        "0717f8e798f3962230e76e9d840385ba127a38d31d6a55acd5c97cf53e4acc9d"),
    "brcmfmac43430-sdio.clm_blob": (
        CONFIG + "cypress/cyfmac43430-sdio.clm_blob",
        "3376b9c9b32d16bf762e21c7fafb665365070ae240d092498d0d1987c22022aa"),
    "brcmfmac43430-sdio.txt": (
        CONFIG + "brcm/brcmfmac43430-sdio.txt",
        "fc3949a4c32f07c18308e7e145c7615be314158e7d714a80e04e4791f16495f9"),
    "brcmfmac43455-sdio.bin": (
        CONFIG + "cypress/cyfmac43455-sdio-minimal.bin",
        "3075cb0bdc4b28ed4f08e01b1a216d0ebc70f4022d9d3272a4a43b3c90456e60"),
    "brcmfmac43455-sdio.clm_blob": (
        CONFIG + "cypress/cyfmac43455-sdio.clm_blob",
        "9823842cae9fb9a5dd1e5fb31f595516ec7deee341354bef30bb3026eee29cc1"),
    "brcmfmac43455-sdio.txt": (
        CONFIG + "brcm/brcmfmac43455-sdio.txt",
        "ca709be81a78bdb6932936374f39943acbd7af07fae6151011127599a3ce9e3d"),
    "brcmfmac43456-sdio.bin": (
        CONFIG + "brcm/brcmfmac43456-sdio.bin",
        "ddf83f2100885b166be52d21c8966db164fdd4e1d816aca2acc67ee9cc28d726"),
    "brcmfmac43456-sdio.clm_blob": (
        CONFIG + "brcm/brcmfmac43456-sdio.clm_blob",
        "2dbd7d22fc9af0eb560ceab45b19646d211bc7b34a1dd00c6bfac5dd6ba25e8a"),
    "brcmfmac43456-sdio.txt": (
        CONFIG + "brcm/brcmfmac43456-sdio.txt",
        "44e0bb322dc1f39a4b0a89f30ffdd28bc93f7d7aaf534d06d229fe56f6198194"),
}

# The Pi 5 and Pi 500 kernel asks for the 43455 set under these names.
PI5_SUFFIX = "raspberrypi,5-model-b"
PI5_BASE = "brcmfmac43455-sdio"
PI5_EXTS = (".bin", ".clm_blob", ".txt")

# Licence name in debian/copyright -> file on the card.
LICENCES = {
    "binary-redist-Cypress": "LICENCE.cypress",
    "Synaptics": "LICENCE.synaptics",
}


class FirmwareError(Exception):
    """A problem to report to the user without a traceback."""


def download(url: str) -> bytes:
    try:
        with urllib.request.urlopen(url, timeout=60) as reply:
            return reply.read()
    except (urllib.error.URLError, OSError, http.client.HTTPException) as exc:
        raise FirmwareError(f"cannot download {url}: {exc}") from exc


def sha256(data: bytes) -> str:
    return hashlib.sha256(data).hexdigest()


def extract_licences(text: str) -> dict[str, str]:
    """Return the first block of each LICENCES name in a Debian copyright
    file, as plain text (one leading space and the '.' lines removed)."""
    found: dict[str, str] = {}
    lines = text.splitlines()
    i = 0
    while i < len(lines):
        line = lines[i]
        i += 1
        if not line.startswith("License: "):
            continue
        name = line[len("License: "):].strip()
        block = []
        while i < len(lines) and lines[i].startswith(" "):
            body = lines[i][1:]
            block.append("" if body.strip() == "." else body)
            i += 1
        if name in LICENCES and name not in found and len(block) > 3:
            found[name] = "\n".join(block).rstrip() + "\n"
    missing = [n for n in LICENCES if n not in found]
    if missing:
        raise FirmwareError("licence text not found: " + ", ".join(missing))
    return found


def cached(cache: pathlib.Path) -> bool:
    stamp = cache / "REVISION"
    if not stamp.is_file() or stamp.read_text().strip() != REVISION:
        return False
    names = list(BLOBS) + list(LICENCES.values()) + ["SOURCE"]
    return all((cache / n).is_file() and (cache / n).stat().st_size > 0
               for n in names)


def fetch(cache: pathlib.Path = CACHE, fetcher=download) -> None:
    """Fill cache with the blobs, licences and SOURCE, checking every
    download against its pinned sum. Does nothing when already complete."""
    if cached(cache):
        return
    cache.mkdir(parents=True, exist_ok=True)
    parts: dict[str, bytes] = {}
    for name, (path, want) in BLOBS.items():
        url = BASE_URL.format(rev=REVISION, path=path)
        print(f"fetching {url}")
        data = fetcher(url)
        if sha256(data) != want:
            raise FirmwareError(f"{name}: checksum differs from the pinned "
                                f"{want[:12]}; not using it")
        parts[name] = data
    url = BASE_URL.format(rev=REVISION, path=COPYRIGHT)
    print(f"fetching {url}")
    copyright_text = fetcher(url)
    if sha256(copyright_text) != COPYRIGHT_SHA256:
        raise FirmwareError("debian/copyright checksum differs from the "
                            "pinned one; not using it")
    licences = extract_licences(copyright_text.decode("utf-8"))
    for name, data in parts.items():
        _write(cache / name, data)
    for key, name in LICENCES.items():
        _write(cache / name, licences[key].encode("utf-8"))
    _write(cache / "SOURCE",
           f"https://github.com/{REPOSITORY}\ncommit {REVISION}\n"
           "Licences: LICENCE.cypress, LICENCE.synaptics\n".encode())
    (cache / "REVISION").write_text(REVISION + "\n")


def _write(target: pathlib.Path, data: bytes) -> None:
    partial = target.with_suffix(target.suffix + ".part")
    partial.write_bytes(data)
    partial.replace(target)


def card_files(cache: pathlib.Path = CACHE) -> dict[str, bytes]:
    """Return the files for the card's firmware/ folder, by name."""
    files = {n: (cache / n).read_bytes()
             for n in list(BLOBS) + list(LICENCES.values()) + ["SOURCE"]}
    for ext in PI5_EXTS:
        files[f"{PI5_BASE}.{PI5_SUFFIX}{ext}"] = files[PI5_BASE + ext]
    return files


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    parser.add_argument("--cache", type=pathlib.Path, default=CACHE)
    args = parser.parse_args()
    try:
        fetch(args.cache)
    except FirmwareError as exc:
        print(f"wifi_firmware: {exc}", file=sys.stderr)
        return 1
    print(f"Wi-Fi firmware in {args.cache}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
