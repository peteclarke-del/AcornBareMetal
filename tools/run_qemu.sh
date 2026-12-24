#!/usr/bin/env bash
# Boot a Circle kernel8.img in QEMU's raspi3b machine, or the raspi4b with
# QEMU_MACHINE=raspi4b and a kernel8-rpi4.img.
#
# Usage: tools/run_qemu.sh [--headless] [kernel8.img]
#
# The default kernel is build/pi-phase0-qemu/kernel8.img. The SD card is
# build/qemu-sd.img, created on first use as a 128 MB FAT32 image. Serial
# output goes to build/qemu-serial.log. QEMU exits when the kernel halts.
#
# Environment:
#   QEMU_MACHINE  raspi3b (default) or raspi4b; QEMU's Pi 4 has no USB, so
#                 the keyboard, mouse and network adapter are left out
#   QEMU_SD       SD card image to use instead of build/qemu-sd.img
#   QEMU_SERIAL   serial log to write instead of build/qemu-serial.log
#   QEMU_TIMEOUT  seconds before QEMU is stopped (default 600)
#   QEMU_MONITOR  Unix socket for the QEMU monitor, so a test can send keys
#   QEMU_QMP      Unix socket for QMP, so a test can press and release keys
#                 one at a time
#   QEMU_VNC_PORT host port forwarded to the Pi's VNC port 5900 on 127.0.0.1;
#                 adds a USB network adapter on QEMU's user network. Circle's
#                 USB networking needs a QEMU with its dwc2 fix (see
#                 docs/test-harness.md)
#   QEMU_CTL_PORT host port forwarded to the control port 6500 the same way;
#                 usable with or without QEMU_VNC_PORT
#   QEMU_PCAP     with QEMU_VNC_PORT, record the Pi's network traffic to
#                 this pcap file
#   QEMU_BIN      qemu-system-aarch64 to run (default: build/qemu from
#                 tools/build_qemu.sh if present, else the one on PATH)
#   QEMU_EXTRA    more QEMU arguments, split on spaces (for instance -icount
#                 from tools/qa/qemu_perf.py)
#   QEMU_PLUGIN   a TCG plugin and its arguments, passed as one -plugin
#                 argument, so its path may contain spaces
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

QEMU="${QEMU_BIN:-}"
if [ -z "$QEMU" ]; then
    QEMU=qemu-system-aarch64
    if [ -x "$BUILD/qemu/bin/qemu-system-aarch64" ]; then
        QEMU="$BUILD/qemu/bin/qemu-system-aarch64"
    fi
fi
if [ "$DISPLAY_OPT" != none ] && ! "$QEMU" -display help | grep -qx gtk; then
    DISPLAY_OPT=sdl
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

MACHINE="${QEMU_MACHINE:-raspi3b}"
USB_OPT=(-device usb-kbd -device usb-mouse)
if [ "$MACHINE" != raspi3b ]; then
    USB_OPT=()
fi

rm -f "$SERIAL"
MONITOR_OPT=()
if [ -n "${QEMU_MONITOR:-}" ]; then
    MONITOR_OPT=(-monitor "unix:$QEMU_MONITOR,server,nowait")
fi
if [ -n "${QEMU_QMP:-}" ]; then
    MONITOR_OPT+=(-qmp "unix:$QEMU_QMP,server,nowait")
fi
PLUGIN_OPT=()
if [ -n "${QEMU_PLUGIN:-}" ]; then
    PLUGIN_OPT=(-plugin "$QEMU_PLUGIN")
fi
NET_OPT=()
if [ -n "${QEMU_VNC_PORT:-}${QEMU_CTL_PORT:-}" ]; then
    FORWARDS=""
    if [ -n "${QEMU_VNC_PORT:-}" ]; then
        FORWARDS+=",hostfwd=tcp:127.0.0.1:$QEMU_VNC_PORT-:5900"
    fi
    if [ -n "${QEMU_CTL_PORT:-}" ]; then
        FORWARDS+=",hostfwd=tcp:127.0.0.1:$QEMU_CTL_PORT-:6500"
    fi
    NET_OPT=(-netdev "user,id=net0$FORWARDS"
             -device usb-net,netdev=net0)
    if [ -n "${QEMU_PCAP:-}" ]; then
        NET_OPT+=(-object "filter-dump,id=dump0,netdev=net0,file=$QEMU_PCAP")
    fi
fi
set +e
flock "$LOCK" timeout "${QEMU_TIMEOUT:-600}" "$QEMU" \
    -M "$MACHINE" \
    -kernel "$KERNEL" \
    -global bcm2835-fb.xres=1280 -global bcm2835-fb.yres=720 \
    -drive file="$SD",if=sd,format=raw \
    "${USB_OPT[@]}" \
    -serial file:"$SERIAL" \
    -semihosting \
    "${MONITOR_OPT[@]}" \
    "${NET_OPT[@]}" \
    "${PLUGIN_OPT[@]}" \
    ${QEMU_EXTRA:-} \
    -display "$DISPLAY_OPT"
status=$?
set -e

grep -a 'summary suite=' "$SERIAL" | tr -d '\r' || true
exit "$status"
