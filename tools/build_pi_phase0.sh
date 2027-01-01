#!/usr/bin/env bash
# Build the shared Phase 0 C17 runner as a Circle image for the Pi 3B+, 4 or 5,
# whichever board the Circle tree was configured for (tools/build_circle.sh).
# Usage: tools/build_pi_phase0.sh /path/to/circle
#
# Board images include Circle's Wi-Fi driver; the QEMU image does not, as
# QEMU's raspi3b has no chip. BUILD_DIR moves the staging root.
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
BUILD_DIR="${BUILD_DIR:-$ROOT/build}"
CIRCLEHOME="${1:-${CIRCLEDIR:-}}"

if [ -z "$CIRCLEHOME" ]; then
    echo "usage: $0 /path/to/circle" >&2
    exit 2
fi
if [ ! -d "$CIRCLEHOME" ]; then
    echo "error: Circle directory not found: $CIRCLEHOME" >&2
    exit 2
fi
CIRCLEHOME="$(cd "$CIRCLEHOME" && pwd)"

for need in Rules.mk circle.ld include/circle/startup.h \
    lib/libcircle.a lib/usb/libusb.a lib/input/libinput.a \
    lib/fs/libfs.a lib/sound/libsound.a lib/sched/libsched.a lib/net/libnet.a \
    addon/SDCard/libsdcard.a addon/fatfs/libfatfs.a; do
    if [ ! -e "$CIRCLEHOME/$need" ]; then
        echo "error: missing $CIRCLEHOME/$need; build Circle and its libraries first" >&2
        exit 2
    fi
done

if ! grep -q 'ARM_ALLOW_MULTI_CORE' "$CIRCLEHOME/Config.mk" \
        "$CIRCLEHOME/Config2.mk" 2>/dev/null; then
    echo "error: Circle must be configured with --multicore and rebuilt" >&2
    exit 2
fi

PREFIX64="${PREFIX64:-aarch64-none-elf-}"
if ! command -v "${PREFIX64}gcc" >/dev/null 2>&1; then
    echo "error: ${PREFIX64}gcc not found; set PREFIX64 or add the AArch64 toolchain to PATH" >&2
    exit 2
fi

# A Circle tree built by tools/build_circle.sh qemu makes the QEMU image.
if grep -q 'LEAVE_QEMU_ON_HALT' "$CIRCLEHOME/Config.mk" 2>/dev/null; then
    VARIANT=qemu
    VARIANT_DEFINE=-DBBC_QEMU=1
    if [ "$(sed -n 's/^RASPPI = //p' "$CIRCLEHOME/Config.mk")" = 4 ]; then
        VARIANT=qemu-pi4
    fi
else
    case $(sed -n 's/^RASPPI = //p' "$CIRCLEHOME/Config.mk") in
        3) VARIANT=pi3 ;;
        4) VARIANT=pi4 ;;
        5) VARIANT=pi5 ;;
        *) echo "error: $CIRCLEHOME is not configured for RASPPI 3, 4 or 5" >&2; exit 2 ;;
    esac
    VARIANT_DEFINE=
fi
RASPPI=$(sed -n 's/^RASPPI = //p' "$CIRCLEHOME/Config.mk")

# Board images carry the Wi-Fi driver; QEMU's raspi3b has no chip.
WIFI_LIBS=
WIFI_DEFINE=
if [ "$VARIANT" != qemu ]; then
    for need in addon/wlan/libwlan.a addon/wlan/hostap/wpa_supplicant/libwpa_supplicant.a; do
        if [ ! -e "$CIRCLEHOME/$need" ]; then
            echo "error: missing $CIRCLEHOME/$need; rebuild Circle with tools/build_circle.sh" >&2
            echo "(it fetches the hostap submodule: git -C external/circle submodule update --init addon/wlan/hostap)" >&2
            exit 2
        fi
    done
    WIFI_LIBS='$(CIRCLEHOME)/addon/wlan/hostap/wpa_supplicant/libwpa_supplicant.a \
	$(CIRCLEHOME)/addon/wlan/libwlan.a \
	'
    WIFI_DEFINE=-DBBC_WIFI=1
fi
case $VARIANT in
    pi4|qemu-pi4) IMAGE=kernel8-rpi4.img ;;
    pi5) IMAGE=kernel_2712.img ;;
    *) IMAGE=kernel8.img ;;
esac

# The core is built with link-time optimisation, so the hot loops inline across
# files. Circle links with ld, which loads gcc's LTO plugin when given the
# environment the gcc driver would set. PI_LTO=0 builds without.
LTO_FLAGS=
LTO_LD=
if [ "${PI_LTO:-1}" != 0 ]; then
    case $RASPPI in
        3) LTO_CPU=cortex-a53 ;;
        4) LTO_CPU=cortex-a72 ;;
        *) LTO_CPU=cortex-a76 ;;
    esac
    LTO_WRAPPER="$("${PREFIX64}gcc" -print-prog-name=lto-wrapper)"
    LTO_PLUGIN="$(dirname "$LTO_WRAPPER")/liblto_plugin.so"
    if [ -x "$LTO_WRAPPER" ] && [ -f "$LTO_PLUGIN" ]; then
        LTO_FLAGS="-flto=auto -fno-fat-lto-objects"
        LTO_LD=1
    else
        echo "note: no LTO plugin in the toolchain; building without LTO" >&2
    fi
fi

# Make cannot handle spaces in Circle's include and library paths, so the
# build reaches Circle through a link in the system temp folder.
LINKDIR="$(mktemp -d)"
trap 'rm -r "$LINKDIR"' EXIT
ln -s "$CIRCLEHOME" "$LINKDIR/circle"
CIRCLEHOME="$LINKDIR/circle"

STAGE="$BUILD_DIR/pi-phase0-$VARIANT"
rm -rf "$STAGE"
mkdir -p "$STAGE/test/cpu"
cp -R "$ROOT/src" "$STAGE/src"
cp -R "$ROOT/test/cpu/klaus2m5" "$STAGE/test/cpu/klaus2m5"

# The boot owl's table, made from its picture and kept between builds.
OWL="$BUILD_DIR/bbc_owl_art.inc"
if [ ! -f "$OWL" ] || [ "$ROOT/src/frontend/owl.png" -nt "$OWL" ] ||
   [ "$ROOT/tools/owl_to_c.py" -nt "$OWL" ]; then
    python3 "$ROOT/tools/owl_to_c.py" "$OWL"
fi
cp "$OWL" "$STAGE/src/frontend/bbc_owl_art.inc"

# The build id sits after a marker, so a tool can read it out of a kernel image.
build_id="$(git -C "$ROOT" describe --always --dirty 2>/dev/null || echo unknown)+$(date -u +%Y%m%dT%H%MZ)"
cat > "$STAGE/src/platform_circle/version.cpp" <<EOF
#include "version.h"

extern "C" const char bbc_build_id[] = BBC_BUILD_MARKER "$build_id";
EOF

cat > "$STAGE/Makefile" <<EOF
CIRCLEHOME := $CIRCLEHOME
AARCH := 64
RASPPI := $RASPPI
STDLIB_SUPPORT := 1
PREFIX64 := $PREFIX64
OPTIMIZE := -O3 -DNDEBUG $LTO_FLAGS
C_STANDARD := -std=c17

OBJS := \\
	src/platform_circle/main.o \\
	src/platform_circle/kernel.o \\
	src/platform_circle/board.o \\
	src/platform_circle/live.o \\
	src/platform_circle/display.o \\
	src/platform_circle/pads.o \\
	src/platform_circle/mouse.o \\
	src/platform_circle/boot_screen.o \\
	src/platform_circle/sdcard.o \\
	src/platform_circle/remote.o \\
	src/platform_circle/control.o \\
	src/platform_circle/netauth.o \\
	src/platform_circle/version.o \\
	src/platform_circle/netwatch.o \\
	src/platform_circle/ntp.o \\
	src/frontend/ctl_proto.o \\
	src/frontend/ctl_auth.o \\
	src/frontend/ctl_chatter.o \\
	src/frontend/crashrec.o \\
	src/frontend/ctl_machine.o \\
	src/frontend/ctl_run.o \\
	src/frontend/ctl_debug.o \\
	src/frontend/ctl_session.o \\
	src/frontend/ctl_path.o \\
	src/frontend/ctl_files.o \\
	src/frontend/ctl_basic.o \\
	src/frontend/ctl_media.o \\
	src/frontend/ctl_screen.o \\
	src/frontend/ctl_img.o \\
	src/frontend/ctl_bmp.o \\
	src/frontend/ctl_config.o \\
	src/frontend/basic_tok.o \\
	src/frontend/basic_tokens.o \\
	src/frontend/dis6502.o \\
	src/frontend/rfb_server.o \\
	src/frontend/vnc_des.o \\
	src/frontend/bbc_keysym.o \\
	src/frontend/bbc_canvas.o \\
	src/frontend/bbc_fps.o \\
	src/frontend/bbc_hudclk.o \\
	src/frontend/bbc_scale.o \\
	src/frontend/bbc_present.o \\
	src/frontend/bbc_track.o \\
	src/frontend/bbc_pace.o \\
	src/frontend/bbc_notice.o \\
	src/frontend/card_queue.o \\
	src/frontend/bbc_problems.o \\
	src/frontend/bbc_report.o \\
	src/frontend/bbc_netwatch.o \\
	src/frontend/bbc_sntp.o \\
	src/frontend/bbc_clock.o \\
	src/frontend/bbc_layout.o \\
	src/frontend/bbc_logpane.o \\
	src/frontend/bbc_logq.o \\
	src/frontend/bbc_speed.o \\
	src/frontend/bbc_idle.o \\
	src/frontend/bbc_stats.o \\
	src/frontend/bbc_eco.o \\
	src/frontend/bbc_fan.o src/frontend/bbc_case.o src/frontend/bbc_pins.o \\
	src/frontend/bbc_thermal.o \\
	src/frontend/bbc_status.o \\
	src/frontend/bbc_statusbar.o \\
	src/frontend/bbc_owl.o \\
	src/frontend/bbc_kbdlay.o \\
	src/frontend/bbc_pckbd.o \\
	src/frontend/bbc_keymap.o \\
	src/frontend/bbc_keychord.o \\
	src/frontend/bbc_keyhold.o \\
	src/frontend/bbc_pointer.o \\
	src/frontend/bbc_config.o \\
	src/frontend/bbc_joy.o \\
	src/frontend/bbc_wifi.o \\
	src/frontend/bbc_board.o \\
	src/frontend/bbc_compat.o \\
	src/frontend/bbc_host.o \\
	src/frontend/bbc_cost.o \\
	src/frontend/bbc_display.o \\
	src/frontend/bbc_guard.o \\
	src/frontend/bbc_addon.o \\
	src/frontend/bbc_menu.o \\
	src/frontend/bbc_romscan.o \\
	src/frontend/bbc_romindex.o \\
	src/platform/platform_pi.o \\
	src/runner_main.o \\
	src/harness/bbc_harness.o \\
	src/harness/format.o \\
	src/harness/trace.o \\
	src/harness/phase0.o \\
	src/harness/scenario.o \\
	src/harness/scenario_exec.o \\
	src/harness/sha256.o \\
	src/emulator/shared/acorn_machine.o \\
	src/emulator/shared/acorn_boot.o \\
	src/emulator/shared/acorn_debug.o \\
	src/emulator/electron/elk_machine.o \\
	src/emulator/electron/elk_exp.o \\
	src/emulator/electron/elk_ap5.o \\
	src/emulator/electron/elk_sd.o \\
	src/emulator/shared/sd_spi.o \\
	src/emulator/shared/tape.o \\
	src/emulator/shared/tape_src.o \\
	src/emulator/shared/tape_uef.o \\
	src/emulator/shared/tape_csw.o \\
	src/emulator/shared/tape_wav.o \\
	src/emulator/shared/tape_pcm.o \\
	src/emulator/shared/tape_write.o \\
	src/emulator/shared/tape_file.o \\
	src/emulator/shared/inflate.o \\
	src/emulator/electron/elk_ula.o \\
	src/emulator/electron/elk_tape.o \\
	src/emulator/electron/elk_timing.o \\
	src/emulator/shared/acorn_text.o \\
	src/emulator/electron/elk_keys.o \\
	src/emulator/bbc/bbc_machine.o \\
	src/emulator/bbc/bbc_rtc.o \\
	src/emulator/bbc/bbc_rtc_clock.o \\
	src/emulator/bbc/bbc_sound.o \\
	src/emulator/bbc/bbc_cassette.o \\
	src/emulator/bbc/bbc_serial.o \\
	src/emulator/bbc/bbc_keyboard.o \\
	src/emulator/bbc/bbc_rom.o \\
	src/emulator/bbc/bbc_carrier.o \\
	src/emulator/bbc/bbc_media.o \\
	src/emulator/bbc/bbc_memmap.o \\
	src/emulator/bbc/bbc_video.o \\
	src/emulator/bbc/bbc_crtc.o \\
	src/emulator/bbc/i8271.o \\
	src/emulator/bbc/bbc_adc.o \\
	src/emulator/bbc/bbc_amx.o \\
	src/emulator/bbc/bbc_amx_port.o \\
	src/emulator/shared/via6522.o \\
	src/emulator/shared/keyq.o \\
	src/emulator/shared/tube_ula.o \\
	src/emulator/shared/tube_cpu.o \\
	src/emulator/shared/tube_65c02.o \\
	src/emulator/shared/tube_z80.o \\
	src/cpu/yaze/simz80.o \\
	src/emulator/shared/tube_6809.o \\
	src/cpu/mc6809nc/mc6809.o \\
	src/emulator/shared/tube_80186.o \\
	src/cpu/cpu80186/cpu80186.o \\
	src/cpu/cpu80186/iop80186.o \\
	src/cpu/cpu80186/mem80186.o \\
	src/emulator/shared/tube_arm2.o \\
	src/cpu/mame_arm/arm.o \\
	src/emulator/shared/bus1m.o \\
	src/emulator/shared/bus_jim.o \\
	src/emulator/shared/bus_scsi.o \\
	src/emulator/shared/bus_music5000.o \\
	src/emulator/shared/bus_beebsid.o \\
	src/audio/fastsid/fastsid.o \\
	src/emulator/shared/tube_run.o \\
	src/emulator/shared/wd1770.o \\
	src/emulator/shared/disc_track.o \\
	src/emulator/shared/disc_image.o \\
	src/emulator/shared/disc_cells.o \\
	src/emulator/shared/disc_hfe.o \\
	src/emulator/shared/disc_fsd.o \\
	src/emulator/shared/disc_open.o \\
	src/emulator/shared/sdcard.o \\
	src/emulator/shared/mmc_volume.o \\
	src/emulator/bbc/sn76489.o \\
	src/emulator/shared/audio_ring.o \\
	src/cpu/qe6502/src/qe6502.o

LIBS := \\
	${WIFI_LIBS}\$(CIRCLEHOME)/addon/SDCard/libsdcard.a \\
	\$(CIRCLEHOME)/addon/fatfs/libfatfs.a \\
	\$(CIRCLEHOME)/lib/net/libnet.a \\
	\$(CIRCLEHOME)/lib/sched/libsched.a \\
	\$(CIRCLEHOME)/lib/sound/libsound.a \\
	\$(CIRCLEHOME)/lib/usb/libusb.a \\
	\$(CIRCLEHOME)/lib/input/libinput.a \\
	\$(CIRCLEHOME)/lib/fs/libfs.a \\
	\$(CIRCLEHOME)/lib/libcircle.a

DEFINE += -DBBC_PI_TARGET=1 -DQE6502_NO_ABI=1 -DARM_ALLOW_MULTI_CORE $VARIANT_DEFINE $WIFI_DEFINE
CFLAGS += -I src/harness -I src/platform -I src/platform_circle -I src/emulator/shared -I src/emulator/bbc -I src/emulator/electron -I src/frontend \\
	-I src/cpu/qe6502/include -I test/cpu/klaus2m5

include \$(CIRCLEHOME)/Rules.mk
-include \$(DEPS)
EOF

LD_ARG=()
if [ -n "$LTO_LD" ]; then
    cat > "$LINKDIR/ld-lto.sh" <<EOF
#!/bin/sh
export COLLECT_GCC="\$(command -v ${PREFIX64}gcc)"
export COLLECT_LTO_WRAPPER="$LTO_WRAPPER"
export COLLECT_GCC_OPTIONS="'-O3' '-flto' '-nostdlib' '-mcpu=$LTO_CPU' '-mlittle-endian'"
exec ${PREFIX64}ld -plugin "$LTO_PLUGIN" -plugin-opt="$LTO_WRAPPER" \\
    -plugin-opt=-fresolution="$STAGE/lto.res" -plugin-opt=-flinker-output=exec "\$@"
EOF
    chmod +x "$LINKDIR/ld-lto.sh"
    LD_ARG=(LD="$LINKDIR/ld-lto.sh")
fi
make -C "$STAGE" -j"$(nproc)" "${LD_ARG[@]}"

# Circle halts silently at start-up when the kernel ends past KERNEL_MAX_SIZE,
# so a kernel that does not fit fails the build instead.
limit=$(sed -n 's/.*-DKERNEL_MAX_SIZE=\([0-9a-fA-Fx]*\).*/\1/p' "$CIRCLEHOME/Config.mk" | head -n 1)
limit=$((${limit:-0x200000}))
used=$("${PREFIX64}size" "$STAGE/${IMAGE%.img}.elf" | awk 'NR == 2 { print $4 }')
if [ "$used" -gt "$limit" ]; then
    echo "error: the kernel takes $used bytes, over Circle's KERNEL_MAX_SIZE of $limit;" >&2
    echo "rebuild Circle with tools/build_circle.sh, which raises it" >&2
    exit 1
fi
echo "Pi Phase 0 image: $STAGE/$IMAGE ($used of $limit bytes)"
