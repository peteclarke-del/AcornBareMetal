#!/usr/bin/env bash
# Boot a Circle kernel8.img in QEMU's raspi3b machine.
#
# Usage: tools/run_qemu.sh [--headless] [kernel8.img]
#
# The default kernel is build/pi-phase0-qemu/kernel8.img. The SD card is
# build/qemu-sd.img, created on first use as a 128 MB FAT32 image. Serial
# output goes to build/qemu-serial.log. QEMU exits when the kernel halts.
#
# Environment:
#   QEMU_SD       SD card image to use instead of build/qemu-sd.img
#   QEMU_SERIAL   serial log to write instead of build/qemu-serial.log
#   QEMU_TIMEOUT  seconds before QEMU is stopped (default 600)
#   QEMU_MONITOR  Unix socket for the QEMU monitor, so a test can send keys
#   QEMU_VNC_PORT host port forwarded to the Pi's VNC port 5900 on 127.0.0.1;
#                 adds a USB network adapter on QEMU's user network. Circle's
#                 USB networking needs a QEMU with its dwc2 fix (see
#                 docs/test-harness.md)
#   QEMU_BIN      qemu-system-aarch64 to run (default: the one on PATH)
#   EMU_LOCK      lock file shared by emulator runs on this machine
#                 (default emu.lock in the system temp folder)
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
BUILD="$ROOT/build"
DISPLAY_OPT="gtk,zoom-to-fit=on"

if [ "${1:-}" = "--headless" ]; then
    DISPLAY_OPT="none"
    shift
fi

KERNEL="${1:-$BUILD/pi-phase0-qemu/kernel8.img}"
SD="${QEMU_SD:-$BUILD/qemu-sd.img}"
SERIAL="${QEMU_SERIAL:-$BUILD/qemu-serial.log}"
LOCK="${EMU_LOCK:-${TMPDIR:-/tmp}/emu.lock}"

if [ ! -f "$KERNEL" ]; then
    echo "error: $KERNEL not found; build it with tools/build_pi_phase0.sh build/circle-qemu" >&2
    exit 2
fi

if [ ! -f "$SD" ]; then
    mkdir -p "$BUILD"
    truncate -s 128M "$SD"
    echo 'start=2048, type=c' | sfdisk -q "$SD"
    mkfs.vfat -F 32 --offset 2048 -n ACORN "$SD" $(( (128 * 1024 * 1024 / 512 - 2048) / 2 )) >/dev/null
fi

rm -f "$SERIAL"
MONITOR_OPT=()
if [ -n "${QEMU_MONITOR:-}" ]; then
    MONITOR_OPT=(-monitor "unix:$QEMU_MONITOR,server,nowait")
fi
NET_OPT=()
if [ -n "${QEMU_VNC_PORT:-}" ]; then
    NET_OPT=(-netdev "user,id=net0,hostfwd=tcp:127.0.0.1:$QEMU_VNC_PORT-:5900"
             -device usb-net,netdev=net0)
fi
set +e
flock "$LOCK" timeout "${QEMU_TIMEOUT:-600}" "${QEMU_BIN:-qemu-system-aarch64}" \
    -M raspi3b \
    -kernel "$KERNEL" \
    -global bcm2835-fb.xres=1280 -global bcm2835-fb.yres=720 \
    -drive file="$SD",if=sd,format=raw \
    -device usb-kbd -device usb-mouse \
    -serial file:"$SERIAL" \
    -semihosting \
    "${MONITOR_OPT[@]}" \
    "${NET_OPT[@]}" \
    -display "$DISPLAY_OPT"
status=$?
set -e

grep -a 'summary suite=' "$SERIAL" | tr -d '\r' || true
exit "$status"
