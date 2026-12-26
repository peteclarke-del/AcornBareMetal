# Acorn 8-bit machines on Raspberry Pi, bare metal

A bare-metal emulator that turns a Raspberry Pi into an Acorn 8-bit computer:
the BBC Model B, the Model B+ 64K, the Master 128 or the Electron. It boots
from an SD card with no operating system, draws to HDMI at 50 Hz and takes its
ROMs from the card. The machine and its options are chosen from a menu at
run time, and the running machine can be driven and debugged over the network.

The emulator core is C17 and runs unchanged on a PC for testing. The Pi layer
is C++ on [Circle](https://github.com/rsta2/circle). The ROMs are not included:
Acorn and third-party ROMs are copyrighted, so you supply your own.

## What works today

Tested here on a PC and in QEMU's Pi 3 model. The Pi 4 is the only board tried
on real hardware; see [Supported boards](#supported-boards).

| Area | Model B | B+ 64K | Master 128 | Electron |
| --- | --- | --- | --- | --- |
| CPU | NMOS 6502 | NMOS 6502 | 65C12 | 6502 |
| OS and BASIC boot | MOS 1.20 | MOS 2.00 | MOS 3.20 | OS 1.00, BASIC 2 |
| Video | every mode, MODE 7 by an SAA5050 model | the same, with shadow screen | the same, with shadow RAM | modes 0 to 6, RAM contention |
| Sound | SN76489 | SN76489 | SN76489 | one channel |
| Disc interface | 8271 (DFS, .ssd .dsd) | 1770 (.ssd .dsd) | 1770 (.ssd .dsd, ADFS .adf .adm .adl) | Plus 3 1770 (ADFS) |
| MMFS (`BEEB.MMB`) | yes | yes | yes | with the AP5 |
| Cassette | UEF, CSW, WAV and text capture, 1200 and 300 baud; saves to UEF | the same | the same | the same at 1200 baud |
| RAM options | 16 or 32 KB, sideways RAM boards | 64 KB or B+128, boards | built in, cartridges | RAM boards, Plus 1, cartridges |
| Printer, user port, RS423 | yes | yes | yes | printer through the Plus 1 |
| Tube second processor | 65C02, Z80, 6809, ARM2; needs a DFS ROM with the host code | the same | the same and 65C102, 80186; internal or external | 65C02, Z80, 6809, ARM2, with the AP5 and a Plus 1 ROM that has the host code |
| Analogue port | uPD7002 ADC at &FEC0, two sticks, fire on PB4 and PB5 | the same | ADC at &FE18 | Plus 1 ADC, idle; First Byte interface at &FCC0 |
| 1 MHz bus | JIM RAM, BeebSID, Music 5000, ADFS hard disc | the same | the same | the same, behind the AP5 |

Common to all four:

- Every sideways slot takes a ROM or RAM, chosen from the ROMs found on the
  card.
- USB keyboard, mapped by position on a UK layout. A real BBC or Electron
  keyboard has no F11, so Alt+M or holding BREAK for two seconds opens the
  menu.
- Disc images are mounted from the SD card and written back after changes.
- The F11 menu picks the machine, ROMs, RAM, drives, expansions and display
  options, and saves them to `config/acorn.ini`.
- A VNC remote display over Ethernet or Wi-Fi, with keyboard and pasted text.
- A password-protected control port for debugging, a command line client and a
  VS Code debugger extension.
- Picture size (4:3, whole numbers, stretch), scanlines, a status bar of
  drive, tape and card lights, a frame rate counter and on-screen notices,
  held back on boards too slow to keep 50 Hz with them.
- Second processors and 1 MHz bus devices are offered only where the board
  can still make every field; the Expansions page says what was left out.

## Planned

None of this exists yet.

- The AMX mouse and VideoNuLA.
- The 32016, 65816, PDP-11, OPC, F100 and RISC-V second processors.
- The BeebSCSI services port (VFS, LV-DOS volumes), and real floppies through
  a USB Greaseweazle.
- Saving tapes to CSW or WAV.
- The Model A, Master Compact and Atom.
- Blank discs created from the menu, and named configurations.
- An overclock mode.
- A "super Electron" beyond anything Acorn made.

## Quick start

1. Get the ROMs. Put the ones you own in a folder, sorted by machine as
   described in [the user guide](docs/user-guide.md#roms-and-the-card-contents).
   A Model B needs the operating system, BASIC, the DFS ROM and the teletext
   character ROM; the other machines have their own sets.
2. Build a card. Either run the graphical installer, `installer/acorn-pi-installer`,
   or the command line builder:

   ```sh
   tools/make_card.py --list                  # find the card
   tools/make_card.py --device /dev/sdX --roms path/to/roms
   ```

   Without `--device` it writes `build/acorn-card.img` for Raspberry Pi Imager.
   It needs the Circle toolchain to build the kernels the first time; see
   [building and testing](docs/development.md#building-and-testing).
3. Put the card in the Pi, connect HDMI0 (the socket beside the USB-C power
   input on a Pi 4) and a USB keyboard, and power up. The owl boot screen
   shows for at least four seconds, then the machine starts.
4. Press F11 for the menu. Change the machine, ROMs and drives there, then
   save the settings.

With no HDMI display, point a VNC viewer at `acorn.local:5900`. See
[Network](#network).

## Using it

- Machines: choose the model under Machine, then Apply and reset. A new card
  starts as a Model B with DFS and 32 KB.
- Discs: put `.ssd`, `.dsd`, `.adf`, `.adm` or `.adl` images under `software/discs/`.
  The menu's Disc drives page attaches them to drive 0 or 1 and sets write
  protect. Changes reach the card about two seconds after the last write.
- MMFS: a `BEEB.MMB` container under `software/mmc/` serves its discs
  through the user port. `tools/make_mmb.py` builds one from `.ssd` images.
- Tapes: the Cassette tape row inserts a UEF, CSW or WAV image from
  `software/tapes/`, rewinds or ejects it, or makes a blank UEF. `SAVE` and
  `*SPOOL` append to the inserted UEF.
- Expansions: the Expansions page fits a Tube second processor and 1 MHz bus
  devices, and on the Electron the Plus 1, Plus 3, AP5 and RAM boards.
- Display: Picture size, Scanlines and Status bar on the Display and remote
  page. Rows the board cannot hold are greyed with the reason.
- Keyboard: F1 to F9 are f1 to f9, F10 is f0, F12 and Pause are BREAK, End is
  COPY, F11 or Alt+M opens the menu.

Every setting, its `acorn.ini` key and its default are in the
[user guide](docs/user-guide.md).

## Network

The remote display is on by default. The Pi brings the network up in the
background, so the machine starts at once, with or without a cable. It serves
the screen over VNC on port 5900 through Ethernet or, when the card holds a
network, Wi-Fi; `link = auto|ethernet|wifi` chooses. Set `remote_password` (1
to 8 characters) to require a password. The Pi announces itself as
`acorn.local`; change it with `hostname`.

VNC traffic is not encrypted. A watchdog restarts DHCP and the Ethernet link
while there is no address, and `net_wait = on` holds the machine's start until
the network is up. `ACORN.LOG` on the card records the link, the address and
what the network did; it is the first place to look when a viewer cannot
connect. [docs/network.md](docs/network.md) has the Wi-Fi setup and the steps
to take when the network did not come up.

## Developing for it

A control port on 6500 (off by default, password of at least 8 characters)
stops, steps and inspects the running machine, searches and saves memory,
traces instructions, moves files on the card, loads or reads back BBC BASIC as
text, and resets the machine and changes its discs and tape. It also captures
the frame or the composed display as PPM or PNG, reads the characters on the
screen, waits for text, drives the menu and changes settings, and reports a
health summary and the kernel's build id. Two clients use it:

- `tools/acorn_remote.py`, a command line client built on `tools/acorn_ctl.py`;
- the VS Code debugger in `tools/vscode-debug`, with breakpoints, stepping,
  registers, BeebAsm and ld65 symbols, and a `launch` that sends a build and
  runs it.

A development card, built with `make_card.py --control-password-file FILE
--control-firmware`, also takes new kernels and a `reboot` over the port;
`tools/pi_test.py` uses that to send a kernel, restart the board and run boot,
disc, tape, menu, picture and 50 Hz checks on real hardware. The
protocol is in [docs/control.md](docs/control.md) and the workflow in
[docs/development.md](docs/development.md).

## Supported boards

One card boots every supported board; the firmware picks the kernel for the
board it finds.

| Board | Kernel | Status |
| --- | --- | --- |
| Pi 4 (2, 4, 8 GB) | `kernel8-rpi4.img` | tried on hardware |
| Pi 400 | `kernel8-rpi4.img` | same kernel as the Pi 4; not tried |
| Pi 3B+ | `kernel8.img` | runs the whole machine in QEMU's `raspi3b`; not tried on hardware |
| Pi 5 | `kernel_2712.img` | builds; not run |
| Pi 500 | `kernel_2712.img` | not tried |

Use HDMI0, the connector beside the USB-C power socket on a Pi 4. Options
that cost emulation time (stretch, whole-number scaling, scanlines) are
offered only on a board that holds 50 Hz with them on. The Pi 3 and Zero 2 W
figures are estimates, not measurements, and the Pi 5's 50 Hz output is
untested. The table of options and the reasons are in the
[user guide](docs/user-guide.md#supported-boards).

Not built, or not proven:

- Only a Pi 4 has run it on hardware. The Pi 3B+ runs in QEMU only, and the
  Pi 400, Pi 5, Pi 500 and Zero 2 W have not been tried.
- The Pi 5 and 500 may not give 50 Hz: Circle cannot yet set the display mode
  there, so the picture can follow the display's own refresh rate.
- The HDMI picture is the only video output. GPIO video, 15 kHz RGB for a
  CRT are not built.
- Wi-Fi needs a kernel built with Circle's driver. Release kernels leave it
  out (see [Licence](#licence)), so they use Ethernet.
- The cost of second processors and 1 MHz bus devices on a Pi is estimated
  from instruction counts in QEMU; it has not been measured on one.
- A WAV tape is read inside the machine tick, so a slow card read can cost a
  field while a recording plays.
- Tapes save to UEF only, and the later second processors are not built (see
  [Planned](#planned)).

### Joysticks

USB gamepads (Circle's standard, PS3, PS4, Xbox 360 and One, 8BitDo and
Switch Pro drivers) drive the BBC's analogue port and the Electron's Plus 1 or
First Byte interface. A port takes its stick from a pad, from the keyboard, or
from nothing. Nothing here has been tried on real hardware: no pad has been
connected to a Pi, and QEMU has no gamepad to plug in.

The `[joystick]` section of `config/acorn.ini` sets:

| Key | Meaning |
| --- | --- |
| `joy1`, `joy2` | `auto` (the first pad on port 1, the second on port 2), `off`, `pad1`, `pad2`, `keys` or `remote` |
| `source` | `stick`, `dpad` or `both` (the d-pad wins while it is pressed) |
| `deadzone` | 0 to 50 percent of the travel, default 15; the rest is stretched over the full range |
| `invert_x1`, `invert_y1`, `invert_x2`, `invert_y2` | `on` or `off` |
| `fire1`, `fire2` | the pad button for each fire button: `a`, `b`, `x`, `y`, `lb`, `rb`, `lt`, `rt`, `back`, `start`, `l3`, `r3` or `none` (default `a` and `b`) |
| `keys` | the keyboard joystick as six key names for up, down, left, right, fire and fire 2, default `up,down,left,right,rctrl,ralt` |
| `padkey` | `button key`: a pad button that presses a keyboard key (for example `padkey = x space`); one line per button, up to 12, and `padkey = x none` takes one out. Keys are named as for `keys` |

The BBC analogue port has only one fire button per stick, so `fire2` only
matters to the Electron's First Byte interface. Keys that make up a
keyboard joystick do not also press matrix keys.

## Building and testing

Host builds need a C17 compiler and Python 3; the Pi kernels need an
`aarch64-none-elf` toolchain.

```sh
make unit            # unit tests
make cpu-tests       # Dormann and Harte CPU conformance suites
make fixtures        # open test ROMs, then:
make scenarios       # machine scenarios on the host
make test-qa         # Python tests for the runner and the card tools
make tsan            # the threaded Tube and bus tests under ThreadSanitizer
make pi-kernels      # kernels for the Pi 3B+, Pi 4 and Pi 5/500
make qemu-menu       # drive the menu in the Pi image under QEMU
```

`make pi-kernels` and `make card` include Circle's Wi-Fi driver, which is
GPL-2-only, so those kernels are for your own use. `make release-kernels` and
`make_card.py --no-wifi-driver` leave it out. Every target is described in
[docs/development.md](docs/development.md).

## Documents

- [User guide](docs/user-guide.md): the card, the machines, the menu, settings
  and troubleshooting.
- [Development guide](docs/development.md): building, testing, the control
  port and the debugger.
- [Network](docs/network.md) and [control port](docs/control.md).
- [Card installer](docs/installer.md).
- [Architecture](docs/architecture.md): hardware map, chipset models and the
  emulator design, including parts not built yet.
- [Test harness](docs/test-harness.md), [synthetic fixtures](docs/synthetic-fixtures.md)
  and [Pi platform checks](docs/pi-phase0.md).
- Designs, not built: [hardware design notes](docs/hardware-design-notes.md),
  [AHAL](docs/ahal.md) and the [input bridge protocol](docs/input-bridge-protocol.md).
- [Third-party notices](docs/third-party.md).

## Licence

GPLv3, as Circle is. The vendored qe6502 core is MIT.

The exception is Circle's Wi-Fi chip driver (`addon/wlan`), which is GPL
version 2 only or the Lucent Public License. A kernel built with it is for your
own use only. Kernels and cards meant for sharing are built without it, and
stay that way until its author's permission is recorded in
[docs/third-party.md](docs/third-party.md).
