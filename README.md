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

Tested here on a PC, in QEMU's Pi 3 model and on a Pi 3B+ and a Pi 4; see
[Supported boards](#supported-boards). What each board was measured to do, at
its standard clock and at each Pi clock step, is in [docs/boards.md](docs/boards.md).

| Area | Model B | B+ 64K | Master 128 | Electron |
| --- | --- | --- | --- | --- |
| CPU | NMOS 6502 | NMOS 6502 | 65C12 | 6502 |
| OS and BASIC boot | MOS 1.20 | MOS 2.00 | MOS 3.20 | OS 1.00, BASIC 2 |
| Video | every mode, MODE 7 by an SAA5050 model | the same, with shadow screen | the same, with shadow RAM | modes 0 to 6, RAM contention |
| Sound | SN76489 | SN76489 | SN76489 | one channel |
| Disc interface | 8271 (DFS, .ssd .dsd) | 1770 (.ssd .dsd) | 1770 (.ssd .dsd, ADFS .adf .adm .adl) | Plus 3 1770 (ADFS, or DFS .ssd .dsd from the ELKDFS ROM) |
| MMFS (`BEEB.MMB`) | yes | yes | yes | with the Plus 1 and AP5 |
| Cassette | UEF, CSW, WAV and text capture, 1200 and 300 baud; saves to UEF | the same | the same | the same at 1200 baud |
| RAM options | 16 or 32 KB, sideways RAM boards | 64 KB or B+128, boards | built in, cartridges | RAM boards, Plus 1, cartridges |
| Printer, user port, RS423 | yes; AMX mouse on the user port | yes; AMX mouse | yes; AMX mouse | printer through the Plus 1 |
| Tube second processor | 65C02, Z80, 6809, ARM2; needs a DFS ROM with the host code | the same | the same and 65C102, 80186; internal or external | 65C02, Z80, 6809, ARM2, with the AP5 and a Plus 1 ROM that has the host code |
| Analogue port | uPD7002 ADC at &FEC0, two sticks, fire on PB4 and PB5 | the same | ADC at &FE18 | Plus 1 ADC; First Byte interface at &FCC0 |
| Clock and CMOS | none | none | MC146818 clock running from machine time (set with `rtc set` on the control port), CMOS RAM | none |
| 1 MHz bus | JIM RAM, BeebSID, Music 5000, ADFS hard disc | the same | the same | the same, behind the AP5 |

Common to all four:

- Every sideways slot takes a ROM or RAM, chosen from the ROMs found on the
  card. On the BBC machines a ROM on a bank-switching carrier board (AMX
  Design, Inter-Word, Inter-Base, SpellMaster and others, up to 128 KB) is
  recognised by its size and CRC-32 and fitted whole; the ROM list names
  64 KB and 128 KB images too. The `slotN_carrier` override for an unlisted image is
  an `acorn.ini` key only, with no menu control yet. The Trilogy, Genie, Datagem,
  RAMagic, DFS E00, PMS and STL clock carriers are not supported yet: they have no switching code, and
  the Quest Paint and Wapping types are unit tested but not run on a real ROM.
- USB keyboard, mapped by position on a UK layout. A real BBC or Electron
  keyboard has no F11, so Alt+M or holding BREAK for two seconds opens the
  menu.
- Disc images are mounted from the SD card and written back after changes.
  `.hfe` (versions 1 and 3) is read and written track by track; `.fsd` is
  read only. Changing a disc leaves the drive not ready for a second and
  reports the change to the next program that asks, as a real swap does.
- BREAK resets the CPU and the peripherals but keeps RAM, shadow RAM and
  sideways RAM, as the hardware does. The system VIA is left alone, so the
  MOS sees a BREAK and not a power-on.
- The F11 menu picks the machine, ROMs, RAM, drives, expansions and display
  options, and saves them to `config/acorn.ini`.
- Key ghosting (three keys at the corners of a matrix rectangle make the
  fourth read as pressed) on all four machines, off by default; see the
  [user guide](docs/user-guide.md#joysticks).
- An AMX mouse on the user port of the BBC machines, driven by a USB mouse, a
  VNC viewer's pointer or the control port.
- USB gamepads and keyboard keys as joysticks, set on the Joysticks page of
  the menu and in the `[joystick]` section; see the
  [user guide](docs/user-guide.md#joysticks).
- Case presets for RetroFlag, GPi Case and Geekworm X-C1: the
  power switch shuts the card down safely, the reset button is BREAK, and the
  case LED and fan pins are set from the preset; see the
  [user guide](docs/user-guide.md#cases).
- An overclocked 6502 in steps from 2x to 64x, each offered where the board holds it (no board holds 64x yet), or as fast as the board holds, and fast
  forward, set on the Speed page of the menu. Page Down held fast forwards. The frame rate counter's first line shows the emulated clock and the Pi's own clock.
- A VNC remote display over Ethernet or Wi-Fi, with keyboard and the viewer's
  clipboard typed on Alt+V.
- A password-protected control port for debugging, a command line client and a
  VS Code extension with debugger, live screen, BBC BASIC
  support, trace and hardware views.
- The HDMI picture is drawn off-screen and swapped in at vertical sync, and on
  a 50 Hz display the sync paces the machine, so there is no tearing or drift;
  other refresh rates repeat whole fields.
- Picture size (4:3, whole numbers, stretch), a display type (generic RGB, monochrome in green, amber or white, or an RGB monitor with light or strong scanlines: every source line carrying the same dark share, stretch included), a status bar in the
  manner of VICE (power, lock, drive, tape, card and joystick lights, each with
  a legend), a speed and frame rate readout at the top right and a log of
  notices in the left margin, held back on boards too slow to keep 50 Hz with
  them.
- Second processors and 1 MHz bus devices are offered only where the board
  can still make every field; the Expansions page says what was left out.
- Problems found at start-up (a line of `acorn.ini` not understood, a ROM or
  image missing or the wrong size, an add-on that cannot be fitted) are listed
  on screen and on the remote display with the file, the line and the fix. The
  list waits for a key, or 15 seconds if the machine can still start.
- A card with no usable system ROM shows a page of its own: the folders and
  file names each machine expects, what was found, and the remote display
  address once the network is up. It reads the same with no keyboard fitted.
- A board with no keyboard says so in a short notice, with the remote display
  address, once the network is up (the remote display must be on). The note
  goes when a keyboard is plugged in. A remote display or control port with no
  password gets a notice too. A Pi that gets no frame buffer from the firmware
  runs headless, with the network, control port and remote display working.
  Control connections are written to ACORN.LOG
  only, one line for each address, and never drawn, so a script that
  connects per command does not slow the emulation.
- On the Electron the AP5 plugs into a cartridge slot, so it is offered only
  once the Plus 1 is fitted, and the Plus 1 stays while the AP5 is on.
- Inserting a disc or tape from the control port that fails raises a notice with
  the reason, and the failure is listed by `problems` until a later insert of
  that file works.

## Not built

- VideoNuLA.
- The 32016, 65816, PDP-11, OPC, F100 and RISC-V second processors.
- The BeebSCSI services port (VFS, LV-DOS volumes), and real floppies through
  a USB Greaseweazle.
- Saving tapes to CSW or WAV.
- The Model A, Master Compact and Atom.
- Blank discs created from the menu, and named configurations.

Known gaps:

- The Master 512's DOS Plus does not boot.
- A second BREAK during the first seconds of a disc autoboot loses the
  autoboot.
- A save to a write-protected Electron ADFS disc that has already met an
  error reports "Disc error 50", not "Disc protected". Whether a real Plus 3
  does the same is not confirmed.
- A file written to the card through the control port (`put`, `rm`) makes
  fields start up to 17 ms late on a Pi 3B+, 37 ms on a Pi 4B and 43 ms on a
  Pi 500, and the sound can run dry on the Pi 4B.
- Scenarios that need a ROM or image the host does not have are not run; the
  runner lists them.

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
- Discs: put `.ssd`, `.dsd`, `.adf`, `.adm`, `.adl`, `.hfe` or `.fsd` images under
  `software/discs/`. `.hfe` and `.fsd` are read track by track, so protected discs and
  formatting work; `.fsd` is read only.
  The menu's Disc drives page attaches them to drive 0 or 1 and sets write
  protect. Changes reach the card about two seconds after the last write.
- MMFS: a `BEEB.MMB` container under `software/mmc/` serves its discs
  through the user port. `tools/make_mmb.py` builds one from `.ssd` images.
  `tools/make_ssd.py` builds one disc from a folder: files are `$.NAME` or
  take a directory, load and execute address from a `NAME.inf`, a name over 7
  characters or a title over 12 is refused, and a `!BOOT` file sets boot
  option 3 (`--boot` overrides).
- MMC: the MMC card page under Storage browses the card for a `.MMB`
  container to serve through the user port.
- Tapes: the Cassette tape page under Storage inserts a UEF, CSW or WAV image from
  `software/tapes/`, rewinds or ejects it, or makes a blank UEF. `SAVE` and
  `*SPOOL` append to the inserted UEF.
- Expansions: the Expansions page opens a Tube coprocessor page and a 1 MHz
  bus page, and on the Electron lists the Plus 1, Plus 3, AP5 and the other
  edge devices. Internal upgrades holds the RAM and turbo boards. A row that
  cannot be fitted with what is already fitted is greyed with the reason.
- Display: Picture size, Display type and Status bar on the Display and remote
  page. Rows the board cannot hold are greyed with the reason.
- Pi clock: `tools/make_card.py --pi-clock mild|medium|high`, or the installer's
  Pi clock page, writes a raised ARM clock for each board into `config.txt`.
  The default, standard, changes nothing. It is the board's own clock, not the
  emulated CPU's overclock. Under-voltage and firmware throttling show on the
  status bar and in the log. See the [user guide](docs/user-guide.md#pi-clock).

> **Warning: raising the Pi clock is at your own risk.** It runs the board
> beyond its rated speed and can cause crashes, corrupt the card, shorten the
> life of the board or damage it. It needs adequate cooling and a good power
> supply. Any damage or loss is your own responsibility; this project accepts
> none.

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
to take when the network did not come up. The Master 128's clock is set by
SNTP once the network is up (`ntp`, `ntp_server`, `timezone`). The clock holds
local time: `timezone` is minutes east of UTC, or `uk` for GMT with British
Summer Time. Switching `ntp` off and on again restarts the task.

## Developing for it

A control port on 6500 (off by default, password of at least 8 characters)
stops, steps and inspects the running machine, searches and saves memory,
traces instructions and device events (disc controllers, VIAs, tape, serial), moves files on the card, loads or reads back BBC BASIC as
text, and resets the machine and changes its discs and tape. It also captures
the frame or the composed display as PPM or PNG (or a burst of up to 16
copies from consecutive fields, each tagged with its field), reads the characters on the screen, waits for text, drives the menu, changes settings and saves, loads or
restores them as the menu does, and reports a
health summary and the kernel's build id. It reads the kernel's log and the
crash record a panic leaves on the card.

The control port is a development aid and never a dependency. With `control = off`, the default, every machine, expansion, menu page, save and load, disc, tape, sound, VNC and network feature works with no client attached, and the port's hooks cost one untaken branch: they allocate nothing until a client arms them and give everything back when the last client leaves.

Two clients use it:

- `tools/acorn_remote.py`, a command line client built on `tools/acorn_ctl.py`;
- the VS Code extension in `tools/vscode-debug`: a debugger with breakpoints,
  logpoints, data watchpoints, BBC BASIC line breakpoints, line stepping
  and variables, 6502 stepping, registers, BeebAsm and ld65 symbols and a
  `launch` that sends a build and runs it, plus a live screen panel, trace and
  hardware views, machine and disc control, and three examples. It keeps the control password
  only in VS Code secret storage or asks for it, never in a launch file.

On the command line `--symbols FILE` (BeebAsm, ld65 or `name = &ADDR` labels)
lets `bp`, `watch`, `dis`, `peek` and `trace range` take label names and
prints `<label+N>` in replies; `profile on`, run, `profile get` lists the
hottest addresses; `basic check FILE` checks a BASIC listing before it is sent.

A development card, built with `make_card.py --control-password-file FILE
--control-firmware` (and optionally `--control-evict-seconds N`), also takes
new kernels and a `reboot` over the port;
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
| Pi 3B+ | `kernel8.img` | runs on hardware (measured 2026-12-29) and in QEMU's `raspi3b` |
| Pi 5 | `kernel_2712.img` | builds; not run |
| Pi 500 | `kernel_2712.img` | not tried |

Use HDMI0, the connector beside the USB-C power socket on a Pi 4. Options
that cost emulation time (stretch, whole-number scaling, display types with scanlines, the CPU overclock) are
offered only on a board that holds 50 Hz with them on. The limits come from
a Pi 3B+ and a Pi 4B, the overclock steps as measured on 2027-01-02 with released games (a Pi 3B+ holds the BBC
models at 2x and the Electron at 4x, a Pi 4B 4x and 8x); the Zero 2 W is unmeasured, and the Pi 5's 50 Hz output is untested. The Pi 5 budget comes from a Pi 500 run against a Pi 4B on the same loop; the Zero 2 W's is still an assumption. The table of options and the reasons are in the
[user guide](docs/user-guide.md#supported-boards).

Not built, or not proven:

- Only a Pi 4 and a Pi 3B+ have run it on hardware. The
  Pi 400, Pi 5, Pi 500 and Zero 2 W have not been tried.
- The Pi 5 and 500 may not give 50 Hz: Circle cannot yet set the display mode
  there, so the picture can follow the display's own refresh rate.
- The HDMI picture is the only video output. GPIO video and 15 kHz RGB for a
  CRT are not built.
- QEMU's raspi3b has no Wi-Fi chip, so its kernel runs without the driver;
  every Pi kernel includes it.
- The limits for second processors and 1 MHz bus devices come from
  instruction counts in QEMU. The Pi 3B+ and Pi 4B have been measured with
  them fitted ([docs/boards.md](docs/boards.md)); the limits do not use those
  figures yet.
- The 6809 second processor needs a 2 KB client ROM that `make_card.py` does
  not supply; MAME's CMS 6809 ROM is a different board and is refused.
- A WAV tape is read inside the machine tick, so a slow card read can cost a
  field while a recording plays.
- Tapes save to UEF only, and the later second processors are not built (see
  [Not built](#not-built)).

## Building and testing

Host builds need a C17 compiler and Python 3; the Pi kernels need an
`aarch64-none-elf` toolchain.

```sh
make unit            # unit tests
make cpu-tests       # vendored Dormann images and single-step vectors, 6502, Z80 and 80186, offline
make cpu-full        # fetches and runs the complete Harte, Z80 and 8088 sets
make fixtures        # open test ROMs, then:
make scenarios       # machine scenarios on the host
make test-qa         # Python tests for the runner and the card tools
make tsan            # the threaded Tube and bus tests under ThreadSanitizer
make warn            # the project's sources under the stricter warnings
make asan            # the unit tests under ASan and UBSan
make coverage        # line and branch coverage (88.8% of lines, 61.8% of branches)
make fuzz            # a fixed-seed run of the parser fuzzer
make pi-kernels      # kernels for the Pi 3B+, Pi 4 and Pi 5/500
make qemu-menu       # drive the menu in the Pi image under QEMU
```

Every Pi kernel includes Circle's Wi-Fi driver (see [Licence](#licence)).
Every target is described in
[docs/development.md](docs/development.md).

## Documents

- [User guide](docs/user-guide.md): the card, the machines, the menu, settings
  and troubleshooting.
- [Troubleshooting](docs/troubleshooting.md): every start-up message and
  failure notice, its cause and its fix.
- [Development guide](docs/development.md): building, testing, the control
  port and the debugger.
- [Network](docs/network.md) and [control port](docs/control.md).
- [Card installer](docs/installer.md).
- [Architecture](docs/architecture.md): hardware map, chipset models and the
  emulator design, including parts not built yet.
- [Test harness](docs/test-harness.md),
  [synthetic fixtures](docs/synthetic-fixtures.md) and
  [Pi platform checks](docs/pi-platform-checks.md).
- [CPU accuracy](docs/cpu-accuracy.md), [tape formats](docs/tapes.md),
  [debugger label files](docs/labels.md) and the
  [VS Code extension](tools/vscode-debug/README.md).
- Designs, not built: [hardware design notes](docs/hardware-design-notes.md),
  [AHAL](docs/ahal.md), the [input bridge protocol](docs/input-bridge-protocol.md)
  and the keyboard bridge's [board design data](hardware/input-bridge/README.md).
- [Third-party notices](docs/third-party.md).

## Licence

GPLv3, as Circle is. The vendored qe6502 core is MIT.

Circle's Wi-Fi chip driver (`addon/wlan`) comes from Plan 9 and is MIT
licensed, which combines with GPLv3; every Pi kernel includes it. The terms are
in [docs/third-party.md](docs/third-party.md).
