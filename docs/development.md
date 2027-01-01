# Development guide

## Building and testing

Host builds need a C17 compiler and Python 3.

```sh
make host        # build/bbc-harness
make phase0      # CPU and platform checks, report in build/phase0-host.json
make scenarios   # machine scenarios, report in build/scenarios-host.json
make smoke       # synthetic ROM smoke test
make test-qa     # Python tests for the runner and asset tools
make elkulator-check  # sideways RAM against Elkulator (ELKULATOR=path to the test-control build)
```

Run one scenario:

```sh
python3 tools/qa/run.py --suite scenarios \
    --scenario test/scenarios/boot/master128_basic.scn
```

Build the Pi image with Circle, for one board or for all three:

```sh
make pi-phase0 CIRCLEDIR=/path/to/circle   # the board CIRCLEDIR is configured for
make pi-kernels                            # Pi 3B+, Pi 4 and Pi 5/500, building Circle as needed
make release-kernels                       # the same three, copied to build/release/
make qemu-pi4                              # start the Pi 4 image in QEMU's raspi4b
```

Every Pi kernel includes Circle's Wi-Fi driver; QEMU's raspi3b has no chip, so
the QEMU kernel does not. The chip's firmware is fetched when a card with a
network name is built. Every kernel logs `network: Wi-Fi driver built in` or
`not built in` at start-up.

[Pi platform checks](pi-platform-checks.md) covers the toolchain, SD card layout
and running the checks on the board.

## Checks

The targets down to `make pi-kernels` need no QEMU. The `qemu-` targets boot
the Pi image under QEMU and take minutes each; run one at a time.

| Target | What it runs |
| --- | --- |
| `make unit` | Every host unit test, one target for each module (for example `make cost`, `make menu`, `make ctl`, `make bus1m`). |
| `make fixtures` | Builds the open test ROMs and disc images the scenarios use, and adds them to the asset index. |
| `make scenarios` | Machine scenarios on the host. |
| `make test-qa` | Python tests for the runner, the asset tools and the card builder. |
| `make installer-test` | The installer's tests. |
| `make test-vscode` | The debugger adapter against the host control server (`make vscode-deps` first). |
| `make tsan` | The Tube own-core, 1 MHz bus and card queue tests, the ones that use threads, under ThreadSanitizer. |
| `make asan` | Every host unit test under the address and undefined-behaviour sanitizers. |
| `make fuzz` | A fixed-seed run of the parser fuzzer; `FUZZ_RUNS=N` makes it longer. |
| `make coverage` | Line and branch coverage of `make unit` and `make scenarios`, per file under `src/`, worst first, with a total (88.6% of lines at the last run); the table is also in `build/cov/coverage.txt`. |
| `make warn` | The project's own sources with the stricter warnings. |
| `make cpu-tests` | The vendored CPU suites and single-step vectors (part of `make unit`). `make cpu-full` fetches the complete sets first; see [cpu-accuracy.md](cpu-accuracy.md). |
| `make pi-kernels` | The three kernels, with the compiler warnings on; needs the `aarch64-none-elf` toolchain on `PATH`. |
| `make qemu-menu` | The menu, driven by keys, in the Pi image under QEMU. |
| `make qemu-vnc` | A VNC login, typing, pasting and the menu. |
| `make qemu-net` | A boot with the network down, the wait and the recovery, and the clock set from a canned SNTP server. |
| `make qemu-ctl` | The control port, the command line client and the VS Code adapter. |
| `make qemu-firstrun` | A card with no ROMs and a card with a bad `acorn.ini`: the start-up problem report. |
| `make qemu-perf` | Instructions per field in fixed scenarios against `test/perf/baseline.json`. |

## Development card

A card built with a control password and `--control-firmware` lets the build
machine replace the kernels and restart the Pi, so a change is tried without
taking the card out. Build the card once:

```sh
tools/make_card.py --device /dev/sdX --control-password-file pw.txt \
    --control-firmware
```

`--control-password-file` switches the control port on from the start with
that password. `--control-firmware` needs it and sets `control_firmware = on`,
which lets a client change the kernels and boot files and restart the board.
`--control-evict-seconds N` (5 to 3600, default 30) sets how long a connection
must be quiet before a new one may take its slot when all four are held.
After that the loop is:

```sh
make pi-kernels
export ACORN_PASSWORD=$(cat pw.txt)
tools/acorn_remote.py put build/pi-phase0-pi4/kernel8-rpi4.img kernel8-rpi4.img
tools/acorn_remote.py reboot
```

`put` writes `kernel8-rpi4.img.part` and renames it into place only when the
size matches and, when a CRC is sent, the CRC matches, so a dropped transfer leaves the old kernel. `reboot`
closes the connection, saves the pending card writes and the log, and
restarts the board. Without `--control-firmware` the boot files cannot be
changed over the port and `reboot` is refused. The host is `acorn.local`
unless `--host` or `ACORN_HOST` says otherwise.

## Control port

`control = on` and a `control_password` of 8 to 32 characters in
`config/acorn.ini` open a text protocol on port 6500 for debugging the running
machine; the Display and remote page of the menu has a switch for it. The
port stays shut without a password. [docs/control.md](control.md) has the
settings, the login and the commands. The development card above switches it on
from the start. `make qemu-ctl` logs in to the Pi image in QEMU, stops and
steps it, moves files and BASIC with the command line client, and attaches the
VS Code adapter.

## Testing in QEMU

The same image runs in QEMU's `raspi3b` machine, so most Pi testing can be
done on the PC with the screen shown in a window. With the `aarch64-none-elf`
toolchain on `PATH`:

```sh
make qemu-phase0       # platform checks in the Pi image
make qemu-scenarios    # scenarios in the Pi image, build/scenarios-qemu.json
make qemu-live         # the Model B in a QEMU window, ROMs from the asset index
make qemu-menu         # drive the run-time menu with keys sent through QEMU
make qemu-vnc          # log in over VNC, type, paste and open the menu
make qemu-net          # boot with the network down and check the wait and the recovery
make qemu-perf         # instructions per field in fixed scenarios, against a baseline
```

`make qemu-live` writes `build/live-sd.img` with the ROMs and boots it. The
keyboard maps by position on a UK layout: F1 to F9 are f1 to f9, F10 is f0,
F11 or Alt+M opens the menu, F12 and Pause are BREAK (held for two seconds
they open it too) and End is COPY. QEMU emulates the Pi well
below full speed, so the machine runs slower than a real one there.

`make qemu-vnc` needs a QEMU whose dwc2 USB host controller completes NAKed
transfers, as Circle expects; with stock QEMU 10.2 the USB Ethernet never
gets a reply. `tools/build_qemu.sh` builds one into `build/qemu` (about ten
minutes; it needs glib, SDL2, ninja and a C compiler), and `tools/run_qemu.sh`
uses it from then on. `QEMU_BIN` names another build.

`make qemu-perf` is the speed check that works without a Pi. QEMU's frame
rate is not a measure of the Pi, but under `-icount` the instructions the
image runs per emulated field are exact. It runs fixed scenarios (the idle prompts, graphics, sound and disc loads, the
control port, BASIC breakpoints, display options, the status bar, the
Electron, the 1 MHz bus synths and each second processor), prints the
average, median and worst instructions per field with the busiest functions
and an estimated time per field on a Pi 3B+ and a Pi 4 (from an assumed IPC,
so only a guide), and fails when an average is more than 2% over
`test/perf/baseline.json` (0.2% for the rows with the control port off, 8% for
the second-processor rows, whose own-core thread makes the count vary a few
percent from run to run). After a change that moves the cost on purpose,
refresh the baseline with `make qemu-perf PERF_UPDATE=1`.

The renderer skips rows that did not change, so the picture options are
measured on a screen that scrolls (`mode7-scroll`), where every row is drawn.
Stretching the picture to fill the 720p screen costs 4.3 million instructions
a field more than the 4:3 picture there (+32%, `mode7-stretch`), and 0.7
million in the MODE 2 loop (+8%, `mode2-stretch`), so a board with little
room left cannot hold it at 50 Hz, and the Display page does not offer it
there (see [Display options and boards](user-guide.md#display-options-and-boards) for which boards get which options).
Whole numbers cost 0.23 million a field at MODE 7 (+2%, `mode7-whole`); 4:3
costs nothing extra. The frame rate counter costs 0.28 million (2.8%,
`fps-on` over `mode7-idle`). Scanlines cost 46 thousand instructions a field
in the MODE 2 loop at the default picture, which has two rows to a source
line at 720p (`mode2-scan-light`, `mode2-scan-strong`; light and strong cost
the same), and 1.00 million (light) to 1.14 million (strong) on the stretched MODE 7
picture (`mode7-scan-light`, `mode7-scan-strong` over `mode7-stretch`), whose
500 rows are stretched to 720 and graded, with two dimmed copies of a line
where a scanline straddles two shades. At a whole number of rows the
four-term dim costs 113 thousand more than the old two-term one
(`mode7-scan-light-43`).

Add `QEMU_FLAGS=--headless` to run without the window. See
[docs/test-harness.md](test-harness.md), "Pi in QEMU".

Results are `PASS`, `FAIL`, `ERROR` or `NOT RUN`. Pi-only checks are `NOT RUN`
on the host. A scenario whose asset is missing is `NOT RUN`; an asset with the
wrong size or hash is `ERROR`.

## Test assets

Tests that need ROMs or disc images name them as logical assets. Index a
private asset folder, then point the runner at it:

```sh
python3 tools/qa/assets.py --source /path/to/assets --output build/asset-index.json
BBC_TEST_ASSETS=/path/to/assets make scenarios
```

The repository's own `roms/`, `mmc/` and `media/` folders (`media/discs`,
`harddiscs`, `mmc`, `tapes`) are private and ignored by git; the indexer reads
them when the source is the repository root. [docs/test-harness.md](test-harness.md)
lists the names they get.

[test/manifests/required-private-assets.txt](../test/manifests/required-private-assets.txt)
lists the assets the full suite needs. Open test programs and synthetic
fixtures keep the public tests usable without them.

## Firmware helper

`tools/fetch_firmware.sh` fetches the BBC-side ROMs that PiTubeDirect and
Pi1MHz publish into `pitubedirect/` and `pi1mhz/`. Rerun it to pick up
upstream changes.

## Subsystems

### Storage

Disc controllers are `src/emulator/bbc/i8271.c` and
`src/emulator/shared/wd1770.c`; the MMC card is `mmc_volume.c` and `sdcard.c`
in `src/emulator/shared`. Images are written back by the platform layer in
`src/platform_circle/live.cpp`.

### Expansions

The Electron's Plus 1, Plus 3, AP5 and RAM boards are in
`src/emulator/electron/`; sideways RAM boards for the BBC models are in
`src/frontend/bbc_board.c`, and the Master's cartridge registers (IFJ, the ABR
and AQR locks) are in `src/emulator/bbc/bbc_machine.c`.

The second processors are in `src/emulator/shared/`: `tube_ula.c` is the Tube
ULA, `tube_cpu.c` the table of processors and the patch that
moves two client ROMs to the Electron's `&FCE0`, and `tube_65c02.c`,
`tube_z80.c`, `tube_6809.c`, `tube_80186.c` and `tube_arm2.c` one processor
each. `tube_run.c` runs a processor either in the machine's own tick or from
a worker on core 1. A new processor needs an entry in the table, an entry in
the add-on catalogue in `src/frontend/bbc_addon.c` with its measured cost, and
a perf scenario for that cost.

The 1 MHz bus is `bus1m.c`, which routes FRED and JIM to the devices on it,
including the narrow window of the AP5. Its devices are `bus_jim.c`,
`bus_music5000.c`, `bus_beebsid.c` (over `src/audio/fastsid/`) and
`bus_scsi.c`, the hard disc adapter. `bbc_addon.c` decides whether the board
holds an add-on and on which core; `bbc_config.c` builds them when the
machine is made; the Expansions page is in `bbc_menu.c`. The Pi runs the
Tube on core 1, the synths on core 2 and the hard disc and card transfers
on core 3, from `src/platform_circle/live.cpp`.

### Tapes

`tape_src.c` turns a tape into transition times on demand from the format
readers: `tape_uef.c`, `tape_csw.c`, `tape_wav.c` over the decoder in
`tape_pcm.c`, and the text capture in `tape.c`. `tape_file.c` opens a file,
inflating gzip with `inflate.c`, and `tape_write.c` records a save and appends
it to a UEF. The BBC's serial ULA and ACIA are in
`src/emulator/bbc/bbc_cassette.c` and `bbc_serial.c`; the Electron's tape is
`elk_tape.c`. [tapes.md](tapes.md) has the formats and limits.

### Control port

Commands are in `src/frontend/ctl_*.c`, one file for each group, with the
network side in `src/platform_circle/control.cpp`. A new command goes in the
group's table and in [control.md](control.md).

### Status bar

`acorn_machine_status()` in `src/emulator/shared/acorn_machine.c` reads the
front panel from the machine; `bbc_status.c` turns it into lights and a list
of items with legends. `bbc_statusbar.c` places the bar on HDMI and paints it
for both displays; `bbc_canvas.c` gives the remote display's place and colours. The cost of the bar is in `bbc_cost.c`. The row is drawn
from the live loop in `src/platform_circle/live.cpp`.
