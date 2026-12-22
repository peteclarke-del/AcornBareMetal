#!/usr/bin/env python3
"""Build SD card images for the Pi image under QEMU.

An image is an MBR disc with one FAT32 partition, made by sfdisk and
mkfs.vfat. Files are written to the root directory under 8.3 names, which is
all Circle's FAT driver reads. Only the standard library is needed, so no
root access, loop mounts or mtools.

Usage:
    fat_image.py IMAGE --size-mb 128 FILE[=NAME] ...
"""

from __future__ import annotations

import argparse
import os
import shutil
import struct
import subprocess
import sys
from pathlib import Path

SECTOR = 512
PARTITION_START = 2048
END_OF_CHAIN = 0x0FFFFFFF


def find_tool(name: str) -> str:
    path = shutil.which(name)
    if path is None:
        for folder in ("/usr/sbin", "/sbin"):
            candidate = os.path.join(folder, name)
            if os.access(candidate, os.X_OK):
                return candidate
        raise RuntimeError(f"{name} not found; install util-linux and dosfstools")
    return path


def create_image(path: Path, size_mb: int = 128, label: str = "ACORN") -> None:
    """Create a blank image with one FAT32 partition from sector 2048."""
    path.parent.mkdir(parents=True, exist_ok=True)
    with open(path, "wb") as image:
        image.truncate(size_mb * 1024 * 1024)
    subprocess.run([find_tool("sfdisk"), "-q", str(path)],
                   input=f"start={PARTITION_START}, type=c\n", text=True,
                   check=True)
    sectors = size_mb * 1024 * 1024 // SECTOR - PARTITION_START
    subprocess.run([find_tool("mkfs.vfat"), "-F", "32",
                    "--offset", str(PARTITION_START), "-n", label, str(path),
                    str(sectors // 2)],
                   check=True, stdout=subprocess.DEVNULL)


def short_name(name: str) -> bytes:
    """Return the 11-byte directory form of an 8.3 name."""
    base, dot, ext = name.upper().partition(".")
    allowed = set("ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-~!#$%&'()@^`{}")
    if (not base or len(base) > 8 or len(ext) > 3 or "." in ext
            or not set(base + ext) <= allowed):
        raise ValueError(f"not an 8.3 name: {name}")
    return base.ljust(8).encode("ascii") + ext.ljust(3).encode("ascii")


class FatVolume:
    """The FAT32 volume in the first partition of an image file."""

    def __init__(self, image: Path):
        self.file = open(image, "r+b")
        self.file.seek(446 + 8)
        (self.base,) = struct.unpack("<I", self.file.read(4))
        self.base *= SECTOR
        boot = self.read(0, SECTOR)
        (self.bytes_per_sector, self.sectors_per_cluster, reserved,
         self.fat_count) = struct.unpack_from("<HBHB", boot, 11)
        (self.fat_sectors,) = struct.unpack_from("<I", boot, 36)
        (self.root_cluster,) = struct.unpack_from("<I", boot, 44)
        (fsinfo_sector,) = struct.unpack_from("<H", boot, 48)
        (total_sectors,) = struct.unpack_from("<I", boot, 32)
        if boot[82:87] != b"FAT32" or self.bytes_per_sector != SECTOR:
            raise ValueError("partition is not FAT32 with 512-byte sectors")
        self.fsinfo = fsinfo_sector * SECTOR
        self.fat_offset = reserved * SECTOR
        self.data_offset = (reserved + self.fat_count * self.fat_sectors) * SECTOR
        self.cluster_bytes = self.sectors_per_cluster * SECTOR
        self.cluster_count = (total_sectors - self.data_offset // SECTOR) \
            // self.sectors_per_cluster
        self.fat = bytearray(self.read(self.fat_offset,
                                       self.fat_sectors * SECTOR))
        self.next_free = 2

    def close(self) -> None:
        for copy in range(self.fat_count):
            self.write(self.fat_offset + copy * self.fat_sectors * SECTOR,
                       self.fat)
        free = sum(1 for cluster in range(2, self.cluster_count + 2)
                   if self.entry(cluster) == 0)
        self.write(self.fsinfo + 488, struct.pack("<II", free,
                                                  self.next_free))
        self.file.close()

    def read(self, offset: int, size: int) -> bytes:
        self.file.seek(self.base + offset)
        return self.file.read(size)

    def write(self, offset: int, data: bytes) -> None:
        self.file.seek(self.base + offset)
        self.file.write(data)

    def entry(self, cluster: int) -> int:
        return struct.unpack_from("<I", self.fat, cluster * 4)[0] & 0x0FFFFFFF

    def set_entry(self, cluster: int, value: int) -> None:
        old = struct.unpack_from("<I", self.fat, cluster * 4)[0]
        struct.pack_into("<I", self.fat, cluster * 4,
                         (old & 0xF0000000) | value)

    def cluster_offset(self, cluster: int) -> int:
        return self.data_offset + (cluster - 2) * self.cluster_bytes

    def allocate(self, count: int) -> list[int]:
        clusters = []
        cluster = self.next_free
        while len(clusters) < count:
            if cluster >= self.cluster_count + 2:
                raise RuntimeError("image is full")
            if self.entry(cluster) == 0:
                clusters.append(cluster)
            cluster += 1
        self.next_free = cluster
        for here, after in zip(clusters, clusters[1:] + [END_OF_CHAIN]):
            self.set_entry(here, after)
        return clusters

    def chain(self, cluster: int) -> list[int]:
        clusters = []
        while 2 <= cluster < 0x0FFFFFF8:
            clusters.append(cluster)
            cluster = self.entry(cluster)
        return clusters

    def root_slots(self):
        """Yield (offset, raw entry) for every root directory slot."""
        for cluster in self.chain(self.root_cluster):
            base = self.cluster_offset(cluster)
            block = self.read(base, self.cluster_bytes)
            for pos in range(0, self.cluster_bytes, 32):
                yield base + pos, block[pos:pos + 32]

    def find(self, name: str) -> bytes | None:
        wanted = short_name(name)
        for _, raw in self.root_slots():
            if raw[0] == 0:
                return None
            if raw[0] != 0xE5 and raw[11] & 0x08 == 0 and raw[:11] == wanted:
                return raw
        return None

    def free_slot(self) -> int:
        for offset, raw in self.root_slots():
            if raw[0] in (0x00, 0xE5):
                return offset
        last = self.chain(self.root_cluster)[-1]
        (new,) = self.allocate(1)
        self.set_entry(last, new)
        self.write(self.cluster_offset(new), bytes(self.cluster_bytes))
        return self.cluster_offset(new)

    def add_file(self, name: str, data: bytes) -> None:
        if self.find(name) is not None:
            raise FileExistsError(name)
        clusters = self.allocate(-(-len(data) // self.cluster_bytes))
        for index, cluster in enumerate(clusters):
            part = data[index * self.cluster_bytes:
                        (index + 1) * self.cluster_bytes]
            self.write(self.cluster_offset(cluster), part)
        first = clusters[0] if clusters else 0
        entry = bytearray(32)
        entry[0:11] = short_name(name)
        entry[11] = 0x20
        struct.pack_into("<H", entry, 20, first >> 16)
        struct.pack_into("<H", entry, 26, first & 0xFFFF)
        struct.pack_into("<I", entry, 28, len(data))
        self.write(self.free_slot(), bytes(entry))

    def read_file(self, name: str) -> bytes:
        raw = self.find(name)
        if raw is None:
            raise FileNotFoundError(name)
        first = (struct.unpack_from("<H", raw, 20)[0] << 16) | \
            struct.unpack_from("<H", raw, 26)[0]
        (size,) = struct.unpack_from("<I", raw, 28)
        data = b"".join(self.read(self.cluster_offset(c), self.cluster_bytes)
                        for c in self.chain(first))
        return data[:size]


def main(argv: list[str]) -> int:
    parser = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    parser.add_argument("image", type=Path)
    parser.add_argument("--size-mb", type=int, default=128)
    parser.add_argument("files", nargs="*", metavar="FILE[=NAME]",
                        help="host file, stored under its own name or NAME")
    args = parser.parse_args(argv)
    create_image(args.image, args.size_mb)
    volume = FatVolume(args.image)
    try:
        for spec in args.files:
            source, _, name = spec.partition("=")
            volume.add_file(name or Path(source).name,
                            Path(source).read_bytes())
    finally:
        volume.close()
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
