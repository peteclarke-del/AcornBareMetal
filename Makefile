CC ?= gcc
CPPFLAGS ?=
CFLAGS ?= -std=c17 -O3 -DNDEBUG -flto -Wall -Wextra -Wpedantic
LDFLAGS ?= -flto -lm

CPPFLAGS += -D_POSIX_C_SOURCE=200809L -DQE6502_NO_ABI=1 \
            -Isrc/harness -Isrc/platform -Isrc/emulator/shared -Isrc/emulator/bbc -Isrc/emulator/electron -Isrc/frontend \
            -Isrc/cpu/qe6502/include -Itest/cpu/klaus2m5

# Second-processor cores and 1 MHz bus devices, with the files that wrap them.
EXPANSION_SRCS := \
	src/emulator/shared/tube_65c02.c \
	src/emulator/shared/tube_z80.c src/cpu/yaze/simz80.c \
	src/emulator/shared/tube_6809.c src/cpu/mc6809nc/mc6809.c \
	src/emulator/shared/tube_80186.c src/cpu/cpu80186/cpu80186.c src/cpu/cpu80186/iop80186.c src/cpu/cpu80186/mem80186.c \
	src/emulator/shared/tube_arm2.c src/cpu/mame_arm/arm.c \
	src/emulator/shared/bus1m.c src/emulator/shared/bus_jim.c src/emulator/shared/bus_scsi.c \
	src/emulator/shared/bus_music5000.c src/emulator/shared/bus_beebsid.c src/audio/fastsid/fastsid.c

HARNESS_SOURCES := \
	src/harness/bbc_harness.c \
	src/harness/format.c \
	src/harness/scenario.c \
	src/harness/scenario_exec.c \
	src/harness/sha256.c \
	src/harness/trace.c \
	src/harness/phase0.c \
	src/frontend/bbc_config.c \
	src/frontend/bbc_joy.c \
	src/frontend/bbc_speed.c \
	src/frontend/bbc_fan.c src/frontend/bbc_case.c src/frontend/bbc_pins.c \
	src/frontend/bbc_romscan.c \
	src/frontend/bbc_notice.c \
	src/frontend/bbc_problems.c \
	src/frontend/bbc_report.c \
	src/frontend/bbc_board.c src/frontend/bbc_compat.c src/frontend/bbc_cost.c src/frontend/bbc_display.c src/frontend/bbc_guard.c \
	src/frontend/bbc_host.c \
	src/frontend/bbc_addon.c \
	src/emulator/shared/acorn_machine.c src/emulator/shared/acorn_boot.c src/emulator/shared/acorn_debug.c src/emulator/shared/via6522.c src/emulator/shared/keyq.c \
	src/emulator/shared/tube_ula.c src/emulator/shared/tube_cpu.c $(EXPANSION_SRCS) src/emulator/shared/tube_run.c \
	src/emulator/electron/elk_machine.c src/emulator/electron/elk_exp.c src/emulator/electron/elk_sd.c src/emulator/shared/sd_spi.c src/emulator/electron/elk_ap5.c \
	src/emulator/electron/elk_ula.c src/emulator/electron/elk_tape.c \
	src/emulator/electron/elk_timing.c \
	src/emulator/shared/acorn_text.c \
	src/emulator/electron/elk_keys.c \
	src/emulator/bbc/bbc_machine.c \
	src/emulator/bbc/bbc_rtc.c \
	src/emulator/bbc/bbc_rtc_clock.c \
	src/emulator/bbc/bbc_sound.c \
	src/emulator/bbc/bbc_cassette.c \
	src/emulator/bbc/bbc_serial.c \
	src/emulator/bbc/bbc_keyboard.c \
	src/emulator/bbc/bbc_rom.c \
	src/emulator/bbc/bbc_carrier.c \
	src/emulator/bbc/bbc_media.c \
	src/emulator/bbc/bbc_memmap.c \
	src/emulator/bbc/bbc_video.c \
	src/emulator/bbc/bbc_crtc.c \
	src/emulator/bbc/i8271.c src/emulator/bbc/bbc_adc.c src/emulator/bbc/bbc_amx.c src/emulator/bbc/bbc_amx_port.c \
	src/emulator/shared/wd1770.c src/emulator/shared/disc_track.c src/emulator/shared/disc_image.c src/emulator/shared/disc_cells.c src/emulator/shared/disc_hfe.c src/emulator/shared/disc_fsd.c src/emulator/shared/disc_open.c \
	src/emulator/shared/sdcard.c \
	src/emulator/shared/tape.c src/emulator/shared/tape_src.c src/emulator/shared/tape_uef.c src/emulator/shared/tape_csw.c src/emulator/shared/tape_wav.c src/emulator/shared/tape_pcm.c src/emulator/shared/tape_write.c src/emulator/shared/tape_file.c src/emulator/shared/inflate.c \
	src/emulator/shared/mmc_volume.c \
	src/emulator/bbc/sn76489.c src/emulator/shared/audio_ring.c \
	src/platform/platform_host.c \
	src/cpu/qe6502/src/qe6502.c \
	src/runner_main.c

HARNESS_HEADERS := $(wildcard src/harness/*.h src/platform/*.h src/emulator/*/*.h src/frontend/*.h) \
	src/cpu/qe6502/include/qe6502/qe6502.h

BUILD_DIR := build
HOST_RUNNER := $(BUILD_DIR)/bbc-harness
PHASE0_JSON := $(BUILD_DIR)/phase0-host.json
SCENARIO_JSON := $(BUILD_DIR)/scenarios-host.json
SMOKE_BIN := $(BUILD_DIR)/synthetic-smoke
SMOKE_SOURCES := test/smoke/synthetic_rom_smoke.c src/cpu/qe6502/src/qe6502.c
VIDEO_TEST_BIN := $(BUILD_DIR)/video-test
PICGOLDEN_TEST_BIN := $(BUILD_DIR)/picgolden-test
PICCACHE_TEST_BIN := $(BUILD_DIR)/piccache-test
KEYMAP_TEST_BIN := $(BUILD_DIR)/keymap-test
KEYSYM_TEST_BIN := $(BUILD_DIR)/keysym-test
KEYCHORD_TEST_BIN := $(BUILD_DIR)/keychord-test
KEYHOLD_TEST_BIN := $(BUILD_DIR)/keyhold-test
POINTER_TEST_BIN := $(BUILD_DIR)/pointer-test
CANVAS_TEST_BIN := $(BUILD_DIR)/canvas-test
FPS_TEST_BIN := $(BUILD_DIR)/fps-test
PACE_TEST_BIN := $(BUILD_DIR)/pace-test
TRACK_TEST_BIN := $(BUILD_DIR)/track-test
HUDCLK_TEST_BIN := $(BUILD_DIR)/hudclk-test
SPEED_TEST_BIN := $(BUILD_DIR)/speed-test
SCALE_TEST_BIN := $(BUILD_DIR)/scale-test
DISPLAY_TEST_BIN := $(BUILD_DIR)/display-test
PRESENT_TEST_BIN := $(BUILD_DIR)/present-test
LAYOUT_TEST_BIN := $(BUILD_DIR)/layout-test
LOGPANE_TEST_BIN := $(BUILD_DIR)/logpane-test
CHATTER_TEST_BIN := $(BUILD_DIR)/ctl-chatter-test
CRASHREC_TEST_BIN := $(BUILD_DIR)/crashrec-test
LOGQ_TEST_BIN := $(BUILD_DIR)/logq-test
HOST_TEST_BIN := $(BUILD_DIR)/host-test
COST_TEST_BIN := $(BUILD_DIR)/cost-test
COST_MATRIX_BIN := $(BUILD_DIR)/cost-matrix-test
GUARD_TEST_BIN := $(BUILD_DIR)/guard-test
STATUS_TEST_BIN := $(BUILD_DIR)/status-test
STATUSBAR_TEST_BIN := $(BUILD_DIR)/statusbar-test
ADDON_TEST_BIN := $(BUILD_DIR)/addon-test
NOTICE_TEST_BIN := $(BUILD_DIR)/notice-test
PROBLEMS_TEST_BIN := $(BUILD_DIR)/problems-test
NETWATCH_TEST_BIN := $(BUILD_DIR)/netwatch-test
SNTP_TEST_BIN := $(BUILD_DIR)/sntp-test
CLOCK_TEST_BIN := $(BUILD_DIR)/clock-test
CARDQUEUE_TEST_BIN := $(BUILD_DIR)/card-queue-test
IDLE_TEST_BIN := $(BUILD_DIR)/idle-test
STATS_TEST_BIN := $(BUILD_DIR)/stats-test
ECO_TEST_BIN := $(BUILD_DIR)/eco-test
THERMAL_TEST_BIN := $(BUILD_DIR)/thermal-test
FAN_TEST_BIN := $(BUILD_DIR)/fan-test
PINS_TEST_BIN := $(BUILD_DIR)/pins-test
CASE_TEST_BIN := $(BUILD_DIR)/case-test
OWL_TEST_BIN := $(BUILD_DIR)/owl-test
KBDLAY_TEST_BIN := $(BUILD_DIR)/kbdlay-test
JOY_TEST_BIN := $(BUILD_DIR)/joy-test
PCKBD_TEST_BIN := $(BUILD_DIR)/pckbd-test
FDC_TEST_BIN := $(BUILD_DIR)/fdc-test
WD1770_TEST_BIN := $(BUILD_DIR)/wd1770-test
DISCTRACK_TEST_BIN := $(BUILD_DIR)/disctrack-test
DISCHFE_TEST_BIN := $(BUILD_DIR)/dischfe-test
DISCFSD_TEST_BIN := $(BUILD_DIR)/discfsd-test
SOUND_TEST_BIN := $(BUILD_DIR)/sound-test
SDCARD_TEST_BIN := $(BUILD_DIR)/sdcard-test
SDCARD_SCRATCH ?= $(BUILD_DIR)/sdcard-scratch
VIA_TEST_BIN := $(BUILD_DIR)/via-test
BBC_CHIP_TEST_BIN := $(BUILD_DIR)/bbc-chip-test
VIA6522_TEST_BIN := $(BUILD_DIR)/via6522-test
VIADIFF_TEST_BIN := $(BUILD_DIR)/via-diff-test
ADC_TEST_BIN := $(BUILD_DIR)/adc-test
AMX_TEST_BIN := $(BUILD_DIR)/amx-test
TUBE_ULA_TEST_BIN := $(BUILD_DIR)/tube-ula-test
TUBE_65C02_TEST_BIN := $(BUILD_DIR)/tube-65c02-test
TUBE_Z80_TEST_BIN := $(BUILD_DIR)/tube-z80-test
TUBE_6809_TEST_BIN := $(BUILD_DIR)/tube-6809-test
TUBE_80186_TEST_BIN := $(BUILD_DIR)/tube-80186-test
TUBE_ARM2_TEST_BIN := $(BUILD_DIR)/tube-arm2-test
BUS1M_TEST_BIN := $(BUILD_DIR)/bus1m-test
BUS_JIM_TEST_BIN := $(BUILD_DIR)/bus-jim-test
BUS_MUSIC5000_TEST_BIN := $(BUILD_DIR)/bus-music5000-test
BUS_BEEBSID_TEST_BIN := $(BUILD_DIR)/bus-beebsid-test
BUS_SCSI_TEST_BIN := $(BUILD_DIR)/bus-scsi-test
TUBE_RUN_TEST_BIN := $(BUILD_DIR)/tube-run-test
TUBE_OWN_TEST_BIN := $(BUILD_DIR)/tube-own-test
KEYQ_BBC_BIN := $(BUILD_DIR)/keyq-bbc-test
KEYQ_ELK_BIN := $(BUILD_DIR)/keyq-elk-test
KEYQ_BIN := $(BUILD_DIR)/keyq-test
ACORNBOOT_BIN := $(BUILD_DIR)/acorn-boot-test
VIA_TRACE_BBC_BIN := $(BUILD_DIR)/via-trace-bbc-test
VIA_TRACE_AP5_BIN := $(BUILD_DIR)/via-trace-ap5-test
ACORN_TEST_BIN := $(BUILD_DIR)/acorn-test
OC_DIFF_TEST_BIN := $(BUILD_DIR)/oc-diff-test
ACORN_STATUS_TEST_BIN := $(BUILD_DIR)/acorn-status-test
RAM_TEST_BIN := $(BUILD_DIR)/ram-test
CARRIER_TEST_BIN := $(BUILD_DIR)/carrier-test
ELK_ULA_TEST_BIN := $(BUILD_DIR)/elk-ula-test
ELK_TIMING_TEST_BIN := $(BUILD_DIR)/elk-timing-test
BBC_TIMING_TEST_BIN := $(BUILD_DIR)/bbc-timing-test
BBC_STRETCH_TEST_BIN := $(BUILD_DIR)/bbc-stretch-test
BBC_CRTC_TEST_BIN := $(BUILD_DIR)/bbc-crtc-test
BBC_RTC_TEST_BIN := $(BUILD_DIR)/bbc-rtc-clock-test
BBC_VIDLOG_TEST_BIN := $(BUILD_DIR)/bbc-vidlog-test
IRQ_TIMING_TEST_BIN := $(BUILD_DIR)/irq-timing-test
CPU_BUS_TEST_BIN := $(BUILD_DIR)/cpu-bus-test
M6809_TEST_BIN := $(BUILD_DIR)/m6809-test
ACORN_TEXT_TEST_BIN := $(BUILD_DIR)/acorn-text-test
ELK_KEYS_TEST_BIN := $(BUILD_DIR)/elk-keys-test
ELK_TAPE_TEST_BIN := $(BUILD_DIR)/elk-tape-test
INFLATE_TEST_BIN := $(BUILD_DIR)/inflate-test
TAPE_SRC_TEST_BIN := $(BUILD_DIR)/tape-src-test
TAPE_WRITE_TEST_BIN := $(BUILD_DIR)/tape-write-test
TAPE_PCM_TEST_BIN := $(BUILD_DIR)/tape-pcm-test
TAPE_WAV_TEST_BIN := $(BUILD_DIR)/tape-wav-test
ELK_VIDEO_TEST_BIN := $(BUILD_DIR)/elk-video-test
ELK_MACHINE_TEST_BIN := $(BUILD_DIR)/elk-machine-test
ELK_AP5_TEST_BIN := $(BUILD_DIR)/elk-ap5-test
ELK_SD_TEST_BIN := $(BUILD_DIR)/elk-sd-test
SD_SPI_TEST_BIN := $(BUILD_DIR)/sd-spi-test
CONFIG_TEST_BIN := $(BUILD_DIR)/config-test
WIFI_TEST_BIN := $(BUILD_DIR)/wifi-test
MENU_TEST_BIN := $(BUILD_DIR)/menu-test
BOARD_TEST_BIN := $(BUILD_DIR)/board-test
COMPAT_TEST_BIN := $(BUILD_DIR)/compat-test
ROMSCAN_TEST_BIN := $(BUILD_DIR)/romscan-test
DIS6502_TEST_BIN := $(BUILD_DIR)/dis6502-test
BASIC_TOK_TEST_BIN := $(BUILD_DIR)/basic-tok-test
BASICTOOL_BIN := $(BUILD_DIR)/basictool
CTL_TEST_BIN := $(BUILD_DIR)/ctl-test
CTLPATH_TEST_BIN := $(BUILD_DIR)/ctlpath-test
DEBUGTAB_TEST_BIN := $(BUILD_DIR)/debugtab-test
DEBUG_TEST_BIN := $(BUILD_DIR)/debug-test
DES_TEST_BIN := $(BUILD_DIR)/des-test
RFB_TEST_BIN := $(BUILD_DIR)/rfb-test
RFB_HOST_SERVER := $(BUILD_DIR)/rfb-host-server
CTL_HOST_SERVER := $(BUILD_DIR)/ctl-host-server
RFB_SOURCES := src/frontend/rfb_server.c src/frontend/vnc_des.c
RFB_HEADERS := src/frontend/rfb_server.h src/frontend/vnc_des.h
MACHINE_SOURCES := \
	src/emulator/bbc/bbc_machine.c \
	src/emulator/bbc/bbc_rtc.c \
	src/emulator/bbc/bbc_rtc_clock.c \
	src/emulator/bbc/bbc_sound.c \
	src/emulator/bbc/bbc_cassette.c \
	src/emulator/bbc/bbc_serial.c \
	src/emulator/bbc/bbc_keyboard.c \
	src/emulator/bbc/bbc_rom.c \
	src/emulator/bbc/bbc_carrier.c \
	src/emulator/bbc/bbc_media.c \
	src/emulator/bbc/bbc_memmap.c \
	src/emulator/bbc/bbc_video.c \
	src/emulator/bbc/bbc_crtc.c \
	src/emulator/bbc/i8271.c src/emulator/bbc/bbc_adc.c src/emulator/shared/wd1770.c src/emulator/shared/disc_track.c src/emulator/shared/disc_image.c src/emulator/shared/disc_cells.c src/emulator/shared/disc_hfe.c src/emulator/shared/disc_fsd.c src/emulator/shared/disc_open.c src/emulator/bbc/sn76489.c src/emulator/shared/audio_ring.c src/emulator/bbc/bbc_amx.c src/emulator/bbc/bbc_amx_port.c \
	src/emulator/shared/sdcard.c src/emulator/shared/tape.c src/emulator/shared/tape_src.c src/emulator/shared/tape_uef.c src/emulator/shared/tape_csw.c src/emulator/shared/tape_wav.c src/emulator/shared/tape_pcm.c src/emulator/shared/tape_write.c src/emulator/shared/tape_file.c src/emulator/shared/inflate.c src/emulator/shared/mmc_volume.c \
	src/emulator/shared/acorn_machine.c src/emulator/shared/acorn_boot.c src/emulator/shared/acorn_debug.c src/emulator/shared/via6522.c src/emulator/shared/keyq.c \
	src/emulator/shared/tube_ula.c src/emulator/shared/tube_cpu.c $(EXPANSION_SRCS) src/emulator/shared/tube_run.c \
	src/emulator/electron/elk_machine.c src/emulator/electron/elk_exp.c src/emulator/electron/elk_sd.c src/emulator/shared/sd_spi.c src/emulator/electron/elk_ap5.c src/emulator/electron/elk_tape.c src/emulator/electron/elk_ula.c src/emulator/electron/elk_timing.c src/emulator/shared/acorn_text.c src/emulator/electron/elk_keys.c \
	src/cpu/qe6502/src/qe6502.c src/harness/format.c

.PHONY: carrier warn asan fuzz hudclk speed cpu-tests cpu-full all host phase0 tsan scenarios smoke unit video picgolden piccache keymap keysym keychord keyhold canvas fps present scale display layout logpane chatter crashrec logq hostboard cost guard status statusbar addon notice problems netwatch sntp clock cardqueue idle statsline eco thermal fan pins case owl kbdlay pckbd joy config wifi board compat romscan romindex dis6502 basictok ctl ctlpath debugtab debug menu des rfb fdc sound via viatrace keyq acornboot via6522 viadiff adc tubeula tube65c02 tubez80 tube6809 tube80186 tubearm2 bus1m busjim busmusic5000 busbeebsid busscsi tuberun tubeown acorn acstatus ram elkula bbctiming bbccrtc bbcrtc bbcchip bbcvidlog bbcstretch cpubus cpu6809 irqtiming elktiming acorntext elkkeys elktape inflate tapesrc tapewrite tapepcm tapewav elkap5 elksd sdspi elkmachine elkvideo ocdiff fixtures test-qa coverage pi-phase0 pi-kernels release-kernels card qemu-phase0 qemu-scenarios qemu-live qemu-menu qemu-vnc qemu-net qemu-ctl qemu-firstrun qemu-pi4 vscode-deps test-vscode clean amx pointer

all: host

host: $(HOST_RUNNER)

$(HOST_RUNNER): $(HARNESS_SOURCES) $(HARNESS_HEADERS) Makefile
	mkdir -p $(BUILD_DIR)
	$(CC) $(CPPFLAGS) $(CFLAGS) $(HARNESS_SOURCES) -o $@ $(LDFLAGS)

phase0: host
	python3 tools/qa/run.py --suite phase0 --binary $(HOST_RUNNER) --report $(PHASE0_JSON)

scenarios: host
	python3 tools/qa/run.py --suite scenarios --binary $(HOST_RUNNER) --report $(SCENARIO_JSON)

$(SMOKE_BIN): $(SMOKE_SOURCES) Makefile
	mkdir -p $(BUILD_DIR)
	$(CC) $(CPPFLAGS) $(CFLAGS) $(SMOKE_SOURCES) -o $@ $(LDFLAGS)

smoke: $(SMOKE_BIN) fixtures
	$(SMOKE_BIN) build/fixtures

UNIT_TESTS := video picgolden piccache keymap keysym keychord keyhold canvas fps pace track hudclk speed present scale display layout logpane chatter crashrec logq hostboard cost guard status statusbar addon notice problems netwatch sntp clock cardqueue idle statsline eco thermal fan pins case owl kbdlay pckbd joy config wifi board compat romscan dis6502 basictok ctl ctlpath debugtab debug menu des rfb fdc sdcard sound via viatrace keyq acornboot via6522 viadiff adc tubeula tube65c02 tubez80 tube6809 tube80186 tubearm2 bus1m busjim busmusic5000 busbeebsid busscsi tuberun tubeown acorn ram elkula bbctiming bbccrtc bbcrtc bbcchip bbcvidlog bbcstretch cpubus cpu6809 irqtiming elktiming acorntext elkkeys elktape inflate tapesrc tapewrite tapepcm tapewav elkap5 elksd sdspi elkmachine elkvideo acstatus ocdiff disctrack dischfe discfsd amx pointer carrier
unit: $(UNIT_TESTS) cpu-tests

video: $(VIDEO_TEST_BIN)
	$(VIDEO_TEST_BIN)

$(VIDEO_TEST_BIN): test/video/video_test.c src/emulator/bbc/bbc_video.c src/emulator/bbc/bbc_crtc.c src/emulator/bbc/bbc_video.h src/emulator/bbc/bbc_vidlog.h src/emulator/bbc/bbc_crtc.h Makefile
	mkdir -p $(BUILD_DIR)
	$(CC) $(CPPFLAGS) $(CFLAGS) test/video/video_test.c src/emulator/bbc/bbc_video.c src/emulator/bbc/bbc_crtc.c -o $@ $(LDFLAGS)

picgolden: $(PICGOLDEN_TEST_BIN)
	$(PICGOLDEN_TEST_BIN)

piccache: $(PICCACHE_TEST_BIN)
	$(PICCACHE_TEST_BIN)

$(PICCACHE_TEST_BIN): test/video/pic_cache_test.c src/emulator/bbc/bbc_video.c src/emulator/bbc/bbc_crtc.c src/emulator/bbc/bbc_video.h src/emulator/bbc/bbc_vidlog.h src/emulator/bbc/bbc_crtc.h Makefile
	mkdir -p $(BUILD_DIR)
	$(CC) $(CPPFLAGS) $(CFLAGS) test/video/pic_cache_test.c src/emulator/bbc/bbc_video.c src/emulator/bbc/bbc_crtc.c -o $@ $(LDFLAGS)

$(PICGOLDEN_TEST_BIN): test/video/pic_golden_test.c src/emulator/bbc/bbc_video.c src/emulator/bbc/bbc_crtc.c src/emulator/bbc/bbc_video.h src/emulator/bbc/bbc_vidlog.h src/emulator/bbc/bbc_crtc.h Makefile
	mkdir -p $(BUILD_DIR)
	$(CC) $(CPPFLAGS) $(CFLAGS) test/video/pic_golden_test.c src/emulator/bbc/bbc_video.c src/emulator/bbc/bbc_crtc.c -o $@ $(LDFLAGS)

keymap: $(KEYMAP_TEST_BIN)
	$(KEYMAP_TEST_BIN)

$(KEYMAP_TEST_BIN): test/frontend/keymap_test.c src/frontend/bbc_keymap.c src/frontend/bbc_keymap.h Makefile
	mkdir -p $(BUILD_DIR)
	$(CC) $(CPPFLAGS) -Isrc/frontend $(CFLAGS) test/frontend/keymap_test.c src/frontend/bbc_keymap.c -o $@ $(LDFLAGS)

keychord: $(KEYCHORD_TEST_BIN)
	$(KEYCHORD_TEST_BIN)

$(KEYCHORD_TEST_BIN): test/frontend/keychord_test.c src/frontend/bbc_keychord.c src/frontend/bbc_keychord.h Makefile
	mkdir -p $(BUILD_DIR)
	$(CC) $(CPPFLAGS) -Isrc/frontend $(CFLAGS) test/frontend/keychord_test.c src/frontend/bbc_keychord.c -o $@ $(LDFLAGS)

pointer: $(POINTER_TEST_BIN)
	$(POINTER_TEST_BIN)

$(POINTER_TEST_BIN): test/frontend/pointer_test.c src/frontend/bbc_pointer.c src/frontend/bbc_pointer.h Makefile
	mkdir -p $(BUILD_DIR)
	$(CC) $(CPPFLAGS) -Isrc/frontend $(CFLAGS) test/frontend/pointer_test.c src/frontend/bbc_pointer.c -o $@ $(LDFLAGS)

keyhold: $(KEYHOLD_TEST_BIN)
	$(KEYHOLD_TEST_BIN)

$(KEYHOLD_TEST_BIN): test/frontend/keyhold_test.c src/frontend/bbc_keyhold.c src/frontend/bbc_keyhold.h Makefile
	mkdir -p $(BUILD_DIR)
	$(CC) $(CPPFLAGS) -Isrc/frontend $(CFLAGS) test/frontend/keyhold_test.c src/frontend/bbc_keyhold.c -o $@ $(LDFLAGS)

keysym: $(KEYSYM_TEST_BIN)
	$(KEYSYM_TEST_BIN)

$(KEYSYM_TEST_BIN): test/frontend/keysym_test.c src/frontend/bbc_keysym.c src/frontend/bbc_keysym.h src/frontend/bbc_keymap.c src/frontend/bbc_keymap.h Makefile
	mkdir -p $(BUILD_DIR)
	$(CC) $(CPPFLAGS) -Isrc/frontend $(CFLAGS) test/frontend/keysym_test.c src/frontend/bbc_keysym.c src/frontend/bbc_keymap.c -o $@ $(LDFLAGS)

canvas: $(CANVAS_TEST_BIN)
	$(CANVAS_TEST_BIN)

$(CANVAS_TEST_BIN): test/frontend/canvas_test.c src/frontend/bbc_canvas.c src/frontend/bbc_canvas.h src/frontend/bbc_menu.h src/frontend/bbc_config.h src/emulator/bbc/bbc_video.c $(HARNESS_HEADERS) Makefile
	mkdir -p $(BUILD_DIR)
	$(CC) $(CPPFLAGS) -Isrc/frontend $(CFLAGS) test/frontend/canvas_test.c src/frontend/bbc_canvas.c src/frontend/bbc_statusbar.c src/frontend/bbc_status.c src/harness/format.c src/emulator/bbc/bbc_video.c src/emulator/bbc/bbc_crtc.c -o $@ $(LDFLAGS)

layout: $(LAYOUT_TEST_BIN)
	$(LAYOUT_TEST_BIN)

$(LAYOUT_TEST_BIN): test/frontend/layout_test.c src/frontend/bbc_layout.c src/frontend/bbc_layout.h src/frontend/bbc_statusbar.c src/frontend/bbc_statusbar.h src/frontend/bbc_status.c src/frontend/bbc_scale.c src/frontend/bbc_scale.h Makefile
	mkdir -p $(BUILD_DIR)
	$(CC) $(CPPFLAGS) -Isrc/frontend $(CFLAGS) test/frontend/layout_test.c src/frontend/bbc_layout.c src/frontend/bbc_statusbar.c src/frontend/bbc_status.c src/harness/format.c src/frontend/bbc_scale.c -o $@ $(LDFLAGS)

logpane: $(LOGPANE_TEST_BIN)
	$(LOGPANE_TEST_BIN)

$(LOGPANE_TEST_BIN): test/frontend/logpane_test.c src/frontend/bbc_logpane.c src/frontend/bbc_logpane.h src/frontend/bbc_layout.h Makefile
	mkdir -p $(BUILD_DIR)
	$(CC) $(CPPFLAGS) -Isrc/frontend $(CFLAGS) test/frontend/logpane_test.c src/frontend/bbc_logpane.c -o $@ $(LDFLAGS)

chatter: $(CHATTER_TEST_BIN)
	$(CHATTER_TEST_BIN)

$(CHATTER_TEST_BIN): test/frontend/ctl_chatter_test.c src/frontend/ctl_chatter.c src/frontend/ctl_chatter.h Makefile
	mkdir -p $(BUILD_DIR)
	$(CC) $(CPPFLAGS) -Isrc/frontend $(CFLAGS) test/frontend/ctl_chatter_test.c src/frontend/ctl_chatter.c -o $@ $(LDFLAGS)

crashrec: $(CRASHREC_TEST_BIN)
	$(CRASHREC_TEST_BIN)

$(CRASHREC_TEST_BIN): test/frontend/crashrec_test.c src/frontend/crashrec.c src/frontend/crashrec.h Makefile
	mkdir -p $(BUILD_DIR)
	$(CC) $(CPPFLAGS) -Isrc/frontend $(CFLAGS) test/frontend/crashrec_test.c src/frontend/crashrec.c src/harness/format.c -o $@ $(LDFLAGS)

logq: $(LOGQ_TEST_BIN)
	$(LOGQ_TEST_BIN)

$(LOGQ_TEST_BIN): test/frontend/logq_test.c src/frontend/bbc_logq.c src/frontend/bbc_logq.h Makefile
	mkdir -p $(BUILD_DIR)
	$(CC) $(CPPFLAGS) -Isrc/frontend $(CFLAGS) test/frontend/logq_test.c src/frontend/bbc_logq.c -o $@ -pthread $(LDFLAGS)

scale: $(SCALE_TEST_BIN)
	$(SCALE_TEST_BIN)

display: $(DISPLAY_TEST_BIN)
	$(DISPLAY_TEST_BIN)

$(DISPLAY_TEST_BIN): test/frontend/display_test.c src/frontend/bbc_display.c src/frontend/bbc_display.h src/frontend/bbc_scale.h Makefile
	mkdir -p $(BUILD_DIR)
	$(CC) $(CPPFLAGS) -Isrc/frontend $(CFLAGS) test/frontend/display_test.c src/frontend/bbc_display.c -o $@ $(LDFLAGS)

present: $(PRESENT_TEST_BIN)
	$(PRESENT_TEST_BIN)

$(PRESENT_TEST_BIN): test/frontend/present_test.c src/frontend/bbc_present.c src/frontend/bbc_present.h src/frontend/bbc_scale.c src/emulator/bbc/bbc_video.c src/emulator/bbc/bbc_crtc.c test/frontend/neon_shim.h Makefile
	mkdir -p $(BUILD_DIR)
	$(CC) $(CPPFLAGS) -Isrc/frontend -Itest/frontend $(CFLAGS) -DBBC_PRESENT_NEON_SHIM -Dbbc_present_line=present_line_neon -c src/frontend/bbc_present.c -o $@.neon.o
	$(CC) $(CPPFLAGS) -Isrc/frontend $(CFLAGS) test/frontend/present_test.c src/frontend/bbc_present.c src/frontend/bbc_scale.c src/emulator/bbc/bbc_video.c src/emulator/bbc/bbc_crtc.c $@.neon.o -o $@ $(LDFLAGS)

$(SCALE_TEST_BIN): test/frontend/scale_test.c src/frontend/bbc_scale.c src/frontend/bbc_scale.h src/emulator/bbc/bbc_video.h Makefile
	mkdir -p $(BUILD_DIR)
	$(CC) $(CPPFLAGS) -Isrc/frontend $(CFLAGS) test/frontend/scale_test.c src/frontend/bbc_scale.c -o $@ $(LDFLAGS)

hostboard: $(HOST_TEST_BIN)
	$(HOST_TEST_BIN)

$(HOST_TEST_BIN): test/frontend/host_test.c src/frontend/bbc_host.c src/frontend/bbc_host.h Makefile
	@mkdir -p $(BUILD_DIR)
	$(CC) $(CPPFLAGS) -Isrc/frontend $(CFLAGS) test/frontend/host_test.c src/frontend/bbc_host.c -o $@ $(LDFLAGS)

cost: $(COST_TEST_BIN) $(COST_MATRIX_BIN)
	$(COST_TEST_BIN)
	$(COST_MATRIX_BIN)

status: $(STATUS_TEST_BIN)
	$(STATUS_TEST_BIN)

$(STATUS_TEST_BIN): test/frontend/status_test.c src/frontend/bbc_status.c src/frontend/bbc_status.h src/emulator/shared/acorn_status.h Makefile
	@mkdir -p $(BUILD_DIR)
	$(CC) $(CPPFLAGS) $(CFLAGS) test/frontend/status_test.c src/frontend/bbc_status.c src/harness/format.c -o $@ $(LDFLAGS)

statusbar: $(STATUSBAR_TEST_BIN)
	$(STATUSBAR_TEST_BIN)

$(STATUSBAR_TEST_BIN): test/frontend/statusbar_test.c src/frontend/bbc_statusbar.c src/frontend/bbc_statusbar.h src/frontend/bbc_status.c src/frontend/bbc_status.h src/frontend/bbc_scale.c src/frontend/bbc_scale.h Makefile
	@mkdir -p $(BUILD_DIR)
	$(CC) $(CPPFLAGS) $(CFLAGS) test/frontend/statusbar_test.c src/frontend/bbc_statusbar.c src/frontend/bbc_status.c src/frontend/bbc_scale.c src/harness/format.c -o $@ $(LDFLAGS)

$(COST_TEST_BIN): test/frontend/cost_test.c src/frontend/bbc_cost.c src/frontend/bbc_display.c src/frontend/bbc_cost.h src/frontend/bbc_speed.c src/frontend/bbc_speed.h src/frontend/bbc_host.c src/frontend/bbc_host.h src/frontend/bbc_scale.h Makefile
	@mkdir -p $(BUILD_DIR)
	$(CC) $(CPPFLAGS) -Isrc/frontend $(CFLAGS) test/frontend/cost_test.c src/frontend/bbc_cost.c src/frontend/bbc_display.c src/frontend/bbc_speed.c src/frontend/bbc_host.c -o $@ $(LDFLAGS)

$(COST_MATRIX_BIN): test/frontend/cost_matrix_test.c src/frontend/bbc_cost.c src/frontend/bbc_display.c src/frontend/bbc_cost.h src/frontend/bbc_speed.c src/frontend/bbc_speed.h src/frontend/bbc_host.c src/frontend/bbc_host.h src/frontend/bbc_scale.h Makefile
	@mkdir -p $(BUILD_DIR)
	$(CC) $(CPPFLAGS) -Isrc/frontend $(CFLAGS) test/frontend/cost_matrix_test.c src/frontend/bbc_cost.c src/frontend/bbc_display.c src/frontend/bbc_speed.c src/frontend/bbc_host.c -o $@ $(LDFLAGS)

guard: $(GUARD_TEST_BIN)
	$(GUARD_TEST_BIN)

$(GUARD_TEST_BIN): test/frontend/guard_test.c src/frontend/bbc_guard.c src/frontend/bbc_guard.h src/frontend/bbc_speed.h Makefile
	@mkdir -p $(BUILD_DIR)
	$(CC) $(CPPFLAGS) -Isrc/frontend $(CFLAGS) test/frontend/guard_test.c src/frontend/bbc_guard.c -o $@ $(LDFLAGS)

addon: $(ADDON_TEST_BIN)
	$(ADDON_TEST_BIN)

$(ADDON_TEST_BIN): test/frontend/addon_test.c src/frontend/bbc_addon.c src/frontend/bbc_addon.h src/frontend/bbc_board.c src/frontend/bbc_compat.c src/frontend/bbc_board.h src/frontend/bbc_cost.h src/frontend/bbc_host.c Makefile
	@mkdir -p $(BUILD_DIR)
	$(CC) $(CPPFLAGS) -Isrc/frontend -Isrc/emulator/bbc -Isrc/emulator/shared $(CFLAGS) test/frontend/addon_test.c src/frontend/bbc_addon.c src/frontend/bbc_board.c src/frontend/bbc_compat.c src/harness/format.c src/frontend/bbc_cost.c src/frontend/bbc_display.c src/frontend/bbc_host.c -o $@ $(LDFLAGS)

notice: $(NOTICE_TEST_BIN)
	$(NOTICE_TEST_BIN)

problems: $(PROBLEMS_TEST_BIN)
	$(PROBLEMS_TEST_BIN)

$(PROBLEMS_TEST_BIN): test/frontend/problems_test.c src/frontend/bbc_problems.c src/frontend/bbc_problems.h src/frontend/bbc_report.c src/frontend/bbc_report.h src/harness/format.c Makefile
	mkdir -p $(BUILD_DIR)
	$(CC) $(CPPFLAGS) -Isrc/frontend -Isrc/harness $(CFLAGS) test/frontend/problems_test.c src/frontend/bbc_problems.c src/frontend/bbc_report.c src/harness/format.c -o $@ $(LDFLAGS)

$(NOTICE_TEST_BIN): test/frontend/notice_test.c src/frontend/bbc_notice.c src/frontend/bbc_notice.h Makefile
	mkdir -p $(BUILD_DIR)
	$(CC) $(CPPFLAGS) -Isrc/frontend $(CFLAGS) test/frontend/notice_test.c src/frontend/bbc_notice.c -o $@ $(LDFLAGS)

cardqueue: $(CARDQUEUE_TEST_BIN)
	$(CARDQUEUE_TEST_BIN)

$(CARDQUEUE_TEST_BIN): test/frontend/card_queue_test.c src/frontend/card_queue.c src/frontend/card_queue.h Makefile
	mkdir -p $(BUILD_DIR)
	$(CC) $(CPPFLAGS) -Isrc/frontend $(CFLAGS) test/frontend/card_queue_test.c src/frontend/card_queue.c -o $@ $(LDFLAGS) -lpthread

netwatch: $(NETWATCH_TEST_BIN)
	$(NETWATCH_TEST_BIN)

$(NETWATCH_TEST_BIN): test/frontend/netwatch_test.c src/frontend/bbc_netwatch.c src/frontend/bbc_netwatch.h src/harness/format.h Makefile
	mkdir -p $(BUILD_DIR)
	$(CC) $(CPPFLAGS) -Isrc/frontend $(CFLAGS) test/frontend/netwatch_test.c src/frontend/bbc_netwatch.c src/harness/format.c -o $@ $(LDFLAGS)

sntp: $(SNTP_TEST_BIN)
	$(SNTP_TEST_BIN)

$(SNTP_TEST_BIN): test/frontend/sntp_test.c src/frontend/bbc_sntp.c src/frontend/bbc_sntp.h Makefile
	mkdir -p $(BUILD_DIR)
	$(CC) $(CPPFLAGS) -Isrc/frontend $(CFLAGS) test/frontend/sntp_test.c src/frontend/bbc_sntp.c -o $@ $(LDFLAGS)

clock: $(CLOCK_TEST_BIN)
	$(CLOCK_TEST_BIN)

$(CLOCK_TEST_BIN): test/frontend/clock_test.c src/frontend/bbc_clock.c src/frontend/bbc_clock.h Makefile
	mkdir -p $(BUILD_DIR)
	$(CC) $(CPPFLAGS) -Isrc/frontend $(CFLAGS) test/frontend/clock_test.c src/frontend/bbc_clock.c -o $@ $(LDFLAGS)

thermal: $(THERMAL_TEST_BIN)
	$(THERMAL_TEST_BIN)

$(THERMAL_TEST_BIN): test/frontend/thermal_test.c src/frontend/bbc_thermal.c src/frontend/bbc_thermal.h Makefile
	@mkdir -p $(BUILD_DIR)
	$(CC) $(CPPFLAGS) -Isrc/frontend $(CFLAGS) test/frontend/thermal_test.c src/frontend/bbc_thermal.c -o $@ $(LDFLAGS)

fan: $(FAN_TEST_BIN)
	$(FAN_TEST_BIN)

$(FAN_TEST_BIN): test/frontend/fan_test.c src/frontend/bbc_fan.c src/frontend/bbc_pins.c src/frontend/bbc_fan.h Makefile
	@mkdir -p $(BUILD_DIR)
	$(CC) $(CPPFLAGS) -Isrc/frontend $(CFLAGS) test/frontend/fan_test.c src/frontend/bbc_fan.c src/frontend/bbc_pins.c -o $@ $(LDFLAGS)

pins: $(PINS_TEST_BIN)
	$(PINS_TEST_BIN)

$(PINS_TEST_BIN): test/frontend/pins_test.c src/frontend/bbc_pins.c src/frontend/bbc_pins.h Makefile
	@mkdir -p $(BUILD_DIR)
	$(CC) $(CPPFLAGS) -Isrc/frontend $(CFLAGS) test/frontend/pins_test.c src/frontend/bbc_pins.c -o $@ $(LDFLAGS)

case: $(CASE_TEST_BIN)
	$(CASE_TEST_BIN)

$(CASE_TEST_BIN): test/frontend/case_test.c src/frontend/bbc_case.c src/frontend/bbc_case.h src/frontend/bbc_fan.c src/frontend/bbc_case.c src/frontend/bbc_pins.c src/harness/format.c Makefile
	@mkdir -p $(BUILD_DIR)
	$(CC) $(CPPFLAGS) -Isrc/frontend $(CFLAGS) test/frontend/case_test.c src/frontend/bbc_case.c src/frontend/bbc_fan.c src/frontend/bbc_pins.c src/harness/format.c -o $@ $(LDFLAGS)

idle: $(IDLE_TEST_BIN)
	$(IDLE_TEST_BIN)

$(IDLE_TEST_BIN): test/frontend/idle_test.c src/frontend/bbc_idle.c src/frontend/bbc_idle.h src/harness/format.h Makefile
	@mkdir -p $(BUILD_DIR)
	$(CC) $(CPPFLAGS) -Isrc/frontend $(CFLAGS) test/frontend/idle_test.c src/frontend/bbc_idle.c src/harness/format.c -o $@ $(LDFLAGS)

statsline: $(STATS_TEST_BIN)
	$(STATS_TEST_BIN)

$(STATS_TEST_BIN): test/frontend/stats_line_test.c src/frontend/bbc_stats.c src/frontend/bbc_stats.h src/harness/format.h Makefile
	@mkdir -p $(BUILD_DIR)
	$(CC) $(CPPFLAGS) -Isrc/frontend $(CFLAGS) test/frontend/stats_line_test.c src/frontend/bbc_stats.c src/harness/format.c -o $@ $(LDFLAGS)

eco: $(ECO_TEST_BIN)
	$(ECO_TEST_BIN)

$(ECO_TEST_BIN): test/frontend/eco_test.c src/frontend/bbc_eco.c src/frontend/bbc_eco.h Makefile
	@mkdir -p $(BUILD_DIR)
	$(CC) $(CPPFLAGS) -Isrc/frontend $(CFLAGS) test/frontend/eco_test.c src/frontend/bbc_eco.c -o $@ $(LDFLAGS)

joy: $(JOY_TEST_BIN)
	$(JOY_TEST_BIN)

$(JOY_TEST_BIN): test/frontend/joy_test.c src/frontend/bbc_joy.c src/frontend/bbc_joy.h src/emulator/shared/joy.h Makefile
	mkdir -p $(BUILD_DIR)
	$(CC) $(CPPFLAGS) -Isrc/frontend -Isrc/emulator/shared $(CFLAGS) test/frontend/joy_test.c src/frontend/bbc_joy.c -o $@ $(LDFLAGS)

kbdlay: $(KBDLAY_TEST_BIN)
	$(KBDLAY_TEST_BIN)

$(KBDLAY_TEST_BIN): test/frontend/kbdlay_test.c src/frontend/bbc_kbdlay.c src/frontend/bbc_kbdlay.h src/frontend/bbc_keymap.c src/emulator/electron/elk_keys.c Makefile
	mkdir -p $(BUILD_DIR)
	$(CC) $(CPPFLAGS) -Isrc/frontend -Isrc/emulator/electron $(CFLAGS) test/frontend/kbdlay_test.c src/frontend/bbc_kbdlay.c src/frontend/bbc_keymap.c src/emulator/electron/elk_keys.c -o $@ $(LDFLAGS)

pckbd: $(PCKBD_TEST_BIN)
	$(PCKBD_TEST_BIN)

$(PCKBD_TEST_BIN): test/frontend/pckbd_test.c src/frontend/bbc_pckbd.c src/frontend/bbc_pckbd.h src/frontend/bbc_hotkey.h src/frontend/bbc_kbdlay.c src/frontend/bbc_keymap.c src/emulator/electron/elk_keys.c Makefile
	mkdir -p $(BUILD_DIR)
	$(CC) $(CPPFLAGS) -Isrc/frontend -Isrc/emulator/electron $(CFLAGS) test/frontend/pckbd_test.c src/frontend/bbc_pckbd.c src/frontend/bbc_kbdlay.c src/frontend/bbc_keymap.c src/emulator/electron/elk_keys.c -o $@ $(LDFLAGS)

owl: $(OWL_TEST_BIN)
	$(OWL_TEST_BIN)

# The owl's picture is made into a table for bbc_owl.c to include.
$(BUILD_DIR)/bbc_owl_art.inc: src/frontend/owl.png tools/owl_to_c.py
	python3 tools/owl_to_c.py $@

$(OWL_TEST_BIN): test/frontend/owl_test.c src/frontend/bbc_owl.c src/frontend/bbc_owl.h $(BUILD_DIR)/bbc_owl_art.inc Makefile
	mkdir -p $(BUILD_DIR)
	$(CC) $(CPPFLAGS) -Isrc/frontend -I$(BUILD_DIR) $(CFLAGS) test/frontend/owl_test.c src/frontend/bbc_owl.c -o $@ $(LDFLAGS)

fps: $(FPS_TEST_BIN)
	$(FPS_TEST_BIN)

$(FPS_TEST_BIN): test/frontend/fps_test.c src/frontend/bbc_fps.c src/frontend/bbc_fps.h Makefile
	mkdir -p $(BUILD_DIR)
	$(CC) $(CPPFLAGS) -Isrc/frontend $(CFLAGS) test/frontend/fps_test.c src/frontend/bbc_fps.c -o $@ $(LDFLAGS)

pace: $(PACE_TEST_BIN)
	$(PACE_TEST_BIN)

$(PACE_TEST_BIN): test/frontend/pace_test.c src/frontend/bbc_pace.c src/frontend/bbc_pace.h Makefile
	mkdir -p $(BUILD_DIR)
	$(CC) $(CPPFLAGS) -Isrc/frontend $(CFLAGS) test/frontend/pace_test.c src/frontend/bbc_pace.c -o $@ $(LDFLAGS)

track: $(TRACK_TEST_BIN)
	$(TRACK_TEST_BIN)

$(TRACK_TEST_BIN): test/frontend/track_test.c src/frontend/bbc_track.c src/frontend/bbc_track.h src/frontend/bbc_present.c src/frontend/bbc_scale.c src/emulator/bbc/bbc_video.c src/emulator/bbc/bbc_crtc.c Makefile
	mkdir -p $(BUILD_DIR)
	$(CC) $(CPPFLAGS) -Isrc/frontend $(CFLAGS) test/frontend/track_test.c src/frontend/bbc_track.c src/frontend/bbc_present.c src/frontend/bbc_scale.c src/emulator/bbc/bbc_video.c src/emulator/bbc/bbc_crtc.c -o $@ $(LDFLAGS)

hudclk: $(HUDCLK_TEST_BIN)
	$(HUDCLK_TEST_BIN)

$(HUDCLK_TEST_BIN): test/frontend/hudclk_test.c src/frontend/bbc_hudclk.c src/frontend/bbc_hudclk.h src/harness/format.c Makefile
	mkdir -p $(BUILD_DIR)
	$(CC) $(CPPFLAGS) -Isrc/frontend $(CFLAGS) test/frontend/hudclk_test.c src/frontend/bbc_hudclk.c src/harness/format.c -o $@ $(LDFLAGS)

speed: $(SPEED_TEST_BIN)
	$(SPEED_TEST_BIN)

$(SPEED_TEST_BIN): test/frontend/speed_test.c src/frontend/bbc_speed.c src/frontend/bbc_speed.h Makefile
	mkdir -p $(BUILD_DIR)
	$(CC) $(CPPFLAGS) -Isrc/frontend $(CFLAGS) test/frontend/speed_test.c src/frontend/bbc_speed.c -o $@ $(LDFLAGS)

board: $(BOARD_TEST_BIN)
	$(BOARD_TEST_BIN)

$(BOARD_TEST_BIN): test/frontend/board_test.c src/frontend/bbc_board.c src/frontend/bbc_compat.c src/frontend/bbc_board.h Makefile
	mkdir -p $(BUILD_DIR)
	$(CC) $(CPPFLAGS) -Isrc/frontend $(CFLAGS) test/frontend/board_test.c src/frontend/bbc_board.c src/frontend/bbc_compat.c src/harness/format.c -o $@ $(LDFLAGS)

compat: $(COMPAT_TEST_BIN)
	$(COMPAT_TEST_BIN)

$(COMPAT_TEST_BIN): test/frontend/compat_test.c src/frontend/bbc_compat.c src/frontend/bbc_compat.h src/frontend/bbc_board.c src/frontend/bbc_board.h Makefile
	mkdir -p $(BUILD_DIR)
	$(CC) $(CPPFLAGS) -Isrc/frontend $(CFLAGS) test/frontend/compat_test.c src/frontend/bbc_compat.c src/frontend/bbc_board.c src/harness/format.c -o $@ $(LDFLAGS)

config: $(CONFIG_TEST_BIN)
	$(CONFIG_TEST_BIN)

$(CONFIG_TEST_BIN): test/frontend/config_test.c src/frontend/ctl_config.c src/frontend/ctl_path.c src/frontend/bbc_speed.c src/frontend/bbc_speed.h src/frontend/bbc_config.c src/frontend/bbc_fan.c src/frontend/bbc_case.c src/frontend/bbc_pins.c src/frontend/bbc_joy.c src/frontend/bbc_joy.h src/frontend/bbc_notice.c src/frontend/bbc_notice.h src/frontend/bbc_config.h src/frontend/bbc_board.c src/frontend/bbc_compat.c src/frontend/bbc_board.h src/frontend/bbc_cost.c src/frontend/bbc_display.c src/frontend/bbc_cost.h src/frontend/bbc_addon.c src/frontend/bbc_addon.h src/frontend/bbc_romscan.c src/frontend/bbc_romscan.h $(MACHINE_SOURCES) $(HARNESS_HEADERS) Makefile
	mkdir -p $(BUILD_DIR)
	$(CC) $(CPPFLAGS) -Isrc/frontend $(CFLAGS) test/frontend/config_test.c src/frontend/ctl_config.c src/frontend/ctl_path.c src/frontend/bbc_config.c src/frontend/bbc_fan.c src/frontend/bbc_case.c src/frontend/bbc_pins.c src/frontend/bbc_speed.c src/frontend/bbc_joy.c src/frontend/bbc_notice.c src/frontend/bbc_board.c src/frontend/bbc_compat.c src/frontend/bbc_host.c src/frontend/bbc_cost.c src/frontend/bbc_display.c src/frontend/bbc_addon.c src/frontend/bbc_romscan.c src/harness/sha256.c $(MACHINE_SOURCES) -o $@ $(LDFLAGS) -lm

wifi: $(WIFI_TEST_BIN)
	$(WIFI_TEST_BIN)

$(WIFI_TEST_BIN): test/frontend/wifi_test.c src/frontend/bbc_wifi.c src/frontend/bbc_wifi.h src/frontend/bbc_config.h src/harness/format.c Makefile
	mkdir -p $(BUILD_DIR)
	$(CC) $(CPPFLAGS) -Isrc/frontend $(CFLAGS) test/frontend/wifi_test.c src/frontend/bbc_wifi.c src/harness/format.c -o $@ $(LDFLAGS)

romscan: $(ROMSCAN_TEST_BIN)
	$(ROMSCAN_TEST_BIN)

$(ROMSCAN_TEST_BIN): test/frontend/romscan_test.c src/frontend/bbc_romscan.c src/frontend/bbc_romscan.h src/frontend/bbc_romindex.c src/frontend/bbc_romindex.h src/frontend/bbc_romcat.inc src/harness/format.c Makefile
	mkdir -p $(BUILD_DIR)
	$(CC) $(CPPFLAGS) $(CFLAGS) test/frontend/romscan_test.c src/frontend/bbc_romscan.c src/emulator/bbc/bbc_carrier.c src/emulator/shared/inflate.c src/frontend/bbc_romindex.c src/harness/format.c src/harness/sha256.c -o $@ $(LDFLAGS)

ROMINDEX_BIN := $(BUILD_DIR)/romindex

romindex: $(ROMINDEX_BIN)

$(ROMINDEX_BIN): tools/romindex.c src/frontend/bbc_romindex.c src/frontend/bbc_romindex.h src/frontend/bbc_romscan.c src/frontend/bbc_romscan.h src/frontend/bbc_romcat.inc src/harness/format.c Makefile
	mkdir -p $(BUILD_DIR)
	$(CC) $(CPPFLAGS) -Isrc/frontend $(CFLAGS) tools/romindex.c src/frontend/bbc_romindex.c src/frontend/bbc_romscan.c src/emulator/bbc/bbc_carrier.c src/emulator/shared/inflate.c src/harness/format.c src/harness/sha256.c -o $@ $(LDFLAGS)

basictok: $(BASIC_TOK_TEST_BIN) $(BASICTOOL_BIN)
	$(BASIC_TOK_TEST_BIN)

$(BASIC_TOK_TEST_BIN): test/frontend/basic_tok_test.c src/frontend/basic_tok.c src/frontend/basic_tokens.c src/frontend/basic_tok.h Makefile
	mkdir -p $(BUILD_DIR)
	$(CC) $(CPPFLAGS) -Isrc/frontend $(CFLAGS) test/frontend/basic_tok_test.c src/frontend/basic_tok.c src/frontend/basic_tokens.c -o $@ $(LDFLAGS)

$(BASICTOOL_BIN): tools/basictool.c src/frontend/basic_tok.c src/frontend/basic_tokens.c src/frontend/basic_tok.h Makefile
	mkdir -p $(BUILD_DIR)
	$(CC) $(CPPFLAGS) -Isrc/frontend $(CFLAGS) tools/basictool.c src/frontend/basic_tok.c src/frontend/basic_tokens.c -o $@ $(LDFLAGS)

dis6502: $(DIS6502_TEST_BIN)
	$(DIS6502_TEST_BIN)

$(DIS6502_TEST_BIN): test/frontend/dis6502_test.c src/frontend/dis6502.c src/frontend/dis6502.h Makefile
	mkdir -p $(BUILD_DIR)
	$(CC) $(CPPFLAGS) -Isrc/frontend $(CFLAGS) test/frontend/dis6502_test.c src/frontend/dis6502.c src/harness/format.c -o $@ $(LDFLAGS)

ctlpath: $(CTLPATH_TEST_BIN)
	$(CTLPATH_TEST_BIN)

$(CTLPATH_TEST_BIN): test/frontend/ctl_path_test.c src/frontend/ctl_path.c src/frontend/ctl_path.h Makefile
	mkdir -p $(BUILD_DIR)
	$(CC) $(CPPFLAGS) -Isrc/frontend $(CFLAGS) test/frontend/ctl_path_test.c src/frontend/ctl_path.c -o $@ $(LDFLAGS)

ctl: $(CTL_TEST_BIN)
	$(CTL_TEST_BIN)

$(CTL_TEST_BIN): test/frontend/ctl_proto_test.c src/frontend/bbc_speed.c src/frontend/bbc_speed.h src/frontend/ctl_proto.c src/frontend/ctl_auth.c src/harness/sha256.c src/frontend/ctl_path.c src/frontend/ctl_files.c src/frontend/ctl_basic.c src/frontend/ctl_media.c src/frontend/ctl_screen.c src/frontend/ctl_img.c src/frontend/basic_tok.c src/frontend/basic_tokens.c src/frontend/ctl_machine.c src/frontend/ctl_run.c src/frontend/ctl_debug.c src/frontend/dis6502.c src/frontend/ctl_proto.h src/frontend/ctl_ops.h Makefile
	mkdir -p $(BUILD_DIR)
	$(CC) $(CPPFLAGS) -Isrc/frontend $(CFLAGS) test/frontend/ctl_proto_test.c src/frontend/bbc_speed.c src/frontend/ctl_proto.c src/frontend/ctl_auth.c src/harness/sha256.c src/frontend/ctl_path.c src/frontend/ctl_files.c src/frontend/ctl_basic.c src/frontend/ctl_media.c src/frontend/ctl_screen.c src/frontend/ctl_img.c src/frontend/basic_tok.c src/frontend/basic_tokens.c src/frontend/ctl_machine.c src/frontend/ctl_run.c src/frontend/ctl_debug.c src/frontend/dis6502.c src/emulator/shared/acorn_debug.c src/harness/format.c -o $@ $(LDFLAGS)

debugtab: $(DEBUGTAB_TEST_BIN)
	$(DEBUGTAB_TEST_BIN)

$(DEBUGTAB_TEST_BIN): test/emulator/shared/acorn_debug_tables_test.c src/emulator/shared/acorn_debug.c src/emulator/shared/acorn_debug.h Makefile
	mkdir -p $(BUILD_DIR)
	$(CC) $(CPPFLAGS) $(CFLAGS) test/emulator/shared/acorn_debug_tables_test.c src/emulator/shared/acorn_debug.c -o $@ $(LDFLAGS)

debug: $(DEBUG_TEST_BIN)
	$(DEBUG_TEST_BIN)

$(DEBUG_TEST_BIN): test/emulator/shared/acorn_debug_test.c $(MACHINE_SOURCES) $(HARNESS_HEADERS) Makefile
	mkdir -p $(BUILD_DIR)
	$(CC) $(CPPFLAGS) $(CFLAGS) test/emulator/shared/acorn_debug_test.c $(MACHINE_SOURCES) -o $@ $(LDFLAGS) -lm

menu: $(MENU_TEST_BIN)
	$(MENU_TEST_BIN)

$(MENU_TEST_BIN): test/frontend/menu_test.c src/frontend/bbc_speed.c src/frontend/bbc_speed.h src/frontend/bbc_joy.c src/frontend/bbc_joy.h src/frontend/bbc_cost.c src/frontend/bbc_display.c src/frontend/bbc_menu.c src/frontend/bbc_menu.h src/frontend/ctl_config.c src/frontend/ctl_path.c src/frontend/bbc_romscan.c src/frontend/bbc_romscan.h src/frontend/bbc_romcat.inc src/frontend/bbc_config.c src/frontend/bbc_fan.c src/frontend/bbc_case.c src/frontend/bbc_pins.c src/frontend/bbc_config.h src/frontend/bbc_board.c src/frontend/bbc_compat.c src/frontend/bbc_board.h $(MACHINE_SOURCES) $(HARNESS_HEADERS) Makefile
	mkdir -p $(BUILD_DIR)
	$(CC) $(CPPFLAGS) $(CFLAGS) test/frontend/menu_test.c src/frontend/bbc_menu.c src/frontend/bbc_romscan.c src/frontend/bbc_romindex.c src/harness/sha256.c src/frontend/bbc_config.c src/frontend/bbc_fan.c src/frontend/bbc_case.c src/frontend/bbc_pins.c src/frontend/bbc_speed.c src/frontend/bbc_joy.c src/frontend/bbc_notice.c src/frontend/bbc_board.c src/frontend/bbc_compat.c src/frontend/bbc_host.c src/frontend/bbc_cost.c src/frontend/bbc_display.c src/frontend/bbc_addon.c src/frontend/ctl_config.c src/frontend/ctl_path.c $(MACHINE_SOURCES) -o $@ $(LDFLAGS) -lm

des: $(DES_TEST_BIN)
	$(DES_TEST_BIN)

$(DES_TEST_BIN): test/frontend/des_test.c src/frontend/vnc_des.c src/frontend/vnc_des.h Makefile
	mkdir -p $(BUILD_DIR)
	$(CC) $(CPPFLAGS) -Isrc/frontend $(CFLAGS) test/frontend/des_test.c src/frontend/vnc_des.c -o $@ $(LDFLAGS)

rfb: $(RFB_TEST_BIN)
	$(RFB_TEST_BIN)

$(RFB_TEST_BIN): test/frontend/rfb_test.c $(RFB_SOURCES) $(RFB_HEADERS) Makefile
	mkdir -p $(BUILD_DIR)
	$(CC) $(CPPFLAGS) -Isrc/frontend $(CFLAGS) test/frontend/rfb_test.c $(RFB_SOURCES) -o $@ $(LDFLAGS)

$(RFB_HOST_SERVER): test/frontend/rfb_host_server.c $(RFB_SOURCES) $(RFB_HEADERS) Makefile
	mkdir -p $(BUILD_DIR)
	$(CC) $(CPPFLAGS) -Isrc/frontend $(CFLAGS) test/frontend/rfb_host_server.c $(RFB_SOURCES) -o $@ $(LDFLAGS)

$(CTL_HOST_SERVER): test/frontend/ctl_host_server.c src/frontend/bbc_speed.c src/frontend/bbc_speed.h test/frontend/ctl_host_media.c test/frontend/ctl_host_card.c test/frontend/ctl_host_card.h test/frontend/ctl_host_media.h src/frontend/ctl_proto.c src/frontend/ctl_auth.c src/harness/sha256.c src/frontend/ctl_path.c src/frontend/ctl_files.c src/frontend/ctl_basic.c src/frontend/ctl_media.c src/frontend/ctl_screen.c src/frontend/ctl_img.c src/frontend/basic_tok.c src/frontend/basic_tokens.c src/frontend/ctl_machine.c src/frontend/ctl_run.c src/frontend/ctl_debug.c src/frontend/dis6502.c src/frontend/ctl_bmp.c src/frontend/ctl_config.c src/frontend/bbc_addon.c src/frontend/ctl_proto.h src/frontend/ctl_ops.h src/frontend/ctl_bmp.h src/frontend/ctl_session.h $(MACHINE_SOURCES) Makefile
	mkdir -p $(BUILD_DIR)
	$(CC) $(CPPFLAGS) -Isrc/frontend $(CFLAGS) test/frontend/ctl_host_server.c test/frontend/ctl_host_card.c test/frontend/ctl_host_media.c src/frontend/bbc_config.c src/frontend/bbc_fan.c src/frontend/bbc_case.c src/frontend/bbc_pins.c src/frontend/bbc_speed.c src/frontend/bbc_joy.c src/frontend/bbc_notice.c src/frontend/bbc_board.c src/frontend/bbc_compat.c src/frontend/bbc_host.c src/frontend/bbc_cost.c src/frontend/bbc_display.c src/frontend/ctl_proto.c src/frontend/ctl_auth.c src/harness/sha256.c src/frontend/ctl_path.c src/frontend/ctl_files.c src/frontend/ctl_basic.c src/frontend/ctl_media.c src/frontend/bbc_idle.c src/frontend/ctl_screen.c src/frontend/ctl_img.c src/frontend/basic_tok.c src/frontend/basic_tokens.c src/frontend/ctl_machine.c src/frontend/ctl_run.c src/frontend/ctl_debug.c src/frontend/dis6502.c src/frontend/ctl_bmp.c src/frontend/ctl_config.c src/frontend/bbc_addon.c src/frontend/ctl_session.c $(MACHINE_SOURCES) -o $@ $(LDFLAGS) -lm

fdc: $(FDC_TEST_BIN) $(WD1770_TEST_BIN)
	$(FDC_TEST_BIN)
	$(WD1770_TEST_BIN)

$(FDC_TEST_BIN): test/fdc/i8271_test.c test/fdc/track_build.h src/emulator/bbc/i8271.c src/emulator/bbc/i8271.h src/emulator/shared/disc_track.c src/emulator/shared/disc_track.h src/emulator/shared/disc_image.c src/emulator/shared/disc_image.h Makefile
	mkdir -p $(BUILD_DIR)
	$(CC) $(CPPFLAGS) $(CFLAGS) test/fdc/i8271_test.c src/emulator/bbc/i8271.c src/emulator/shared/disc_track.c src/emulator/shared/disc_image.c src/emulator/shared/acorn_debug.c -o $@ $(LDFLAGS)

elkap5: $(ELK_AP5_TEST_BIN)
	$(ELK_AP5_TEST_BIN)

$(ELK_AP5_TEST_BIN): test/emulator/electron/elk_ap5_test.c src/emulator/electron/elk_ap5.c src/emulator/electron/elk_ap5.h src/emulator/shared/via6522.c src/emulator/shared/sdcard.c src/emulator/shared/mmc_volume.c Makefile
	mkdir -p $(BUILD_DIR)
	$(CC) $(CPPFLAGS) $(CFLAGS) test/emulator/electron/elk_ap5_test.c src/emulator/electron/elk_ap5.c src/emulator/shared/via6522.c src/emulator/shared/sdcard.c src/emulator/shared/mmc_volume.c -o $@ $(LDFLAGS)

elksd: $(ELK_SD_TEST_BIN)
	$(ELK_SD_TEST_BIN)

$(ELK_SD_TEST_BIN): test/emulator/electron/elk_sd_test.c src/emulator/electron/elk_sd.c src/emulator/shared/sd_spi.c src/emulator/shared/sd_spi.h src/emulator/electron/elk_sd.h src/emulator/shared/sdcard.c src/emulator/shared/mmc_volume.c Makefile
	mkdir -p $(BUILD_DIR)
	$(CC) $(CPPFLAGS) $(CFLAGS) test/emulator/electron/elk_sd_test.c src/emulator/electron/elk_sd.c src/emulator/shared/sd_spi.c src/emulator/shared/sdcard.c src/emulator/shared/mmc_volume.c -o  $@ $(LDFLAGS)

sdspi: $(SD_SPI_TEST_BIN)
	$(SD_SPI_TEST_BIN)

$(SD_SPI_TEST_BIN): test/emulator/shared/sd_spi_test.c src/emulator/shared/sd_spi.c src/emulator/shared/sd_spi.h src/emulator/shared/sdcard.c src/emulator/shared/mmc_volume.c Makefile
	mkdir -p $(BUILD_DIR)
	$(CC) $(CPPFLAGS) $(CFLAGS) test/emulator/shared/sd_spi_test.c src/emulator/shared/sd_spi.c src/emulator/shared/sdcard.c src/emulator/shared/mmc_volume.c -o $@ $(LDFLAGS)

elkmachine: $(ELK_MACHINE_TEST_BIN)
	$(ELK_MACHINE_TEST_BIN)

$(ELK_MACHINE_TEST_BIN): test/emulator/electron/elk_machine_test.c $(MACHINE_SOURCES) $(HARNESS_HEADERS) Makefile
	mkdir -p $(BUILD_DIR)
	$(CC) $(CPPFLAGS) $(CFLAGS) test/emulator/electron/elk_machine_test.c $(MACHINE_SOURCES) -o $@ $(LDFLAGS) -lm

elkvideo: $(ELK_VIDEO_TEST_BIN)
	$(ELK_VIDEO_TEST_BIN)

$(ELK_VIDEO_TEST_BIN): test/emulator/electron/elk_video_test.c $(MACHINE_SOURCES) $(HARNESS_HEADERS) Makefile
	mkdir -p $(BUILD_DIR)
	$(CC) $(CPPFLAGS) $(CFLAGS) test/emulator/electron/elk_video_test.c $(filter-out src/emulator/electron/elk_machine.c,$(MACHINE_SOURCES)) -o $@ $(LDFLAGS) -lm

elktape: $(ELK_TAPE_TEST_BIN)
	$(ELK_TAPE_TEST_BIN)

$(ELK_TAPE_TEST_BIN): test/emulator/electron/elk_tape_test.c src/emulator/electron/elk_tape.c src/emulator/electron/elk_tape.h src/emulator/shared/tape.c src/emulator/shared/tape_src.c src/emulator/shared/tape_uef.c src/emulator/shared/tape_csw.c src/emulator/shared/tape_wav.c src/emulator/shared/tape_pcm.c src/emulator/shared/tape_write.c src/emulator/shared/tape_file.c src/emulator/shared/inflate.c src/emulator/shared/tape.h src/emulator/shared/tape_src.h Makefile
	mkdir -p $(BUILD_DIR)
	$(CC) $(CPPFLAGS) $(CFLAGS) test/emulator/electron/elk_tape_test.c src/emulator/electron/elk_tape.c src/emulator/shared/tape.c src/emulator/shared/tape_src.c src/emulator/shared/tape_uef.c src/emulator/shared/tape_csw.c src/emulator/shared/tape_wav.c src/emulator/shared/tape_pcm.c src/emulator/shared/tape_write.c src/emulator/shared/tape_file.c src/emulator/shared/inflate.c src/emulator/shared/acorn_debug.c -o $@ $(LDFLAGS)

inflate: $(INFLATE_TEST_BIN)
	$(INFLATE_TEST_BIN)

tapesrc: $(TAPE_SRC_TEST_BIN) tapesrc-asan
	$(TAPE_SRC_TEST_BIN)

# The same test under the address and undefined-behaviour sanitizers, for the
# parsers' reads of untrusted files.
TAPE_SRC_ASAN_BIN := $(BUILD_DIR)/tape-src-test-asan
tapesrc-asan: $(TAPE_SRC_ASAN_BIN)
	$(TAPE_SRC_ASAN_BIN)

$(TAPE_SRC_ASAN_BIN): $(TAPE_SRC_TEST_BIN)
	@mkdir -p $(dir $@)
	$(CC) $(CPPFLAGS) -std=c17 -O1 -g -Wall -Wextra -Wpedantic -fsanitize=address,undefined -fno-sanitize-recover=undefined test/emulator/shared/tape_src_test.c src/emulator/shared/tape_src.c src/emulator/shared/tape_uef.c src/emulator/shared/tape_csw.c src/emulator/shared/tape_wav.c src/emulator/shared/tape_pcm.c src/emulator/shared/tape_write.c src/emulator/shared/tape_file.c src/emulator/shared/inflate.c src/emulator/shared/tape.c src/emulator/shared/acorn_debug.c -o $@ -lm

$(TAPE_SRC_TEST_BIN): test/emulator/shared/tape_src_test.c src/emulator/shared/tape_src.c src/emulator/shared/tape_src.h src/emulator/shared/tape_uef.c src/emulator/shared/tape_csw.c src/emulator/shared/tape_wav.c src/emulator/shared/tape_pcm.c src/emulator/shared/tape_uef.h src/emulator/shared/tape_csw.h src/emulator/shared/inflate.c src/emulator/shared/tape.c src/emulator/shared/tape.h Makefile
	mkdir -p $(BUILD_DIR)
	$(CC) $(CPPFLAGS) $(CFLAGS) test/emulator/shared/tape_src_test.c src/emulator/shared/tape_src.c src/emulator/shared/tape_uef.c src/emulator/shared/tape_csw.c src/emulator/shared/tape_wav.c src/emulator/shared/tape_pcm.c src/emulator/shared/tape_write.c src/emulator/shared/tape_file.c src/emulator/shared/inflate.c src/emulator/shared/tape.c src/emulator/shared/acorn_debug.c -o $@ $(LDFLAGS)

tapewav: $(TAPE_WAV_TEST_BIN)
	$(TAPE_WAV_TEST_BIN)

$(TAPE_WAV_TEST_BIN): test/emulator/shared/tape_wav_test.c src/emulator/shared/tape_src.c src/emulator/shared/tape_src.h src/emulator/shared/tape_wav.c src/emulator/shared/tape_wav.h src/emulator/shared/tape_pcm.c src/emulator/shared/tape_pcm.h src/emulator/shared/tape_uef.c src/emulator/shared/tape_csw.c src/emulator/shared/inflate.c src/emulator/shared/tape.c Makefile
	mkdir -p $(BUILD_DIR)
	$(CC) $(CPPFLAGS) $(CFLAGS) test/emulator/shared/tape_wav_test.c src/emulator/shared/tape_src.c src/emulator/shared/tape_wav.c src/emulator/shared/tape_pcm.c src/emulator/shared/tape_uef.c src/emulator/shared/tape_csw.c src/emulator/shared/inflate.c src/emulator/shared/tape.c src/emulator/shared/acorn_debug.c -o $@ $(LDFLAGS) -lm

tapepcm: $(TAPE_PCM_TEST_BIN)
	$(TAPE_PCM_TEST_BIN)

$(TAPE_PCM_TEST_BIN): test/emulator/shared/tape_pcm_test.c src/emulator/shared/tape_pcm.c src/emulator/shared/tape_pcm.h Makefile
	mkdir -p $(BUILD_DIR)
	$(CC) $(CPPFLAGS) $(CFLAGS) test/emulator/shared/tape_pcm_test.c src/emulator/shared/tape_pcm.c -o $@ $(LDFLAGS) -lm

tapewrite: $(TAPE_WRITE_TEST_BIN)
	$(TAPE_WRITE_TEST_BIN)

$(TAPE_WRITE_TEST_BIN): test/emulator/shared/tape_write_test.c src/emulator/shared/tape_write.c src/emulator/shared/tape_write.h src/emulator/shared/tape_file.c src/emulator/shared/tape_file.h src/emulator/shared/tape_src.c src/emulator/shared/tape_uef.c src/emulator/shared/tape_csw.c src/emulator/shared/tape_wav.c src/emulator/shared/tape_pcm.c src/emulator/shared/tape_write.c src/emulator/shared/tape_file.c src/emulator/shared/inflate.c src/emulator/shared/tape.c Makefile
	mkdir -p $(BUILD_DIR)
	$(CC) $(CPPFLAGS) $(CFLAGS) test/emulator/shared/tape_write_test.c src/emulator/shared/tape_write.c src/emulator/shared/tape_file.c src/emulator/shared/tape_src.c src/emulator/shared/tape_uef.c src/emulator/shared/tape_csw.c src/emulator/shared/tape_wav.c src/emulator/shared/tape_pcm.c src/emulator/shared/inflate.c src/emulator/shared/tape.c src/emulator/shared/acorn_debug.c -o $@ $(LDFLAGS)

$(INFLATE_TEST_BIN): test/emulator/shared/inflate_test.c src/emulator/shared/inflate.c src/emulator/shared/inflate.h Makefile
	mkdir -p $(BUILD_DIR)
	$(CC) $(CPPFLAGS) $(CFLAGS) test/emulator/shared/inflate_test.c src/emulator/shared/inflate.c -o $@ $(LDFLAGS)

elkkeys: $(ELK_KEYS_TEST_BIN)
	$(ELK_KEYS_TEST_BIN)

$(ELK_KEYS_TEST_BIN): test/emulator/electron/elk_keys_test.c src/emulator/electron/elk_keys.c src/emulator/electron/elk_keys.h Makefile
	mkdir -p $(BUILD_DIR)
	$(CC) $(CPPFLAGS) $(CFLAGS) test/emulator/electron/elk_keys_test.c src/emulator/electron/elk_keys.c -o $@ $(LDFLAGS)

acorntext: $(ACORN_TEXT_TEST_BIN)
	$(ACORN_TEXT_TEST_BIN)

$(ACORN_TEXT_TEST_BIN): test/emulator/shared/acorn_text_test.c src/emulator/shared/acorn_text.c src/emulator/shared/acorn_text.h Makefile
	mkdir -p $(BUILD_DIR)
	$(CC) $(CPPFLAGS) $(CFLAGS) test/emulator/shared/acorn_text_test.c src/emulator/shared/acorn_text.c -o $@ $(LDFLAGS)

bbctiming: $(BBC_TIMING_TEST_BIN)
	$(BBC_TIMING_TEST_BIN)

$(BBC_TIMING_TEST_BIN): test/emulator/bbc/bbc_timing_test.c src/emulator/bbc/bbc_timing.h Makefile
	mkdir -p $(BUILD_DIR)
	$(CC) $(CPPFLAGS) $(CFLAGS) test/emulator/bbc/bbc_timing_test.c -o $@ $(LDFLAGS)

cpu6809: $(M6809_TEST_BIN)
	$(M6809_TEST_BIN)

$(M6809_TEST_BIN): test/cpu/m6809_test.c src/cpu/mc6809nc/mc6809.c src/cpu/mc6809nc/mc6809.h src/cpu/mc6809nc/mc6809_host.h Makefile
	mkdir -p $(BUILD_DIR)
	$(CC) $(CPPFLAGS) $(CFLAGS) test/cpu/m6809_test.c src/cpu/mc6809nc/mc6809.c -o $@ $(LDFLAGS)

cpubus: $(CPU_BUS_TEST_BIN)
	$(CPU_BUS_TEST_BIN)

$(CPU_BUS_TEST_BIN): test/cpu/bus_test.c src/cpu/qe6502/src/qe6502.c Makefile
	mkdir -p $(BUILD_DIR)
	$(CC) $(CPPFLAGS) $(CFLAGS) test/cpu/bus_test.c src/cpu/qe6502/src/qe6502.c -o $@ $(LDFLAGS)

irqtiming: $(IRQ_TIMING_TEST_BIN)
	$(IRQ_TIMING_TEST_BIN)

$(IRQ_TIMING_TEST_BIN): test/cpu/irq_timing_test.c src/cpu/qe6502/src/qe6502.c Makefile
	mkdir -p $(BUILD_DIR)
	$(CC) $(CPPFLAGS) $(CFLAGS) test/cpu/irq_timing_test.c src/cpu/qe6502/src/qe6502.c -o $@ $(LDFLAGS)

bbcrtc: $(BBC_RTC_TEST_BIN)
	$(BBC_RTC_TEST_BIN)

$(BBC_RTC_TEST_BIN): test/emulator/bbc/bbc_rtc_clock_test.c src/emulator/bbc/bbc_rtc_clock.c src/emulator/bbc/bbc_rtc_clock.h Makefile
	mkdir -p $(BUILD_DIR)
	$(CC) $(CPPFLAGS) $(CFLAGS) test/emulator/bbc/bbc_rtc_clock_test.c src/emulator/bbc/bbc_rtc_clock.c -o $@ $(LDFLAGS)

bbccrtc: $(BBC_CRTC_TEST_BIN)
	$(BBC_CRTC_TEST_BIN)

$(BBC_CRTC_TEST_BIN): test/emulator/bbc/bbc_crtc_test.c src/emulator/bbc/bbc_crtc.c src/emulator/bbc/bbc_crtc.h Makefile
	mkdir -p $(BUILD_DIR)
	$(CC) $(CPPFLAGS) $(CFLAGS) test/emulator/bbc/bbc_crtc_test.c src/emulator/bbc/bbc_crtc.c -o $@ $(LDFLAGS)

bbcvidlog: $(BBC_VIDLOG_TEST_BIN)
	$(BBC_VIDLOG_TEST_BIN)

$(BBC_VIDLOG_TEST_BIN): test/emulator/bbc/bbc_vidlog_test.c $(MACHINE_SOURCES) $(HARNESS_HEADERS) src/emulator/bbc/bbc_vidlog.h Makefile
	mkdir -p $(BUILD_DIR)
	$(CC) $(CPPFLAGS) $(CFLAGS) test/emulator/bbc/bbc_vidlog_test.c $(filter-out src/emulator/bbc/bbc_machine.c,$(MACHINE_SOURCES)) -o $@ $(LDFLAGS) -lm

bbcstretch: $(BBC_STRETCH_TEST_BIN)
	$(BBC_STRETCH_TEST_BIN)

$(BBC_STRETCH_TEST_BIN): test/emulator/bbc/bbc_stretch_test.c $(MACHINE_SOURCES) $(HARNESS_HEADERS) Makefile
	mkdir -p $(BUILD_DIR)
	$(CC) $(CPPFLAGS) $(CFLAGS) test/emulator/bbc/bbc_stretch_test.c $(filter-out src/emulator/bbc/bbc_machine.c,$(MACHINE_SOURCES)) -o $@ $(LDFLAGS) -lm

elktiming: $(ELK_TIMING_TEST_BIN)
	$(ELK_TIMING_TEST_BIN)

$(ELK_TIMING_TEST_BIN): test/emulator/electron/elk_timing_test.c src/emulator/electron/elk_timing.c src/emulator/electron/elk_timing.h src/emulator/electron/elk_ula.c src/emulator/electron/elk_ula.h Makefile
	mkdir -p $(BUILD_DIR)
	$(CC) $(CPPFLAGS) $(CFLAGS) test/emulator/electron/elk_timing_test.c src/emulator/electron/elk_timing.c src/emulator/electron/elk_ula.c -o $@ $(LDFLAGS)

elkula: $(ELK_ULA_TEST_BIN)
	$(ELK_ULA_TEST_BIN)

$(ELK_ULA_TEST_BIN): test/emulator/electron/elk_ula_test.c src/emulator/electron/elk_ula.c src/emulator/electron/elk_ula.h Makefile
	mkdir -p $(BUILD_DIR)
	$(CC) $(CPPFLAGS) $(CFLAGS) test/emulator/electron/elk_ula_test.c src/emulator/electron/elk_ula.c -o $@ $(LDFLAGS)

ram: $(RAM_TEST_BIN)
	$(RAM_TEST_BIN)

$(RAM_TEST_BIN): test/emulator/shared/ram_test.c $(MACHINE_SOURCES) $(HARNESS_HEADERS) Makefile
	mkdir -p $(BUILD_DIR)
	$(CC) $(CPPFLAGS) $(CFLAGS) test/emulator/shared/ram_test.c $(MACHINE_SOURCES) -o $@ $(LDFLAGS) -lm

carrier: $(CARRIER_TEST_BIN)
	$(CARRIER_TEST_BIN)

$(CARRIER_TEST_BIN): test/emulator/bbc/carrier_test.c $(MACHINE_SOURCES) $(HARNESS_HEADERS) Makefile
	mkdir -p $(BUILD_DIR)
	$(CC) $(CPPFLAGS) $(CFLAGS) test/emulator/bbc/carrier_test.c $(MACHINE_SOURCES) -o $@ $(LDFLAGS) -lm

acorn: $(ACORN_TEST_BIN)
	$(ACORN_TEST_BIN)

acstatus: $(ACORN_STATUS_TEST_BIN)
	$(ACORN_STATUS_TEST_BIN)

$(ACORN_STATUS_TEST_BIN): test/emulator/shared/acorn_status_test.c $(MACHINE_SOURCES) $(HARNESS_HEADERS) Makefile
	mkdir -p $(BUILD_DIR)
	$(CC) $(CPPFLAGS) $(CFLAGS) test/emulator/shared/acorn_status_test.c $(MACHINE_SOURCES) -o $@ $(LDFLAGS) -lm

ocdiff: $(OC_DIFF_TEST_BIN)
	$(OC_DIFF_TEST_BIN)

$(OC_DIFF_TEST_BIN): test/emulator/shared/oc_diff_test.c $(MACHINE_SOURCES) $(HARNESS_HEADERS) Makefile
	mkdir -p $(BUILD_DIR)
	$(CC) $(CPPFLAGS) $(CFLAGS) -DACORN_OC_REFERENCE test/emulator/shared/oc_diff_test.c $(MACHINE_SOURCES) -o $@ $(LDFLAGS) -lm

$(ACORN_TEST_BIN): test/emulator/shared/acorn_machine_test.c $(MACHINE_SOURCES) $(HARNESS_HEADERS) Makefile
	mkdir -p $(BUILD_DIR)
	$(CC) $(CPPFLAGS) $(CFLAGS) test/emulator/shared/acorn_machine_test.c $(MACHINE_SOURCES) -o $@ $(LDFLAGS) -lm

bbcchip: $(BBC_CHIP_TEST_BIN)
	$(BBC_CHIP_TEST_BIN)

$(BBC_CHIP_TEST_BIN): test/emulator/bbc/bbc_chip_test.c $(MACHINE_SOURCES) $(HARNESS_HEADERS) Makefile
	mkdir -p $(BUILD_DIR)
	$(CC) $(CPPFLAGS) $(CFLAGS) test/emulator/bbc/bbc_chip_test.c $(filter-out src/emulator/bbc/bbc_machine.c,$(MACHINE_SOURCES)) -o $@ $(LDFLAGS) -lm

via: $(VIA_TEST_BIN)
	$(VIA_TEST_BIN)

$(VIA_TEST_BIN): test/emulator/bbc/via_test.c $(MACHINE_SOURCES) $(HARNESS_HEADERS) Makefile
	mkdir -p $(BUILD_DIR)
	$(CC) $(CPPFLAGS) $(CFLAGS) test/emulator/bbc/via_test.c $(filter-out src/emulator/bbc/bbc_machine.c,$(MACHINE_SOURCES)) -o $@ $(LDFLAGS) -lm

via6522: $(VIA6522_TEST_BIN)
	$(VIA6522_TEST_BIN)

$(VIA6522_TEST_BIN): test/emulator/shared/via6522_test.c src/emulator/shared/via6522.c src/emulator/shared/via6522.h Makefile
	mkdir -p $(BUILD_DIR)
	$(CC) $(CPPFLAGS) $(CFLAGS) test/emulator/shared/via6522_test.c src/emulator/shared/via6522.c -o $@ $(LDFLAGS)

viadiff: $(VIADIFF_TEST_BIN)
	$(VIADIFF_TEST_BIN)

$(VIADIFF_TEST_BIN): test/emulator/shared/via_diff_test.c src/emulator/shared/via6522.c src/emulator/shared/via6522.h Makefile
	mkdir -p $(BUILD_DIR)
	$(CC) $(CPPFLAGS) $(CFLAGS) test/emulator/shared/via_diff_test.c src/emulator/shared/via6522.c -o $@ $(LDFLAGS)

adc: $(ADC_TEST_BIN)
	$(ADC_TEST_BIN)

$(ADC_TEST_BIN): test/emulator/bbc/adc_test.c src/emulator/bbc/bbc_adc.c src/emulator/bbc/bbc_adc.h src/emulator/shared/joy.h Makefile
	mkdir -p $(BUILD_DIR)
	$(CC) $(CPPFLAGS) -Isrc/emulator/bbc -Isrc/emulator/shared $(CFLAGS) test/emulator/bbc/adc_test.c src/emulator/bbc/bbc_adc.c -o $@ $(LDFLAGS)

amx: $(AMX_TEST_BIN)
	$(AMX_TEST_BIN)

$(AMX_TEST_BIN): test/emulator/bbc/amx_test.c src/emulator/bbc/bbc_amx.c src/emulator/bbc/bbc_amx.h Makefile
	mkdir -p $(BUILD_DIR)
	$(CC) $(CPPFLAGS) -Isrc/emulator/bbc $(CFLAGS) test/emulator/bbc/amx_test.c src/emulator/bbc/bbc_amx.c -o $@ $(LDFLAGS)

tubeula: $(TUBE_ULA_TEST_BIN)
	$(TUBE_ULA_TEST_BIN)

$(TUBE_ULA_TEST_BIN): test/emulator/shared/tube_ula_test.c src/emulator/shared/tube_ula.c src/emulator/shared/tube_ula.h Makefile
	mkdir -p $(BUILD_DIR)
	$(CC) $(CPPFLAGS) $(CFLAGS) test/emulator/shared/tube_ula_test.c src/emulator/shared/tube_ula.c -o $@ $(LDFLAGS)

tube65c02: $(TUBE_65C02_TEST_BIN)
	$(TUBE_65C02_TEST_BIN)

$(TUBE_65C02_TEST_BIN): test/emulator/shared/tube_65c02_test.c src/emulator/shared/tube_cpu.c src/emulator/shared/tube_cpu.h $(EXPANSION_SRCS) src/emulator/shared/tube_ula.c src/emulator/shared/tube_ula.h src/cpu/qe6502/src/qe6502.c Makefile
	mkdir -p $(BUILD_DIR)
	$(CC) $(CPPFLAGS) $(CFLAGS) test/emulator/shared/tube_65c02_test.c src/emulator/shared/tube_cpu.c $(EXPANSION_SRCS) src/emulator/shared/tube_ula.c src/cpu/qe6502/src/qe6502.c -o $@ $(LDFLAGS)

tubez80: $(TUBE_Z80_TEST_BIN)
	$(TUBE_Z80_TEST_BIN)

tube6809: $(TUBE_6809_TEST_BIN)
	$(TUBE_6809_TEST_BIN)

$(TUBE_6809_TEST_BIN): test/emulator/shared/tube_6809_test.c src/emulator/shared/tube_cpu.c src/emulator/shared/tube_cpu.h $(EXPANSION_SRCS) src/cpu/mc6809nc/mc6809_host.h src/emulator/shared/tube_ula.c src/emulator/shared/tube_ula.h src/cpu/qe6502/src/qe6502.c Makefile
	mkdir -p $(BUILD_DIR)
	$(CC) $(CPPFLAGS) $(CFLAGS) test/emulator/shared/tube_6809_test.c src/emulator/shared/tube_cpu.c $(EXPANSION_SRCS) src/emulator/shared/tube_ula.c src/cpu/qe6502/src/qe6502.c -o $@ $(LDFLAGS)

tube80186: $(TUBE_80186_TEST_BIN)
	$(TUBE_80186_TEST_BIN)

$(TUBE_80186_TEST_BIN): test/emulator/shared/tube_80186_test.c src/emulator/shared/tube_cpu.c src/emulator/shared/tube_cpu.h $(EXPANSION_SRCS) src/cpu/cpu80186/cpu80186_host.h src/cpu/mame_arm/arm_host.h src/emulator/shared/tube_ula.c src/emulator/shared/tube_ula.h src/cpu/qe6502/src/qe6502.c Makefile
	mkdir -p $(BUILD_DIR)
	$(CC) $(CPPFLAGS) $(CFLAGS) test/emulator/shared/tube_80186_test.c src/emulator/shared/tube_cpu.c $(EXPANSION_SRCS) src/emulator/shared/tube_ula.c src/cpu/qe6502/src/qe6502.c -o $@ $(LDFLAGS)

tubearm2: $(TUBE_ARM2_TEST_BIN)
	$(TUBE_ARM2_TEST_BIN)

$(TUBE_ARM2_TEST_BIN): test/emulator/shared/tube_arm2_test.c src/emulator/shared/tube_cpu.c src/emulator/shared/tube_cpu.h $(EXPANSION_SRCS) src/cpu/mame_arm/arm_host.h src/emulator/shared/tube_ula.c src/emulator/shared/tube_ula.h src/cpu/qe6502/src/qe6502.c Makefile
	mkdir -p $(BUILD_DIR)
	$(CC) $(CPPFLAGS) $(CFLAGS) test/emulator/shared/tube_arm2_test.c src/emulator/shared/tube_cpu.c $(EXPANSION_SRCS) src/emulator/shared/tube_ula.c src/cpu/qe6502/src/qe6502.c -o $@ $(LDFLAGS)

bus1m: $(BUS1M_TEST_BIN)
	$(BUS1M_TEST_BIN)

$(BUS1M_TEST_BIN): test/emulator/shared/bus1m_test.c src/emulator/shared/bus1m.c src/emulator/shared/bus1m.h Makefile
	mkdir -p $(BUILD_DIR)
	$(CC) $(CPPFLAGS) $(CFLAGS) test/emulator/shared/bus1m_test.c src/emulator/shared/bus1m.c -o $@ $(LDFLAGS) -lpthread

# The two threaded tests under ThreadSanitizer.
tsan:
	mkdir -p $(BUILD_DIR)
	$(CC) $(CPPFLAGS) -std=c17 -O1 -g -fsanitize=thread test/emulator/shared/tube_own_test.c src/emulator/shared/tube_run.c src/emulator/shared/tube_ula.c -o $(BUILD_DIR)/tube-own-tsan -lpthread
	$(BUILD_DIR)/tube-own-tsan
	$(CC) $(CPPFLAGS) -std=c17 -O1 -g -fsanitize=thread test/emulator/shared/bus1m_test.c src/emulator/shared/bus1m.c -o $(BUILD_DIR)/bus1m-tsan -lpthread
	$(BUILD_DIR)/bus1m-tsan
	$(CC) $(CPPFLAGS) -Isrc/frontend -std=c17 -O1 -g -fsanitize=thread -DCARD_THREADS test/frontend/card_queue_test.c src/frontend/card_queue.c -o $(BUILD_DIR)/card-queue-tsan -lpthread
	$(BUILD_DIR)/card-queue-tsan

busbeebsid: $(BUS_BEEBSID_TEST_BIN)
	$(BUS_BEEBSID_TEST_BIN)

$(BUS_BEEBSID_TEST_BIN): test/emulator/shared/bus_beebsid_test.c src/emulator/shared/bus_beebsid.c src/emulator/shared/bus_beebsid.h src/audio/fastsid/fastsid.c src/emulator/shared/bus1m.c src/emulator/shared/bus1m.h Makefile
	mkdir -p $(BUILD_DIR)
	$(CC) $(CPPFLAGS) $(CFLAGS) test/emulator/shared/bus_beebsid_test.c src/emulator/shared/bus_beebsid.c src/audio/fastsid/fastsid.c src/emulator/shared/bus1m.c -o $@ $(LDFLAGS)

busmusic5000: $(BUS_MUSIC5000_TEST_BIN)
	$(BUS_MUSIC5000_TEST_BIN)

$(BUS_MUSIC5000_TEST_BIN): test/emulator/shared/bus_music5000_test.c src/emulator/shared/bus_music5000.c src/emulator/shared/bus_music5000.h src/emulator/shared/bus_jim.c src/emulator/shared/bus1m.c src/emulator/shared/bus1m.h Makefile
	mkdir -p $(BUILD_DIR)
	$(CC) $(CPPFLAGS) $(CFLAGS) test/emulator/shared/bus_music5000_test.c src/emulator/shared/bus_music5000.c src/emulator/shared/bus_jim.c src/emulator/shared/bus1m.c -o $@ $(LDFLAGS)

busjim: $(BUS_JIM_TEST_BIN)
	$(BUS_JIM_TEST_BIN)

busscsi: $(BUS_SCSI_TEST_BIN)
	$(BUS_SCSI_TEST_BIN)

$(BUS_SCSI_TEST_BIN): test/emulator/shared/bus_scsi_test.c src/emulator/shared/bus_scsi.c src/emulator/shared/bus_scsi.h src/emulator/shared/bus1m.c src/emulator/shared/bus1m.h Makefile
	mkdir -p $(BUILD_DIR)
	$(CC) $(CPPFLAGS) $(CFLAGS) test/emulator/shared/bus_scsi_test.c src/emulator/shared/bus_scsi.c src/emulator/shared/bus1m.c -o $@ $(LDFLAGS)

$(BUS_JIM_TEST_BIN): test/emulator/shared/bus_jim_test.c src/emulator/shared/bus_jim.c src/emulator/shared/bus_jim.h src/emulator/shared/bus1m.c src/emulator/shared/bus1m.h Makefile
	mkdir -p $(BUILD_DIR)
	$(CC) $(CPPFLAGS) $(CFLAGS) test/emulator/shared/bus_jim_test.c src/emulator/shared/bus_jim.c src/emulator/shared/bus1m.c -o $@ $(LDFLAGS)

$(TUBE_Z80_TEST_BIN): test/emulator/shared/tube_z80_test.c src/emulator/shared/tube_cpu.c src/emulator/shared/tube_cpu.h $(EXPANSION_SRCS) src/emulator/shared/tube_ula.c src/emulator/shared/tube_ula.h src/cpu/qe6502/src/qe6502.c Makefile
	mkdir -p $(BUILD_DIR)
	$(CC) $(CPPFLAGS) $(CFLAGS) test/emulator/shared/tube_z80_test.c src/emulator/shared/tube_cpu.c $(EXPANSION_SRCS) src/emulator/shared/tube_ula.c src/cpu/qe6502/src/qe6502.c -o $@ $(LDFLAGS)

tuberun: $(TUBE_RUN_TEST_BIN)
	$(TUBE_RUN_TEST_BIN)

tubeown: $(TUBE_OWN_TEST_BIN)
	$(TUBE_OWN_TEST_BIN)

$(TUBE_OWN_TEST_BIN): test/emulator/shared/tube_own_test.c src/emulator/shared/tube_run.c src/emulator/shared/tube_run.h src/emulator/shared/tube_cpu.h src/emulator/shared/tube_ula.c src/emulator/shared/tube_ula.h Makefile
	mkdir -p $(BUILD_DIR)
	$(CC) $(CPPFLAGS) $(CFLAGS) test/emulator/shared/tube_own_test.c src/emulator/shared/tube_run.c src/emulator/shared/tube_ula.c -o $@ $(LDFLAGS) -lpthread

$(TUBE_RUN_TEST_BIN): test/emulator/shared/tube_run_test.c src/emulator/shared/tube_run.c src/emulator/shared/tube_run.h src/emulator/shared/tube_cpu.h src/emulator/shared/tube_ula.c src/emulator/shared/tube_ula.h Makefile
	mkdir -p $(BUILD_DIR)
	$(CC) $(CPPFLAGS) $(CFLAGS) test/emulator/shared/tube_run_test.c src/emulator/shared/tube_run.c src/emulator/shared/tube_ula.c -o $@ $(LDFLAGS)

acornboot: $(ACORNBOOT_BIN)
	$(ACORNBOOT_BIN)

$(ACORNBOOT_BIN): test/emulator/shared/acorn_boot_test.c src/emulator/shared/acorn_boot.c src/emulator/shared/acorn_boot.h Makefile
	mkdir -p $(BUILD_DIR)
	$(CC) $(CPPFLAGS) $(CFLAGS) test/emulator/shared/acorn_boot_test.c src/emulator/shared/acorn_boot.c -o $@ $(LDFLAGS)

keyq: $(KEYQ_BIN) $(KEYQ_BBC_BIN) $(KEYQ_ELK_BIN)
	$(KEYQ_BIN)
	$(KEYQ_BBC_BIN)
	$(KEYQ_ELK_BIN)

$(KEYQ_BIN): test/emulator/shared/keyq_test.c src/emulator/shared/keyq.c src/emulator/shared/keyq.h Makefile
	mkdir -p $(BUILD_DIR)
	$(CC) $(CPPFLAGS) $(CFLAGS) test/emulator/shared/keyq_test.c src/emulator/shared/keyq.c -o $@ $(LDFLAGS)

$(KEYQ_BBC_BIN): test/emulator/shared/keyq_bbc_test.c $(MACHINE_SOURCES) $(HARNESS_HEADERS) Makefile
	mkdir -p $(BUILD_DIR)
	$(CC) $(CPPFLAGS) $(CFLAGS) test/emulator/shared/keyq_bbc_test.c $(filter-out src/emulator/bbc/bbc_machine.c,$(MACHINE_SOURCES)) -o $@ $(LDFLAGS) -lm

$(KEYQ_ELK_BIN): test/emulator/shared/keyq_elk_test.c $(MACHINE_SOURCES) $(HARNESS_HEADERS) Makefile
	mkdir -p $(BUILD_DIR)
	$(CC) $(CPPFLAGS) $(CFLAGS) test/emulator/shared/keyq_elk_test.c $(filter-out src/emulator/electron/elk_machine.c,$(MACHINE_SOURCES)) -o $@ $(LDFLAGS) -lm

viatrace: $(VIA_TRACE_BBC_BIN) $(VIA_TRACE_AP5_BIN)
	$(VIA_TRACE_BBC_BIN)
	$(VIA_TRACE_AP5_BIN)

$(VIA_TRACE_BBC_BIN): test/emulator/shared/via_trace_bbc_test.c test/emulator/shared/via_trace.h $(MACHINE_SOURCES) $(HARNESS_HEADERS) Makefile
	mkdir -p $(BUILD_DIR)
	$(CC) $(CPPFLAGS) $(CFLAGS) test/emulator/shared/via_trace_bbc_test.c $(filter-out src/emulator/bbc/bbc_machine.c,$(MACHINE_SOURCES)) -o $@ $(LDFLAGS) -lm

$(VIA_TRACE_AP5_BIN): test/emulator/shared/via_trace_ap5_test.c test/emulator/shared/via_trace.h src/emulator/electron/elk_ap5.c src/emulator/electron/elk_ap5.h src/emulator/shared/via6522.c src/emulator/shared/sdcard.c src/emulator/shared/mmc_volume.c Makefile
	mkdir -p $(BUILD_DIR)
	$(CC) $(CPPFLAGS) $(CFLAGS) test/emulator/shared/via_trace_ap5_test.c src/emulator/shared/via6522.c src/emulator/shared/sdcard.c src/emulator/shared/mmc_volume.c -o $@ $(LDFLAGS)

sdcard: $(SDCARD_TEST_BIN)
	rm -rf $(SDCARD_SCRATCH)
	mkdir -p $(SDCARD_SCRATCH)
	$(SDCARD_TEST_BIN) $(SDCARD_SCRATCH)
	python3 test/emulator/shared/check_volume.py $(SDCARD_SCRATCH)
	rm -rf $(SDCARD_SCRATCH)

$(SDCARD_TEST_BIN): test/emulator/shared/sdcard_test.c src/emulator/shared/sdcard.c src/emulator/shared/sdcard.h src/emulator/shared/mmc_volume.c src/emulator/shared/mmc_volume.h Makefile
	mkdir -p $(BUILD_DIR)
	$(CC) $(CPPFLAGS) $(CFLAGS) test/emulator/shared/sdcard_test.c src/emulator/shared/sdcard.c src/emulator/shared/mmc_volume.c -o $@ $(LDFLAGS)

sound: $(SOUND_TEST_BIN)
	$(SOUND_TEST_BIN)

$(SOUND_TEST_BIN): test/sound/sn76489_test.c src/emulator/bbc/sn76489.c src/emulator/shared/audio_ring.c src/emulator/shared/audio_ring.h src/emulator/bbc/sn76489.h Makefile
	mkdir -p $(BUILD_DIR)
	$(CC) $(CPPFLAGS) $(CFLAGS) test/sound/sn76489_test.c src/emulator/bbc/sn76489.c src/emulator/shared/audio_ring.c -o $@ $(LDFLAGS) -lm

$(WD1770_TEST_BIN): test/fdc/wd1770_test.c test/fdc/track_build.h src/emulator/shared/wd1770.c src/emulator/shared/wd1770.h src/emulator/shared/disc_track.c src/emulator/shared/disc_track.h src/emulator/shared/disc_image.c src/emulator/shared/disc_image.h Makefile
	mkdir -p $(BUILD_DIR)
	$(CC) $(CPPFLAGS) $(CFLAGS) test/fdc/wd1770_test.c src/emulator/shared/wd1770.c src/emulator/shared/disc_track.c src/emulator/shared/disc_image.c src/emulator/shared/acorn_debug.c -o $@ $(LDFLAGS)

disctrack: $(DISCTRACK_TEST_BIN)
	$(DISCTRACK_TEST_BIN)

discfsd: $(DISCFSD_TEST_BIN)
	$(DISCFSD_TEST_BIN)

$(DISCFSD_TEST_BIN): test/fdc/disc_fsd_test.c src/emulator/shared/disc_fsd.c src/emulator/shared/disc_fsd.h src/emulator/shared/disc_track.c src/emulator/shared/disc_track.h src/emulator/shared/disc_image.c src/emulator/shared/disc_image.h Makefile
	mkdir -p $(BUILD_DIR)
	$(CC) $(CPPFLAGS) $(CFLAGS) test/fdc/disc_fsd_test.c src/emulator/shared/disc_fsd.c src/emulator/shared/disc_track.c src/emulator/shared/disc_image.c -o $@ $(LDFLAGS)

dischfe: $(DISCHFE_TEST_BIN)
	$(DISCHFE_TEST_BIN)

$(DISCHFE_TEST_BIN): test/fdc/disc_hfe_test.c src/emulator/shared/disc_hfe.c src/emulator/shared/disc_hfe.h src/emulator/shared/disc_cells.c src/emulator/shared/disc_track.c src/emulator/shared/disc_track.h src/emulator/shared/disc_image.c src/emulator/shared/disc_image.h Makefile
	mkdir -p $(BUILD_DIR)
	$(CC) $(CPPFLAGS) $(CFLAGS) test/fdc/disc_hfe_test.c src/emulator/shared/disc_hfe.c src/emulator/shared/disc_cells.c src/emulator/shared/disc_track.c src/emulator/shared/disc_image.c -o $@ $(LDFLAGS)

$(DISCTRACK_TEST_BIN): test/fdc/disc_track_test.c src/emulator/shared/disc_track.c src/emulator/shared/disc_track.h src/emulator/shared/disc_image.c src/emulator/shared/disc_image.h Makefile
	mkdir -p $(BUILD_DIR)
	$(CC) $(CPPFLAGS) $(CFLAGS) test/fdc/disc_track_test.c src/emulator/shared/disc_track.c src/emulator/shared/disc_image.c -o $@ $(LDFLAGS)

fixtures:
	python3 tools/build_synthetic_fixtures.py --output build/fixtures --index build/fixtures/index.json --merge-index build/asset-index.json

test-qa: host $(RFB_HOST_SERVER) $(CTL_HOST_SERVER)
	python3 -m unittest discover -s test/qa -p 'test_*.py'

# Build the same Phase 0 runner for a real Pi 3B+ with Circle.
# Example: make pi-phase0 CIRCLEDIR=/path/to/circle
pi-phase0:
	@test -n "$(CIRCLEDIR)" || { echo "error: set CIRCLEDIR=/path/to/circle"; exit 2; }
	tools/build_pi_phase0.sh "$(CIRCLEDIR)"

# Builds Circle and the image for each supported board: kernel8.img (Pi 3B+),
# kernel8-rpi4.img (Pi 4) and kernel_2712.img (Pi 5 and 500), under
# build/pi-phase0-<board>/.
pi-kernels:
	for b in pi3 pi4 pi5; do \
	  test -f build/circle-$$b/lib/libcircle.a || tools/build_circle.sh $$b || exit 1; \
	  tools/build_pi_phase0.sh build/circle-$$b || exit 1; \
	done

# Copies the kernels pi-kernels builds to build/release/. Anything that
# packages kernels takes them from here.
release-kernels: pi-kernels
	mkdir -p build/release
	rm -f build/release/*.img
	cp build/pi-phase0-pi3/kernel8.img build/pi-phase0-pi4/kernel8-rpi4.img \
	  build/pi-phase0-pi5/kernel_2712.img build/release/

# Builds the Pi image and a bootable SD card image, build/acorn-card.img.
# Extra options go in CARD_FLAGS; see tools/make_card.py.
card:
	python3 tools/make_card.py $(CARD_FLAGS)

# Builds Circle for QEMU on first use, then boots the image in a window.
# QEMU_FLAGS=--headless runs without one.
qemu-phase0:
	test -f build/circle-qemu/lib/libcircle.a || tools/build_circle.sh qemu
	tools/build_pi_phase0.sh build/circle-qemu
	tools/run_qemu.sh $(QEMU_FLAGS)

# Runs the scenarios in the Pi image under QEMU; same flags as qemu-phase0.
qemu-scenarios:
	test -f build/circle-qemu/lib/libcircle.a || tools/build_circle.sh qemu
	tools/build_pi_phase0.sh build/circle-qemu
	python3 tools/qa/run.py --suite scenarios --target qemu \
		$(if $(filter --headless,$(QEMU_FLAGS)),,--qemu-window)

# Boots the Model B in a QEMU window from the ROMs in the asset index.
qemu-live:
	test -f build/circle-qemu/lib/libcircle.a || tools/build_circle.sh qemu
	tools/build_pi_phase0.sh build/circle-qemu
	python3 tools/make_sd.py --output build/live-sd.img
	QEMU_SD=build/live-sd.img QEMU_SERIAL=build/live-serial.log \
		tools/run_qemu.sh $(QEMU_FLAGS)

# Drives the run-time menu in the Pi image with keys sent through QEMU.
qemu-menu:
	test -f build/circle-qemu/lib/libcircle.a || tools/build_circle.sh qemu
	tools/build_pi_phase0.sh build/circle-qemu
	python3 tools/qa/qemu_menu.py $(QEMU_FLAGS)

# Runs the synthetic sideways RAM ROM in the test-control Elkulator build
# (ELKULATOR=path) and compares its result with this emulator's scenario.
elkulator-check: fixtures
	python3 tools/qa/elkulator_check.py

qemu-vnc:
	test -f build/circle-qemu/lib/libcircle.a || tools/build_circle.sh qemu
	tools/build_pi_phase0.sh build/circle-qemu
	python3 tools/qa/qemu_vnc.py $(QEMU_FLAGS)

# Boots with the network link down and checks the wait for the network, the
# watchdog and the recovery, then the clock set from a canned SNTP server.
qemu-net:
	test -f build/circle-qemu/lib/libcircle.a || tools/build_circle.sh qemu
	tools/build_pi_phase0.sh build/circle-qemu
	python3 tools/qa/qemu_net.py $(QEMU_FLAGS)

# Boots a card with no ROMs and a card with a bad acorn.ini and checks the
# start-up problem report and the control port's problems command.
qemu-firstrun:
	test -f build/circle-qemu/lib/libcircle.a || tools/build_circle.sh qemu
	tools/build_pi_phase0.sh build/circle-qemu
	python3 tools/qa/qemu_firstrun.py $(QEMU_FLAGS)

qemu-ctl:
	test -f build/circle-qemu/lib/libcircle.a || tools/build_circle.sh qemu
	tools/build_pi_phase0.sh build/circle-qemu
	python3 tools/qa/qemu_ctl.py $(QEMU_FLAGS)

# Boots the Pi 4 image in QEMU's raspi4b and checks its board line.
qemu-pi4:
	test -f build/circle-qemu-pi4/lib/libcircle.a || tools/build_circle.sh qemu-pi4
	tools/build_pi_phase0.sh build/circle-qemu-pi4
	python3 tools/qa/qemu_pi4.py

# Instruction counter for QEMU's -icount mode, used by tools/qa/qemu_perf.py.
PERF_PLUGIN := $(BUILD_DIR)/qemu-plugins/libperfprof.so

$(PERF_PLUGIN): tools/qemu-plugins/perfprof.c
	mkdir -p $(dir $@)
	$(CC) -shared -fPIC -O2 -Wall -Wextra -Wno-unused-parameter -I build/qemu/include \
		$$(pkg-config --cflags glib-2.0) $< -o $@ $$(pkg-config --libs glib-2.0)

# Instructions per field under QEMU -icount for fixed scenarios, compared with
# test/perf/baseline.json. PERF_UPDATE=1 rewrites the baseline; PERF_MARGIN is
# the allowed growth in percent (default 2); PERF_ARGS adds options such as
# --scenario NAME.
qemu-perf: $(PERF_PLUGIN)
	test -f build/circle-qemu/lib/libcircle.a || tools/build_circle.sh qemu
	tools/build_pi_phase0.sh build/circle-qemu
	python3 tools/qa/qemu_perf.py $(if $(PERF_UPDATE),--update) $(PERF_ARGS)

vscode-deps:
	cd tools/vscode-debug && npm ci --no-audit --no-fund

test-vscode: $(CTL_HOST_SERVER)
	@if [ -d tools/vscode-debug/node_modules ]; then \
		cd tools/vscode-debug && npm test; \
	else \
		echo "test-vscode: skipped (run make vscode-deps first)"; \
	fi

clean:
	rm -rf $(BUILD_DIR)

# Graphical installer: logic tests, then the window tests when a display is
# available (xvfb-run -a make installer-test).
.PHONY: installer installer-test install-installer
installer:
	installer/acorn-pi-installer

# A launcher entry and icon for this user, pointing at this checkout.
install-installer:
	install -d $(HOME)/.local/share/applications \
	    $(HOME)/.local/share/icons/hicolor/scalable/apps
	sed 's|@LAUNCHER@|$(CURDIR)/installer/acorn-pi-installer|' \
	    installer/data/com.github.pclarke.AcornPiInstaller.desktop.in \
	    > $(HOME)/.local/share/applications/com.github.pclarke.AcornPiInstaller.desktop
	install -m 644 installer/acorn_installer/data/icons/hicolor/scalable/apps/com.github.pclarke.AcornPiInstaller.svg \
	    $(HOME)/.local/share/icons/hicolor/scalable/apps/

installer-test:
	python3 -m unittest discover -s installer/tests -t installer

CPU_SUITE_BIN := $(BUILD_DIR)/cpu-suite
CPU_TEST_DIR := $(BUILD_DIR)/cpu-tests
Z80_SUITE_BIN := $(BUILD_DIR)/z80-suite
I86_SUITE_BIN := $(BUILD_DIR)/i86-suite

# `cpu-tests` (part of `unit`) runs the vendored Dormann images and
# single-step vectors and needs no network. `cpu-full` fetches Dormann's
# sources and the complete Harte sets into build/cpu-tests and fails when any
# is missing. See docs/cpu-accuracy.md.
cpu-tests: $(CPU_SUITE_BIN) $(Z80_SUITE_BIN) $(I86_SUITE_BIN)
	$(CPU_SUITE_BIN) unit test/cpu/dormann test/cpu/vectors
	$(Z80_SUITE_BIN) unit test/cpu/vectors/z80.vec
	$(I86_SUITE_BIN) unit test/cpu/vectors/i8088.vec

cpu-full: $(CPU_SUITE_BIN) $(Z80_SUITE_BIN) $(I86_SUITE_BIN)
	python3 tools/cpu/fetch.py klaus
	python3 tools/cpu/fetch.py decimal
	python3 tools/cpu/fetch.py interrupt
	python3 tools/cpu/fetch.py extended
	for set in 6502 synertek65c02 wdc65c02 rockwell65c02; do python3 tools/cpu/fetch.py harte $$set || exit 1; done
	$(CPU_SUITE_BIN) full $(CPU_TEST_DIR) -v
	python3 tools/cpu/fetch.py z80
	python3 tools/cpu/mkz80.py --all
	$(Z80_SUITE_BIN) full $(CPU_TEST_DIR)/z80 -v
	python3 tools/cpu/fetch.py i8088
	python3 tools/cpu/mk8088.py --all
	$(I86_SUITE_BIN) full $(CPU_TEST_DIR)/i8088 -v
	[ -n "$(KEEP_CPU_DATA)" ] || rm -r -f $(CPU_TEST_DIR)

$(Z80_SUITE_BIN): test/cpu/z80_suite.c src/cpu/yaze/simz80.c src/cpu/yaze/simz80.h src/cpu/yaze/mem_mmu.h Makefile
	mkdir -p $(BUILD_DIR)
	$(CC) $(CPPFLAGS) $(CFLAGS) test/cpu/z80_suite.c src/cpu/yaze/simz80.c -o $@ $(LDFLAGS)

$(I86_SUITE_BIN): test/cpu/i86_suite.c src/cpu/cpu80186/cpu80186.c src/cpu/cpu80186/cpu80186.h src/cpu/cpu80186/cpu80186_host.h Makefile
	mkdir -p $(BUILD_DIR)
	$(CC) $(CPPFLAGS) $(CFLAGS) test/cpu/i86_suite.c -o $@ $(LDFLAGS)

$(CPU_SUITE_BIN): test/cpu/cpu_suite.c test/cpu/json_mini.h test/cpu/vectors.h src/cpu/qe6502/src/qe6502.c Makefile
	mkdir -p $(BUILD_DIR)
	$(CC) $(CPPFLAGS) $(CFLAGS) test/cpu/cpu_suite.c src/cpu/qe6502/src/qe6502.c src/emulator/shared/acorn_debug.c -o $@ $(LDFLAGS)

# The project's own sources, checked with the stricter warnings. Vendored code
# (src/cpu, src/audio) is left out.
OWN_SOURCES := $(wildcard src/frontend/*.c src/emulator/*/*.c src/harness/*.c) src/runner_main.c
OWN_WARN := -std=c17 -Wall -Wextra -Wpedantic -Wshadow -Wconversion -Wsign-conversion -Werror

warn: $(BUILD_DIR)/bbc_owl_art.inc
	@printf '%s\n' $(OWN_SOURCES) | xargs -P 4 -I{} $(CC) -fsyntax-only $(CPPFLAGS) -I$(BUILD_DIR) -Isrc/audio/fastsid $(OWN_WARN) {}

# Every host unit test under the address and undefined-behaviour sanitizers.
# The CPU instruction suites are left out: they run millions of cases. Leak
# reports are off: the tests leave their fixtures to the process exit.
asan: export ASAN_OPTIONS := detect_leaks=0
asan:
	$(MAKE) -k $(UNIT_TESTS) BUILD_DIR=build/asan \
	  CFLAGS='-std=c17 -O1 -g -fno-omit-frame-pointer -fsanitize=address,undefined -fno-sanitize-recover=undefined' \
	  LDFLAGS='-fsanitize=address,undefined -lm'

# Line and branch coverage of the unit tests and the scenarios, per source file
# under src/, worst first. Built without LTO or optimisation in build/cov; the
# report is also written to build/cov/coverage.txt.
coverage:
	find build/cov -name '*.gcda' -delete 2>/dev/null || true
	$(MAKE) unit scenarios BUILD_DIR=build/cov \
	  CFLAGS='-std=c17 -O0 -g --coverage' LDFLAGS='--coverage -lm'
	python3 tools/qa/coverage.py --dir build/cov

# A fixed-seed run of the parser fuzzer; pass FUZZ_RUNS=N for a longer one.
FUZZ_RUNS ?= 20000
FUZZ_BIN := $(BUILD_DIR)/fuzz-parsers
FUZZ_SRCS := src/frontend/bbc_config.c src/frontend/bbc_romscan.c src/frontend/bbc_fan.c src/frontend/bbc_case.c src/frontend/bbc_pins.c src/frontend/bbc_speed.c src/frontend/bbc_joy.c \
	src/frontend/bbc_notice.c src/frontend/bbc_board.c src/frontend/bbc_compat.c src/frontend/bbc_host.c src/frontend/bbc_cost.c src/frontend/bbc_display.c \
	src/frontend/ctl_proto.c src/frontend/ctl_auth.c src/harness/sha256.c src/frontend/ctl_path.c \
	src/frontend/ctl_files.c src/frontend/ctl_basic.c src/frontend/ctl_media.c src/frontend/bbc_idle.c \
	src/frontend/ctl_screen.c src/frontend/ctl_img.c src/frontend/basic_tok.c src/frontend/basic_tokens.c \
	src/frontend/ctl_machine.c src/frontend/ctl_run.c src/frontend/ctl_debug.c src/frontend/dis6502.c \
	src/frontend/ctl_bmp.c src/frontend/ctl_config.c src/frontend/bbc_addon.c src/frontend/ctl_session.c \
	test/frontend/ctl_host_card.c $(MACHINE_SOURCES)

fuzz:
	mkdir -p $(BUILD_DIR)
	$(CC) $(CPPFLAGS) -Isrc/audio/fastsid -Itest/frontend -std=c17 -O1 -g -fsanitize=address,undefined -fno-sanitize-recover=undefined \
	  test/fuzz/fuzz_parsers.c $(FUZZ_SRCS) -o $(FUZZ_BIN) -lm
	timeout 600 $(FUZZ_BIN) $(FUZZ_RUNS)

# Coverage tests. Each name is a test/<dir>/<file>_test.c built from the listed sources.
COVER_TESTS := audioring tapefile bbcmedia ctlbasic ctlfiles ctlconfig ctlimg mem80186 arm2 tubecpu ctlmachine ctlsession ctloff ctldebug ctlmedia ctlscreen compattext ctlrun cpu6809modes tubez80map
UNIT_TESTS += $(COVER_TESTS)
unit: $(COVER_TESTS)
AUDIO_RING_TEST_BIN := $(BUILD_DIR)/audio-ring-test
TAPE_FILE_TEST_BIN := $(BUILD_DIR)/tape-file-test
audioring: $(AUDIO_RING_TEST_BIN)
	$(AUDIO_RING_TEST_BIN)

$(AUDIO_RING_TEST_BIN): test/emulator/shared/audio_ring_test.c src/emulator/shared/audio_ring.c src/emulator/shared/audio_ring.h Makefile
	mkdir -p $(BUILD_DIR)
	$(CC) $(CPPFLAGS) $(CFLAGS) test/emulator/shared/audio_ring_test.c src/emulator/shared/audio_ring.c -o $@ $(LDFLAGS)

tapefile: $(TAPE_FILE_TEST_BIN)
	$(TAPE_FILE_TEST_BIN)

$(TAPE_FILE_TEST_BIN): test/emulator/shared/tape_file_test.c src/emulator/shared/tape_file.c src/emulator/shared/tape_uef.c src/emulator/shared/inflate.c Makefile
	mkdir -p $(BUILD_DIR)
	$(CC) $(CPPFLAGS) $(CFLAGS) test/emulator/shared/tape_file_test.c src/emulator/shared/tape_file.c src/emulator/shared/tape_uef.c src/emulator/shared/inflate.c src/emulator/shared/acorn_debug.c -o $@ $(LDFLAGS)
.PHONY: audioring tapefile bbcmedia ctlbasic ctlfiles ctlconfig ctlimg mem80186 arm2 tubecpu ctlmachine ctlsession ctloff ctldebug ctlmedia ctlscreen compattext ctlrun cpu6809modes tubez80map

BBC_MEDIA_TEST_BIN := $(BUILD_DIR)/bbc-media-test
bbcmedia: $(BBC_MEDIA_TEST_BIN)
	$(BBC_MEDIA_TEST_BIN)

$(BBC_MEDIA_TEST_BIN): test/emulator/bbc/bbc_media_test.c $(MACHINE_SOURCES) $(HARNESS_HEADERS) Makefile
	mkdir -p $(BUILD_DIR)
	$(CC) $(CPPFLAGS) $(CFLAGS) test/emulator/bbc/bbc_media_test.c $(filter-out src/emulator/bbc/bbc_machine.c,$(MACHINE_SOURCES)) -o $@ $(LDFLAGS) -lm

# Control port command tests share the mock-ops helper in test/support.
CTL_CMD_SOURCES := src/frontend/ctl_proto.c src/frontend/ctl_auth.c src/harness/sha256.c src/frontend/ctl_path.c \
	src/frontend/ctl_files.c src/frontend/ctl_basic.c src/frontend/ctl_media.c src/frontend/ctl_screen.c src/frontend/ctl_img.c \
	src/frontend/basic_tok.c src/frontend/basic_tokens.c src/frontend/ctl_machine.c src/frontend/ctl_run.c src/frontend/ctl_debug.c \
	src/frontend/dis6502.c src/emulator/shared/acorn_debug.c src/harness/format.c src/frontend/bbc_speed.c
CTL_BASIC_TEST_BIN := $(BUILD_DIR)/ctl-basic-test
ctlbasic: $(CTL_BASIC_TEST_BIN)
	$(CTL_BASIC_TEST_BIN)

$(CTL_BASIC_TEST_BIN): test/frontend/ctl_basic_test.c test/support/ctl_talk.h $(CTL_CMD_SOURCES) Makefile
	mkdir -p $(BUILD_DIR)
	$(CC) $(CPPFLAGS) -Isrc/frontend -Itest/support $(CFLAGS) test/frontend/ctl_basic_test.c $(CTL_CMD_SOURCES) -o $@ $(LDFLAGS)

CTL_FILES_TEST_BIN := $(BUILD_DIR)/ctl-files-test
ctlfiles: $(CTL_FILES_TEST_BIN)
	$(CTL_FILES_TEST_BIN)

$(CTL_FILES_TEST_BIN): test/frontend/ctl_files_test.c test/support/ctl_talk.h $(CTL_CMD_SOURCES) Makefile
	mkdir -p $(BUILD_DIR)
	$(CC) $(CPPFLAGS) -Isrc/frontend -Itest/support $(CFLAGS) test/frontend/ctl_files_test.c $(CTL_CMD_SOURCES) -o $@ $(LDFLAGS)

CTL_CONFIG_TEST_BIN := $(BUILD_DIR)/ctl-config-test
ctlconfig: $(CTL_CONFIG_TEST_BIN)
	$(CTL_CONFIG_TEST_BIN)

$(CTL_CONFIG_TEST_BIN): test/frontend/ctl_config_test.c src/frontend/ctl_config.c src/frontend/ctl_path.c src/frontend/bbc_config.c src/frontend/bbc_fan.c src/frontend/bbc_case.c src/frontend/bbc_pins.c src/frontend/bbc_speed.c src/frontend/bbc_joy.c src/frontend/bbc_notice.c src/frontend/bbc_board.c src/frontend/bbc_compat.c src/frontend/bbc_host.c src/frontend/bbc_cost.c src/frontend/bbc_display.c src/frontend/bbc_addon.c src/frontend/bbc_romscan.c $(MACHINE_SOURCES) $(HARNESS_HEADERS) Makefile
	mkdir -p $(BUILD_DIR)
	$(CC) $(CPPFLAGS) -Isrc/frontend $(CFLAGS) test/frontend/ctl_config_test.c src/frontend/ctl_config.c src/frontend/ctl_path.c src/frontend/bbc_config.c src/frontend/bbc_fan.c src/frontend/bbc_case.c src/frontend/bbc_pins.c src/frontend/bbc_speed.c src/frontend/bbc_joy.c src/frontend/bbc_notice.c src/frontend/bbc_board.c src/frontend/bbc_compat.c src/frontend/bbc_host.c src/frontend/bbc_cost.c src/frontend/bbc_display.c src/frontend/bbc_addon.c src/frontend/bbc_romscan.c src/harness/sha256.c $(MACHINE_SOURCES) -o $@ $(LDFLAGS) -lm

CTL_IMG_TEST_BIN := $(BUILD_DIR)/ctl-img-test
ctlimg: $(CTL_IMG_TEST_BIN)
	$(CTL_IMG_TEST_BIN)

$(CTL_IMG_TEST_BIN): test/frontend/ctl_img_test.c src/emulator/shared/inflate.c $(CTL_CMD_SOURCES) Makefile
	mkdir -p $(BUILD_DIR)
	$(CC) $(CPPFLAGS) -Isrc/frontend $(CFLAGS) test/frontend/ctl_img_test.c src/emulator/shared/inflate.c $(CTL_CMD_SOURCES) -o $@ $(LDFLAGS)

MEM80186_TEST_BIN := $(BUILD_DIR)/mem80186-test
mem80186: $(MEM80186_TEST_BIN)
	$(MEM80186_TEST_BIN)

$(MEM80186_TEST_BIN): test/cpu/mem80186_test.c src/cpu/cpu80186/mem80186.c src/cpu/cpu80186/iop80186.c src/cpu/cpu80186/iop80186.h src/cpu/cpu80186/mem80186.h Makefile
	mkdir -p $(BUILD_DIR)
	$(CC) $(CPPFLAGS) -Isrc/cpu/cpu80186 $(CFLAGS) test/cpu/mem80186_test.c src/cpu/cpu80186/mem80186.c src/cpu/cpu80186/iop80186.c -o $@ $(LDFLAGS)

ARM2_TEST_BIN := $(BUILD_DIR)/arm2-test
arm2: $(ARM2_TEST_BIN)
	$(ARM2_TEST_BIN)

$(ARM2_TEST_BIN): test/cpu/arm2_test.c src/cpu/mame_arm/arm.c src/cpu/mame_arm/arm.h src/cpu/mame_arm/arm_host.h Makefile
	mkdir -p $(BUILD_DIR)
	$(CC) $(CPPFLAGS) -Isrc/cpu/mame_arm $(CFLAGS) test/cpu/arm2_test.c src/cpu/mame_arm/arm.c -o $@ $(LDFLAGS)

TUBE_CPU_TEST_BIN := $(BUILD_DIR)/tube-cpu-test
tubecpu: $(TUBE_CPU_TEST_BIN)
	$(TUBE_CPU_TEST_BIN)

$(TUBE_CPU_TEST_BIN): test/emulator/shared/tube_cpu_test.c src/emulator/shared/tube_cpu.c src/emulator/shared/tube_cpu.h $(EXPANSION_SRCS) src/emulator/shared/tube_ula.c src/emulator/shared/tube_ula.h src/cpu/qe6502/src/qe6502.c Makefile
	mkdir -p $(BUILD_DIR)
	$(CC) $(CPPFLAGS) $(CFLAGS) test/emulator/shared/tube_cpu_test.c src/emulator/shared/tube_cpu.c $(EXPANSION_SRCS) src/emulator/shared/tube_ula.c src/cpu/qe6502/src/qe6502.c -o $@ $(LDFLAGS)

CTL_MACHINE_TEST_BIN := $(BUILD_DIR)/ctl-machine-test
ctlmachine: $(CTL_MACHINE_TEST_BIN)
	$(CTL_MACHINE_TEST_BIN)

$(CTL_MACHINE_TEST_BIN): test/frontend/ctl_machine_test.c test/support/ctl_talk.h $(CTL_CMD_SOURCES) Makefile
	mkdir -p $(BUILD_DIR)
	$(CC) $(CPPFLAGS) -Isrc/frontend -Itest/support $(CFLAGS) test/frontend/ctl_machine_test.c $(CTL_CMD_SOURCES) -o $@ $(LDFLAGS)

CTL_SESSION_TEST_BIN := $(BUILD_DIR)/ctl-session-test
ctlsession: $(CTL_SESSION_TEST_BIN)
	$(CTL_SESSION_TEST_BIN)

$(CTL_SESSION_TEST_BIN): test/frontend/ctl_session_test.c test/support/ctl_talk.h src/frontend/ctl_session.c src/frontend/ctl_session.h $(CTL_CMD_SOURCES) $(MACHINE_SOURCES) Makefile
	mkdir -p $(BUILD_DIR)
	$(CC) $(CPPFLAGS) -Isrc/frontend -Itest/support $(CFLAGS) test/frontend/ctl_session_test.c src/frontend/ctl_session.c src/frontend/bbc_addon.c src/frontend/bbc_board.c src/frontend/bbc_compat.c src/frontend/bbc_cost.c src/frontend/bbc_display.c src/frontend/bbc_host.c src/frontend/bbc_idle.c $(sort $(CTL_CMD_SOURCES) $(MACHINE_SOURCES)) -o $@ $(LDFLAGS) -lm

CTL_OFF_TEST_BIN := $(BUILD_DIR)/ctl-off-test
ctloff: $(CTL_OFF_TEST_BIN)
	$(CTL_OFF_TEST_BIN)

$(CTL_OFF_TEST_BIN): test/frontend/ctl_off_test.c test/support/ctl_talk.h src/frontend/ctl_session.c src/frontend/ctl_session.h $(CTL_CMD_SOURCES) $(MACHINE_SOURCES) Makefile
	mkdir -p $(BUILD_DIR)
	$(CC) $(CPPFLAGS) -Isrc/frontend -Itest/support $(CFLAGS) test/frontend/ctl_off_test.c src/frontend/ctl_session.c src/frontend/bbc_addon.c src/frontend/bbc_board.c src/frontend/bbc_compat.c src/frontend/bbc_cost.c src/frontend/bbc_display.c src/frontend/bbc_host.c src/frontend/bbc_idle.c $(sort $(CTL_CMD_SOURCES) $(MACHINE_SOURCES)) -o $@ $(LDFLAGS) -lm

CTL_DEBUG_TEST_BIN := $(BUILD_DIR)/ctl-debug-test
ctldebug: $(CTL_DEBUG_TEST_BIN)
	$(CTL_DEBUG_TEST_BIN)

$(CTL_DEBUG_TEST_BIN): test/frontend/ctl_debug_test.c test/support/ctl_talk.h $(CTL_CMD_SOURCES) Makefile
	mkdir -p $(BUILD_DIR)
	$(CC) $(CPPFLAGS) -Isrc/frontend -Itest/support $(CFLAGS) test/frontend/ctl_debug_test.c $(CTL_CMD_SOURCES) -o $@ $(LDFLAGS)

CTL_MEDIA_TEST_BIN := $(BUILD_DIR)/ctl-media-test
ctlmedia: $(CTL_MEDIA_TEST_BIN)
	$(CTL_MEDIA_TEST_BIN)

$(CTL_MEDIA_TEST_BIN): test/frontend/ctl_media_test.c test/support/ctl_talk.h $(CTL_CMD_SOURCES) Makefile
	mkdir -p $(BUILD_DIR)
	$(CC) $(CPPFLAGS) -Isrc/frontend -Itest/support $(CFLAGS) test/frontend/ctl_media_test.c $(CTL_CMD_SOURCES) -o $@ $(LDFLAGS)

CTL_SCREEN_TEST_BIN := $(BUILD_DIR)/ctl-screen-test
ctlscreen: $(CTL_SCREEN_TEST_BIN)
	$(CTL_SCREEN_TEST_BIN)

$(CTL_SCREEN_TEST_BIN): test/frontend/ctl_screen_test.c test/support/ctl_talk.h $(CTL_CMD_SOURCES) Makefile
	mkdir -p $(BUILD_DIR)
	$(CC) $(CPPFLAGS) -Isrc/frontend -Itest/support $(CFLAGS) test/frontend/ctl_screen_test.c $(CTL_CMD_SOURCES) -o $@ $(LDFLAGS)

COMPAT_TEXT_TEST_BIN := $(BUILD_DIR)/compat-text-test
compattext: $(COMPAT_TEXT_TEST_BIN)
	$(COMPAT_TEXT_TEST_BIN)

$(COMPAT_TEXT_TEST_BIN): test/frontend/compat_text_test.c src/frontend/bbc_compat.c src/frontend/bbc_board.c src/frontend/bbc_compat.h Makefile
	mkdir -p $(BUILD_DIR)
	$(CC) $(CPPFLAGS) -Isrc/frontend $(CFLAGS) test/frontend/compat_text_test.c src/frontend/bbc_compat.c src/frontend/bbc_board.c src/harness/format.c -o $@ $(LDFLAGS)

CTL_RUN_TEST_BIN := $(BUILD_DIR)/ctl-run-test
ctlrun: $(CTL_RUN_TEST_BIN)
	$(CTL_RUN_TEST_BIN)

$(CTL_RUN_TEST_BIN): test/frontend/ctl_run_test.c test/support/ctl_talk.h $(CTL_CMD_SOURCES) Makefile
	mkdir -p $(BUILD_DIR)
	$(CC) $(CPPFLAGS) -Isrc/frontend -Itest/support $(CFLAGS) test/frontend/ctl_run_test.c $(CTL_CMD_SOURCES) -o $@ $(LDFLAGS)

M6809_MODES_TEST_BIN := $(BUILD_DIR)/m6809-modes-test
cpu6809modes: $(M6809_MODES_TEST_BIN)
	$(M6809_MODES_TEST_BIN)

$(M6809_MODES_TEST_BIN): test/cpu/m6809_modes_test.c src/cpu/mc6809nc/mc6809.c src/cpu/mc6809nc/mc6809.h src/cpu/mc6809nc/mc6809_host.h Makefile
	mkdir -p $(BUILD_DIR)
	$(CC) $(CPPFLAGS) $(CFLAGS) test/cpu/m6809_modes_test.c src/cpu/mc6809nc/mc6809.c -o $@ $(LDFLAGS)

TUBE_Z80_MAP_TEST_BIN := $(BUILD_DIR)/tube-z80-map-test
tubez80map: $(TUBE_Z80_MAP_TEST_BIN)
	$(TUBE_Z80_MAP_TEST_BIN)

$(TUBE_Z80_MAP_TEST_BIN): test/emulator/shared/tube_z80_map_test.c src/emulator/shared/tube_cpu.c src/emulator/shared/tube_cpu.h $(EXPANSION_SRCS) src/emulator/shared/tube_ula.c src/emulator/shared/tube_ula.h src/cpu/qe6502/src/qe6502.c Makefile
	mkdir -p $(BUILD_DIR)
	$(CC) $(CPPFLAGS) $(CFLAGS) test/emulator/shared/tube_z80_map_test.c src/emulator/shared/tube_cpu.c $(EXPANSION_SRCS) src/emulator/shared/tube_ula.c src/cpu/qe6502/src/qe6502.c -o $@ $(LDFLAGS)
