# User guide

Setting up a card, running the machines, the menu and its settings.

- [First boot](#first-boot), [making a card](#making-a-card) and [the graphical installer](#graphical-installer)
- [Machines and the menu](#machines-and-the-menu), [MMFS](#mmfs),
  [cassette tapes](#cassette-tapes), [joysticks](#joysticks) and
  [expansions](#expansions)
- [Display, notices and the network](#display-notices-and-the-network) and
  [supported boards](#supported-boards)
- [ROMs and the card contents](#roms-and-the-card-contents)
- [Settings](#settings), [hotkeys](#hotkeys) and [the card layout](#card-layout)
- [Troubleshooting](#troubleshooting)

## Making a card

`tools/make_card.py` builds a ready-to-boot SD card image: the Raspberry Pi
firmware for the Pi 3B+, Pi 4 and Pi 5/500, a kernel for each
(`kernel8.img`, `kernel8-rpi4.img`, `kernel_2712.img`), the Pi 4 ARM stub,
`config.txt` with a section per board, `cmdline.txt`, a `README.txt`, the
ROMs in `roms/` with an index, and optionally a `config/acorn.ini` and disc
images in `software/discs/`. The root holds only what the Pi boots from; your
own discs, tapes and the MMB go under `software/` (`discs/`, `tapes/`, `mmc/`),
where the menu's file browser opens first. One card boots all three
boards. `--mmb FILE` adds a container for MMFS as `software/mmc/BEEB.MMB`, the
MMFS ROMs, and a configuration that mounts it and puts MMFS in the sideways
slots; the image grows to hold it. The
configuration gets a ROM section for each machine whose MMFS ROM is present,
and that section replaces the machine's default ROM set.

```sh
make card                                    # writes build/acorn-card.img
tools/make_card.py --machine bplus --remote on --hostname beeb \
    --disc elite.ssd --drive0 game.ssd --roms path/to/roms
tools/make_card.py --boot-disc game.ssd      # drive 0, booted at power-on
tools/make_card.py --mmb other.MMB           # a container other than mmc/BEEB.MMB
tools/make_card.py --list-parts              # optional parts and where they come from
tools/make_card.py --with mastersd-rom       # build the MasterSD ROM on this machine
tools/make_card.py --list                    # candidate SD card devices
tools/make_card.py --device /dev/sdX         # build, then write with sudo
```

The ROMs come from the asset index unless `--roms DIR` or `--rom
NAME=PATH` give them, and the run reports which machines have the ROMs to
boot. `--rom-tree DIR` adds a ROM collection sorted into the machine
folders the menu knows (`BBC B`, `BBC B+`, `BBC Master`, `BBC Master
Compact`, `Electron`, `BBC B+ and Master`, `BBC Shared`, `ALL`, `Atom`),
copied to `roms/` on the card with the same folders; the menu offers a ROM
only on the machines its folder or its hash names. Without `--rom-tree`, the
`roms/` folder of the repository is used when it exists; `--no-rom-tree`
leaves it out. Likewise `mmc/BEEB.MMB` is added when it exists and
`--no-mmb` leaves it out. `--boot-disc PATH` (an `.ssd`, `.dsd`, `.adf`, `.adl`,
`.adm`, `.hfe` or `.fsd` image) copies the disc to the card, puts it in drive 0 and sets
`autoboot = on`, so the card starts straight into the disc; it cannot be
combined with `--config`. The firmware is downloaded once into `build/firmware/` (or use
`--firmware DIR`) and the ARM stub is built from Circle's source. A
board's kernel is built only when it is missing or older than what it is
built from (`src/`, the build script and that board's Circle libraries), so
a second card takes seconds; `--rebuild` builds them anyway and `--no-build`
uses the images already built. `--kernel`, `--kernel-pi4` and `--kernel-pi5`
name kernels instead, and the card then boots only the boards named.

Parts that cannot be shipped are fetched or built only when asked for with
`--with PART` (`--list-parts` shows each part's source, pinned checksum and
licence). `--with mastersd-rom` downloads the pinned MMFS source (the
`dmcoles/MMFS` fork at commit `97927fa932bb`, SHA-256 checked, cached under
`~/.cache/acorn-pi/parts`), builds the MasterSD ROM with BeebAsm and puts it
at `roms/BBC Master/MASTERSD.ROM`; `--with-file mastersd-rom=PATH` uses a ROM
you already have. If the part cannot be made the card is built without it and
the run says why.

`--status-bar off|on|activity` writes the `statusbar` key; without it the key
is left out and the bar is on, where the board can hold 50 Hz with it. `--control-password-file FILE` switches the
control port on from the start, and `--control-firmware` makes a development
card (see [docs/development.md](development.md)). `--control-evict-seconds N`
(needs `--control-password-file`) sets how long a connection must be quiet before a new client may make it
leave when all four slots are held (5 to 3600, default 30).

`config.txt` sets `temp_soft_limit=70` for the 3B+, which the firmware would
otherwise hold at 1.2 GHz from 60 C, and `cmdline.txt` sets `socmaxtemp=78`,
the temperature above which the kernel drops the ARM to its minimum clock
(Circle's default is 60 C and its limit 78 C). The Pi 4 and Pi 5 firmware
throttle from 80 C, so the kernel's own step comes first.

A hot board costs speed, not accuracy. A field needs about a third of its
20 ms and core 0 sleeps for the rest. Sleeping is not expected to cool a hot
board by itself: WFI gates the core's clock, but the Cortex-A72 cluster stays
powered, and power falls mainly with the ARM clock and voltage. Whether the
sleep lowers the temperature has not been measured on a Pi. Cores 1 to 3 are
parked in WFI until they have a job; once running, only a start-up or shutdown
step touches a core that has no worker. A Tube coprocessor on core 1 adds
heat. Without a heatsink, a Pi 4 with a Tube can still reach the limit. When
the ARM is held below its top clock, the 5-second log line
says `(throttled)`, the status bar shows `THR`, `machine info` on the control
port reports `throttled=1`, and a notice says "CPU throttled at N C" once
for each episode. At the minimum clock a field takes about twice as long and
a heavy machine can fall below 50 Hz. If that happens, fit a heatsink or a
fan, or open the case; the clock returns to maximum 3 C below the limit. `socmaxtemp` is written
only to newly built cards; an existing card keeps the value in its
`cmdline.txt` until the file is edited or the card rebuilt.

The firmware's own flags are also read once a window. Under-voltage shows
`LOW V` on the status bar; under-voltage, a capped clock, firmware throttling
and the soft temperature limit are each logged once when they start, and again
if they clear and return. `health` reports the raw flags as `throttled=0xN`
and the clock as `clock_mhz`. The cost table judges the options against the
highest clock the firmware allows, capped at the board family's stock clock,
which is what the option costs were measured at. A raised Pi clock gives
headroom, not more options; a firmware ceiling below stock counts for less.
Thermal throttling does not lower the budget.

A fan can be switched by a GPIO pin. Set `fan_pin = N` in `acorn.ini` (BCM
number, not header position; `fan_pin = off` is the default), or give
`--fan-pin N` to `make_card.py`; the menu's Display and remote page has "Fan pin" (used
from the next start) and "Fan on at". The fan runs from the moment the
settings are read until the first temperature reading, runs whenever a
reading fails, comes on at `fan_on` (60 C) and goes off at `fan_off` (50 C),
which must be lower. `fan_active = low` is for a fan that runs on a low level.
The log says "fan: on at boot", "fan: on at N C" and "fan: off at N C",
`machine info` has `fan=on`, `off` or `none`, and the menu's board line shows
the clock, temperature and fan. Pins accepted on a Pi 3 or Pi 4: 4, 5, 6, 12,
13, 14 and 16 to 27. Refused: 0 and 1 (HAT ID), 2 and 3 (I2C), 7 to 11
(SPI) and 15 (serial receive). The official Pi 4 case fan is on GPIO 14, and
the Geekworm NASPi (X-C1 board) fan on GPIO 18; the X-C1's power button is
read by the case settings below. Only 20 to 27
are free of DPI video; 4 to 6, 12, 13 and 16 to 19 carry its data, so a build
that drives a DPI display and a fan needs a pin from 20 to 27
(`docs/hardware-design-notes.md`, section 7). On a Pi 5 or Pi 500 only pin 45,
the fan header, is accepted, driven active low as Circle does; that has not been
tried on a Pi 5. The core 0 sleep needs a wake timer; on the Pi 5 it is the
ARM virtual counter's interrupt, which has not been tried on that board. If
the start-up test finds it dead, core 0 sleeps only on waits over 10 ms and
`idle` falls. The fan runs on or off only; there is no PWM. This is separate
from the clock protection, which stays in force at `socmaxtemp`.

### Pi clock

The Pi clock is the board's own ARM clock, set in `config.txt` when the card is
made. It is separate from the CPU overclock, which speeds up the emulated 6502.
The default is `standard`, which writes nothing.

> ## WARNING: RAISING THE PI CLOCK IS AT YOUR OWN RISK
>
> **It runs the board faster than its rated speed. It can make the board crash,
> corrupt the card, shorten the life of the board or damage it. It needs
> adequate cooling and a good power supply. Any damage or loss is your own
> responsibility; this project accepts none.** Raspberry Pi may treat a raised
> clock as a change that affects the warranty.

`make_card.py --pi-clock mild|medium|high` writes the lines below into the
section of each board the card carries, so one card still boots every board at
that board's own step. Without `--pi-clock-risk-accepted` the builder prints the
warning and asks for the word `OVERCLOCK` to be typed; with `--no-prompt` it
refuses. `--yes` confirms the device write only and is not an acceptance. A
board with no entry for a step uses its highest one.

| Board | mild | medium | high |
| --- | --- | --- | --- |
| Pi 3B+ | 1450 MHz, `over_voltage=2` | 1500 MHz, `over_voltage=4` | as medium |
| Pi 4B | `arm_boost=1` (1800 MHz; no effect before board revision 1.4) | 1900 MHz, `over_voltage_delta=25000` | 2000 MHz, `over_voltage_delta=50000` |
| Pi 400 | 1900 MHz, `over_voltage_delta=25000` | 2000 MHz, `over_voltage_delta=50000` | 2100 MHz, `over_voltage_delta=75000` |
| Pi 5, Pi 500 | 2600 MHz, `over_voltage_delta=30000` | 2800 MHz, `over_voltage_delta=50000` | as medium |

The Pi 3B+ and Pi 4B steps were each run for fifteen minutes under load on
2026-12-30 with no throttling ([board capabilities](boards.md)); the Pi 400 and
Pi 5 steps are untested. The Zero 2 W has no step and always runs at stock. The Pi 3B+ steps also apply
to a Pi 3A+, which shares its section. No step sets `force_turbo` or changes the firmware's temperature limit. Mild
needs a heatsink and some airflow. Medium needs a fan. High needs a fan with
real airflow and a 5 V 3 A supply (the official 27 W supply on a Pi 5). A step
above mild with no `--fan-pin` prints a second warning. The firmware cuts the
clock when the board is too hot or the supply sags; to undo a step, delete the
Pi clock lines from `config.txt` on the card.

The official Pi 4 case fan's control wire is on GPIO 14, the serial transmit
pin. With `fan_pin = 14` the fan wins: the serial log is switched off once the
settings are read and the pin becomes the fan output (the log stays on the card
and on the screen). Before the settings are read the pin carries the UART's
idle level, high, which runs an active-high fan and leaves an active-low one
off until then. To keep the serial log, move
the wire to another allowed pin.

### Cases

Set `case = NAME` in `acorn.ini`, give `--case NAME` to `make_card.py`, pick
the case in the installer, or use the "Case" row on the menu's Display and
remote page (used from the next start). A case preset supplies the pins of
its power button or switch, reset button, LED, power-hold output and fan, as
listed in the [Settings](#settings) table; any pin can be overridden with the
`case_*_pin` keys. The pins are read from the vendors' published scripts
(`docs/third-party.md`); real pins cannot be tested in QEMU, so every row
below is "from vendor docs, not tested on hardware" until it has been tried on
the case itself.

| Preset | Case | Power | Reset | LED | Fan | Switch |
| --- | --- | --- | --- | --- | --- | --- |
| `retroflag` | NESPi+, NESPi 4, SUPERPi, MEGAPi | GPIO 3, slide switch | GPIO 2 | GPIO 14 | none | safe shutdown on |
| `retroflag-gpi` | GPi Case | GPIO 26 | none | none | none | none |
| `geekworm-xc1` | X-C1, NASPi V2.0 | GPIO 4, by pulse width | none | none | GPIO 18 | none |
| `argon-one` | Argon ONE | not read | none | none | not driven (I2C) | none |
| `pi5` | Pi 5 fan header | firmware | none | none | pin 45 | none |
| `fan` | any fan on `fan_pin` | none | none | none | `fan_pin` | none |

On the RetroFlag cases turn the SAFE SHUTDOWN switch on the case's own board
on (they ship with it off). With it off the power switch cuts power directly
and the reset button restarts the whole Pi: no signal reaches the emulator,
and nothing is flushed first. The presets
drive the power-hold pin (GPIO 4 on RetroFlag, 27 on the GPi Case, 17 on the
X-C1) high from the start, so the case keeps power on until the emulator has
finished writing; a card built with `--case` also has the firmware drive it
from the first moment of boot, but a pin set in `acorn.ini` is driven only
once the emulator starts. The power switch moving, or a power button held for
half a second, flushes the discs, the MMB and the CMOS, unmounts the card,
shows "Safe to power off" and then releases the hold pin so the case cuts
power. The X-C1 cuts power when GPIO 17 falls after its button asked for a shutdown,
which the emulator does about 5 s after the card is unmounted, as a halting
board would. Its button is read by pulse width. A press of a second or two
sends a 200 to 600 ms pulse: a power-on reset of the emulated machine, which
the emulator answers by dropping GPIO 17 for a second so the board reads its
button again. A press of three seconds or more is the shutdown. A tap sends
nothing. GPIO 27 is the board's software button: it is held high for 4 s only
when the shutdown was asked for over the control port. The X-C1 button was
checked on a NASPi V2.0; the RetroFlag preset follows the vendor's script and
has not been run with the switch on. If the card is still busy after 10 s the hold pin stays up and the
screen says "Card busy". A short press of the reset button is BREAK and one
held for a second is a power-on reset; `case_reset_short` and
`case_reset_long` change that. The LED is on while running and flashes while
the card is busy. The RetroFlag LED is on GPIO 14, the serial transmit pin, so
the serial log is switched off. The Pi 5 and Pi 500 power buttons are handled
by the firmware and need no setting. Not supported: the Argon ONE's button (its pulses are 20 to 50 ms), its I2C fan
and its shutdown signal. The control port's `case press` and `case release`
(`docs/control.md`) test the settings without the case.

At a terminal, with none of `--machine`, `--remote`, `--config`, the network
options (`--remote-password`, `--remote-password-file`, `--hostname`, `--ip`, `--ntp`, `--ntp-server`, `--timezone` and so on) or the Wi-Fi
options (`--wifi-ssid`, `--wifi-pass`, `--wifi-pass-file`, `--wifi-country`)
given, the
writer asks which machine the card starts (only machines whose ROMs are
present are offered; Model B by default), whether the VNC remote display
starts at boot (yes by default), and if so an optional password (1 to 8
characters; without one anyone on the network can connect), the hostname
(`acorn`) and whether to use Wi-Fi, and if so the network name, the
passphrase and the country code. The answers go into `config/acorn.ini`; the
Wi-Fi network goes into `config/wpa_supplicant.conf` as a key hash, never the
passphrase, with the chip's firmware under `firmware/`. If the firmware cannot
be fetched, the card is still built, with a note, and works over Ethernet; on
the Pi a Wi-Fi link shows "Wi-Fi: no firmware on the card". `--no-prompt` skips the questions, and
nothing is asked when input or output is not a terminal. A card
that will serve the remote display without a password gets a warning, asked or
not; the display is on unless `--remote off` or the configuration says otherwise.

`--device` only accepts a whole, unmounted, removable disk of at most 256 GB;
`--force-large` lifts the limit.
It checks the disk, asks the questions, then names the disk and asks you to
type `yes` before anything is built, so nothing long runs before the card is
agreed; `--yes` skips that. The build runs as you, so nothing under `build/`
becomes root's; sudo is asked for only when the card is written, which
`--write-image IMAGE --device DEV` does alone for an image already built. It
checks the disk again just before writing, then verifies what it wrote. On
other
systems write `build/acorn-card.img` with Raspberry Pi Imager (custom image)
or balenaEtcher.

Other options: `--image FILE` and `--size-mb N` set the image path and size,
`--net-wait [SECONDS]` holds the start until the network is up (1 to 120,
default 20), `--fan-on C` and `--fan-off C` set the fan's temperatures (with
`--fan-pin`), and `--wifi-firmware DIR` names the folder for the Wi-Fi
firmware.

## Graphical installer

`installer/acorn-pi-installer` (or `make installer`) is a small GTK 4 window
for the same job, one question at a time: the machine that starts at boot
(only machines whose ROMs are present), the remote display, the control port
(off unless wanted: password, firmware commands, and how long a quiet connection
is kept when the port is full), the optional
parts, the network (Ethernet or Wi-Fi), the ROMs, the MMB disc collection and an optional boot disc
(`--boot-disc`; not remembered between runs), and the card. A summary
follows, then the build with its log and the result. Back and Next are on every
page; Next stays off until the page is valid and says why. Enter is Next and
Escape is Back. The last answers are remembered, except passwords and the card.

![The machine page](images/installer-machine.png)

Disks that cannot be written are listed under "Not offered" with the reason and
cannot be chosen, and the card can be left alone by saving an image file
instead. The optional parts page offers what cannot be shipped: the MasterSD
ROM, built from the pinned MMFS source. It shows the licence and where the
source comes from, and nothing is downloaded unless it is switched on.

![The optional parts page](images/installer-parts.png)

![The network page](images/installer-network.png)

Before writing, the window names the disk, its size and its model and asks for
confirmation. The build runs as you; only the write runs as root, through
`pkexec` and a small helper that makes the same checks as `--device` and then
verifies the card. See [docs/installer.md](installer.md). `make
install-installer` adds a launcher entry for your user. It needs `python3-gi`,
GTK 4 and libadwaita.

![The confirmation before a card is erased](images/installer-confirm.png)

## First boot

1. Find the card with `tools/make_card.py --list`, then build and write it:
   `tools/make_card.py --device /dev/sdX` (not under sudo; it asks for your
   password when it writes). If the desktop has mounted the card, unmount it
   as the message says, and eject it after the write.
2. Choose the network. With the Wi-Fi answer left at no, the Pi uses its
   Ethernet cable. Answering yes sets `link = auto` with a network on the
   card, which uses Wi-Fi even with the cable in; a wrong passphrase does
   not fall back to the cable (`--link ethernet` forces the cable). The
   network must be WPA2-PSK, 2.4 or 5 GHz; not WPA3-only, and not one that
   requires protected management frames.
3. Connect a display to HDMI0, the socket beside the USB-C power input, and
   power up. `config.txt` asks for 720p50 (`hdmi_group=1`, `hdmi_mode=19`) on
   every board; a TV takes that, some PC monitors show nothing, and then those
   two lines in `config.txt` can go.
4. The owl boot screen shows for at least four seconds, then the machine
   starts. To use the remote display, point a VNC viewer at
   `<hostname>.local:5900` (`acorn.local` by default), or at the address in the
   router's lease list (host `acorn`), or at the one the menu shows on the
   Display and remote page. Enter the password if you set one.
5. F11 opens the menu; it needs a USB keyboard, which on the Pi 500 is
   behind its RP1 USB controller (untested).

A Pi with no cable and no Wi-Fi network still boots; the remote display
starts when the link comes up.

## MMFS

MMFS 1.60 (Martin Mather's MMC filing system) reads discs from a `BEEB.MMB`
container through the user port, as on real hardware. Use the user-port
builds from the release, `MMFS/U/MMFS.rom` for the Model B and B+ and
`MMFS/U/MAMMFS.rom` for the Master 128; the other builds drive different
interfaces. Put them on the card as `MMFS.ROM` and `MAMMFS.ROM` (the asset
index finds them in an unpacked release) and in a sideways slot of the
machine, as with any ROM:

```
mmb = software/mmc/BEEB.MMB
mmb_protect = 0

[modelb]
system_rom = OS12.ROM
font_rom = SAA5050.ROM
slot15 = BASIC2.ROM
slot14 = DNFS.ROM
slot13 = MMFS.ROM
```

The machine boots to DFS and `*MMFS` selects the card; `*DISC` goes back to
the disc drives. MMFS in a slot above DFS would be the filing system at boot
but would also take `*DISC`, `*DISK` and `*DRIVE`, leaving disc images in the
drives unreadable. On the Master 128 the DFS in the system ROM is above slot
8, where `MAMMFS.ROM` goes, so it works the same way.
The menu's Storage, MMC card page browses the SD card for a file ending `.MMB` with
"Attach MMB container" (Delete takes the card out), and "Write protect" stops MMFS writing; both
take effect with "Apply and reset". `tools/make_card.py` writes all of the
above for `mmc/BEEB.MMB`, or `--mmb FILE` for another container.

The Electron's user port is on the AP5. Use `MMFS/U/EMMFS.rom`, put it on the
card as `EMMFS.ROM` and set `[electron]` to `slot4 = EMMFS.ROM` and
`plus1 = on` and `ap5 = on`; `make_card.py` writes that section when `ELECTRON.ROM` and
`EMMFS.ROM` are present.

The file is fixed in size and never loaded whole. The Pi reads the 8 KB
header and each 200 KB disc the first time MMFS touches it, on the second
core, so the machine keeps its 50 Hz while MMFS waits for the data, and keeps
up to twelve in memory. A file on a protected card is opened read-only.

Changes reach the SD card about two seconds after the last write to a disc,
the changed 512-byte blocks only, and sooner when you open the menu or reset.
Switching the Pi off before then loses the last save. If a write fails the
card row of the menu shows "NOT SAVED", the log names it, and the Pi keeps
trying. A card that cannot be saved stays in place until it can be.
`tools/make_mmb.py` builds a container from `.ssd` images; it will not
replace an existing file without `--force`.

`tools/make_ssd.py FOLDER OUT.ssd [--title T] [--boot none|load|run|exec]`
writes one 80-track DFS disc from a folder. Each file becomes `$.NAME`; a
`NAME.inf` beside it (`$.HELLO FF1900 FF1900`) gives the directory letter and
the load and execute addresses, and without one a file loads and runs at
&1900. A name over 7 characters, a directory of more than one character, a
title over 12 characters, a duplicate name (case ignored) and more than 31
files are refused with a message. The catalogue lists the last file saved
first, as Acorn DFS does. A file called `!BOOT` sets the boot option to
`*EXEC` (3) unless `--boot` says otherwise.

## Machines and the menu

Four machines run: the BBC Model B, the default, the B+ 64K, the Master 128
and the Electron. All run on the PC and in the Pi image, where the run-time
menu switches between them.

- The CPU is the vendored qe6502 core, an NMOS 6502 for the Model B and B+
  and a 65C12 for the Master. The real MOS 1.20, MOS 2.00 and MOS 3.20 boot
  to the BASIC prompt. `make cpu-tests` runs Dormann's tests and
  vendored Harte vectors on each CPU model; `docs/cpu-accuracy.md` lists what is
  cycle-exact. Accesses to the 1 MHz devices hold the 2 MHz bus to the next
  1 MHz edge, as on the real machines.
- The CRTC and Video ULA drive a field renderer that draws every screen mode,
  MODE 7 through an SAA5050 model. A 6845 line counter model times the
  vertical sync interrupt and applies palette, Video ULA, CRTC and screen
  wrap writes at the character where they land, so raster palette splits,
  mode splits, vertical rupture, interlace and display delay (not
  in teletext) draw as on the machine; a field with no such write takes the
  whole-field path at no extra cost. The Electron draws a byte at a time as
  the beam moves. Not exact:
  horizontal sync position, sub-character timing, CPU writes to screen RAM
  during a field, the light pen and Electron changes within a byte.
- The System VIA carries the keyboard matrix. On the Pi a USB keyboard types
  on it, mapped by position on a UK layout. With `key_ghosting = on`, three
  keys held at three corners of a rectangle in the matrix make the fourth
  corner read as pressed, as on the real machine (see below).
- Every sideways slot takes a ROM or RAM, and cartridge ROMs and the ROM
  filing system work.
- Cassette tapes load and save on all four machines; see
  [Cassette tapes](#cassette-tapes).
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
  ADFS 2.03 on .adf, .adm and .adl, saving, cataloguing and loading.
- The Electron has OS 1.00 and BASIC 2 booting, with the ULA's modes 0 to
  6, the RAM contention that slows the CPU, its keyboard, interrupts and
  one-channel sound. Put the 32 KB OS and BASIC image on the card as
  `ELECTRON.ROM` and choose "Acorn Electron" in the menu. The Plus 3's
  WD1770 runs ADFS on .adf, .adm and .adl images. The Plus 1 gives
  the analogue joystick ADC, the printer port and two cartridge sockets.
  The Slogger Master RAM Board (normal, turbo and 64K shadow) and the OSTC
  give 2 MHz RAM as the real boards do; "Unrestricted 2 MHz" in the menu is not real
  hardware. The AP5 gives a 6522 VIA at `&FCB0` with a user port, where the
  SD card runs the "U" build of MMFS (`plus1 = on` and `ap5 = on`, MMFS in a sideways slot).
  Its Tube connector and the 1 MHz bus are described under
  [Expansions](#expansions).
- The three BBC models have the SN76489 sound chip on the System VIA, producing 48
  kHz audio, 960 samples a field.
- On the Pi the machine runs in real time from ROMs on the SD card, drawn to
  the screen with its sound on HDMI, and disc images on the card are written
  back after changes. QEMU has no HDMI audio, so it runs silent there.
- F11 opens the run-time menu over the paused machine. It picks the machine
  and its ROM and RAM slots, browses the SD card for disc images and an MMB
  file, sets write protect, fits a Tube second processor and 1 MHz bus devices,
  turns on the Electron's expansions and turbo boards, presses BREAK or powers
  the machine off and on, turns the frame
  rate counter and the remote display on and off, and saves the settings to
  `config/acorn.ini`. These sit on pages under the main menu: Machine, Storage,
  Memory and ROMs, Internal upgrades (not on the Master 128), Expansions, Reset,
  Speed, Display and remote, Joysticks, and Settings
  management, which saves the settings, loads the saved ones again, or
  restores the defaults on a second Enter and keeps the network settings. Save
  shows "Saving" while the card takes the file, then "Saved" or the reason it
  failed. It looks and works like the VICE text menu: a title
  bar, a blue cursor bar, `->` on rows that open a page, a tick or an empty
  box on switches. Up and Down move and wrap, a letter jumps to the next row
  that starts with it, Enter or Right opens a row or flips a switch, Left or
  Backspace or Esc goes up a page on every page, Esc on the main page and
  F11 anywhere close the menu. If a machine change is waiting for a reset
  (a different machine, a Tube, a ROM or a MMB), closing asks "Apply and
  reset", "Keep for later" or "Discard"; Keep leaves it waiting, shown as
  "(changes waiting)" on Reset, until the menu is opened again. The key that
  closes the menu is not passed to the machine, on USB or the remote display. A keyboard with no
  F11, such as a real BBC or Electron keyboard, uses Alt+M or holds BREAK
  for two seconds, which opens the menu and, held again, closes it. BREAK
  holds the machine still while it is down: a short press resets it on
  release (SHIFT+BREAK and CTRL+BREAK work), a two second hold resets
  nothing. Pause is BREAK too. Errors and notices
  appear in a framed box that any key dismisses. Under Memory and ROMs the menu
  scans the card (the `roms` folder, or the one `rom_folder` names in
  `config/acorn.ini`, and the folders below it, the card's root
  and the folders of the configured ROMs) and lists the system, character and
  sideways ROM images it finds by their titles. `roms/INDEX.TXT`, which the
  card builder writes, holds what is known about each ROM, so only files not in
  it are read; the Pi rewrites it when it finds new ones. Long scans show a
  status line that counts files and says keys are ignored until it ends, and
  keep the remote display served; "Sideways ROMs/RAM" shows what
  each slot holds and which slots take a ROM, RAM or neither. "Insert a
  ROM" picks a detected sideways ROM first and then asks which slot to put it
  in, showing what each slot would replace and greying the slots the ROM cannot
  take (the B+'s slot 15 holds BASIC in its 32 KB system ROM, and a 32 KB
  cartridge image needs the lower slot of a pair). Only ROMs known to work on the
  machine being edited are offered: a ROM is known by its SHA-256 in a
  built-in catalogue, or by the folder it sits in (`BBC B`, `BBC B+`,
  `BBC Master`, `BBC Master Compact`, `Electron`, `BBC B+ and Master`,
  `BBC Shared`, `ALL`, `Atom`). Other ROMs are listed greyed under "Unknown
  ROMs", cannot be chosen, and a configured ROM that does not suit the
  machine is marked "not for" it and stops Apply and reset. "Main RAM" shows each machine's
  memory and the Electron's speed-up board. The Model B can be 16K (the
  upper half of its RAM mirrors the lower, as on the real board) or 32K, and
  the B+ 64K or a B+128, which adds sideways RAM in banks 0, 1, 12 and 13
  (`ram = 16` in `config/acorn.ini`).
  Sideways RAM boards for the Model B and B+ (Solidisk SWR 16K to 128K,
  Ramamp, ATPL Sidewise, the Watford ROM boards, Peartree MR3000, MR4200
  and MR4300) are fitted with `board1` to `board4` keys, with `,wp` for a
  write-protect link. Boards with a battery keep their banks over a cold
  reset. A board that does not suit the machine or clashes with another is
  left out with a note. The Watford 32K RAM card, Aries B20, Memex B20 and
  Raven-20 replace the Model B's RAM from &3000 (the Watford card can swap
  all 32K) when the program writes their switch address; the screen keeps
  reading the motherboard RAM. The Internal upgrades page of the Model B and B+
  lists the fitted boards, adds only boards that fit with the others
  already there, and sets a write-protect link or removes one. Battery-backed
  banks are read from `nvram/<model>-<banks>.bin` on the card when the machine
  is built (one file for each set of banks, so changing the board never loads
  another board's contents) and written back about two seconds after they
  change, and when the menu resets or applies.
  The Electron with its Plus 1 has two cartridge sockets, front (banks 2 and
  3) and rear (0 and 1), on the same page: a ROM cartridge (its image is the
  `cart1_rom` or `cart2_rom` setting, or the ROM image row on its page), Ramtop EMRAM32, ARA III Just RAM or
  Retro Hardware ABR, whose banks keep their contents in `nvram/electron-<banks>.bin`
  and lock and unlock through &FCDC to &FCDF; a power cycle clears the locks.
  A ROM already put in one of those banks is left out, and the sideways ROM
  lists offer banks 0 to 3 only where a cartridge is fitted.
  The Ramtop ElkSD Plus 1 cartridge (ROM image from `cart1_rom` or `cart2_rom`)
  keeps the ROM in its first bank with RAM from &B600 up, 16 KB of RAM in the
  second and an SD card on the same SPI engine as the ElkSD128; only one fits.
  The Master 128 has the same two cartridges in its slots 1 (banks 0 and 1)
  and 2 (banks 2 and 3), with no Plus 1 needed; its battery-backed banks are
  kept in `nvram/master128-<banks>.bin`. The Ramtop MasterSD (revision 2) is 16 KB
  of RAM with an SD interface at &FC80 and &FC81. Its MMFS is the sideways RAM
  build, which keeps its workspace in its own bank, so the image from
  `cart1_rom` or `cart2_rom` is loaded into the RAM and put back by a cold
  reset; without one the bank is plain RAM. The card is the MMB image of the Expansions page.
  What the Master's cartridges leave out is under
  [What each board leaves out](#what-each-board-leaves-out).
  The Electron's Expansions page also fits a Ramtop ElkSD64 (not with the Plus 1, AP5 or First Byte):
  32 KB of RAM in banks 12 and 13 and an SD card on &FC71 and &FC72, backed
  by the same card image as the AP5's user port. Its flash ROMs go in banks 14
  and 15 like any other ROM. The ElkSD128 (one or the other) has 128 KB of
  RAM in banks 0 to 7 and a byte-wide SPI engine at &FC80 to &FC81; banks 6 and
  7 lock through &FC82, and the Plus 1's joystick ADC answers idle.

### Applying changes

The menu edits a copy of the settings. Disc and tape changes and the display
options take effect as you make them. A change to the machine, its ROMs and
RAM, the expansions, the Tube or the 1 MHz bus waits until Reset, "Apply and
reset" builds the machine again with it. Apply refuses a ROM that does not
suit the machine and says which.

Left goes up a page and never changes a switch; on the main page it closes the
menu. Esc goes up a page too, and on the main page it closes the menu, asking
first when a machine change is waiting. F11 closes the menu from any page.
"Save settings" writes what the menu shows,
waiting changes included, so a saved file can hold a machine that is not
running yet.

### Track images

`.hfe` and `.fsd` files go in the drives like sector images and give their own
size and sides. The floppy chips read them track by track, so discs with
deleted data, bad CRCs, duplicate sector numbers, sectors whose length differs
from their header and fuzzy bytes behave as the originals do, and a program
can format a disc to any layout the chip can write (the 8271 and 1770
format, read address, read track and write track commands all work).

- `.hfe` (HxC floppy emulator, versions 1 and 3) is read and written. Only
  250 kbit/s tracks are read (a high density file is refused); version 3 opcodes set the index point, skip bits
  and mark weak bytes, and a bit rate change is ignored. A track a program
  writes is stored back into the file.
- `.fsd` is read only; the drive reads as write protected. Its error bytes
  give deleted marks, bad CRCs, short sectors and unreadable tracks, and the
  two discs that rely on fuzzy sectors read them as fuzzy.
- A sector image (`.ssd`, `.dsd`, `.adf`, `.adm`, `.adl`) stays a sector file
  while what is written fits it. If a program writes a track the image cannot
  hold (another sector count or size, a deleted mark, a bad CRC) the original
  file is saved with the writes made before it and then left alone, and the
  disc continues as an HFE file beside it, named after it with `.hfe` (or
  `-1.hfe`, `-2.hfe` and so on if that name is taken, so no other file is
  overwritten). The configuration still names the original; choose the HFE file
  from the menu to use the track image after a restart. With no spare memory
  for the track image, a write that needs one fails with a write fault, or
  with a write protect result on the 8271, and the disc keeps what it had.
- Changing a disc (the menu, the control port, a write-protect change) leaves
  the drive not ready for one second, as a real swap does, and the 8271
  reports the change to the next program that asks. DFS only notices a new
  disc by that, so it would otherwise go on listing the old catalogue. Nothing read from the old disc is kept, and a write in
  progress is dropped, never stored on the new disc.
- Sync, gap 2, gap 3 and gap 5 lengths in a format command are not
  reproduced; only the gap after the index is, so a disc that depends on gap
  sizes is not recreated by formatting.
- Weak and fuzzy bytes, and address or data marks that follow a gap with no
  sync bytes in front of them, are only recognised when a run of zero bytes
  precedes the mark; a protected disc that relies on anything else reads as
  plain data.
- SCP and KryoFlux flux files are not read.

### Booting a disc

SHIFT+BREAK boots the disc in drive 0 on the real machines, and the emulator
does the same on every machine and filing system. `autoboot = on` (in the
global part of `config/acorn.ini`, or in a machine's section to override it
for that machine; off by default) boots the disc in drive 0 at power-on and
when the machine is changed from the menu; with an MMB attached and no floppy in drive 0, or one that no fitted filing system reads, it boots the MMB's disc 0. The control port's `boot` and
`disc insert DRIVE PATH boot` do it on demand, and `reset shift` is the same
hold with no checks on the disc. On the menu's Storage, Disc drives page, under
"Disc drive 0", "Attach and boot disc" browses for an image, puts it in the
drive and boots it, and "Auto-boot at power-on" switches the setting for the
machine being edited.

SHIFT is held until the filing system has started on the disc, then released
after a field or two, so keys the user types afterwards are their own and a
key already held stays held. The Master 128 and B+ also hold `D` or `A` so a
DFS or an ADFS image is read by the filing system that can read it.

| Machine | .ssd, .dsd | .adf, .adl, .adm |
| --- | --- | --- |
| Model B | SHIFT | cannot: no 1770, refused when the disc is inserted |
| B+, Master 128 | SHIFT and `D` | SHIFT and `A` |
| Electron with the Plus 3 | SHIFT and `D` | SHIFT |
| Model B with an MMB and no floppy in drive 0 | SHIFT: MMFS boots the MMB's disc 0 | |

A disc whose boot option is 0 has no `!BOOT` action, so SHIFT+BREAK would
only show the catalogue: the boot is refused with a notice ("Disc has no boot
option: set `*OPT 4,n`") and the machine starts normally. An ADFS image in the
new (E) map has no boot option the emulator can read, so it is booted and left
to the filing system. A machine with no disc interface, or a Master
cartridge, has nothing to boot. With several filing system ROMs fitted the
ROM order still decides who answers SHIFT+BREAK on a Model B.

The boot is refused with a notice ("No filing system ROM fitted for this
disc") when no sideways ROM that reads the image is fitted, judged by the ROM
titles: a DFS, DNFS or MMFS title for an `.ssd`, ADFS for an `.adf`, MMFS for
an MMB. The scenarios cover the Model B, B+ and Master 128 with DFS, the Master
128 and the Electron Plus 3 with ADFS, and the MMB. The Electron with a DFS
image and the B+ with an ADFS image use the same held keys. The Electron's DFS
runs from the Plus 3's DFS ROM (see the Electron paragraph under the
configuration file) and is tested with the private ROM only.

### Cassette tapes

All four machines load tapes from UEF (plain or gzip), CSW and WAV files and
save to a UEF. The BBC family loads at 1200 and 300 baud through the serial
ULA and ACIA with carrier detect and motor control. The Electron's ULA is
fixed at 1200 baud. A WAV is a recording of a real tape, decoded as it plays
from the card and tolerant of level, polarity and offset.

On the Cassette tape page under Storage, Insert tape image inserts an image from the file
browser, which lists `.uef`, `.csw`, `.wav` and `.cass` files, usually from
`software/tapes/`. It also ejects the tape, rewinds it, shows the position as
time and block, and makes a new blank tape, the next free `TAPEnnn.UEF` in
`software/tapes/`. `tape = path` in `acorn.ini` keeps the choice between runs,
and a machine that is applied starts with the tape in the deck.

`SAVE` and `*SPOOL` append to the inserted UEF two seconds after the motor
stops. The write goes through a temporary file, so a failed write leaves the
old tape. Nothing is saved when no tape is in, when the file is read-only, or
when the tape is a CSW or WAV.

Saves go to a UEF only and are appended, never written over earlier blocks;
the Electron is fixed at 1200 baud; there is no fast loading. The chunks read
are listed in [tapes.md](tapes.md).

### Joysticks

USB gamepads (the PS3, PS4, Xbox 360 and One, 8BitDo and Switch Pro drivers,
and any generic HID pad, whose first ten buttons are read as A, B, X, Y, LB,
RB, Back, Start, L3 and R3 and whose hat switch is the d-pad) drive the BBC's analogue port and the Electron's Plus 1 or
First Byte interface. A port takes its stick from a pad, from the keyboard, or
from nothing. Nothing here has been tried on real hardware: no pad has been
connected to a Pi, and QEMU has no gamepad to plug in.

A conversion takes 4 ms for 8 bits and 10 ms for 12.

A stick pushed right or down reads high on the BBC (as in b-em) and low on the
Electron's Plus 1 (as in Elkulator), so the same pad direction gives opposite
ADVAL values on the two machines. Both emulators play real software, but
neither polarity has been checked against hardware. The inversion settings
below turn either one round.

A digital joystick on the BBC user port is not emulated.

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

Key ghosting is a global `key_ghosting = on` or `off`, off by default. The
BBC and Electron keyboards have no diodes in their matrix, so three keys held
at three corners of a rectangle make the fourth corner read as pressed. Off,
a USB keyboard's chords never type a key that is not held. On the BBC, SHIFT
and CTRL have wires of their own and never ghost. On the Electron a longer
chain of held keys through several columns conducts the same way.

The Joysticks page of the F11 menu sets all of this and applies it at once:
the source of each port, the pad stick, the dead zone, the four inversions,
the two fire buttons, the six keyboard-joystick keys and, on a sub-page, the
key each pad button presses. Enter steps a row to its next value (the menu has
no left and right to adjust with). The foot of the page shows each pad's
sticks and buttons as they are now.

A pad also drives the menu, so the emulator is usable with no keyboard: Start
opens and closes it, the d-pad or the left stick steers (a held direction
repeats after 0.4 s and then every 0.1 s), A is Enter and B is Back. Pages
that take typed text, such as the control port password, still need a
keyboard.

The control port's `joy PORT X Y BUTTONS` command drives a port with a stick
(see `docs/control.md`), for tests and for the hardware suite. A port on
`auto` follows it once a client has used it, and `joy PORT off` hands the
port back.

## Expansions

The Expansions page of the menu lists what plugs in from outside: the
Electron's edge devices and the Plus 1's cartridges, the Master's cartridges,
and on every machine a Tube coprocessor page and a 1 MHz bus page. Choices are made on the page and applied with
Reset, "Apply and reset".

### Where things are in the menu

Each page holds one kind of thing and each setting is on one page. Internal
upgrades holds what is inside the case: the Model B and B+'s RAM boards, and
the Electron's turbo board (Slogger Master RAM Board or OSTC, one at a time)
and the 2 MHz option. Expansions holds what plugs in from outside: on the
Electron the edge devices (Plus 1, Plus 3, AP5, First Byte, ElkSD64 and
ElkSD128), the Plus 1's cartridges, and the Tube and 1 MHz bus pages (greyed
until the AP5 is fitted); on the Master 128 the cartridge slots, the Tube and
the 1 MHz bus. Storage holds the Disc drives page (drives 0 and 1), the MMC card, the Cassette
tape and Hard disc images, so a disc is reached one way only.

### What fits with what

Each expansion states where it plugs in, and a row that cannot be chosen is
greyed with the reason. Choosing one never removes another. On the Electron:

| Device | Plugs into | Not with |
| --- | --- | --- |
| Plus 1, Plus 3 | the rear expansion edge | |
| AP5 | the rear expansion edge | needs a cartridge slot, which the Plus 1 provides; not with ElkSD64 or ElkSD128 |
| First Byte joystick interface | the edge | Plus 3 (both answer at &FCC0), Ramtop ElkSD64, Ramtop ElkSD128 |
| Ramtop ElkSD64 | the edge | Plus 1 (it answers at &FC71 and &FC72), AP5, First Byte, ElkSD128 |
| Ramtop ElkSD128 | the edge | Plus 1, Plus 3, AP5, First Byte, ElkSD64 |
| ROM and RAM cartridges, ElkSD Plus 1 | the Plus 1's two sockets | needs the Plus 1; the ElkSD Plus 1 once |
| Tube, JIM RAM, Music 5000, BeebSID, hard disc adapter | the AP5's ports | need the AP5 |
| Slogger Master RAM Board, OSTC | inside the case | each other |

The Plus 3 passes the edge through, so a Plus 1 or an ElkSD64 can sit with it.
The Ramtop cards plug straight into the edge and pass nothing on, so they
take no other edge device but that. The AP5 plugs into a cartridge slot, so it is greyed until the Plus 1 is fitted, and the
Plus 1 stays while the AP5 is on. The pairs the hardware descriptions do
not settle (Plus 3 with Plus 1, Plus 1 with AP5, ElkSD64 with Plus 3) are
allowed because nothing in the machine's address decode clashes; the Ramtop
cards with the AP5 or First Byte interface are refused on the same
description of how they connect, though the decode would allow them.

When `acorn.ini` asks for a set that does not fit together, whatever order
its lines are in, the loader keeps items in this order: Plus 1, Plus 3, AP5,
First Byte interface, the Ramtop cards, the boards and add-ons, then the
cartridges by socket. An item that needs one that is not there (the AP5 needs a cartridge slot), or cannot
share with one already kept, is left out and the problems list says why, for
example "Ramtop ElkSD64: uses the expansion edge: remove the Plus 1". The
control port's `config set` refuses the same changes with the same words, and
leaves the settings as they were.

### Tube second processor

The Tube coprocessor group lists None and then each processor that suits the
machine and that the board can run and still make every 20 ms field.

| Processor | Machines | Client ROM |
| --- | --- | --- |
| 65C02, 3 MHz or 8 MHz | all four | the 6502 client |
| 65C102, 4 MHz | Master 128 | the 6502 client |
| Z80, 6 MHz | all four | the Z80 client |
| 6809, 2 MHz | all four | the 6809 client |
| ARM2, 8 MHz | all four | the ARM client |
| 80186, 10 MHz | Master 128 | the 80186 client |

The client ROM row chooses which ROM the processor boots. The list holds the
ROMs the scan recognises as Tube client ROMs, which it shows as "Tube Z80
client" and the like; `tools/make_card.py` unpacks MAME's `bbc_tube_*.zip`
sets from the ROM tree for them. A processor with no readable client ROM is
left out and the log says so. The keys are `tube`, `tube_rom`, `tube_clock`
and `tube_fit`; see [Settings](#settings).

Each machine reaches its Tube differently:

- The Master has the Tube host in its MOS. Its connector is internal unless
  "External connector" is switched on (`tube_fit = external`).
- The Model B and B+ have it in a filing system ROM, as the real machines do.
  DNFS, an Acorn 1770 DFS 2.xx and the third-party DFS ROMs the scan knows by
  hash all carry it. Acorn's ADFS 1.30 does not. The default sets already
  hold one (DNFS on the B, DFS 2.23 on the B+). With none fitted the page
  says which ROM is needed and the saved setting is kept.
- The Electron's Tube connector is at `&FCE0` to `&FCEF` and needs the AP5
  switched on and a ROM that carries the Tube host code in the Plus 1 slot
  (slot 12). The Plus 1 support ROM (RetroHardware 1.33b) is one. Without
  them the Tube is left out. Of the Z80 and 80186 client ROMs only the Z80
  1.20 and 80186 1.01 images are patched to reach `&FCE0`; other Z80 and
  80186 clients are not fitted on the Electron.

On a board with more than one core a processor that does not fit on core 0
with the machine runs on core 1; the log gives its speed and how often it fell
behind. One dim line at the foot of the group names what the board left out.
The figures are estimates for the Pi 3 and Zero 2 W (see
[Display options and boards](#display-options-and-boards)).

The 32016, 65816, PDP-11, OPC, F100 and RISC-V second processors are not
built.

### User port

The Model B, B+ and Master 128 list "AMX mouse on the user port" on the
Expansions page (`user_port = amx_mouse`). The mouse takes the port, so an
`.mmb` card on the user port is not attached while it is fitted, and the
notice says the mouse is the reason; the Master's MasterSD does not use it. The mouse reads as the AMX hardware does: each count
is a low pulse on CB1 (X) or CB2 (Y), with the direction on PB0 (high is
right) or PB2 (high is up) and the buttons on PB5 (left), PB6 (middle) and PB7
(right).

A VNC viewer's pointer drives the mouse: each picture pixel it moves is two
counts, and the first position after connecting only sets where it starts. The
buttons follow the viewer's. While the menu, the keyboard overlay or a report
is open the pointer is ignored. A USB mouse works the same way, one count per
count it reports, with its left, middle and right buttons. The control port's
`mouse` commands drive it too.

#### Using the AMX mouse ROM

Fit the AMX Mouse Support ROM (v3.31) in a free sideways slot on the
ROMs page, and set the user port to `amx_mouse`. The ROM reserves its
workspace only after a BREAK, so type:

```
*POINTER ON
```

then press BREAK. The start-up banner now reads "AMX Super Rom on" and PAGE
has risen by &100. The pointer commands work only in the two-colour modes, 0
and 4:

```
MODE 4
*MCURSOR OFF
*POINTER 80
*SHOWPOINTER
```

`*POINTER 80` selects the arrow icon and `*SHOWPOINTER` draws it. The ROM does
not follow the mouse by itself: `*MOVEPOINTER` moves the pointer to the mouse
position, so a program calls it in a loop. `*MCURSOR OFF` makes the mouse
count in graphics coordinates (0 to 1279 across, 0 to 1023 up), which
`OSWORD 64` returns: put 64 in `A%`, the address of a 7 byte block in `X%` and
`Y%`, and `CALL &FFF1`. Bytes 0 to 3 are the X and Y coordinates, and byte 6
holds the buttons in bits 7 (right), 6 (middle) and 5 (left), each clear while
its button is down. `*BUTTONS OFF` stops the buttons typing keys.

AMX Pagemaker and Stop Press come as ROMs in the same way: fit the mouse ROM,
the application's support ROM and the application. With them fitted the
start-up banner lists the ROM and the pointer draws; the application itself
loads from its disc. AMX Design is a 32 KB carrier ROM (see ROM carrier
boards below) and reaches its first screen with the mouse ROM and a mouse.

### ROM carrier boards

Some ROMs larger than 16 KB sit on a small carrier board with a PAL that
switches which 16 KB the machine sees. AMX Design and Inter-Word are 32 KB
images of this kind (the Inter-Word type). Fit the whole image in a sideways
slot with `slotN = file` or the ROM page of the menu; the emulator recognises
a known image by its size and CRC-32 and fits the carrier itself, and the
ROM list shows it once, marked `(carrier)`. Moving a slot to another ROM in
the menu drops any carrier set for it.

- The carrier types are `cciword` (32 KB: Inter-Word, AMX Design), `ccibase`
  (64 KB: Inter-Base; the 32 KB Wordwise Plus II image also uses it),
  `ccispell` (128 KB: SpellMaster, Mega3), `palqst` (32 KB: Quest Paint,
  ConQuest, PCB Designer), `palwap` (64 KB: Wapping Editor), `palted` (TED)
  `palabep` and `palabe` (the two BASIC Editors, 32 KB each) and `palmo2`
  (128 KB: Instant Mini Office II, which was sold as four 32 KB files; join
  them at offsets &18000, &10000, &8000 and &0, in file order 1 to 4, into one
  128 KB file). The parts that hold more than ROM (Trilogy, Genie, Datagem, RAMagic, DFS E00, the clock
  carriers) are not supported. The ROM list reads the first 32 KB of a file and
  names a known 64 KB or 128 KB image from that.
- `slotN_carrier = cciword` names the carrier for an image the emulator does
  not know. It is an `acorn.ini` key only: the menu has no control for it,
  and choosing another ROM in the menu drops it. Without it, an unknown image larger than 16 KB leaves the slot
  empty and the problem list says why.
- A 16 KB file that is half of a carrier ROM (the common AMX Design dump)
  is refused with the name of the whole image wanted.
- A BREAK keeps the carrier's bank, as MAME models the boards (the emulator
  restarts these ROMs from either bank); switching the machine off and on
  clears it.
- Carrier ROMs run on the Model B, B+ and Master 128. The Electron refuses them.
- Nothing is spent on this when no carrier ROM is fitted.

With a mouse fitted the machine runs each field in slices of 500 cycles, so
the mouse can take a step in every slice: about 2000 counts a second on each
axis, and the driver in the mouse ROM or program sets the pace below that.
The slicing costs about 2.6 per cent of a field, measured at the MODE 7
prompt. A board that cannot hold that beside the picture options and other
add-ons greys the row on the Expansions page ("board too slow"), and a saved
`user_port = amx_mouse` there is left out with a note.

### 1 MHz bus

The 1 MHz bus group fits devices on the FRED and JIM pages. The Electron's
bus sits behind its AP5, so the group is greyed until the AP5 is on.

- JIM RAM, None or 1, 2, 4, 8 or 16 MB (`bus_jim_ram_mb`), is paged through
  `&FCFE` and `&FCFF` into the `&FD00` window.
- BeebSID (`bus_beebsid`) puts a SID chip at `&FC20` to `&FC3F`.
- The Music 5000 synthesiser (`bus_music5000`, `music5000_gain` from 1 to
  256, 5 if left out) answers JIM pages `&30` to `&3F`, ahead of any JIM RAM.
- An ADFS hard disc is the Acorn SCSI adapter at `&FC40`. Up to eight `.dat`
  images fit (`bus_harddisc_image0` to `bus_harddisc_image7`, set from the Hard
  disc images page, which browses the card). A `.dsc` file of the same name
  gives the geometry. The images stay on the card and are read and written a
  sector at a time.
- "AP5 passes the narrow window" (Electron only, `ap5_bus = narrow`) limits
  the bus to `&FC00` to `&FC0F`, `&FC80` to `&FC8F`, `&FCA0` to `&FCAF` and
  `&FCFF`. Every device above needs other addresses, so with it set they are
  left out with a note. `wide`, the default, passes all of `&FC00` to `&FCFF`.

The sound of BeebSID and the Music 5000 is mixed with the machine's into the
stereo HDMI output. Where the Pi has a spare core the synths render on core 2,
a field behind the picture; the hard disc transfers run on core 3. The
BeebSCSI services port (VFS, LV-DOS volumes) is not built.

### What each board leaves out

An option the board cannot hold at 50 Hz is left out, and the menu names it
at the foot of the Expansions page. The saved key stays in `acorn.ini`, so
the same card works in a faster Pi. When a machine is built from the file the
log says why each add-on was left out: no client ROM, no Tube host ROM, no
AP5, not enough room on the board, or the bus could not take it.

The Master's two cartridge slots take the Retro Hardware ABR and P.R.E.S. AQR
as well as the other RAM cartridges. With IFJ set (ACCCON bit 5) FRED and JIM
go to the cartridge that ROMSEL bit 0 picks: an ABR answers its lock registers
at `&FCDC` to `&FCDF` and an AQR its page and lock registers at `&FCFC` to
`&FCFE`. With IFJ clear they stay on the 1 MHz bus, and an empty slot reads
`&FF`. The Ramtop MasterSD (revision 2) answers at `&FC80` and `&FC81`
behind the same gate; revision 1's registers are not known and are not
modelled.

The P.R.E.S. AQR has 256 KB in 16 pages of 16 KB. A write to `&FCFC` picks the
page both of its banks show, `&FCFD` unlocks writes and `&FCFE` locks them. A
power cycle clears the page register and the lock. The Retro Hardware ABR and
the AQR keep their banks in `nvram/<model>-<banks>.bin`, with the AQR's size
added to the name; the real card's battery is unconfirmed.

## Display, notices and the network

- Picture size ("Picture size" on the Display and remote page, `picture = 4:3`,
  `stretch` or `whole` in `config/acorn.ini`) sets how the picture fills the
  HDMI screen. 4:3 is the largest whole multiple of 640x512 that fits.
  Whole numbers scales each axis by its own whole multiple and so changes the
  shape. Stretch fills the screen with nearest-neighbour sampling. The remote
  display always sends the 640x532 canvas (picture and bar) and the viewer scales it.
- Display type ("Display type" on the Display and remote page, `display_type = generic`,
  `rgb_light`, `rgb_strong`, `mono_green`, `mono_amber` or `mono_white`, `generic` by
  default) says what the picture is made for. Generic is plain RGB with no processing
  and costs nothing. The monochrome types show each colour as its brightness in a
  green, amber or white phosphor, on every board, at no cost, on HDMI only (docs/display-types.md). The RGB monitor types
  add scanlines, which darken the lower half of each source line's rows
  on HDMI for a CRT look, to 3/4 or 3/8 brightness. They need at least two
  rows per scanline: a 50 Hz mode with doubled lines, or any picture at a
  scale of 2 or more. MODE 7 is drawn with two rows for each of its 250
  scanlines and the second is the dark one, so it has scanlines at 720p too.
  At one row per scanline they do nothing, and `machine info` says `scanlines_size none`.
  A stretched picture keeps the whole screen with scanlines on. Where a scanline has
  a whole number of rows, the lower half of them are dark. Otherwise each row is dimmed
  by how much of it falls in the dark half of its scanline, worked out in light as a display
  shows it, so every scanline carries the same light and no band moves down the picture. Where the screen is too short for two rows to each scanline no scanlines
  are drawn. The
  remote display is not affected.
- Speed: `overclock = 2x` up to `64x`, or `max`, in a machine's section of
  `config/acorn.ini` runs its 6502 that many times faster while video,
  timers, sound, disc and tape stay at real time and 50 Hz, like a turbo
  board. A board that cannot hold the rate beside the display options runs
  the next rate down and logs one line. `fastfwd = 2x`, `4x` or `unlimited`
  in the global part runs whole fields back to back, muted, with the display still at 50 Hz.
  Both are off by default and cost nothing when off. The Speed page of the
  menu sets them at once; Page Down held fast forwards unlimited, and Page Up
  steps the fast forward mode through off, 2x, 4x and unlimited; the mode Page Up
  leaves is saved with the next menu save.
- CPU clock ("CPU clock" on the Display and remote page, `cpu_clock = maximum` or
  `automatic` in `acorn.ini`) lets the ARM clock follow the load. In automatic
  mode each 5-second window sets the clock to the lowest 100 MHz step at which
  the busiest field would use at most 60% of its 20 ms (estimated from the
  busiest field of that window, which is high, never low) and lowers it after
  three windows in a row that allow it. A field that passes 70% of its 20 ms
  raises the clock to the maximum at once, before the window ends. A busy
  worker core (a Tube coprocessor, the Music 5000, the encoder) counts as
  load by its busy share of the window, and a Tube coprocessor that fell
  behind holds the maximum. The temperature limit still drops the clock to
  the minimum. With a fan pin set the throttle drives the fan and the clock
  stays at the maximum. The row is offered only where core 0 holds 50 Hz on
  the busiest machine. The default is
  `maximum`: the saving has not been measured on hardware, and a Model B at
  600 MHz needs about 14 ms of its 20 ms on a Pi 4, which leaves little room
  for a Tube or a viewer.
- The status bar ("Status bar" on the Display and remote page, `statusbar = on`, `off`
  or `activity`, on by default) is a row of lights along the bottom of the screen, on HDMI
  and on the remote display, in the manner of VICE. It shows the machine's
  state and no messages, as one row in the middle of the bar. First the machine: `PWR` (green), `CAPS` (red) and
  `SHFT` (amber) lamps as on the keyboard; each disc drive as `D0 T05`, the
  number and the head track, its lamp amber while the motor runs, green
  while reading and red while writing, and `D1 --` for a drive with no disc;
  `TAPE 12%` with the lamp amber and `PLAY` while the motor runs; `SD`
  (green reading, red writing); `TUBE` when a second processor is fitted (a lamp that stays dim: the
  machine does not report Tube activity); and
  `J1` and `J2`, each a cross of four squares and a fire button that light
  with the stick. Then the host: `VNC` and `CTL` lamps, lit while a viewer or
  control client is connected. These keep their places whatever their state.
  After them, only while they apply: `MUTE`, `OC 2x` while overclocked, `THR`
  while the ARM is held below its top clock because the SoC is hot, `OVR`
  while the overclock is held below the rate set because the fields ran
  late (see below), `WARP`
  while the machine runs above real time and `PAUSE` while a debugger holds it.
  Speed and frame rate are on the FPS counter, not the bar. A
  machine shows only what it has: the Electron has no shift lamp, drives
  only with a Plus 3 and sticks only with a Plus 1. A drive or card lamp
  stays on for 0.12 s after the last transfer, so a short read is seen. On a
  narrow screen the least important items go first. "Only on activity" shows
  the bar while a drive, the tape or the card is busy and for two seconds after. On HDMI the bar goes under the picture
  and moves the picture up if there is no room; a picture that fills the
  screen has no bar. On the remote display it has 20 rows of its own under the
  picture. The menu hides it and a change takes effect at once.
- A board too slow to hold 50 Hz with an option on does not use it: the
  picture falls back to 4:3, the display type to generic and the status bar to off, and one line says so in
  `ACORN.LOG` (nothing is said for the status bar on its default, on). `acorn.ini` keeps what it asked for, so the same card works in
  a faster Pi. A `host` setting judges as the board it names, so naming a
  faster one drops nothing and logs nothing. `machine info` on the control port
  gives the option in force and, when it differs, the one asked for. See
  "Display options and boards" below for which board needs what.
- `host = zero2w`, `pi3`, `pi4` or `pi5` in `config/acorn.ini` makes the
  emulator treat the board as that one when it decides which display options
  it can offer; `host = detected` drops it. It is a test setting and is not on
  any menu page; the control port sets it with `config set host`.
- The keyboard overlay ("Show keyboard" on the main menu, or Scroll Lock or
  Alt+K, on a USB keyboard or from a remote viewer; it needs no setting, and
  `keyboard =` in an older `acorn.ini` is ignored) draws the connected
  keyboard over the picture. A USB keyboard is drawn as a PC keyboard (ISO
  by default, ANSI once the keyboard has sent the US backslash and never the
  UK keys), each key with the function it has on the running machine under the
  live USB key map: BBC legends, the Electron's own subset, and the emulator's
  F11 and Scroll Lock marked as such. An ANSI board has no key for the BBC `]`
  under this map. Any key closes it and is not passed to the machine. The
  machine keeps running; the picture under the overlay is not redrawn until
  it closes. A viewer maps by character, so its keys can differ from the
  drawing.
- The boot screen is an owl with one status line under it, shown
  from the moment the screen starts until the machine runs, and for at least
  four seconds so a display has time to lock on. Console text
  while it is up (the board line, reading settings, building the machine,
  loading discs) replaces the status line. A card with no live machine, and
  any error that stops the boot, still get the plain text console. The owl
  is `src/frontend/owl.png`; replace it and build again to change the picture.
- Notices are the short messages about a remote viewer or control client
  arriving or leaving, discs and the MMC card being saved, the network
  coming up, and the like. Each belongs to a kind, and the Notices page under
  Display and remote sets each kind to Show (the line goes to ACORN.LOG and the log column on the display),
  Log (ACORN.LOG only) or Quiet (neither), as `notice.<kind> = show`, `log` or `quiet` in
  `config/acorn.ini`. Viewer, disc and network notices show by
  default; control notices are logged only; card, menu, timing, keyboard and machine notices are logged only.
  Errors are always shown. The serial console still prints every line.
- The log column is the left margin of the HDMI screen beside the picture.
  While the machine runs it lists the newest notices, wrapped to the margin,
  oldest at the top of the lines shown, in white on black above the status bar.
  It is drawn only when a line arrives or the screen was cleared, so it costs
  nothing between notices. It comes back whole after the menu, the start-up
  report or the keyboard overlay closes. A picture that fills the width, such
  as stretch, leaves no margin and no column; the notices still reach ACORN.LOG
  and the serial port. The remote display has no margin and shows no column.
- The frame rate counter ("FPS counter" in the menu, `fps = on` in
  `config/acorn.ini`) shows the machine's speed and the frames presented in the
  last second at the top right of the screen, as `SPD 100%  50.0 fps`, on HDMI and on the remote
  display. The line above it gives the emulated CPU clock in force and the Pi's
  own clock, as `2.00 MHz  Pi 1400`; the emulated clock follows the overclock
  (2x, 4x, a governor's choice under Max) and is the CPU's tick rate, so the
  Electron's rate in RAM-contended modes is lower in effect. The Pi part is
  left out when the board cannot report its clock. It turns red for a second in which a field was late. It is drawn
  over the output after the machine has run, so the emulated machine and the
  scenarios never see it.
- The Pi can run headless as a remote machine: a VNC server over Ethernet
  or Wi-Fi shows the screen and takes the keyboard. Alt+V in the viewer types
  the viewer's clipboard into the machine; the clipboard is never typed on
  its own, although viewers send it when they connect. Core 3
  encodes the updates, so a viewer does not disturb the 50 Hz machine. One
  viewer is served at a time; a new one takes over from the one connected,
  once it has passed the password check when one is set.
- A control port (off by default, password protected) lets a client on the
  network stop the machine, step it, set breakpoints and watchpoints, and read
  and write registers and memory, move files on the SD card, and load or
  read back a BBC BASIC program as text. A command line client and a VS Code
  debugger extension (`tools/vscode-debug`) use it; see
  [docs/control.md](control.md).

## Supported boards

One card boots every supported board. The firmware picks the kernel from
the section of `config.txt` for the board it finds, and the kernel then
reads the board model, revision, SoC, RAM and top ARM clock from the
firmware. It prints them as a `board:` line on the serial port and the
screen at start-up, shows the model, RAM and clock at the foot of the F11
menu, and tags the statistics line with the Pi family.

| Board | Kernel | Ethernet for the remote display | USB host |
| --- | --- | --- | --- |
| Pi 3B+ | `kernel8.img` | LAN7800, on USB | DWC2 |
| Pi 4 (2, 4, 8 GB) and 400 | `kernel8-rpi4.img` | BCM54213 (GENET), on the board | xHCI |
| Pi 5 and 500 | `kernel_2712.img` | MACB, on the board | xHCI through the RP1 |

Circle picks the Ethernet driver for the board, so the remote display needs
no setting. The boards' Wi-Fi works as the link too (see
[docs/network.md](network.md)). Circle's HDMI sound drives HDMI0 only, the connector beside the
USB-C power socket on the Pi 4, so use that one. The picture is drawn
straight into the 16-bit frame buffer the firmware gives, at whatever size
it grants, and timed by the emulator's own 50 Hz clock, so it needs neither
the frame buffer's palette, page flipping nor vertical sync.

### Vertical sync

The picture is drawn into a page the display is not showing and swapped in
during vertical blanking, so it does not tear or flicker. On a 50 Hz HDMI
mode every display refresh shows one new emulated field and the machine runs
in step with the display. On any other rate the machine still runs at its own
50 fields a second and whole fields are repeated: on a 60 Hz monitor the
picture steps once in every six refreshes (five new fields, one repeat), a
regular slight hitch in scrolling. The frame rate readout counts display refreshes,
repeats included, so it reads 50.0 at 50 Hz and 60.0 at 60 Hz; the fields the
machine actually ran are the speed beside it, which stays at 100%. The readout
and the log pane change only when a new field is drawn, so at 60 Hz they
update five times in six refreshes. The picture is one display refresh behind the machine.

### Display options and boards

Options that cost emulation time are offered only on a board that can still
make every 20 ms field with them on. The Display and remote page greys a row the board
cannot hold and says why; a saved `acorn.ini` that asks for more falls back
to 4:3, no scanlines and no status bar at boot and at Apply, logs one line, and keeps its
keys, so the same card works in a faster Pi. The figures behind this are in
[docs/architecture.md](architecture.md), "Cost of the display options".

| Option | Zero 2 W | Pi 3B+ | Pi 4 | Pi 5, 500 |
| --- | --- | --- | --- | --- |
| Picture 4:3 | yes | yes | yes | yes |
| Picture whole numbers, stretch | no | yes | yes | yes |
| Display type with scanlines | no | yes | yes | yes |
| Status bar | no | yes | yes | yes |
| Stretch with scanlines | no | yes | yes | yes |
| CPU overclock 2x | Electron, expected | Electron; BBCs at 4:3 | yes | yes |
| CPU overclock 4x | no | Electron | yes | yes |
| CPU overclock 8x | no | no | Electron | yes |
| CPU overclock 16x | no | no | Electron, not yet measured | yes |
| CPU overclock 32x | no | no | no | Electron |
| FPS counter, keyboard overlay, notices | yes | yes | yes | yes |
| Control port | yes | yes | yes | yes |

The Pi 3B+ (1400 MHz, heatsink) and the Pi 4 (1500 MHz) were measured on
2026-12-29 with the three machines on a 720p screen: the Pi 3B+ held every
display option. A Model B or Master 128 at 2x ran 12.4 ms a field at 4:3, so that is offered;
at stretch it peaked at 18.7 ms in 15 minutes of a game with no field lost, over the 17 ms (85% of a field) the
limit allows, so 2x is refused at stretch and whole numbers (a picture change drops it to off). A Pi 3B+ at 4x took 19 to 23 ms
and at 8x 32 ms a field, so those are not offered. The Pi 4 held 4x for the BBC models and 8x for the Electron, whose loops cost about
half as much; the Pi 3B+ holds the Electron to 4x. In the table "Electron" means that machine only; the rows without a model are for
the BBC models. The Pi 4 column also covers the Pi 400 and
CM4, the Pi 3B+ column the Pi 3A+ and 3B, and the Pi 5 column the Pi 500 and CM5. The B+ is
not measured and is judged as a Model B. The BBC 2x at 4:3 on the Pi 3 column was measured on a 3B+ only; other boards in the column get it when their clock gives the same budget. A Pi 3B at 1.2 GHz is
judged by its clock and is not offered stretch or scanlines. The Zero 2 W is not measured: its row comes from the Pi 4 figures scaled by
clock. The Pi 5 and Pi 500 row uses the budget of a Pi 500 run against a Pi 4 on
the same loop (2.4 instructions a clock); their 50 Hz output is untested. A board the firmware does not identify counts as a Zero 2 W.
The 2x row at 4:3 is judged on its measured field, not on the busiest game peak
plus the 2x cost, which no margin separates from the stretch row.
An overclock is stepped down when the loop falls five fields behind in two
statistics windows running, or when the busiest field of two windows running
takes over 20 ms, which catches a rate such as 4x on a Pi 3B+ (19 to 23 ms)
that runs long without losing fields.
The remote display ignores these options. The FPS counter costs 2.8%, the
keyboard overlay and notices draw only text while shown, and the armed
control port costs 10% more than an idle one, so none of those is held back.

What the tests cover:

- All three kernels build without warnings, and `make unit` and
  `make test-qa` pass.
- The Pi 4 kernel starts in QEMU's `raspi4b` (`make qemu-pi4`) and reports a
  Pi 4 Model B with the BCM2711. QEMU's Pi 4 has no USB or SD controller the
  kernel can use, so nothing beyond the start-up runs there.
- The Pi 3 kernel runs the whole machine, menu and remote display in QEMU's
  `raspi3b` (`make qemu-menu`, `make qemu-vnc`).

The Pi 4 and the Pi 3B+ have run on hardware. Not tried on a board: the
Zero 2 W, and the Pi 5 or 500 (picture, sound, USB keyboard, SD card, Ethernet
and clock). The Pi 5's 50 Hz output is untested: Circle's Pi 5 frame buffer is
limited and the firmware may choose its own display mode, which would leave the
picture at the display's refresh rate. The `[pi500]` and `[pi5]` filters
picking `kernel_2712.img` on a Pi 500 are untested too; Circle lists the
Pi 500 as untested.

Limits:

- GPIO video and 15 kHz RGB for a CRT. HDMI is the only video output.
- Wi-Fi works only in a kernel built with Circle's driver. Release kernels
  leave it out and use Ethernet; see [docs/network.md](network.md).
- The limits for second processors and 1 MHz bus devices are estimated from
  instruction counts in QEMU. [boards.md](boards.md) has the field times
  measured with them fitted on a Pi 3B+ and a Pi 4B.
- A WAV tape is read inside the machine tick, so a slow card read can cost a
  field while a recording plays.
- Saving tapes to CSW or WAV, and the 32016, 65816, PDP-11, OPC, F100 and
  RISC-V second processors.

## ROMs and the card contents

Acorn and third-party ROMs and software are copyrighted. They are not in this
repository and are never built into an image; the emulator loads them from the
SD card at run time.

On the Pi the machine is set up from `config/acorn.ini` on the SD card,
which the menu writes. Without it the image starts a Model B from ROMs in
`roms/`: `OS12.ROM` (MOS 1.20), `BASIC2.ROM` in slot 15,
`DNFS.ROM` in slot 14 and the SAA5050 character ROM, `SAA5050.ROM`. The
B+ defaults to `BPOS2.ROM`, the 32 KB ROM holding MOS 2.00 and BASIC (BASIC
goes in slot 15), with `DFS223.ROM` in slot 14; a 16 KB MOS 2.00 also works,
with BASIC in a slot of its own. The Master 128 defaults to `MOS320.ROM`, the
whole 128 KB system ROM. The Electron
defaults to `ELECTRON.ROM`, OS 1.00 and BASIC 2 in one 32 KB image; the
`[electron]` section sets `plus1 = on`, `plus3 = on`, `ap5 = on` and `firstbyte = on` for the expansions
(also in the menu; the First Byte joystick interface reads at &FCC0, so it
is refused while the Plus 3 or an ElkSD128 is fitted), with their ROMs in slots as `slotN = file` (the menu fits the Plus 1 ROM in slot 12
and the Plus 3's ADFS ROM in slot 13 when you switch them on and the slot is empty): the Plus 1
ROM in slot 12, the ADFS ROM of the Plus 3 in any other free slot (slots 4 and
13 are tested; 13 is the menu's choice, not a bank the board fixes). The Plus 3 carries its ADFS
ROM, so `plus3 = on` with no ADFS in any slot fits `ELKADFS.ROM` from the card in slot 13, or in
the first free one of 12, 15, 14 and 7 to 4; with the file missing or not a ROM, the Plus 3 is
listed under problems with the file wanted. The card builder puts `ELKADFS.ROM` on the card
whenever the Electron is there, from the ROM folder or a file named
`ADFS v1.00 (1983)(Acorn).rom`. `plus3_dfs = on` (the "Plus 3 DFS ROM" row, which needs the Plus 3) adds
the 1770 DFS ROM, so `.ssd` and `.dsd` discs run on the Electron: `ELKDFS.ROM`
from the card goes in bank 0 as sideways RAM that keeps its image across a
reset (every build rewrites bank 0 from the file, replacing anything saved there before), because the ACP/PRES DFS 2.20 pages itself back in bank 0 and writes inside its own bank. Bank 0
An MMFS ROM in a higher bank answers `*DISC` first, so unfit MMFS to use DFS
floppies. Bank 0
must be free (no cartridge in the rear socket, no `slot0`); otherwise, or with
the file missing, "Plus 3 has no DFS ROM" is listed under problems (the menu row greys out while bank 0 is in use). `*DFS` selects it and
`*ADFS` goes back. The card builder puts `ELKDFS.ROM` on the card from
`DFS v2.20 (1986)(ACP).rom`. Cartridge ROMs go in slots 0 to 3. `board = none|mrb|ostc`, `mrb_mode =
normal|turbo|64k`, `ostc_switch = on|off` and `unrestricted_2mhz = on|off`
choose the turbo hardware. Disc images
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

## Settings

`config/acorn.ini` on the card holds the settings. The menu writes it
(Settings management, Save settings) and reads it at start-up. Lines are
`key = value`; keys before the first section are global. A section named
`[modelb]`, `[bplus]`, `[master128]` or `[electron]` holds that machine's
ROMs and options. Switches take `on` or `off`.

### Global keys

| Key | Values | Default | Meaning |
| --- | --- | --- | --- |
| `machine` | `modelb`, `bplus`, `master128`, `electron` | `modelb` | Machine that starts. |
| `drive0`, `drive1` | path | none | Disc image in the drive. |
| `drive0_protect`, `drive1_protect` | switch | off | Write protect. |
| `mmb` | path | none | MMB container for MMFS. |
| `mmb_protect` | switch | off | Stop MMFS writing. |
| `tape` | path | none | Cassette image in the deck. |
| `rom_folder` | path | `roms` | Where the ROM scan starts. |
| `picture` | `4:3`, `whole`, `stretch` | `4:3` | How the picture fills the screen. |
| `display_type` | `generic`, `rgb_light`, `rgb_strong`, `mono_green`, `mono_amber`, `mono_white` | `generic` | What the HDMI picture is made for: plain RGB, an RGB monitor with light or strong scanlines, or a monochrome monitor. A board that cannot hold 50 Hz with it uses generic. |
| `statusbar` | `off`, `on`, `activity` | `on` | Row of lights and figures along the bottom of the screen; `activity` shows it only while something is busy. A board that cannot hold 50 Hz with it leaves it off. |
| `fps` | switch | off | Frame rate counter. |
| `cpu_clock` | `maximum`, `automatic` | `maximum` | ARM clock policy. |
| `fastfwd` | `off`, `2x`, `4x`, `unlimited` | `off` | Fast forward mode. |
| `autoboot` | switch | off | Boot the disc in drive 0 at power-on; also valid in a machine section. |
| `key_ghosting` | switch | off | Model the keyboard matrix ghost keys on every machine; applies at once. The Joysticks page of the menu has a Key ghosting row. |
| `fan_pin` | `off` or a BCM number | `off` | GPIO pin that switches the fan. |
| `fan_on`, `fan_off` | 30 to 85 | 60, 50 | Degrees C; `fan_off` must be below `fan_on`. |
| `fan_active` | `high`, `low` | `high` | Level that runs the fan. |
| `case` | `none`, `retroflag`, `retroflag-gpi`, `geekworm-xc1`, `argon-one`, `pi5`, `fan`, `custom` | `none` | The case the board sits in; a preset fills in the button, LED, power-hold and fan pins. `megapi`, `nespi4`, `superpi`, `gpi`, `naspi` and `argon` are accepted as names. `none` reads and drives no pins. |
| `case_power_pin`, `case_reset_pin`, `case_hold_pin`, `case_hold2_pin`, `case_led_pin` | `off` or a BCM number 0 to 27 | from the preset | Override one pin of the preset. A pin key with no `case` makes the case `custom`. |
| `case_power_active`, `case_reset_active`, `case_hold_active`, `case_hold2_active`, `case_led_active` | `high`, `low` | from the preset | The level of a press, or the level that turns the output on. |
| `case_power_mode` | `auto`, `momentary`, `latching`, `pulse` | `auto` | A button, or a slide switch whose change of position shuts down. `pulse` is for a board that signals by press length (the X-C1). `auto` is latching for RetroFlag cases, pulse for the X-C1. |
| `case_reset_short`, `case_reset_long` | `break`, `none`; `reset`, `none` | `break`, `reset` | What a short press and a held press of the reset button do. |
| `notice.<kind>` | `show`, `log`, `quiet` | see below | What happens to a kind of notice. |
| `host` | `zero2w`, `pi3`, `pi4`, `pi5`, `detected` | detected | Treat the board as this one when deciding which display options to offer. A test setting. |
| `remote` | switch | on | VNC remote display. |
| `remote_password` | 1 to 8 characters | none | VNC password; with none, anyone on the network can connect. |
| `hostname` | name | `acorn` | mDNS name, as `<name>.local`. |
| `link` | `auto`, `ethernet`, `wifi` | `auto` | Network for the remote display. |
| `ip`, `netmask`, `gateway`, `dns` | addresses | DHCP | Fixed addressing. |
| `ntp` | switch | on with the network | Set the clock from the network at start-up, and again when switched back on at run time. Written only when set; `on` reports a failure as a problem, `off` never asks. |
| `ntp_server` | name or address, optional `:port` | `pool.ntp.org` | SNTP server. |
| `timezone` | -720 to 840, or `uk` | 0 | Minutes east of UTC for the Master 128 clock, which holds local time; `uk` is GMT with British Summer Time. |
| `net_wait` | switch | off | Hold the start until the network is up. |
| `net_wait_timeout` | 1 to 120 | 20 | Seconds to wait. |
| `control` | switch | off | Open the control port (6500). |
| `control_password` | 8 to 32 characters | none | Required unless `control_open` is on. |
| `control_open` | switch | off | Accept control clients without a password. |
| `control_firmware` | switch | off | Let clients replace kernels and boot files and restart the board. |
| `control_evict_seconds` | 5 to 3600 | 30 | How long a connection must be quiet before a new client may make it leave when all four slots are held. Read at start-up. |

Notice kinds are `viewer`, `control`, `disc`, `card`, `network`, `menu`,
`timing`, `input`, `machine` and `error`. Viewer, disc and network
notices show by default; the rest, control included, are logged only. Errors
always show, a failed control login among them.

### Keys in a machine section

| Key | Values | Meaning |
| --- | --- | --- |
| `system_rom`, `font_rom` | file | Operating system ROM and teletext character ROM. |
| `slotN` | file, `ram`, `none` | Contents of sideways slot N. |
| `ram` | 16 or 32 (Model B), 64 or 128 (B+) | Main RAM in KB. |
| `board1` to `board4` | board name, optional `,wp` | Sideways RAM boards on the Model B and B+. |
| `cart1`, `cart2`, `cart1_rom`, `cart2_rom` | board name, file | Cartridges on the Electron's Plus 1 and the Master 128. |
| `plus1`, `plus3`, `ap5` | switch | Electron expansions. |
| `plus3_dfs` | switch | Electron: fit the DFS ROM in bank 0 beside the Plus 3's ADFS. |
| `board` | `none`, `mrb`, `ostc` | Electron turbo board. |
| `mrb_mode` | `normal`, `turbo`, `64k` | Mode of the Slogger board. |
| `ostc_switch` | switch | The OSTC's switch. |
| `overclock` | `off`, `2x`, `4x`, `8x`, `16x`, `32x`, `64x`, `max` | CPU speed-up with video, timers and sound at real time. |
| `autoboot` | switch | Overrides the global `autoboot` for this machine. |
| `unrestricted_2mhz` | switch | 2 MHz RAM everywhere; not real hardware. |
| `tube` | `none`, `65c02`, `65c102`, `z80`, `6809`, `80186`, `arm2` | Second processor. `65c102` and `80186` are Master 128 only. Default `none`. |
| `tube_rom` | file | Client ROM the second processor boots. |
| `tube_clock` | 8 | Only the `65c02` has a second speed: 8 MHz. Left out, the part's own speed (3 MHz for the 65C02). At 3 MHz the `65c02` has the 65SC02 opcode set of the real board (the 65C02 additions without the Rockwell bit instructions); at 8 MHz it stands for an accelerated board with the full 65C02 set. Any other value leaves the processor out. |
| `tube_fit` | `internal`, `external` | Master 128 Tube connector. Default `internal`. |
| `bus_jim_ram_mb` | 0 to 16 | JIM RAM on the 1 MHz bus in MB. Default 0, none. |
| `bus_harddisc_image0` to `bus_harddisc_image7` | file | ADFS hard disc images on the SCSI adapter. |
| `bus_music5000` | switch | Music 5000 synthesiser. Default off. |
| `music5000_gain` | 1 to 256 | Music 5000 output gain. Default 5. |
| `bus_beebsid` | switch | BeebSID. Default off. |
| `user_port` | `none`, `amx_mouse` | A device on the BBC user port: an AMX mouse. Default `none`. The SD card of MMFS uses the same port, so only one fits. |
| `ap5_bus` | `wide`, `narrow` | Which part of the 1 MHz bus the Electron's AP5 passes. Default `wide`. |

## Hotkeys

| Key | Action |
| --- | --- |
| F11 | Open or close the menu. |
| Alt+M | The same, for a keyboard with no F11. |
| BREAK held two seconds | The same; no reset happens. |
| F12 or Pause | BREAK. A short press resets the machine on release; Shift and Ctrl work. |
| F1 to F9, F10 | f1 to f9, f0. |
| End | COPY. |
| Scroll Lock or Alt+K | Keyboard overlay. Any key closes it. |
| Page Down (held) | Fast forward, unlimited. |
| Page Up | Step fast forward through off, 2x, 4x and unlimited. |
| Alt+V (remote viewer) | Type the viewer's clipboard into the machine. |

In the menu, Up and Down move, a letter jumps to the next row starting with
it, Enter or Right opens a row or flips a switch, Left or Backspace goes up
a page, Esc does the same and closes the menu from the main page, and F11
closes it from anywhere. A VNC viewer maps keys by character
and has the same F11, F12 and Alt+M.

## Card layout

The root holds what the Pi boots from: the firmware, the kernels
(`kernel8.img`, `kernel8-rpi4.img`, `kernel_2712.img`), `config.txt`,
`cmdline.txt` and `README.txt`. The rest:

| Folder | Contents |
| --- | --- |
| `roms/` | ROM images, with `INDEX.TXT`. Folders below it say which machine a ROM is for. |
| `software/discs/` | Disc images; the menu's file browser opens here. |
| `software/tapes/` | Cassette images. |
| `software/mmc/` | The `BEEB.MMB` container. |
| `config/` | `acorn.ini`, and `wpa_supplicant.conf` when Wi-Fi is set up. |
| `nvram/` | Battery-backed RAM kept between runs. |
| `firmware/` | Wi-Fi firmware, when the kernels have the driver. |

`ACORN.LOG` in the root is written by the Pi: ten seconds and a minute after
the machine starts, each time the menu opens, when the network first comes up
and when a wait gives up. It holds Circle's messages since boot (USB, SD card,
network) and the notices.

## Troubleshooting

Start-up problems are listed on screen before the machine runs, with the
file, the line and the fix; [troubleshooting.md](troubleshooting.md) explains
each message.

No picture. Use HDMI0, the connector beside the USB-C power socket on a Pi 4.
`config.txt` forces 720p50 (`hdmi_group=1`, `hdmi_mode=19`) for every board; a
TV takes that, some PC monitors show nothing, and those two lines can go. The
remote display shows the same screen over the network if the Pi is reachable.
`hdmi_force_hotplug=1` drives HDMI whether or not a display answers, so a Pi
with no display, or one an HDMI switch has turned away from, still starts.
If the firmware gives no frame buffer anyway, the kernel says `screen: no
frame buffer; running headless` on the serial port and carries on: the
machine, the network, the control port and the remote display all work, and
the remote display shows the screen. `ACORN.LOG` records `headless: no
display`. The emulator does not retry; whether the firmware picks up a display
connected or switched back later has not been tried. Reboot the Pi with the
display attached.

No network. Read `ACORN.LOG`. [network.md](network.md#the-network-did-not-come-up)
lists the `net:` lines and what each means.

No keyboard. The menu and the machine need a USB keyboard. A Pi 500's keyboard
is behind its RP1 USB controller, which has not been tried.

A ROM is missing. The
menu marks a configured ROM that is absent or does not suit the machine, and
Apply and reset refuses it. ROMs in the wrong folder appear under Unknown ROMs
and cannot be chosen. Check the folder name in [the card layout](#card-layout)
and the machine's section of `acorn.ini`.

Changes to a disc did not stick. The Pi writes a disc image back about two
seconds after the last write, and sooner when the menu opens or the machine
resets. Switching off before then loses the last save. A failed MMC card write shows
"NOT SAVED" on the card's row and the log names it.
