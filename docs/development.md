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
make release-kernels                       # the same three, without the Wi-Fi driver, in build/release/
make qemu-pi4                              # start the Pi 4 image in QEMU's raspi4b
```

`make pi-kernels` builds kernels that include Circle's Wi-Fi driver, which is
GPL-2-only code (see [Licence](../README.md#licence)), and so does
`tools/make_card.py --with wifi`, which builds them on your machine when the
toolchain is there and says what is missing when it is not. Those kernels and
any card built from them are for your own use. `make card` and
`make release-kernels` leave the driver out, so a kernel or card from them can
be given to others. `make release-kernels` also checks the
built ELF for the driver's symbols. Every kernel logs
`network: Wi-Fi driver built in` or `not built in` at start-up.

[docs/pi-phase0.md](pi-phase0.md) covers the toolchain, SD card layout
and running the checks on the board.

## Checks

Run them cheapest first. The targets down to `make pi-kernels` need no QEMU.
The `qemu-` targets boot the Pi image and are for a finished piece of work,
one at a time.

| Target | What it runs |
| --- | --- |
| `make unit` | Every host unit test, one target for each module (for example `make cost`, `make menu`, `make ctl`, `make bus1m`). |
| `make fixtures` | Builds the open test ROMs and disc images the scenarios use, and adds them to the asset index. |
| `make scenarios` | Machine scenarios on the host. |
| `make test-qa` | Python tests for the runner, the asset tools and the card builder. |
| `make installer-test` | The installer's tests. |
| `make test-vscode` | The debugger adapter against the host control server (`make vscode-deps` first). |
| `make tsan` | The Tube own-core and 1 MHz bus tests, the two that use threads, under ThreadSanitizer. |
| `make pi-kernels` | The three kernels, with the compiler warnings on; needs the `aarch64-none-elf` toolchain on `PATH`. |
| `make qemu-menu` | The menu, driven by keys, in the Pi image under QEMU. |
| `make qemu-vnc` | A VNC login, typing, pasting and the menu. |
| `make qemu-net` | A boot with the network down, the wait and the recovery. |
| `make qemu-ctl` | The control port, the command line client and the VS Code adapter. |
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

`control = on` and a `control_password` of at least 8 characters in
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
minutes; it needs glib, SDL2, ninja and a C compiler), and `run_qemu.sh`
uses it from then on. `QEMU_BIN` names another build.

`make qemu-perf` is the speed check that works without a Pi. QEMU's frame
rate is not a measure of the Pi, but under `-icount` the instructions the
image runs per emulated field are exact. It runs an idle MODE 7 prompt, a
MODE 2 graphics loop, a sound loop, a disc load and an idle Master, prints the
average, median and worst instructions per field with the busiest functions
and an estimated time per field on a Pi 3B+ and a Pi 4 (from an assumed IPC,
so only a guide), and fails when an average is more than 2% over
`test/perf/baseline.json`. After a change that moves the cost on purpose,
refresh the baseline with `make qemu-perf PERF_UPDATE=1`.

Stretching the picture to fill the 720p screen costs about 4.8 million
instructions a field more than the 4:3 picture, 31% at the MODE 7 prompt and
16% in the MODE 2 loop (`mode7-stretch`, `mode2-stretch`), so a board
with little room left cannot hold it at 50 Hz, and the Display page does not
offer it there (see "Display options and boards" for which boards get which options).
Whole numbers cost about 2.4 million a field at MODE 7 (+15%,
`mode7-whole`); 4:3 costs nothing extra. Stretch costs the same on a Master
(`master-stretch`), and the frame rate counter 0.4% (`fps-on`).
Scanlines cost about 236 thousand instructions a field (1.7%) in the MODE 2
loop at the default picture, which has two rows to a source line at 720p
(`mode2-scan-light`, `mode2-scan-strong`; light and strong cost the same). A
stretched MODE 7 picture has 1.4 rows to a source line, so scanlines darken
nothing there and add nothing (`mode7-scan-light`).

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

[test/manifests/required-private-assets.txt](../test/manifests/required-private-assets.txt)
lists the assets the full suite needs. Open test programs and synthetic
fixtures keep the public tests usable without them.

## Firmware helper

`tools/fetch_firmware.sh` fetches the BBC-side ROMs that PiTubeDirect and
Pi1MHz publish into `pitubedirect/` and `pi1mhz/`. Rerun it to pick up
upstream changes.

## Subsystems

Each subsection is where the notes for that part of the emulator go.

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
front panel from the machine; `bbc_status.c` turns it into lights and 80 text
cells. `bbc_statusbar.c` places the row on HDMI and `bbc_canvas.c` draws it on
the remote display. The cost of the bar is in `bbc_cost.c`. The row is drawn
from the live loop in `src/platform_circle/live.cpp`.
