#!/usr/bin/env python3
"""Check virtual card images written by sdcard_test.

Parses the MBR, FAT32 volume and root directory by hand, checks that
BEEB.MMB reads back identical to the source, and runs fsck.vfat -n over the
partition when it is installed (mtools is not needed).
"""
import os
import shutil
import struct
import subprocess
import sys


def check(directory, name):
    img = os.path.join(directory, name + ".img")
    mmb = os.path.join(directory, name + ".mmb")
    with open(img, "rb") as f:
        data = f.read()
    with open(mmb, "rb") as f:
        want = f.read()

    assert data[510:512] == b"\x55\xaa", "MBR signature"
    ptype, start, count = struct.unpack_from("<4xB3xII", data, 446)
    assert ptype == 0x0C, "partition type"
    part = data[start * 512:(start + count) * 512]
    assert len(part) == count * 512, "partition size"

    bps, spc, rsv, nfat = struct.unpack_from("<HBHB", part, 11)
    fatsz, root = struct.unpack_from("<I", part, 36)[0], struct.unpack_from("<I", part, 44)[0]
    assert (bps, spc, nfat) == (512, 1, 2)
    assert part[510:512] == b"\x55\xaa"
    assert part[:512] == part[6 * 512:7 * 512], "backup boot sector"
    fat0 = part[rsv * 512:(rsv + fatsz) * 512]
    fat1 = part[(rsv + fatsz) * 512:(rsv + 2 * fatsz) * 512]
    assert fat0 == fat1, "FATs differ"
    first_data = rsv + 2 * fatsz
    clusters = (count - first_data) // spc
    assert clusters >= 65525, "not FAT32 by cluster count"

    def fat(n):
        return struct.unpack_from("<I", fat0, 4 * n)[0] & 0x0FFFFFFF

    rd = part[(first_data + root - 2) * 512:(first_data + root - 1) * 512]
    assert rd[0:11] == b"BEEB    MMB", "root entry name"
    cl = (struct.unpack_from("<H", rd, 20)[0] << 16) | struct.unpack_from("<H", rd, 26)[0]
    size = struct.unpack_from("<I", rd, 28)[0]
    assert size == len(want), "file size"

    chunks = []
    n = cl
    while n < 0x0FFFFFF8:
        chunks.append(part[(first_data + n - 2) * 512:(first_data + n - 1) * 512])
        n = fat(n)
    assert fat(cl) == cl + 1 or len(chunks) == 1, "not contiguous"
    got = b"".join(chunks)[:size]
    assert got == want, "file contents differ"
    print("%s: BEEB.MMB %d bytes reads back identical" % (name, size))

    fsck = shutil.which("fsck.vfat") or shutil.which("dosfsck")
    if fsck:
        pimg = os.path.join(directory, name + ".part")
        with open(pimg, "wb") as f:
            f.write(part)
        r = subprocess.run([fsck, "-n", pimg], capture_output=True, text=True)
        os.remove(pimg)
        print(r.stdout.strip())
        assert r.returncode == 0, "fsck.vfat: " + r.stdout + r.stderr
    else:
        print("fsck.vfat not installed, skipped")


if __name__ == "__main__":
    for nm in ("small", "max"):
        check(sys.argv[1], nm)
