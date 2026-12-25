# Acorn 8-bit machines on Raspberry Pi, bare metal

A bare-metal emulator that turns a Raspberry Pi 3B+, 4 or 5 (and 500) into any of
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
- cassette loading and saving with UEF tape images, and loading from CSW and WAV;
- MMC storage through the unmodified MMFS ROMs and a `BEEB.MMB` container on
  the SD card, and ADFS hard discs through the Pi1MHz BeebSCSI support;
- Tube coprocessors and 1 MHz bus devices on the same Pi, based on
  PiTubeDirect and Pi1MHz, leaving the GPIO header free for other
  peripherals.

[docs/architecture.md](docs/architecture.md) holds the hardware map and the
emulator design.

## Machines and the menu

What each machine models, and the run-time menu, are in
[docs/user-guide.md](docs/user-guide.md#machines-and-the-menu).

Not modelled yet: the BBC's ADC and joysticks, the AMX mouse, SCSI hard
discs, the Tube and the 1 MHz bus, the B+ 128K, the other machines,
named configurations and blank discs in the menu.

Planned for a later release, beyond anything Acorn made: a "super Electron"
with a faster CPU, enhanced video and sound, and perhaps a second processor
for sound or graphics.

## Supported boards

One card boots a Pi 3B+, Pi 4 or Pi 5/500; the table of boards and the display
options each can hold is in
[docs/user-guide.md](docs/user-guide.md#supported-boards).

## Building and testing

Build targets, the Pi image and the QEMU checks are in
[docs/development.md](docs/development.md#building-and-testing).

### Making a card

The card builder, the graphical installer and the first boot are in
[docs/user-guide.md](docs/user-guide.md#making-a-card).

### MMFS

MMFS 1.60 runs unmodified against a `BEEB.MMB` container on the SD card;
see [docs/user-guide.md](docs/user-guide.md#mmfs).

### Control port

A password-protected text protocol on port 6500 for debugging the running
machine; see [docs/development.md](docs/development.md#control-port) and
[docs/control.md](docs/control.md).

### Remote display

The screen is served over VNC on port 5900; the settings, the network watchdog
and what to do when there is no address are in
[docs/network.md](docs/network.md#remote-display).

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
`roms/`: `OS12.ROM` (MOS 1.20), `BASIC2.ROM` in slot 15,
`DNFS.ROM` in slot 14 and the SAA5050 character ROM, `SAA5050.ROM`. The
B+ defaults to `BPOS2.ROM`, the 32 KB ROM holding MOS 2.00 and BASIC (BASIC
goes in slot 15), with `DFS223.ROM` in slot 14; a 16 KB MOS 2.00 also works,
with BASIC in a slot of its own. The Master 128 defaults to `MOS320.ROM`, the
whole 128 KB system ROM. The Electron
defaults to `ELECTRON.ROM`, OS 1.00 and BASIC 2 in one 32 KB image; the
`[electron]` section sets `plus1 = on`, `plus3 = on` and `ap5 = on` for the expansions
(also in the menu), with their ROMs in slots as `slotN = file` (the menu fits the Plus 1 ROM in slot 12
and the Plus 3's ADFS ROM in slot 13 when you switch them on and the slot is empty): the Plus 1
ROM in slot 12, the ADFS ROM of the Plus 3 in any other free slot (slots 4 and
13 are tested; 13 is the menu's choice, not a bank the board fixes), and cartridge
ROMs in slots 0 to 3. `board = none|mrb|ostc`, `mrb_mode =
normal|turbo|64k`, `ostc_switch = on|off` and `unrestricted_2mhz = on|off`
choose the turbo hardware. In any model's section `tube = 65c02` (or
`65c102` on the Master) fits a second processor, booting the client ROM named
by `tube_rom`; `z80`, `6809`, `80186` (Master only) and `arm2`
are also built in, running the Acorn Z80, 6809, 80186 and ARM client ROMs (the
scan lists them as "Tube Z80 client", "Tube 6809 client", "Tube 80186 client"
and "Tube ARM client"); `tube_clock = 8` sets its speed in MHz, and on the Master
`tube_fit = internal|external` picks the connector. A processor the board
cannot hold at 50 Hz, or one with no readable client ROM, is left out with a
note and the setting stays in the file. `bus_jim_ram_mb = 4` fits 1 to 16 MB of
JIM RAM on the 1 MHz bus (the Electron needs its AP5; `ap5_bus = narrow` passes only
the few ranges some AP5 boards decode, `wide` is the default). Disc images
in the root named `DRIVE0.SSD` or `DRIVE0.DSD` (and `DRIVE1`) go in the
drives when there is no configuration; otherwise the menu puts images from
any folder in them. Changes are written back two seconds after the last
write. `tools/make_card.py` builds the release card layout (ROMs under `roms/`,
discs under `software/discs/`, the MMB at `software/mmc/BEEB.MMB`).
`tools/make_sd.py` builds a card from the asset index in the older flat
layout, which the QEMU runs keep to exercise the fallback; `--drive0
disc.ssd` adds a disc and `--file disc.ssd=DISCS/GAME.SSD` any other file. Cards made with ROMs at the
root still work: a ROM not found in `roms/` is looked for at the root.
With `RUNNER.TXT` on the card the image runs that test suite instead, and
with neither a configuration nor `OS12.ROM` it runs the platform checks.

`tools/fetch_firmware.sh` fetches the BBC-side ROMs that PiTubeDirect and
Pi1MHz publish into `pitubedirect/` and `pi1mhz/`. Rerun it to pick up
upstream changes.

## Documents

- [Architecture](docs/architecture.md): hardware map, memory map, chipset,
  Tube, 1 MHz bus, input mapping and emulator design.
- [Test harness](docs/test-harness.md): runners, asset pack, scenario format,
  test catalog and reports.
- [Card installer](docs/installer.md): the graphical installer, its event
  stream and its privileged helper.
- [Pi platform checks](docs/pi-phase0.md): building and running the Circle
  image on a Pi 3B+.
- [Synthetic fixtures](docs/synthetic-fixtures.md): the open test ROMs and
  their expected output.
- [Hardware design notes](docs/hardware-design-notes.md): the input bridge,
  Bluetooth and expansion boards; [AHAL](docs/ahal.md) is the resource and
  provider specification and [input bridge protocol](docs/input-bridge-protocol.md)
  the USB protocol.

## Licence

The project is intended for release under GPLv3, since Circle is GPLv3. The
vendored qe6502 core is MIT.

The exception is Circle's Wi-Fi chip driver (`addon/wlan`), which is GPL
version 2 only or the Lucent Public License. A kernel built with it is for your
own use only. Kernels and cards meant for sharing are built without it, and
stay that way until its author's permission is recorded in
[docs/third-party.md](docs/third-party.md).
