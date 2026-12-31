#!/usr/bin/env python3
"""Generate src/emulator/bbc/bbc_carriers.inc, the table of sideways ROM images
that need a carrier board.

Reads the MAME software list for the BBC ROM cartridges (bbc_rom.xml) beside
the unpacked sets, and writes for each image that sits on a carrier its title,
size, CRC-32 and carrier type. It also writes each 16 KB piece of such an
image, and the known flat dumps of one half, so that the loader can say which
whole image is wanted. Only names, sizes and CRCs are written, never image
data.

usage: gen_carriers.py MAME_BBC_ROM_DIR [OUTPUT]
"""

import glob
import os
import sys
import zipfile
import xml.etree.ElementTree as ET
import zlib

PIECE = 0x4000
HEAD = 0x8000

# Flat dumps of one half of an image, which the list does not carry:
# crc -> (title of the part, set name of the whole image).
FLAT_HALVES = {
    0xB8AB60BD: ("AMX Design 1.00, half of the ROM", "amxdesgn"),
    0x7E4DAAAC: ("Inter-Word 1.02, half of the ROM", "iword"),
}


def images(root, base):
    """(set, title, file name, size, crc, carrier) of each carrier image that is
    one file, the images that are several files laid out by offset in one data
    area (set, title, size, carrier, [(file name, offset)]), and the sets skipped
    for any other layout."""
    kept, joined, skipped = [], [], []
    for sw in root.iter("software"):
        for part in sw.findall("part"):
            carrier = None
            for f in part.findall("feature"):
                if f.get("name") == "slot":
                    carrier = f.get("value")
            if carrier in (None, "ram"):
                continue
            roms = [r for da in part.findall("dataarea") for r in da.findall("rom")]
            areas = part.findall("dataarea")
            if len(roms) > 1 and len(areas) == 1 and carrier == "palmo2":
                joined.append((sw.get("name"), sw.findtext("description"),
                               int(areas[0].get("size")), carrier,
                               [(r.get("name"), int(r.get("offset"), 16),
                                 int(r.get("size")), int(r.get("crc"), 16))
                                for r in roms]))
                continue
            if len(roms) != 1:
                skipped.append(sw.get("name"))
                continue
            r = roms[0]
            kept.append((sw.get("name"), sw.findtext("description"), r.get("name"),
                         int(r.get("size")), int(r.get("crc"), 16), carrier))
    return kept, joined, skipped


def read_image(base, setname, fname):
    """The file from the set's folder or zip, or from any other set that holds
    it (a clone shares its parent's files); None when it is absent."""
    for d in [setname] + [os.path.basename(p) for p in glob.glob(base + "/*/")]:
        path = os.path.join(base, d, fname)
        if os.path.isfile(path):
            return open(path, "rb").read()
    for path in sorted(glob.glob(os.path.join(base, "*", "*", fname))):
        return open(path, "rb").read()
    for z in sorted(glob.glob(base + "/*.zip")):
        with zipfile.ZipFile(z) as zf:
            if fname in zf.namelist():
                return zf.read(fname)
    return None


def main():
    base = sys.argv[1]
    out = sys.argv[2] if len(sys.argv) > 2 else "src/emulator/bbc/bbc_carriers.inc"
    root = ET.parse(os.path.join(base, "bbc_rom.xml")).getroot()
    kept, joined, skipped = images(root, base)
    titles = {s: t for s, t, *_ in kept}
    rows = {}
    for s, title, fname, size, crc, carrier in kept:
        data = read_image(base, s, fname) if size > HEAD else b""
        if size > HEAD and data is None:
            sys.exit("not in the folder, no head: " + fname)
        rows[crc] = (title, size, carrier, None, zlib.crc32(data[:HEAD]) if size > HEAD else 0)
    # Images assembled from several files: the whole data area, as the board
    # holds it, which is what a user's single 128K file is.
    for s, title, size, carrier, files in joined:
        whole = bytearray(size)
        for fname, offset, fsize, fcrc in files:
            data = read_image(base, s, fname)
            if data is None or len(data) != fsize or zlib.crc32(data) != fcrc:
                whole = None
                print("not in the folder, no image: " + fname, file=sys.stderr)
                break
            whole[offset:offset + fsize] = data
        if whole is not None:
            rows[zlib.crc32(bytes(whole))] = (
                title, size, carrier, None,
                zlib.crc32(bytes(whole[:HEAD])) if size > HEAD else 0)
    # Pieces of each larger image, and the list's own partial dumps.
    pieces = {}
    for s, title, fname, size, crc, carrier in kept:
        data = read_image(base, s, fname)
        if data is None:
            print("not in the folder, no pieces: " + fname, file=sys.stderr)
            continue
        if len(data) != size or zlib.crc32(data) != crc:
            sys.exit("%s does not match the list" % fname)
        for i in range(0, size - PIECE + 1, PIECE) if size > PIECE else []:
            c = zlib.crc32(data[i:i + PIECE])
            pieces.setdefault(c, []).append((title + ", 16K piece %d" % (i // PIECE), title))
    for c, found in pieces.items():
        if c not in rows and len(found) == 1:
            rows[c] = (found[0][0], PIECE, None, found[0][1], 0)
    for sw in root.iter("software"):
        whole = sw.get("cloneof")
        if whole in titles and not any(
                f.get("name") == "slot" for f in sw.iter("feature")):
            for r in sw.iter("rom"):
                if int(r.get("size")) == PIECE:
                    rows[int(r.get("crc"), 16)] = (
                        sw.findtext("description") + ", half of the ROM",
                        PIECE, None, titles[whole], 0)
    for crc, (title, whole) in FLAT_HALVES.items():
        rows[crc] = (title, PIECE, None, titles[whole], 0)
    with open(out, "w") as f:
        f.write("/* Generated by tools/gen_carriers.py from the MAME BBC ROM list: "
                "names, sizes and CRC-32s (of the whole image and of its first 32K), no image data. */\n")
        for crc in sorted(rows):
            title, size, carrier, whole, head = rows[crc]
            f.write('{"%s", %du, 0x%08xu, %s, %s, 0x%08xu},\n' % (
                title.replace('"', '\\"'), size, crc,
                '"%s"' % carrier if carrier else "NULL",
                '"%s"' % whole.replace('"', '\\"') if whole else "NULL", head))
    print("%d entries; skipped (several files): %s" % (len(rows), " ".join(skipped)))


main()
