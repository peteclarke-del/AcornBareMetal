#!/bin/sh
# Build Circle and the libraries the Pi image links against.
# Usage: tools/build_circle.sh pi3|pi4|pi5|qemu|qemu-pi4
#
# qemu-pi4 is the same for QEMU's raspi4b machine, which has no USB.
# Each target gets its own copy of external/circle under build/, because
# Circle is configured in-tree and the QEMU build differs from the board build.
# The QEMU build exits QEMU on halt (start QEMU with -semihosting) and applies
# Circle's USB fix for QEMU; neither may go on a real board.
# Every build gets the fixes in tools/circle-patches.
# Every target except qemu (QEMU's raspi3b has no Wi-Fi chip) also builds
# Circle's Wi-Fi driver and the wpa_supplicant port from its hostap
# submodule, which this script fetches when it is empty.
#
# KERNEL_MAX_SIZE is the room Circle leaves for the kernel image and its BSS
# before the core 0 stack; Circle halts at start-up, with nothing on screen,
# when the kernel ends past it. Its default of 2 MB is too small for the
# emulator's static state, so it is raised to 4 MB (a multiple of 16 KB).
set -eu

target=${1:-}
case $target in
    pi3) rasppi=3; extra= ;;
    pi4) rasppi=4; extra= ;;
    pi5) rasppi=5; extra= ;;
    qemu) rasppi=3; extra="--qemu -d LEAVE_QEMU_ON_HALT -d USE_QEMU_USB_FIX" ;;
    qemu-pi4) rasppi=4; extra="--qemu -d LEAVE_QEMU_ON_HALT" ;;
    *) echo "usage: $0 pi3|pi4|pi5|qemu|qemu-pi4" >&2; exit 2 ;;
esac

top=$(cd "$(dirname "$0")/.." && pwd)
src=$top/external/circle
dest=$top/build/circle-$target
prefix=${PREFIX64:-aarch64-none-elf-}

if [ ! -f "$src/Rules.mk" ]; then
    echo "error: $src is empty; run: git submodule update --init" >&2
    exit 2
fi
if ! command -v "${prefix}gcc" >/dev/null 2>&1; then
    echo "error: ${prefix}gcc not found; add the AArch64 toolchain to PATH or set PREFIX64" >&2
    exit 2
fi

wifi=1
[ "$target" = qemu ] && wifi=0
hostap=$src/addon/wlan/hostap
if [ $wifi = 1 ] && [ ! -f "$hostap/wpa_supplicant/Makefile.circle" ]; then
    echo "fetching Circle's hostap submodule"
    if ! git -C "$src" submodule update --init addon/wlan/hostap; then
        echo "error: cannot fetch $hostap; run:" >&2
        echo "  git -C $src submodule update --init addon/wlan/hostap" >&2
        exit 2
    fi
fi

mkdir -p "$top/build"
# A symlink at dest is removed, not followed; src may itself be a symlink, so
# its contents are copied rather than the link.
if [ -L "$dest" ]; then
    rm "$dest"
elif [ -e "$dest" ]; then
    rm -r "$dest"
fi
mkdir "$dest"
cp -R "$src/." "$dest"
cd "$dest"
for p in "$top"/tools/circle-patches/*.patch; do
    patch -p1 --quiet < "$p"
done
./configure -r $rasppi -p "$prefix" --multicore -d KERNEL_MAX_SIZE=0x400000 $extra -f
./makeall --nosample -j"$(nproc)" >/dev/null
make -C addon/SDCard -j"$(nproc)" >/dev/null
make -C addon/fatfs -j"$(nproc)" >/dev/null
if [ $wifi = 1 ]; then
    (cd addon/wlan && ./makeall --nosample -j"$(nproc)" >/dev/null)
fi
echo "Circle for $target: $dest"
