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

Three machines run: the BBC Model B, the default, the B+ 64K and the Master
128. All run on the PC and in the Pi image, where the run-time menu switches
between them.

- The CPU is the vendored qe6502 core, an NMOS 6502 for the Model B and B+
  and a 65C12 for the Master. The real MOS 1.20, MOS 2.00 and MOS 3.20 boot
  to the BASIC prompt.
- The CRTC and Video ULA drive a field renderer that draws every screen mode,
  MODE 7 through an SAA5050 model.
- The System VIA carries the keyboard matrix. On the Pi a USB keyboard types
  on it, mapped by position on a UK layout.
- Every sideways slot takes a ROM or RAM, and cartridge ROMs and the ROM
  filing system work.
- Cassette tapes load and save at 1200 and 300 baud through the serial ULA
  and ACIA, with carrier detect and motor control. Tapes are the project's
  own text capture; UEF is still to come.
- RS423 runs through the 6850 ACIA at the line rate, with interrupts and
  flow control.
- The User VIA drives the printer port (strobe, acknowledge and busy) and the
  user port, with its timers and interrupts.
- The Model B has its Intel 8271, so DFS 1.20 reads, writes and formats .ssd
  and .dsd images.
- The B+ has its 20 KB shadow screen, selected through &FE34 and reached by
  the MOS VDU code, so shadow modes (MODE 128 to 135) leave HIMEM at &8000.
  Bit 7 of ROMSEL pages its 12 KB of extra RAM in at &8000. Acorn's WD1770
  interface at &FE80 runs 1770 DFS 2.23 on .ssd and .dsd images.
- The Master has its memory map (ROMSEL, ACCCON, shadow RAM, ANDY, HAZEL and
  LYNNE), RTC/CMOS and WD1770. DFS 2.24 works on .ssd and .dsd images and
  ADFS 2.03 on .adf and .adl, saving, cataloguing and loading.
- All three have the SN76489 sound chip on the System VIA, producing 48
  kHz audio, 960 samples a field.
- On the Pi the machine runs in real time from ROMs on the SD card, drawn to
  the screen with its sound on HDMI, and disc images on the card are written
  back after changes. QEMU has no HDMI audio, so it runs silent there.
- F11 opens the run-time menu over the paused machine. It picks the machine
  and its ROM and RAM slots, browses the SD card for disc images, sets write
  protect, presses BREAK or powers the machine off and on, and saves the
  settings to `config/acorn.ini`.
- A scenario test harness runs the same C engine on the host and in the Pi
  image, and the Circle build for the Pi 3B+ runs the platform checks: HDMI
  720p50 timing, 48 kHz HDMI audio, USB HID hotplug, SD/FAT and multicore
  timers.

Not modelled yet: the ADC and joysticks, the AMX mouse, MMC, SCSI
hard discs, the Tube and the 1 MHz bus, the B+ 128K, Electron and other
machines, UEF tapes, and tapes, named configurations and blank discs in the
menu.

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
make qemu-menu         # drive the run-time menu with keys sent through QEMU
```

`make qemu-live` writes `build/live-sd.img` with the ROMs and boots it. The
keyboard maps by position on a UK layout: F1 to F9 are f1 to f9, F10 is f0,
F11 opens the menu, F12 is BREAK and End is COPY. QEMU emulates the Pi well below full speed, so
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

On the Pi the machine is set up from `config/acorn.ini` on the SD card,
which the menu writes. Without it the image starts a Model B from ROMs in
the root of the card: `OS12.ROM` (MOS 1.20), `BASIC2.ROM` in slot 15,
`DNFS.ROM` in slot 14 and the SAA5050 character ROM, `SAA5050.ROM`. The
B+ defaults to `BPOS2.ROM`, the 32 KB ROM holding MOS 2.00 and BASIC (BASIC
goes in slot 15), with `DFS223.ROM` in slot 14; a 16 KB MOS 2.00 also works,
with BASIC in a slot of its own. The Master 128 defaults to `MOS320.ROM`, the
whole 128 KB system ROM. Disc images
in the root named `DRIVE0.SSD` or `DRIVE0.DSD` (and `DRIVE1`) go in the
drives when there is no configuration; otherwise the menu puts images from
any folder in them. Changes are written back two seconds after the last
write. `tools/make_sd.py` builds a card from the asset index; `--drive0
disc.ssd` adds a disc and `--file disc.ssd=DISCS/GAME.SSD` any other file.
With `RUNNER.TXT` on the card the image runs that test suite instead, and
with neither a configuration nor `OS12.ROM` it runs the platform checks.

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
