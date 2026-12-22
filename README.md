# Acorn 8-bit machines on Raspberry Pi, bare metal

A bare-metal emulator that turns a Raspberry Pi 3B+ or later into any of
Acorn's 8-bit computers, with the expansion ROMs and hardware the user picks,
running at full speed with steady, smooth timing. It covers the whole range:
the BBC Master 128 (with the Master Turbo and Master 512 as configurations of
it), the Master Compact, the BBC Micro Model B+, Model B and Model A, the
Electron and the Atom. The machine and its options are chosen from a menu at
run time. A new installation starts as a BBC Model B with DFS and 32 KB.

Work starts with the Master, the most complete machine, and moves down the
range; the other machines reuse its CPU, video, sound and storage models.

The target for each machine is full speed at a real 50 Hz HDMI refresh, with:

- every sideways slot usable as ROM or RAM, for application ROMs such as View
  and ViewSheet and support ROMs such as the AMX mouse ROM;
- USB keyboard, and a USB mouse presented as an AMX mouse on the User VIA;
- hardware options, VideoNuLA among them, switched at run time from an
  on-screen menu;
- disc images browsed on the SD card and mounted in the emulated drives,
  blank images of every format created from the menu, and the machine's own
  commands used to format, save, load and copy on them;
- real BBC and Electron floppies read through a USB Greaseweazle;
- cassette loading and saving with UEF tape images;
- MMC storage through the unmodified MMFS ROMs and a `BEEB.MMB` container on
  the SD card, and ADFS hard discs through the Pi1MHz BeebSCSI support;
- Tube coprocessors and 1 MHz bus devices on the same Pi, based on
  PiTubeDirect and Pi1MHz, leaving the GPIO header free for other
  peripherals.

[docs/architecture.md](docs/architecture.md) holds the hardware map and the
emulator design.

## Current state

- A C17 core with the Master memory map (ROMSEL, ACCCON, shadow RAM, ANDY,
  HAZEL, sideways ROM and RAM), both VIAs, the 6850 ACIA, RTC/CMOS, keyboard
  matrix and CRTC/Video ULA registers. It runs on the vendored qe6502 core in
  65C12 mode.
- The Model B memory map as well, which is the default machine. It runs the
  qe6502 core as an NMOS 6502.
- The real MOS 3.20 and MOS 1.20 boot to the BASIC prompt. A field renderer
  draws every screen mode, MODE 7 through an SAA5050 model.
- On the Pi the Model B runs in real time from ROMs on the SD card, drawn to
  the screen and typed on a USB keyboard. There is no sound yet.
- The Model B has its Intel 8271 floppy controller, so DFS 1.20 reads and
  writes .ssd and .dsd images. The Master has its WD1770, which DFS 2.24
  drives the same way. The sound chip, ADC, MMC, Tube and 1 MHz bus are not
  modelled yet.
- A scenario test harness runs the same C engine on the host and on the Pi.
- A Circle build for the Pi 3B+ runs the platform checks: HDMI 720p50 timing,
  48 kHz HDMI audio, USB HID hotplug, SD/FAT and multicore timers.

## Building and testing

Host builds need a C17 compiler and Python 3.

```sh
make host        # build/bbc-harness
make phase0      # CPU and platform checks, report in build/phase0-host.json
make scenarios   # machine scenarios, report in build/scenarios-host.json
make smoke       # synthetic ROM smoke test
make test-qa     # Python tests for the runner and asset tools
```

Run one scenario:

```sh
python3 tools/qa/run.py --suite scenarios \
    --scenario test/scenarios/boot/master128_basic.scn
```

Build the Pi 3B+ image with Circle:

```sh
make pi-phase0 CIRCLEDIR=/path/to/circle
```

[docs/pi-phase0.md](docs/pi-phase0.md) covers the toolchain, SD card layout
and running the checks on the board.

The same image runs in QEMU's `raspi3b` machine, so most Pi testing can be
done on the PC with the screen shown in a window. With the `aarch64-none-elf`
toolchain on `PATH`:

```sh
make qemu-phase0       # platform checks in the Pi image
make qemu-scenarios    # scenarios in the Pi image, build/scenarios-qemu.json
make qemu-live         # the Model B in a QEMU window, ROMs from the asset index
```

`make qemu-live` writes `build/live-sd.img` with the ROMs and boots it. The
keyboard maps by position on a UK layout: F1 to F9 are f1 to f9, F10 is f0,
F12 is BREAK and End is COPY. QEMU emulates the Pi well below full speed, so
the machine runs slower than a real one there.

Add `QEMU_FLAGS=--headless` to run without the window. See
[docs/test-harness.md](docs/test-harness.md), "Pi in QEMU".

Results are `PASS`, `FAIL`, `ERROR` or `NOT RUN`. Pi-only checks are `NOT RUN`
on the host. A scenario whose asset is missing is `NOT RUN`; an asset with the
wrong size or hash is `ERROR`.

## ROMs and test assets

Acorn and third-party ROMs and software are copyrighted. They are not in this
repository and are never built into an image; the emulator loads them from the
SD card at run time.

Tests that need ROMs or disc images name them as logical assets. Index a
private asset folder, then point the runner at it:

```sh
python3 tools/qa/assets.py --source /path/to/assets --output build/asset-index.json
BBC_TEST_ASSETS=/path/to/assets make scenarios
```

[test/manifests/required-private-assets.txt](test/manifests/required-private-assets.txt)
lists the assets the full suite needs. Open test programs and synthetic
fixtures keep the public tests usable without them.

On the Pi the image starts the machine when the root of the SD card holds
`OS12.ROM` (MOS 1.20). It also loads `BASIC2.ROM` into slot 15, `DNFS.ROM`
into slot 14 and the SAA5050 character ROM, `SAA5050.ROM`, when present.
Disc images in the root named `DRIVE0.SSD` or `DRIVE0.DSD` (and `DRIVE1`)
go in the floppy drives, and changes are written back to the same file two
seconds after the last write. `tools/make_sd.py` builds such a card from the
asset index; `--drive0 disc.ssd` adds a disc. With
`RUNNER.TXT` on the card the image runs that test suite instead, and with
neither it runs the platform checks.

On the Pi SD card the MMC container is `/roms/mmc/BEEB.MMB` and the MMFS
Master ROM is in `/roms/`.

`tools/fetch_firmware.sh` fetches the BBC-side ROMs that PiTubeDirect and
Pi1MHz publish into `pitubedirect/` and `pi1mhz/`. Rerun it to pick up
upstream changes.

## Documents

- [Architecture](docs/architecture.md): hardware map, memory map, chipset,
  Tube, 1 MHz bus, input mapping and emulator design.
- [Test harness](docs/test-harness.md): runners, asset pack, scenario format,
  test catalog and reports.
- [Pi platform checks](docs/pi-phase0.md): building and running the Circle
  image on a Pi 3B+.
- [Synthetic fixtures](docs/synthetic-fixtures.md): the open test ROMs and
  their expected output.

## Licence

The project is intended for release under GPLv3, since Circle is GPLv3. The
vendored qe6502 core is MIT.
