# Test harness

The harness runs the emulator headless on the host and on the Pi through the
same scenario engine. The ROMs and disc images the full suite needs are kept in
a private asset pack outside the repository. The repository holds test code,
scenario definitions, hashes and synthetic fixtures; no copyrighted ROMs, disc
images or screenshots are committed.

## 1. Rules

1. Test the emulated machine through its guest-visible behaviour: keyboard
   matrix, media, reset, screen, audio, serial and printer streams, tape
   waveforms, cartridge slots and memory. Unit tests may call internal
   functions directly.
2. Headless host tests use emulated time only. They do not sleep, read the wall
   clock or depend on host speed.
3. The same emulation core and the same scenario engine run on the host and on
   the Pi. The host is the quick regression target. The Pi is the timing,
   platform and performance target.
4. A missing asset is `NOT RUN`, never `PASS`. The full suite is `INCOMPLETE`
   when a required asset is absent.
5. Original ROM and media files are read-only. Tests that write to a disc or
   hard disc use a temporary copy and verify the original checksum afterwards.
6. Python is used for host orchestration only. It is not used for emulation,
   timing or the Pi test runner.

## 2. Components

| Component | Language | Runs on | Purpose |
| --- | --- | --- | --- |
| Portable emulator core | C17 | Host and Pi | The same machine, CPU and device code under test |
| Embedding library and scenario engine | C17 | Host and Pi | Create and reset a machine, inject input, run scenario steps, capture results |
| Host runner | Python 3 standard library | Development PC | Select tests, resolve assets, launch headless runs, write reports |
| CPU test runners | C17 | Host | Run functional vectors and bus-cycle traces without a full machine |
| Synthetic test ROMs | Python (`tools/build_synthetic_fixtures.py`) | Host and Pi | Open fixtures for memory paging, VIAs, video, Tube and simple boot |
| Pi test runner | C17, bare metal | Pi | Run scenarios and platform checks from SD, write logs |
| Asset index helper | Python 3 | Host | Map logical asset names to files and check SHA-256 |

The embedding library and scenario engine are test-support code. They do not
belong inside the hot emulation core. They call the core through the same public
machine interface used by the front end.

The scenario engine drives the machine through these operations:

- Create a machine from a hardware profile; cold reset, warm reset and BREAK.
- Run a chosen number of fields (40,000 CPU cycles each on the BBC family,
  39,936 on the Electron). Headless runs never use wall-clock time.
- Press and release keys by matrix position, and type text.
- Feed RS423 receive bytes and line states (RTS, CTS, DCD, break); read RS423
  transmit bytes.
- Capture and replay cassette waveforms.
- Read printer output bytes and strobe events; set acknowledge.
- Insert or replace floppy and MMC images.
- Read guest memory, a Mode 7 text snapshot, a frame region hash and the 48 kHz
  audio output for checks.
- Keep a ring-buffer trace of bus cycles and device events, 256 events deep
  (`src/harness/trace.h`).

`make unit` runs the plain-C tests under `test/` and needs no ROMs: front end,
devices, machines, Tube second processors, tape formats and the CPU suites.
The notable ones:

- `rfb` drives the VNC server through every handshake version,
  authentication, pixel formats and both encodings, byte by byte as well as
  whole.
- `des` checks the cipher against the textbook DES vector and a VNC challenge
  response, and that passwords stop at eight characters.
- `keysym` checks the character mapping and SHIFT forcing.
- `canvas` checks the frame and menu drawing.
- `scale` checks the picture layout planner, scanline rows and dimming.
- `notice` checks the notice kinds and levels.
- `owl` checks the boot screen art.
- `hostboard` checks the board table.
- `cost` checks the cost rule on every board family.
- `fps` checks the frame rate reading, its late flag and the overlay's
  position and colours.
- `bbctiming` and `bbcstretch` check the 1 MHz hold, as a cost table and as a
  counted loop on each BBC model.
- `irqtiming` checks interrupt recognition, CLI, SEI and PLP delay, branch
  postponement and the NMI edge.
- `cpubus` checks dummy cycles, NMI taking over BRK and IRQ, and RTI.
- `cpu6809` checks 6809 instructions, addressing, stacking and interrupts.

The CPU suites are `cpu-tests` (vendored Dormann images and Harte vectors on
every CPU model, the Z80 and 8088 vectors, offline) and `cpu-full` (the
complete Harte, Z80 and 8088 sets, fetched); see `docs/cpu-accuracy.md`.

`make test-qa` runs the Python tests in `test/qa`, including the VNC client
against `build/rfb-host-server` and the control client against
`build/ctl-host-server`, host builds of the same servers.

Three more targets guard the code's own hygiene. `make warn` compiles every
project source (not `src/cpu` or `src/audio`) with `-Wshadow -Wconversion
-Wsign-conversion -Werror` on top of the usual warnings; the tests are not
compiled with these flags. `make asan` builds and runs the unit tests, minus
the CPU instruction suites, under AddressSanitizer and UBSan in `build/asan`
(leak reports are off). `make fuzz` builds `test/fuzz/fuzz_parsers.c` with the
sanitizers and runs a fixed-seed mutation of random and near-valid input
through the control line parser and the card commands behind it (on a scratch
folder), the ini reader, UEF and gzip decoders, the disc boot option reader and
the ROM classifier (`FUZZ_RUNS=N` for a longer run). Built with
`-DFUZZ_LIBFUZZER` under clang the same file is a libFuzzer target.

## 3. Run modes

| Mode | Where | Pacing | Use |
| --- | --- | --- | --- |
| Host headless | PC | Emulated time only | Unit, CPU, boot, sideways, video, audio, input, storage, Tube, compatibility |
| Pi in QEMU | PC, QEMU `raspi3b` | Emulated Pi clock, not real time | The real bare-metal image with its menu, video, input and SD access, shown in a window |
| Pi fast | Pi bare metal | No wall-clock waiting | Functional tests on the real Pi core and platform |
| Pi timed | Pi bare metal | Real 50 Hz and audio clock | Performance, 30-minute soak, real USB/SD/HDMI/audio checks |

The Pi runner is the same kernel image. When the card holds `RUNNER.TXT` it
runs the listed scenarios and writes `RESULTS.TXT` to the card and JSON lines
to the serial console. It does not need Python or an operating system.

### Pi in QEMU

QEMU's `raspi3b` machine emulates enough of a Pi 3 to run the same Circle
image that goes on the SD card, so most testing happens on the PC with the
result visible in a window. Circle supports this directly: the image is built
with Circle's `--qemu` configure option and booted with
`qemu-system-aarch64 -M raspi3b -kernel kernel8.img`.

`make qemu-phase0` builds Circle for QEMU on first use
(`tools/build_circle.sh qemu`), builds the runner image and boots it with
`tools/run_qemu.sh`, which creates `build/qemu-sd.img` (128 MB, FAT32) if it is
missing, logs serial output to `build/qemu-serial.log` and exits with QEMU's
status when the image halts. Pass `QEMU_FLAGS=--headless` to run without a
window. The Arm GNU `aarch64-none-elf` toolchain must be on `PATH`.

QEMU 10 also has a `raspi4b` machine, but it lacks PCIe and so USB, and has
no random number generator or SD controller the kernel can use; there is no
Pi 5 machine. `make qemu-pi4` builds Circle for it (`tools/build_circle.sh
qemu-pi4`, no QEMU USB fix) and boots `kernel8-rpi4.img` with
`QEMU_MACHINE=raspi4b`. The kernel skips the USB host there. The check,
`tools/qa/qemu_pi4.py`, waits for the start-up `board:` line and requires it
to name a Pi 4 Model B with the BCM2711. The machine itself is not started
under it.

| Pi feature | Under QEMU |
| --- | --- |
| Four cores, system timer, interrupts | Yes |
| Framebuffer | Yes, shown in the QEMU window at a set resolution |
| SD card (EMMC) and FAT | Yes, from a raw image built from the private asset pack |
| USB keyboard and mouse | Yes (`usb-kbd`, `usb-mouse`) |
| Serial console | Yes, to the host terminal or a pipe |
| Exit with a status, host file access | Yes, through semihosting |
| HDMI audio | No; the HDMI audio platform check reports `NOT RUN`. Sound scenarios measure the emulated output and still run |
| HDMI mode and 50 Hz vsync | No; the framebuffer has no real refresh |
| Real-time behaviour and cycle timing | No; only the real Pi proves deadlines |
| USB Greaseweazle | Only by passing a real device through to QEMU |
| USB Ethernet | `usb-net` with user networking, but only with a QEMU whose dwc2 controller completes NAKed transfers (see below) |

`make qemu-scenarios` runs the scenario suite inside the same image:
`tools/qa/run.py --suite scenarios --target qemu` writes the scenarios
(`S000.SCN` on), the assets they name (`A000` on, keeping their own
extension when it fits 8.3 and `.BIN` otherwise, listed in `ASSETS.TXT`)
and the runner arguments (`RUNNER.TXT`) to `build/scenarios-qemu.sd.img`,
boots the image, and reads the JSONL results back from `RESULTS.TXT` on the
card, falling back to the serial log. Assets over 32 MiB stay off the card,
so a scenario that needs one (the real `BEEB.MMB`) reports `NOT RUN` there. The report is
`build/scenarios-qemu.json`, in the same form as a host run. Scenario steps
drive the emulated keyboard inside the image, as on the host.

Without `RUNNER.TXT` the image starts the live machine if the card holds
`config/acorn.ini` or `OS12.ROM`, and runs the platform checks if not. `make qemu-live`
builds such a card with `tools/make_sd.py` and opens the QEMU window, where
the machine takes USB keyboard input. QEMU's monitor `sendkey` and
`screendump` commands drive and capture it for frame checks; `run_qemu.sh`
opens the monitor on a Unix socket when `QEMU_MONITOR` names one.

The QEMU scripts in `tools/qa/` (`qemu_menu`, `qemu_vnc`, `qemu_ctl`,
`qemu_net`, `qemu_perf`) share `qemu_common.py`: `Machine` starts the image
through `run_qemu.sh`, waits on the serial log, drives the monitor (`sendkey`,
`screendump`) and stops the whole process tree; `make_card` builds the card
from a configuration text, extra files and `make_sd.py` options. The control
port checks use `acorn_ctl.Client`, the same client as the command line tools.

`make elkulator-check` (`tools/qa/elkulator_check.py`) runs
`synthetic_elk_ram_rom` in the test-control Elkulator build named by
`ELKULATOR`, with `-ram 2 -rom 13`, on a private Xvfb display under the
shared emulator lock. It reads `&A8` and `&A9` through the `ELKULATOR_CONTROL`
`peek` command and compares them with what `electron.sideways_ram` expects of
this emulator. It skips when the build, the fixtures or `xvfb-run` are
missing. Elkulator has no cartridge lock registers, so the check covers plain
RAM in a bank only.

`make qemu-menu` (`tools/qa/qemu_menu.py`) drives the run-time menu that way. It
boots a card with the ROMs and a blank DFS disc in `DISCS/` (the flat layout
`make_sd.py` writes), opens the menu with F11, turns the frame rate counter on
and looks for it at the top right of the picture, steps the status bar through
On, Only on activity and Off on the Display page, checking lit pixels at both
ends of the bottom rows with the picture intact, then none once the idle
activity bar hides and when it is off, puts the disc in drive 0 from the file
browser, saves a BASIC program to it, saves the settings, picks a small
`TEST.MMB` as the MMC card and applies it, saves a program to disc 0 through
MMFS in slot 13, and opens the Joysticks page and steps a joystick source, and
switches to the Master 128, following each step in the serial log. It also
changes the notice levels, checks the keyboard overlay, Escape and the menu
keys, lists the scanned ROMs and inserts a test ROM into slot 4. Afterwards the
card must hold the programs in the disc image and in the MMB, which must not
have changed size, and the settings in `config/acorn.ini`. The MMB steps are
skipped when the asset index has no MMFS ROM. Pictures go to
`build/qemu-menu*.ppm`. The serial log reports the field rate and core
statistics every 250 fields: core 0 must sleep at least 10 percent, no field may
start 10 ms late, and cores 1 to 3 must each sleep at least 95 percent in some
window and not wake in their quietest. Runs take the shared emulator lock.

`make qemu-ctl` (`tools/qa/qemu_ctl.py`) boots the live Model B with the
control port on, forwards port 6500, logs in with a wrong and a right
password, reads registers, stops the machine, steps it and resumes it, and
sets a breakpoint and sees it hit. It also boots a disc with `!BOOT` and
autoboot on, which must reach its program with no key pressed. It
then runs `tools/acorn_remote.py` for card files and BASIC, and the VS Code
adapter's test (`tools/vscode-debug/test/qemu.test.ts`, when `make
vscode-deps` has been run) against the same forwarded port. It also drives
joystick 1 with the `joy` command and reads the stick back through `ADVAL`
on the screen.

QEMU has no gamepad that Circle's HID driver recognises (it offers a
keyboard, mouse and tablets), so the pad glue in `src/platform_circle/pads.cpp`
is not run under QEMU. The pad-to-stick mapping and the menu steering are
unit tested on synthetic pad states, and the rest of the path is run with the
control port's `joy` command.

`make qemu-firstrun` (`tools/qa/qemu_firstrun.py`) boots a card with no ROMs
and checks that the log and the control port's `problems` command name the
missing system ROM. With the ROMs in the asset index it then boots a card
with a bad line in acorn.ini and a missing disc image and checks both are
listed and that the start-up report closes by itself.

`make qemu-vnc` (`tools/qa/qemu_vnc.py`) checks the remote display end to end.
It boots a Model B card with `remote = on`, `statusbar = on` and a password,
forwards a host port to the Pi's port 5900 (`QEMU_VNC_PORT` in `run_qemu.sh`),
and connects with `tools/qa/rfb_client.py`. A wrong password must be refused;
then it waits for the MOS banner and for lit pixels at both ends of rows 512 to
531, where the status bar is drawn under the picture, types `MODE 1`, `COLOUR
129` and `CLS` as keysyms and expects a red screen, sends `COLOUR 130` and `CLS`
as clipboard text, checks nothing is typed until Alt+V, then expects yellow, and
opens and closes the menu with F11 and Escape. Stock QEMU 10.2 retries NAKed
bulk transfers inside its dwc2 controller, which Circle does not expect, so DHCP
never completes. `tools/build_qemu.sh` builds QEMU with the change Circle's own
QEMU fork carries (`tools/qemu-patches`) into `build/qemu`, which `run_qemu.sh`
prefers; `QEMU_BIN` names another build. `QEMU_PCAP` records the Pi's traffic
for tcpdump or Wireshark.

`make qemu-net` (`tools/qa/qemu_net.py`) checks the network watchdog and the
wait for the network at boot. It takes QEMU's link down through the monitor
(`set_link net0 off`), which drops frames both ways, so the guest sees a link
and gets no DHCP answer. Three boots: a wait of 15 s that times out and then
recovers when the link returns (the serial log must show the wait, the
timeout notice, the machine starting, the DHCP restart, the up lines and a
VNC login); a wait of 40 s that ends with the network up when the link returns
after 6 s; and no wait at all. QEMU's `usb-net` does not report carrier to the
guest, so the PHY polling and the Pi 4 link handling in the Circle patch are
not exercised; only a Pi 4 can confirm them.

Circle's CDC Ethernet driver, which drives QEMU's `usb-net`, sends no
zero-length packet after a frame that is a whole number of USB packets, so
the device holds such a frame until the next one arrives. That stalled the
viewer whenever an update came to a multiple of 64 bytes on the wire.
`tools/circle-patches/cdc-ethernet-pad.patch` pads those frames by a byte, as
Linux's usbnet does; `tools/build_circle.sh` applies it to both builds. The
Pi 3B+'s LAN7800 has its own driver, which also sends no zero-length packet;
the chip finds frame boundaries from its transmit header, but this is
unproven on the board.

`make qemu-perf` (`tools/qa/qemu_perf.py`) measures how heavy the emulator is
in the Pi image. QEMU's wall-clock speed says nothing about a Pi: it is a
function of the PC, its load and the plugin. Under `-icount` the guest's
instruction count is exact, so the number of AArch64 instructions the image
runs per emulated field is stable, and a change in it is a change in the code.
The live loop calls `bbc_perf_mark` once at the start of every field, and
`tools/qemu-plugins/perfprof.c` (built to `build/qemu-plugins`) adds up the
instructions core 0 runs between two calls; the other cores, which carry the
card jobs, are left out. Each scenario is
one QEMU run (`-icount shift=3,sleep=off`, so a field never waits for its
time) on a card the script generates, with the machine left to settle for a
warm-up and then 100 fields counted:

| Scenario | What runs |
|---|---|
| `mode7-idle` | Model B at the BASIC prompt, no disc |
| `mode2-graphics` | a MODE 2 BASIC loop filling random triangles |
| `sound` | a BASIC loop queueing notes on all four sound channels with envelopes |
| `disc-load` | a BASIC loop doing `*LOAD` of a 4 KB file from DFS |
| `control-idle` | Model B at the BASIC prompt with the control port on and no client connected |
| `control-client` | the same with a client logged in and idle |
| `control-armed` | the same with a client logged in and a breakpoint and a watchpoint armed, so the checked run loop runs |
| `control-profile` | the same idle prompt with a client logged in and `profile on`, so the debug loop counts every instruction |
| `control-trace` | the same with `trace on` |
| `basic4-loop` | Master 128 running a BASIC REPEAT loop that prints a counter, with a client logged in and idle |
| `basic4-bp` | the same with a BASIC line breakpoint armed as the VS Code extension sets it, on a line that never runs, so its condition is tested at every statement |
| `basic4-step` | the same with a step over armed whose condition never holds, as the extension builds it for a line that calls a PROC |
| `basic4-dense` | a REPEAT loop of arithmetic statements with no PRINT, so nearly every instruction is the statement loop; client idle |
| `basic4-dense-bp`, `basic4-dense-step` | that loop with a line breakpoint, and with a step over |
| `control-transfer` | the same with a client reading a 256 KB card file in a loop |
| `mode7-stretch` | the MODE 7 prompt with the picture stretched to fill the screen |
| `mode7-scan-light` | the MODE 7 prompt, stretched, with light scanlines (at 720p no line has two rows, so none is dimmed) |
| `mode7-scan-strong` | the same with strong scanlines |
| `mode2-scan-light` | the MODE 2 triangle loop at the default picture with light scanlines (two rows to a line at 720p, so they darken) |
| `mode2-scan-strong` | the same with strong scanlines |
| `mode2-stretch` | the MODE 2 triangle loop with the picture stretched |
| `mode7-whole` | the MODE 7 prompt with the picture at a whole-number scale on each axis |
| `mode7-scan-light-43` | the MODE 7 prompt at the default picture with light scanlines (one row to a line at 720p, so none is dimmed) |
| `master-stretch` | Master 128 at the BASIC prompt with the picture stretched |
| `fps-on` | the MODE 7 prompt with the frame rate counter on |
| `mode7-bar-on` | the MODE 7 prompt with the status bar on |
| `disc-bar-on` | the `disc-load` loop with the status bar on |
| `disc-bar-activity` | the same with the bar on activity |
| `master-idle` | Master 128 at the BASIC prompt |
| `electron-idle` | Electron at the BASIC prompt |
| `electron-turbo` | Electron with the Slogger Master RAM Board in turbo mode, at the BASIC prompt |
| `bbc_b_overclock_2x` | the MODE 7 prompt with the CPU at 2x; `host = pi4` |
| `bbc_b_overclock_8x` | the same at 8x; `host = pi5`, the only board that holds it |
| `master_overclock_4x` | Master 128 at the BASIC prompt with the CPU at 4x |
| `music5000-play` | Model B with the Music 5000 playing a note while BASIC counts |
| `beebsid-play` | Model B with BeebSID playing a note while BASIC counts |
| `parasite-65c02` | Master 128 with a 65C02 second processor at the BASIC prompt |
| `parasite-z80`, `parasite-6809`, `parasite-80186`, `parasite-arm2` | Master 128 with that second processor at the client's prompt |

The bar scenarios must stay within 0.5% (idle) and 1.0% (disc loading) of the
run without the bar. The display scenarios set `host = pi4` in `acorn.ini`:
QEMU's board reports a Pi 3B, which would hold back the options being
measured.

The `control-client`, `control-armed` and `control-transfer` runs forward the
control port from the host, connect once it is listening and open the
measuring window only after the login.

Each BASIC program (the MODE 2 triangles, sound, disc load and the BASIC IV
loops) is the `!BOOT` file of a generated DFS disc with boot option 3
(`*EXEC !BOOT`). Once the keyboard has attached and the machine has
settled, the script presses SHIFT+BREAK through QMP, releases BREAK five
fields later (the machine resets on the release) and keeps SHIFT down through
the boot, which boots the disc; the warm-up is counted from the release. Two screendumps inside
the window must differ by at least 200 pixels for the programs and stay the
same at idle, and the MODE 2 picture must show at least six colours, so a
program that did not start fails the run instead of being measured as idle.
Scenarios that need the Master or Electron ROM are skipped when it is not in
the asset index.

The summary lists the average, median and worst instructions per field, the
change against `test/perf/baseline.json` and the functions that run most of
the instructions, and `build/qemu-perf.json` holds the same with the
per-field detail. It also prints an estimated time per field for a Pi 3B+ at
1.4 GHz and a Pi 4 at 1.5 and 1.8 GHz, from instructions divided by clock and
an assumed IPC (0.8 for the Cortex-A53, 1.5 for the A72). That is a guess for
orientation, not a measurement; only a run on the board shows the real time.
The counts include the guest's own timer and scheduler work, which grows a
little with the virtual time a field takes, so they run a few percent above a
real board's.

The run fails when a scenario's average is more than 2% above the baseline;
`PERF_MARGIN=5` changes the margin. Two runs of the same scenario agree to
within about 0.03%, so the margin leaves room for a real regression to show. The
control scenarios are also judged against `mode7-idle` from the same run, so a
stale baseline cannot hide their cost: `control-idle` and `control-client`
within the margin, `control-armed` within 8% and `control-transfer` within 5%.
`basic4-bp` and `basic4-step` are judged against `basic4-loop`, and the
`basic4-dense` pair against `basic4-dense`, of the same run, within the same 8%
as `control-armed`; they measure 6.0% to 6.6%. `control-profile` and
`control-trace` are judged against `control-client` within 12%: the debug loop
they run costs the same for both, about a tenth of a field. After a change that
is meant to make the emulator heavier or lighter, rewrite the baseline with
`make qemu-perf PERF_UPDATE=1` and commit it with the change.
`PERF_ARGS='--scenario sound'` runs one scenario; a baseline update then
replaces only that scenario's entry. Every scenario's configuration sets
`notice.network = log`: QEMU has no network, so the "network still down" notice
would otherwise land in a measured window and add about 2% to it. Perf therefore
does not cover a notice that is on screen.

The QEMU tier proves the bare-metal build, start-up, multicore hand-off, menu,
input, SD and screen output. Pi timed mode on real hardware remains the only
proof of 50 Hz pacing, audio and performance.

## 4. Private test asset pack

The pack is selected by an environment variable on the host. On the Pi it is
copied to a work directory on the SD card. Its layout is flexible; the asset
index provides the mapping.

```text
$BBC_TEST_ASSETS/
  index.json                 logical name -> path, kind, size, sha256; required/missing lists
  roms/                      Master system ROM and expansion/support ROMs
  roms/mmfs/                 MMFS 1.60 ROMs for all release builds
  roms/mmc/BEEB.MMB          MMFS MMB container used by MMC tests
  media/floppy/              DFS and ADFS disc images
  media/tape/                cassette waveform or data fixtures
  media/harddisc/            BeebSCSI .dat/.dsc pairs and VFS volumes
  media/dosplus/             Master 512 DOS Plus and application images
  golden/                    private frame hashes, audio captures and reference data
```

On the bare-metal SD card the MMB is wherever `mmb` in `config/acorn.ini`
names it (`tools/make_card.py` puts it at `software/mmc/BEEB.MMB`, `tools/make_sd.py` at `MMC/BEEB.MMB`) and the MMFS ROMs
are in the root as `MMFS.ROM` and `MAMMFS.ROM`. Tests copy the assets and
never write to the original.

The index maps logical names used by scenarios, for example
`master128_system_rom`, `amx_mouse_rom`, `view_disc`, `master512_rom`,
`dosplus_disc1`, `beebscsi_boot`, `domesday_volume`, `mmfs_rom`,
`mmfs_master_rom`,
`mmfs_release_pack` and `mmc_beeb_mmb`. Tests never hard-code a user's local
path. Open synthetic fixtures and captures in the repository also use logical
names, for example `synthetic_rs423_rom`, `synthetic_tape_rom`,
`synthetic_memory_paging_rom`,
`cassette_1200hz_capture`, `cassette_bad_crc_capture`,
`synthetic_printer_rom`, `synthetic_user_via_rom`, `cartridge_help_rom_a`,
`cartridge_help_rom_b`, `cartridge_help_rom_c`, `cartridge_help_rom_d`,
`cartridge_pair_32k_rom`, `synthetic_cart_ram_rom`,
`synthetic_cart_ifj_rom` and `cartridge_romfs_rom`.

Rules for assets:

- Check size and SHA-256 when the asset is first loaded. Record the hash in the
  test result so a failure can be tied to an exact image version.
- ROM images also pass the loader's own size, header and reset-vector checks.
- An unknown or missing logical name gives `NOT RUN (asset missing)`.
- A hash mismatch gives `ERROR (asset mismatch)`. The runner does not continue
  with a possibly wrong image.
- Copy write-test media to a temporary directory. After the test, check that
  the original hash is unchanged.
- Golden frames and hashes are private test data. They may be generated from
  real hardware or an accepted reference. Only hashes and synthetic patterns
  are committed, not copyrighted screens.

#### Asset index helper

`tools/qa/assets.py` scans a private asset folder, assigns stable logical
names, records each file's size and SHA-256 hash, writes `index.json` and
reports missing required assets:

```sh
python3 tools/qa/assets.py --source /path/to/asset-pack
python3 tools/qa/assets.py --source . --output build/asset-index.json
```

`--source` defaults to `$BBC_TEST_ASSETS` or the current folder. `--output`
defaults to `<source>/index.json`. Only known ROM and media extensions are
indexed; logs, text files, JSON files and archives are ignored. The index has
this shape:

```json
{
  "schema": 1,
  "generated_utc": "2026-12-21T12:00:00+00:00",
  "assets": {
    "mmfs_master_rom": {
      "path": "roms/mmfs/MMFS/U/MAMMFS.rom",
      "kind": "rom",
      "size": 16384,
      "sha256": "..."
    }
  },
  "required": ["master128_system_rom", "mmfs_master_rom"],
  "missing_required": ["master128_system_rom"]
}
```

MAME ROM sets are zip files, which the helper does not read. The Electron
scenarios need three members, `electron/os_basic.ic2`,
`electron_plus1/plus1.rom` and `electron_plus3/adfs.rom`; unpack them first,
next to the zips, then index:

```sh
python3 tools/qa/unpack_mame.py roms/Electron/MAME electron electron_plus1 electron_plus3
```

The Z80 Tube scenario needs `z80_120.rom` from `bbc_tube_z80.zip`, which sits
in `roms/ALL/MAME/`:

```sh
python3 tools/qa/unpack_mame.py roms/ALL/MAME bbc_tube_z80
```

`make_card.py` unpacks the `bbc_tube_*.zip` sets in the ROM tree itself and
lays the members out under `roms/ALL/MAME/<set>/` on the card.

Kinds are `rom`, `disc`, `tape`, `hdd`, `dosplus`, `mmc`, `golden` and `other`.
Paths are relative to the source folder. The helper recognises
`mmfs_rom` and `mmfs_master_rom` from `MMFS/U/MMFS.rom` and
`MMFS/U/MAMMFS.rom` paths, and `mmc_beeb_mmb` from a `BEEB.MMB` file.
Use `--alias NAME=REL_PATH` to map another logical name, for
example `--alias master128_system_rom=roms/mos320.rom`. All other files get a
lowercase logical name from their relative path; collisions get a numeric
suffix.

Required names come from `test/manifests/required-private-assets.txt` by
default. `--required NAME[,NAME...]` and `--requirements FILE` override that
file. A text requirements file has one name per line, with `#` comments. A JSON
requirements file is a list of names or an object with a `required` list. The
index is still written when assets are missing. The helper exits `0` when all
required names are found, `1` when any are missing, and `2` on an input or
path error. `--no-required` writes the index without a required check.

This helper only indexes files. The loader still checks ROM size, header and
reset-vector rules when a test uses an asset.

The open synthetic ROMs and cassette captures have a full build contract in
[docs/synthetic-fixtures.md](synthetic-fixtures.md): ROM header, entries, mode
selector block, output strings, checks and cassette capture format. The list
of names is in `test/manifests/synthetic-assets.txt`.

The packer copies only the assets needed for the selected tests, plus the
scenario files, to the Pi SD card. It writes a simple resolved index for the C
runner so the Pi does not need a JSON parser.

## 5. Scenario format

A scenario is a small line-oriented text file. It is data, not a programming
language. Complex setup belongs in a C test or a synthetic ROM. A scenario has
header fields followed by a `steps:` line and an ordered step list. Blank lines
and lines starting with `#` are ignored. In quoted text, `\"`, `\\`, `\r` and
`\n` are escapes for quote, backslash, carriage return and line feed. `type`
does not press RETURN; use `press RETURN` after it.

Header fields:

| Field | Meaning |
| --- | --- |
| `id` | Stable test name, for example `boot.master128.basic` |
| `tags` | Selection labels: `unit`, `cpu`, `boot`, `sideways`, `video`, `audio`, `input`, `storage`, `tube`, `perf`, `pi`, `soak` |
| `model` | `master128`, `turbo`, `master512`, `master512_1mb` or `aiv` |
| `requires` | Logical asset names; none for pure unit tests |
| `timeout_fields` | Maximum emulated fields before the test is a timeout |
| `profile` | Hardware profile overrides: overclock (`overclock=N` with N 1, 2, 4, 8 or max, the CPU ticks per hardware cycle; `max` is 8 here), ROM slot map, Electron expansions, turbo board (`board=mrb-normal/mrb-turbo/mrb-64k/ostc`), a Tube (`tube=ID:ASSET[:internal]`, a parasite CPU id from `tube_cpu.c` and the asset name of its boot ROM; `internal` makes it a Master's internal Tube), JIM RAM (`jim=MB`, 1 to 16, on the BBC range) and ABR cartridge (`abr=0` rear, `abr=2` front), catalogue boards and cartridges (`boards=id[:wp],...`, `cart1=id[:wp][:asset]` for the Electron's front socket or the Master's slot 1, `cart2=` for the other; an id that does not fit fails the scenario), coprocessor clock, mouse profile, initial SWR state |
| `golden` | Private golden file or hash set |
| `run_in` | `host`, `pi`, or `both` |

Step types:

| Step | Effect |
| --- | --- |
| `reset cold`, `reset break`, `reset warm` | Apply the named reset |
| `boot`, `boot_refused` | BREAK with SHIFT held until the filing system has started on the disc, as SHIFT+BREAK boots a disc on the real machines; the Master and B+ also hold `D` or `A` to select DFS or ADFS, and the Electron holds `D` for a DFS image. The MMB's disc in drive 0 boots through MMFS when no floppy is inserted, and MMB card activity counts as the filing system starting. `boot` fails if the request is refused (no disc or MMB, or boot option 0); `boot_refused` passes only if it is |
| `run_fields N` | Advance N emulated fields headlessly |
| `run_until_text "text"` | Advance until Mode 7 text contains the literal or pattern; fails on timeout |
| `press KEY`, `release KEY`, `type "text"` | Inject keyboard events through the matrix |
| `mouse_move DX,DY`, `mouse_button L/M/R down/up` | Inject relative mouse input |
| `insert floppy N asset`, `replace floppy N asset` | Load a floppy image into drive 0 or 1; `.ssd` and `.dsd` load as DFS, `.adf` and `.adl` as ADFS, and `.dsd` and `.adl` have two sides |
| `insert hdd N asset`, `replace hdd N asset` | Load a hard-disc or VFS volume |
| `insert tape asset`, `eject tape` | Attach a cassette input capture asset; detach it |
| `capture_tape NAME` | Save cassette output to a named test capture |
| `capture_uef NAME` | Keep what the program saved to cassette as a UEF image; fails if nothing was saved |
| `replay_tape NAME` | Attach a cassette input from a named capture made earlier in the test |
| `serial_rx "text"` | Queue RS423 receive bytes |
| `serial_line rts/cts/dcd/break asserted/clear` | Set an RS423 line state |
| `printer_ack on/off` | Enable or disable printer acknowledge pulses |
| `via_pin user cb1/cb2/ca1/ca2 high/low` | Drive a User VIA external pin for a test |
| `insert cartridge N asset`, `eject cartridge N` | Load or remove a cartridge in socket 0/1 or 2/3 |
| `stick PORT X Y BUTTONS` | Set joystick 0 or 1 to X and Y (-32768 to 32767, 0 centre, right and down positive) and BUTTONS (bit 0 fire 1, bit 1 fire 2); the BBC analogue port and the Electron's joystick interface |
| `cartridge_mode N rom/ram/absent` | Set a cartridge bank type before reset |
| `insert mmc asset`, `replace mmc asset`, `eject mmc` | Attach, swap or remove the MMC backing file |
| `expect_text "pattern"` | Check the current Mode 7 text snapshot |
| `expect_frame region=x,y,w,h hash=...` | Hash the rendered frame, or a region of it, and compare. The hash is 64 bit FNV-1a over the width and height as whole numbers, then the region's pixel bytes (physical colours, 0 to 7) row by row. A step without `hash=` fails and reports the hash it got |
| `expect_mem addr=... bytes=...` or `ascii="..."` | Compare guest memory bytes or an ASCII string |
| `expect_serial_tx "pattern"` | Check captured RS423 transmit bytes |
| `expect_cassette_motor on/off` | Check the cassette motor relay state |
| `expect_printer "pattern"` | Check captured printer bytes |
| `expect_printer_strobes N` | Check the number of printer strobe events |
| `expect_audio rms=LO..HI freq=LO..HI min=LO..HI max=LO..HI` | Check the newest 4096 samples (about 85 ms) of 48 kHz output, which the step consumes: `rms` and `freq` (rising zero crossings) about the mean, `min` and `max` raw. Any subset of keys; `hash=` is reserved for goldens and reports `NOT RUN` |
| `expect_metric misses=0 underruns=0 ...` | Check counters, used mainly on the Pi timed runner |
| `capture frame`, `capture audio`, `capture trace`, `capture state` | Write an artefact for the report |
| `asset_hash asset` | Record or check the asset hash used by the test |

Text and byte pattern checks (`expect_text`, `expect_serial_tx` and
`expect_printer`) match as a substring by default. A pattern that starts with
`^` and ends with `$` must match the whole captured text or byte stream.

`expect_frame` hashes the frame as `acorn_machine_render` draws it: the picture
from the last complete vertical sync, one entry per emulated scan line. The
raster scenarios (`video.bbc.*`, `electron.video.*`) use synthetic operating
system images that split the screen at a chosen line and character, and check
regions that are one colour or a repeated stripe, so each hash is computed
outside the emulator. The line where the change lands is checked only on the
side of the change that is far from it.

Mode 7 text is used for prompt-ready and banner checks because the screen RAM
already contains character codes. This is a screen-memory decode, not OCR.
Graphical applications such as View, ViewSheet and AMX Art use frame region
hashes plus a scripted key sequence. No OCR is required for the test to run.

The parser checks step names and arguments against this vocabulary during
load. An unknown step or a malformed argument gives an `ERROR` result.

The first failed step fails the test and stops that scenario. The result records
the step number, expected value, actual value, machine state summary and paths
to the captured artefacts.

## 6. Test catalog

This catalog is the plan. The Tube scenarios under `test/scenarios/tube/`
boot each second processor from a host ROM, and the JIM RAM and SCSI read
scenarios cover the 1 MHz bus. Suites for the ADC and for DOS Plus on the
Master 512 are design, not built; the scenarios that exist are under
`test/scenarios/`.

The suite covers the full machine, not only boot.

| Suite | What it checks | Assets | Main mode |
| --- | --- | --- | --- |
| `unit.*` | Memory map, ACCCON bits, ROMSEL, VIA timers, CRTC, ULA, SAA5050, SN76489, RTC, ADC, WD1770, Tube FIFO, 80186 timers/DMA, SCSI state | None | Host |
| `cpu.65c12.*` | Functional corpus, decimal mode, BRK/IRQ, addressing, RMW, bus-cycle timing | Open test vectors | Host C runner |
| `cpu.65c102.*` | 65C02/Rockwell instructions, 4 MHz timing, bus traces | Open test vectors | Host C runner |
| `cpu.80186.*` | 80186 instructions, flags, interrupts, timers, DMA, bus traces | Open test vectors | Host C runner |
| `synthetic.*` | Named `synthetic.memory_paging` scenario in section 6.1; open test ROMs for memory paging, shadow RAM, VIA, video, sound and Tube | Synthetic ROMs in repo | Host and Pi fast |
| `boot.master128.*` | Named `boot.master128.basic` scenario in section 6.1; cold boot, BASIC prompt, `*HELP`, `*ROMS`, REPORT, CMOS defaults | `master128_system_rom` | Host and Pi fast |
| `boot.turbo.*` | Turbo banner, Tube language start, `*CONFIGURE INTUBE` path | Master ROM, 65C102 assets | Host and Pi fast |
| `boot.master512.*` | 80186 monitor, DOS Plus and GEM boot | Master 512 ROM and DOS Plus images | Host and Pi fast |
| `boot.aiv.*` | VFS banner and AIV SCSI/VFS start | AIV ROM, VFS assets | Host |
| `sideways.*` | All 16 slots as ROM/RAM, 32 KB pairs, ROMSEL/ANDY, `*SRDATA`/`*SRROM`, `*SRREAD`/`*SRWRITE` (OSWORD 5/6), OSBYTE `&44`/`&45`, ROMFS, `*UNPLUG`/`*INSERT` | System ROM and support ROM images | Host |
| `cartridge.*` | Named cartridge ROM/RAM, 32 KB pair, IFJ and ROMFS scenarios in section 6.1; all slots 0-3, rear/front sockets, absent sockets, ROMSEL/ROMQA | Open test cartridges; system ROM | Host and Pi fast |
| `cartridge.ifj.*` | Named `cartridge.ifj.route` scenario in section 6.1; IFJ (ACCCON bit 5) routes FRED/JIM to cartridge at 2 MHz or to 1 MHz bus, not both; floating bus when empty | Synthetic cartridge ROMs | Host |
| `apps.view.*` | Start View, type text, save, reload, check file and screen | View is in system ROM; disc image | Host |
| `apps.viewsheet.*` | Enter data and formula, recalculate, save, reload | System ROM; disc image | Host |
| `apps.edit.*` | Start EDIT, edit and save a BASIC file | System ROM; disc image | Host |
| `apps.amx.*` | AMX ROM finds the mouse; move, click, all three buttons, cursor limits | `amx_mouse_rom`, AMX software disc | Host |
| `video.modes.*` | Named `video.modes.mode7_text` scenario in section 6.1; modes 0-7 and 128-135, palette, border, cursor, flash | Synthetic plus system ROM | Host and Pi hashes |
| `video.effects.*` | Mid-line ACCCON D, shadow double buffer, CRTC scrolling, split screen, interlaced fields | Synthetic plus system ROM | Host |
| `video.teletext.*` | Mode 7 characters, graphics, attributes and flashing | Synthetic plus system ROM | Host |
| `audio.*` | Tone frequency, volume steps, noise modes, envelope timing, capture length | Synthetic and test programs | Host; Pi platform check |
| `serial.rs423.*` | Named ACIA, loopback, baud/format, flow control, overrun/IRQ and MOS stream scenarios in section 6.1 | Synthetic ROM; system ROM | Host and Pi fast |
| `storage.cassette.*` | Named motor, tone timing, save/load round trip, bad block and baud-rate scenarios in section 6.1 | System ROM, synthetic ROM, tape capture | Host |
| `printer.*`, `user_via.*` | Named Port A strobe, acknowledge/busy, MOS disable/enable, User VIA timers/registers and user-port IRQ scenarios in section 6.1 | System ROM, synthetic ROMs | Host and Pi fast |
| `input.keyboard.*` | Every matrix key, Shift, Ctrl, keypad, BREAK, CTRL+BREAK, rollover, auto-repeat | System ROM | Host |
| `input.mouse.*` | AMX quadrature pulses, direction bits, buttons, rate limit; 512 two-button profile | System ROM, support ROMs | Host |
| `input.platform.*` | USB keyboard/mouse hot-plug and re-enumeration | None | Pi timed, manual-assisted |
| `storage.dfs.*` | Format, catalogue, save, load, delete, write-back, read-only original | Floppy image | Host |
| `storage.adfs.*` | ADFS floppy and hard-disc read/write, directories, free space | Floppy and BeebSCSI images | Host |
| `storage.mmc.*` | user-port SD interface, SD commands and timeouts, virtual FAT32 mapping, MMFS boot, `*CAT`/`*LOAD`/`*SAVE`/`*RENAME`/`*DELETE`, disc switching, bad or missing `BEEB.MMB`, original hash check | MMFS ROMs, `BEEB.MMB`, in-memory copy | Host and Pi fast |
| `storage.mmc.platform.*` | the MMB read from the Pi SD card, MMFS boot and transfer under load; no SD access on core 0 | MMFS Master ROM, `BEEB.MMB` | Pi fast and timed |
| `storage.beebscsi.*` | SCSI identify/read/write, multiple LUNs, boot from hard disc, error cases | BeebSCSI `.dat`/`.dsc` | Host and Pi fast |
| `storage.vfs.*` | VFS volume mount, file read, F-code SCSI data path | VFS ROM, Domesday data volume | Host |
| `tube.turbo.*` | Tube probes, reset, FIFO sizes, IRQ/NMI/DRQ, Tube language and transfer checks | 65C102 assets | Host and Pi fast |
| `tube.modelb.*`, `tube.bplus.*` | 6502 and Z80 parasite start from a filing system ROM's Tube host code (DNFS on the B, DFS 2.23 on the B+), and no Tube without one | Tube client ROMs, DNFS, DFS | Host |
| `tube.master512.*` | 80186 Tube registers, INT0, DMA0, boot monitor, DOS Plus I/O | Master 512 assets | Host and Pi fast |
| `perf.host.*` | Cycles per emulated cycle and frame work time on the host | None or synthetic | Host |
| `perf.pi.*` | Deadline misses, worst frame time, audio ring, FIFO errors, co-pro load | Assets or soak scenario | Pi timed |
| `soak.*` | 30-minute Master 128, Turbo and Master 512 runs under idle and active load | Assets | Pi timed |
| `platform.display.*` | Selected HDMI mode, frame interval, tear/flicker check | None | Pi timed, visual check |
| `platform.audio.*` | 48 kHz HDMI output, 960 samples per field, no underrun | None | Pi timed |
| `platform.storage.*` | SD/FAT reads, async disc service under host load | Assets | Pi timed |
| `domesday.aiv.*` | LaserDisc media side, F-codes and video overlay, after v1 | AIV assets | Host |

A single scenario should test one clear behaviour. A long demonstration is not
a substitute for unit and timing tests.

### 6.1 Explicit scenario coverage

The scenario files below are written before the device code. Each test ID maps
to one file under `test/scenarios/`. A scenario starts as `NOT RUN` until its
emulator device exists. It passes only when every step and assertion passes.

The C17 scenario loader parses the header fields and steps, unescapes quoted
text (`\"`, `\\`, `\r`, `\n`) and checks scenario syntax. The host runner loads
all `*.scn` files under `test/scenarios/` by default, or the files selected with
`--scenario FILE`. It resolves logical assets from the asset index and passes a
simple resolved map with each asset's path, size and SHA-256 to the C runner.
The C runner checks each scenario's required assets. A missing required asset
gives `NOT RUN` with the missing logical name in the detail. A size or SHA-256
mismatch gives `ERROR` with `asset mismatch` and the asset name. A fully loaded
scenario still gives `NOT RUN` until the emulator core can execute it. Run the
whole set with `make scenarios`; reports go to `build/scenarios-host.json` and
`.jsonl`.

#### Boot, MODE 7 and memory paging

| Test ID | Scenario file | Main asset | Pass condition |
| --- | --- | --- | --- |
| `boot.master128.basic` | `test/scenarios/boot/master128_basic.scn` | `master128_system_rom` | Cold boot shows `Acorn MOS` and `BASIC`, reaches the `>` prompt and runs `PRINT "BOOT-OK"`; screen shows `BOOT-OK`. |
| `boot.bplus.basic` | `test/scenarios/boot/bplus_basic.scn` | `bplus_system_rom` | The B+ with MOS 2.00 shows `Acorn OS 64K`, reaches BASIC from the 32 KB ROM's slot 15 and runs `PRINT "BOOT-OK"`. |
| `video.modes.mode7_text` | `test/scenarios/video/mode7_text.scn` | `master128_system_rom` | Cold boot reaches BASIC; `MODE 7` and `PRINT "MODE 7 TEXT OK"` run; the Mode 7 text snapshot contains `MODE 7 TEXT OK`. |
| `video.bplus.shadow_mode` | `test/scenarios/video/bplus_shadow.scn` | `bplus_system_rom` | `MODE 135` on the B+ leaves `HIMEM` at 32768 and the MOS draws into the shadow screen, whose text snapshot shows the output. |
| `synthetic.memory_paging` | `test/scenarios/synthetic/memory_paging.scn` | `synthetic_memory_paging_rom` | Test ROM checks ROM write protection, sideways RAM writes, 32 KB pair selection, ROMSEL readback and ACCCON X/E/D (ANDY/HAZEL) mapping; screen shows `PAGING READY` then `MEMORY PAGING PASS`. |

#### Overclock

Files are under `test/scenarios/speed/`. The `overclock=N` profile key sets
the CPU ticks per hardware cycle.

| Test ID | Scenario file | Main asset | Pass condition |
| --- | --- | --- | --- |
| `speed.overclock.<model>.<N>x` | `overclock_<model>_<N>x.scn` | `synthetic_overclock_rom` | A RAM loop counted over five vsyncs gives 86, 172, 344 and 685 passes at 1x, 2x, 4x and 8x, while the System VIA T1 free run counts 10 timeouts and the vsyncs count 5 at every rate. Models `master`, `modelb`, `bplus`. The Electron uses `synthetic_elk_overclock_os_rom`, which counts in MODE 6 over five clock interrupts and gives 65, 111, 221 and 515 passes, with five display-end and five clock interrupts at every rate. |
| `speed.overclock.disc.<model>.<N>x` | `overclock_disc_<model>_<N>x.scn` | blank DFS or ADFS disc | The disc save and load round trip of the 1x scenario passes at 2x, 4x and 8x. |
| `speed.overclock.tape.<model>.<N>x` | `overclock_tape_<model>_<N>x.scn` | UEF tape | The UEF load of the 1x scenario passes at 2x, 4x and 8x. |

#### RS423 serial

| Test ID | Scenario file | Main asset | Pass condition |
| --- | --- | --- | --- |
| `serial.rs423.acia_registers` | `test/scenarios/serial/rs423_acia_registers.scn` | `synthetic_rs423_rom` | Cold boot runs the ACIA test ROM; reset, status, TDRE/RDRF and control/command checks pass; screen shows `RS423 ACIA PASS`. |
| `serial.rs423.tx_rx_loopback` | `test/scenarios/serial/rs423_tx_rx_loopback.scn` | `master128_system_rom` | BASIC enables RS423 input and output; `serial_rx` runs `PRINT "RX-OK"`; screen and TX capture contain `RX-OK`. |
| `serial.rs423.baud_format` | `test/scenarios/serial/rs423_baud_format.scn` | `synthetic_rs423_rom` | Test ROM checks 75 to 19200 baud, 7/8 data bits, no/even/odd parity and 1/2 stop bits; screen shows `RS423 BAUD PASS`. |
| `serial.rs423.flow_control` | `test/scenarios/serial/rs423_flow_control.scn` | `synthetic_rs423_rom` | CTS clear blocks transmit; CTS asserted releases it; DCD and break status and IRQs are checked; screen shows `RS423 FLOW PASS`. |
| `serial.rs423.overrun_irq` | `test/scenarios/serial/rs423_overrun_irq.scn` | `synthetic_rs423_rom` | RX bytes arrive while interrupts are masked; overrun and IRQ flags are checked and cleared; screen shows `RS423 OVERRUN PASS`. |
| `serial.rs423.mos_streams` | `test/scenarios/serial/rs423_mos_streams.scn` | `master128_system_rom` | BASIC selects RS423 output with OSBYTE 205/3; `PRINT "SERIAL-MOS-OK"` appears on screen and in the RS423 TX capture. |

#### Cassette

| Test ID | Scenario file | Main asset | Pass condition |
| --- | --- | --- | --- |
| `storage.cassette.motor` | `test/scenarios/cassette/motor.scn` | `master128_system_rom` | `*MOTOR 1` and `*MOTOR 0` switch the relay; `expect_cassette_motor` sees on then off. |
| `storage.cassette.tone_timing` | `test/scenarios/cassette/tone_timing.scn` | `synthetic_tape_rom`, `cassette_1200hz_capture` | Test ROM reads the 1200 Hz capture through the serial ULA and checks timing and ACIA status; screen shows `CASSETTE TONE PASS`. |
| `storage.cassette.save_load_roundtrip` | `test/scenarios/cassette/save_load_roundtrip.scn` | `master128_system_rom` | `SAVE "TAPEDEMO"` writes a BASIC program, `capture_tape` stores the output, a cold reset then `replay_tape` and `LOAD` restores it; `LIST` shows `TAPE ROUNDTRIP`; motor goes on and off. |
| `storage.cassette.bad_block` | `test/scenarios/cassette/bad_block.scn` | `master128_system_rom`, `cassette_bad_crc_capture` | Loading the corrupted capture reports `Data?` and does not hang. |
| `storage.cassette.baud_rates` | `test/scenarios/cassette/baud_rates.scn` | `synthetic_tape_rom` | Test ROM checks 300 and 1200 baud selection, OSBYTE 140 and tone/clock switching; screen shows `CASSETTE BAUD PASS`. |

#### Printer and User VIA devices

| Test ID | Scenario file | Main asset | Pass condition |
| --- | --- | --- | --- |
| `printer.via.port_a_strobe` | `test/scenarios/printer/via_port_a_strobe.scn` | `master128_system_rom` | `VDU 2,1,65,1,66,3` sends A and B; printer capture is `AB` with exactly two strobes. |
| `printer.via.ack_busy` | `test/scenarios/printer/via_ack_busy.scn` | `synthetic_printer_rom` | With acknowledge off the ROM waits on `PRINTER WAIT`; acknowledge on completes `ACK-TEST` with eight strobes. |
| `printer.mos.disable_enable` | `test/scenarios/printer/mos_disable_enable.scn` | `master128_system_rom` | `VDU 1` with the printer disabled gives no bytes and no strobes; after `VDU 2` one byte gives `C` and one strobe. |
| `user_via.registers_timers` | `test/scenarios/printer/user_via_registers_timers.scn` | `synthetic_user_via_rom` | Test ROM checks DDR, ORA/ORB, T1/T2 one-shot and free-run, IFR/IER and PCR; screen shows `USER VIA REGS PASS`. |
| `user_via.user_port_irq` | `test/scenarios/printer/user_via_user_port_irq.scn` | `synthetic_user_via_rom` | User port PB/CB1/CB2 input and output and the System IRQ path pass while the printer is idle; screen shows `USER VIA PORT PASS`. |

#### Cartridge slots and ROMFS

| Test ID | Scenario file | Main asset | Pass condition |
| --- | --- | --- | --- |
| `cartridge.rom.slots0_1` | `test/scenarios/cartridge/rom_slots0_1.scn` | `master128_system_rom`, `cartridge_help_rom_a`, `cartridge_help_rom_b` | Rear socket ROMs appear in `*ROMS` as `CART-S0-OK` and `CART-S1-OK`; their service calls run. |
| `cartridge.rom.slots2_3` | `test/scenarios/cartridge/rom_slots2_3.scn` | `master128_system_rom`, `cartridge_help_rom_c`, `cartridge_help_rom_d` | Front socket ROMs appear in `*ROMS` as `CART-S2-OK` and `CART-S3-OK`; their service calls run. |
| `cartridge.rom.pair32k` | `test/scenarios/cartridge/rom_pair32k.scn` | `master128_system_rom`, `cartridge_pair_32k_rom` | A 32 KB pair in slots 0/1 appears as `PAIR LOWER` and `PAIR UPPER`; `*HELP` reports `PAIR BANK SWITCH OK` after ROMSEL/ROMQA selection. |
| `cartridge.ram.read_write` | `test/scenarios/cartridge/ram_read_write.scn` | `synthetic_cart_ram_rom` | Test ROM writes and reads cartridge RAM in slots 0/1, survives a soft BREAK and shows `CART RAM PASS`. |
| `cartridge.ifj.route` | `test/scenarios/cartridge/ifj_route.scn` | `master128_system_rom`, `synthetic_cart_ifj_rom` | `*IFJ` drives an ABR's lock registers through FRED: they act only with IFJ set and ROMSEL bit 0 clear; `&70` to `&75` read `55 55 55 66 77 5A`. |
| `boards.elk_aqr_front`, `boards.master_aqr_slot1` | `test/scenarios/boards/` | `synthetic_elk_aqr_rom`, `synthetic_aqr_rom` | `*AQR` (the Electron also runs it at boot) writes 16 pages through `&FCFC`, checks both banks, tries a write with the lock set and one after unlock; the pages survive a cold reset. |
| `electron.sideways_ram` | `test/scenarios/electron/sideways_ram.scn` | `synthetic_elk_ram_rom` | Service ROM pages RAM bank 2 and leaves `55 AA` at `&A8`; the Elkulator cross-check runs the same ROM. |
| `electron.abr_lock` | `test/scenarios/electron/abr_lock.scn` | none | BASIC machine code writes the ABR cartridge RAM, locks it through `&FCDD`, unlocks through `&FCDC`; the bytes at `&A8` are `55 55 AA`. |
| `electron.abr_power_cycle` | `test/scenarios/electron/abr_power_cycle.scn` | none | A program locks the ABR bank through `&FCDD`; after a cold reset a second program writes `AA` to it and reads `AA` back, so the lock did not survive. |
| `cartridge.mastersd.card` | `test/scenarios/cartridge/mastersd_card.scn` | `master128_system_rom`, `synthetic_mastersd_rom`, `synthetic_mmb` | `*MSD` starts the card through the MasterSD registers and reads block 0 of the synthetic MMB; the answers and the `&55 &AA` signature land at `&70`. |
| `cartridge.mastersd.ifj` | `test/scenarios/cartridge/mastersd_ifj.scn` | `master128_system_rom`, `synthetic_mastersd_rom` | `&FC81` reads the 1 MHz bus (`&FF`) without IFJ and the SPI status (`0`) with it. |
| `cartridge.mastersd.catalogue` | `test/scenarios/cartridge/mastersd_catalogue.scn` | `master128_system_rom`, `mastersd_mmfs_rom`, `synthetic_mmb` | The MMFS ROM built from the open source for the MasterSD (`tools/make_card.py --with mastersd-rom`, or any `MASTERSD.ROM` under the asset root) is loaded into the cartridge RAM; `*MMFS` and `*CAT` list `MMBDISC0` and `HELLO` through the SD interface. Skipped when the ROM is absent. |
| `cartridge.romfs.catalog` | `test/scenarios/cartridge/romfs_catalog.scn` | `master128_system_rom`, `cartridge_romfs_rom` | `*ROM` selects ROMFS and `*CAT` lists `README` and `HELLO`. |
| `cartridge.romfs.read` | `test/scenarios/cartridge/romfs_read.scn` | `master128_system_rom`, `cartridge_romfs_rom` | `*LOAD "README"` puts `ROMFS-README-OK` at `&2100`; `*LOAD "HELLO"` puts `ROMFS-HELLO-OK` at `&2000`. |
| `cartridge.romfs.run` | `test/scenarios/cartridge/romfs_run.scn` | `master128_system_rom`, `cartridge_romfs_rom` | `*RUN "RUNME"` executes from the cartridge ROMFS and shows `ROMFS-RUN-OK`. |
| `boards.master_*` | `test/scenarios/boards/master_*.scn` | `synthetic_bank_probe_rom`, `master128_system_rom` | `*PROBE` on the Master 128 with each cartridge in slot 1 and slot 2: banks 4 to 7 plus the cartridge's banks are RAM, and after a cold reset only ABR keeps its contents. |
| `boards.elk_*` | `test/scenarios/boards/elk_*.scn` | `synthetic_elk_bank_probe_rom`, `electron_os_basic_rom` | The probe on the Electron: ROM cartridge, EMRAM32, Just RAM and ABR in the front and rear sockets, ElkSD64 and ElkSD128, with the cold-reset check. `elk_elksd128_lock` writes `&FC82` and repeats the probe with `*PROBE`. |
| `boards.modelb.<id>_switch` | `test/scenarios/boards/modelb_*_switch.scn` | `modelb_mos_rom`, `basic2_rom` | One BASIC line writes `&5000` and `&2FFF` in each state of the Watford 32K, Aries B20, Memex B20 and Raven-20 latches: the motherboard and board RAM are independent at `&5000` and shared at `&2FFF`. |
| `boards.<model>.<id>`, `boards.<model>.<id>_wp` | `test/scenarios/boards/*.scn` | `synthetic_bank_probe_rom`, OS and BASIC ROMs | A probe in a free bank finds exactly the banks the catalogue lists as RAM (`&70-&73`), none write protected, and after a cold reset only the battery-backed ones still hold their pattern (`&77/&78`). With `:wp` no bank takes a write. Model B and B+ boards, plus the 128K B+. |

#### Floppy discs

| Test ID | Scenario file | Main asset | Pass condition |
| --- | --- | --- | --- |
| `storage.dfs.save_load` | `test/scenarios/floppy/dfs_save_load.scn` | `modelb_mos_rom`, `basic2_rom`, `dnfs120_rom`, `dfs_blank_80t_disc` | DFS 1.20 on the 8271 saves a BASIC program to the blank disc; after a cold reset `CHAIN` runs it and shows `DISC ROUNDTRIP`. |
| `storage.dfs.master_save_load` | `test/scenarios/floppy/master_dfs_save_load.scn` | `master128_system_rom`, `dfs_blank_80t_disc` | DFS 2.24 on the WD1770 does the same and shows `MASTER DISC`. |
| `storage.dfs.bplus_save_load` | `test/scenarios/floppy/bplus_dfs_save_load.scn` | `bplus_system_rom`, `bplus_dfs_rom`, `dfs_blank_80t_disc` | 1770 DFS 2.23 on the B+ interface at `&FE80` does the same and shows `BPLUS DISC`. |
| `storage.adfs.master_save_load` | `test/scenarios/floppy/master_adfs_save_load.scn` | `master128_system_rom`, `adfs_blank_l_disc` | ADFS 2.03 saves to the blank L disc in double density, `*FREE` shows `2,048 Bytes Used`, and after a cold reset `CHAIN` shows `ADFS ROUNDTRIP`. |

#### MMC and MMFS

`insert mmc ASSET` mounts a copy of the container, held in memory, on the
User VIA's card socket. After the scenario the runner hashes the asset again
and fails the run if it changed. `tools/make_mmb.py` builds an MMB from
`.ssd` images; the `synthetic_mmb` fixture is made with it.

`tools/make_sd.py --mmb FILE` and `tools/make_card.py --mmb FILE` put a
container on a card (`software/mmc/BEEB.MMB` from `make_card.py`, `MMC/BEEB.MMB` from `make_sd.py`) with the MMFS ROMs and a configuration
that mounts it. QEMU runs leave assets over 32 MB off the card, so the 100 MB
real container is tested on the host only.

| Test ID | Scenario file | Main asset | Pass condition |
| --- | --- | --- | --- |
| `storage.mmc.modelb_save_load` | `test/scenarios/mmc/modelb_save_load.scn` | `modelb_mos_rom`, `basic2_rom`, `mmfs_rom`, `synthetic_mmb` | MMFS (slot 14) boots, `*CAT` lists `HELLO` on `MMBDISC0`, `*DIN 1` mounts `MMBDISC1`, `SAVE` writes a program there, and after a cold reset `CHAIN` shows `MMB ROUNDTRIP`. |
| `storage.mmc.bplus_save_load` | `test/scenarios/mmc/bplus_save_load.scn` | `bplus_system_rom`, `mmfs_rom`, `synthetic_mmb` | The same on the B+. |
| `storage.mmc.master_save_load` | `test/scenarios/mmc/master_save_load.scn` | `master128_system_rom`, `mmfs_master_rom`, `synthetic_mmb` | The same with MAMMFS in slot 8, selected with `*MMFS` because the Master's DFS sits above it. |
| `storage.mmc.modelb_dfs_coexist` | `test/scenarios/mmc/modelb_dfs_coexist.scn` | `modelb_mos_rom`, `basic2_rom`, `dnfs120_rom`, `mmfs_rom`, `synthetic_mmb` | With DFS in slot 13 below MMFS in slot 14, MMFS is the boot filing system; `*DISC` then `*MMFS` switches to DFS and back. |
| `storage.mmc.real_mmb_catalogue` | `test/scenarios/mmc/real_mmb_catalogue.scn` | `modelb_mos_rom`, `basic2_rom`, `mmfs_rom`, `mmc_beeb_mmb` | `*DCAT` on the private 100 MB `BEEB.MMB` lists `MENU`. Host only: the file does not fit the QEMU card. |

#### Sound

| Test ID | Scenario file | Main asset | Pass condition |
| --- | --- | --- | --- |
| `audio.modelb.tone` | `test/scenarios/sound/modelb_tone.scn` | `modelb_mos_rom`, `basic2_rom` | The start-up bell measures 518-528 Hz and then falls silent; `SOUND 1,-15,89,40` gives 445-455 Hz at rms 3500-4500 and `SOUND 1,-7,89,40` the same pitch at rms 550-750. |
| `audio.master128.tone_noise` | `test/scenarios/sound/master128_tone_noise.scn` | `master128_system_rom` | The start-up bell, then `SOUND 1,-15,89,40` at 445-455 Hz and `SOUND 0,-15,4,40` noise at rms 3000-5000, each followed by silence. |

## 7. Determinism, traces and goldens

- Test time is the emulated master tick. Inputs are scheduled at an exact field
  or tick. No test depends on how fast the host CPU is.
- Initial RAM is filled with a documented pattern. Real hardware powers up with
  junk, so tests that rely on uninitialised RAM state must say so.
- Each test starts from a known CMOS image and a known ROM slot map. A changed
  CMOS setting must be part of the scenario, not leftover state from an earlier
  test.
- Any random test uses a recorded seed.
- The trace ring buffer records master tick, CPU PC, bus read/write, address,
  data, device hit and interrupt changes. Full tracing may be enabled for CPU
  tests. Normal runs keep only the last N events to avoid slowing the core.
- A golden hash or image is changed only through an explicit update command.
  The diff is reviewed before commit. A normal test run never updates a golden.
- When a comparison fails, the report includes the actual frame or audio data
  and the trace tail. This is enough to reproduce most faults.

## 8. Results and artefacts

Each test result records:

- Test id, tags, machine model, scenario file version and asset hashes.
- Status: `PASS`, `FAIL`, `NOT RUN` or `ERROR`.
- Number of fields and master ticks, and the first failed step if any.
- Host performance numbers or Pi timing counters where relevant.
- Paths to captures and logs.

The host runner writes a JSON report and a short text summary. It exits `0`
when the suite has no `FAIL` or `ERROR` results, even if some results are
`NOT RUN`. It exits `1` when any result is `FAIL` or `ERROR`, and `2` on a
runner or input error.

Artefacts on failure:

- Frame capture as a PNG (host) or raw/BMP file later converted to PNG.
- Last few seconds of audio as WAV.
- Trace tail as CSV/JSONL.
- State summary: PC, registers, ROMSEL, ACCCON, selected machine profile, Tube
  and FIFO status, frame and audio counters.
- The exact resolved scenario and hardware configuration.

The Pi runner writes line-oriented results and raw captures to SD and prints the
same lines to the serial console. The host converts these to the normal report
format.

## 9. Pi test runner

The Pi runner has two jobs.

**Fast functional smoke tests.** It runs selected boot, sideways, video hash,
Tube and storage tests without wall-clock pacing. These are not performance
claims; they prove that the Pi build of the same core behaves like the host
build.

**Timed tests.** It runs real-time checks with the 50 Hz and 48 kHz clocks:

- Frame-start interval versus the 20 ms deadline.
- Worst frame work time and missed-deadline count.
- Audio ring low-water mark and underruns; sample count per field.
- Tube FIFO errors and co-processor throughput.
- SCSI, floppy and MMC service latency under host load.
- RS423, cassette and printer captures do not stall the 50 Hz frame or audio
  ring.
- Optional screen captures and frame hashes for cross-checking with the host.

The runner reads the test list and resolved asset paths from SD, so it does not
need Python. It writes to a separate work directory and leaves the asset pack
untouched.

Some checks need a person:

- The monitor must report that it is actually showing 50 Hz. The Pi can record
  the selected mode and hardware-timed frame intervals, but it cannot prove
  what the monitor panel displays.
- USB unplug/replug is prompted by the runner on the serial console or screen.
  The runner waits for the event and records pass or timeout.
- Visual tearing, flicker and geometry are checked by eye for the final
  acceptance run. The automated capture checks pixels and timing.

**Driving a board from a PC.** `tools/pi_test.py` runs the checks on a
development card through the control port (docs/control.md, "Hardware tests"):
it sends a kernel, restarts the board, confirms the build id and runs the
`quick` or `full` suite from `tools/pi_cases.py`. A case reads the screen with
`screen text`, waits with `wait text`, drives the menu with `menu key`, changes
settings with `config set` and looks at the picture with `screen shot`; it
needs no OCR and nothing on the Pi but the normal kernel. The runner and its
cases are tested against the host control server (`test/qa/test_pi_test.py`,
`test/qa/test_pi_cases.py`) and the command set on the Pi image in QEMU
(`make qemu-ctl`).

## 10. Non-goals

- The harness does not replace real hardware for analogue video artefacts,
  genlock, RS423 electrical levels, cassette audio quality, printer mechanics
  or LaserDisc video quality. It tests the guest-visible digital and register
  behaviour.
- It does not OCR arbitrary graphical screens. Mode 7 text check plus pixel
  comparisons are enough for the target software list.
- It does not distribute ROMs, disc images or golden screenshots of copyrighted
  software.
- It does not use a third-party test framework that must run on the bare-metal
  Pi. The Python host runner and the C scenario engine are small and controlled
  by this project.
