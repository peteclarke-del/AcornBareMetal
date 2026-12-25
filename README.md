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
