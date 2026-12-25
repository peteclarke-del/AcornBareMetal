# User guide

Setting up a card, installing and starting the emulator.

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
tools/make_card.py --mmb other.MMB           # a container other than mmc/BEEB.MMB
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
`--no-mmb` leaves it out. The firmware is downloaded once into `build/firmware/` (or use
`--firmware DIR`) and the ARM stub is built from Circle's source. A
board's kernel is built only when it is missing or older than what it is
built from (`src/`, the build script and that board's Circle libraries), so
a second card takes seconds; `--rebuild` builds them anyway and `--no-build`
uses the images already built. `--kernel`, `--kernel-pi4` and `--kernel-pi5`
name kernels instead, and the card then boots only the boards named.

`config.txt` sets `temp_soft_limit=70` for the 3B+, which the firmware would
otherwise hold at 1.2 GHz from 60 C, and `cmdline.txt` sets `socmaxtemp=75`,
the temperature at which the kernel drops the ARM to its minimum clock
(Circle's default is 60 C and its limit 78 C).

At a terminal, with none of `--machine`, `--remote`, `--config`, the network
options (`--remote-password`, `--remote-password-file`, `--hostname`, `--ip` and so on) or the Wi-Fi
options (`--wifi-ssid`, `--wifi-pass`, `--wifi-pass-file`, `--wifi-country`)
given, the
writer asks which machine the card starts (only machines whose ROMs are
present are offered; Model B by default), whether the VNC remote display
starts at boot (yes by default), and if so an optional password (1 to 8
characters; without one anyone on the network can connect), the hostname
(`acorn`) and whether to use Wi-Fi, and if so the network name, the
passphrase and the country code. The answers go into `config/acorn.ini`; the
Wi-Fi network goes into `config/wpa_supplicant.conf` as a key hash, never the
passphrase, with the chip's firmware under `firmware/`. The Wi-Fi questions and
firmware are left out when the kernels have no Wi-Fi driver (`--no-wifi-driver`,
or prebuilt kernels without it). `--no-prompt` skips the questions, and
nothing is asked when input or output is not a terminal. A card
that will serve the remote display without a password gets a warning, asked or
not; the display is on unless `--remote off` or the configuration says otherwise.

`--device` only accepts a whole, unmounted, removable disk of at most 256 GB.
It checks the disk, asks the questions, then names the disk and asks you to
type `yes` before anything is built, so nothing long runs before the card is
agreed; `--yes` skips that. The build runs as you, so nothing under `build/`
becomes root's; sudo is asked for only when the card is written, which
`--write-image IMAGE --device DEV` does alone for an image already built. It
checks the disk again just before writing, then verifies what it wrote. On
other
systems write `build/acorn-card.img` with Raspberry Pi Imager (custom image)
or balenaEtcher.

## Graphical installer

`installer/acorn-pi-installer` (or `make installer`) is a small GTK 4 window
for the same job, one question at a time: the machine that starts at boot
(only machines whose ROMs are present), the remote display, the network
(Ethernet or Wi-Fi), the ROMs and MMB disc collection, and the card. A summary
follows, then the build with its log and the result. Back and Next are on every
page; Next stays off until the page is valid and says why. Enter is Next and
Escape is Back. The last answers are remembered, except passwords and the card.

![The machine page](images/installer-machine.png)

Disks that cannot be written are listed under "Not offered" with the reason and
cannot be chosen, and the card can be left alone by saving an image file
instead. The network page carries the GPL-2-only note for Circle's Wi-Fi driver;
turning the driver off builds kernels that can be shared and leaves Wi-Fi out.

![The network page](images/installer-network.png)

Before writing, the window names the disk, its size and its model and asks for
confirmation. The build runs as you; only the write runs as root, through
`pkexec` and a small helper that makes the same checks as `--device` and then
verifies the card. See [docs/installer.md](installer.md). `make
install-installer` adds a launcher entry for your user. It needs `python3-gi`,
GTK 4 and libadwaita.

![The confirmation before a card is erased](images/installer-confirm.png)

## Testing on a Pi 4 and a Pi 500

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
   power up. The Pi 4 is forced to 720p50 (`hdmi_group=1`, `hdmi_mode=19`);
   a TV takes that, some PC monitors show nothing, and then those two lines
   in `config.txt` can go. The Pi 5 and 500 use the display's own mode.
4. Nothing is drawn at boot. Point a VNC viewer at `<hostname>.local:5900`
   (`acorn.local` by default), or at the address in the router's lease list
   (host `acorn`), or at the one the menu shows on the Display and remote
   page. Enter the password if you set one.
5. F11 opens the menu; it needs a USB keyboard, which on the Pi 500 is
   behind its RP1 USB controller (untested). The Pi 500 has not been tried.

A Pi with no cable and no Wi-Fi network still boots; the remote display
starts when the link comes up. The card is built with the GPL-2-only Wi-Fi
driver, so it is for your own use.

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
The menu's "MMC card" row browses the SD card for a file ending `.MMB` (Delete
takes the card out), and "Write protect" below it stops MMFS writing; both
take effect with "Apply and reset". `tools/make_card.py` writes all of the
above for `mmc/BEEB.MMB`, or `--mmb FILE` for another container.

The Electron's user port is on the AP5. Use `MMFS/U/EMMFS.rom`, put it on the
card as `EMMFS.ROM` and set `[electron]` to `slot4 = EMMFS.ROM` and
`ap5 = on`; `make_card.py` writes that section when `ELECTRON.ROM` and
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

## Machines and the menu

Four machines run: the BBC Model B, the default, the B+ 64K, the Master 128
and the Electron. All run on the PC and in the Pi image, where the run-time
menu switches between them.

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
  own text capture; UEF is still to come. The menu (Disc drives, Cassette
  tape) inserts an image from `software/tapes/`, rewinds it and ejects it
  at once on all four machines; `tape = path` in `acorn.ini` keeps it between
  runs and an applied machine starts with it in the deck.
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
- The Electron has OS 1.00 and BASIC 2 booting, with the ULA's modes 0 to
  6, the RAM contention that slows the CPU, its keyboard, interrupts and
  one-channel sound. Put the 32 KB OS and BASIC image on the card as
  `ELECTRON.ROM` and choose "Acorn Electron" in the menu. The Plus 3's
  WD1770 runs ADFS on .adf and .adl images. The Plus 1 gives
  the analogue joystick ADC, the printer port and two cartridge sockets.
  Cassette loads and saves through the ULA at 1200 baud. The Slogger
  Master RAM Board (normal, turbo and 64K shadow) and the OSTC give 2 MHz RAM
  as the real boards do; "Unrestricted 2 MHz" in the menu is not real
  hardware. The AP5 gives a 6522 VIA at `&FCB0` with a user port, where the
  SD card runs the "U" build of MMFS (`ap5 = on`, MMFS in a sideways slot);
  its Tube connector reads as empty.
- The three BBC models have the SN76489 sound chip on the System VIA, producing 48
  kHz audio, 960 samples a field.
- On the Pi the machine runs in real time from ROMs on the SD card, drawn to
  the screen with its sound on HDMI, and disc images on the card are written
  back after changes. QEMU has no HDMI audio, so it runs silent there.
- F11 opens the run-time menu over the paused machine. It picks the machine
  and its ROM and RAM slots, browses the SD card for disc images and an MMB
  file, sets write protect, turns on the Electron's expansions and turbo
  boards, presses BREAK or powers the machine off and on, turns the frame
  rate counter and the remote display on and off, and saves the settings to
  `config/acorn.ini`. These sit on pages under the main menu: Machine, Disc
  drives, ROMs and RAM, Expansions, Reset, Display and remote, and Settings
  management, which saves the settings, loads the saved ones again, or
  restores the defaults on a second Enter and keeps the network settings. It looks and works like the VICE text menu: a title
  bar, a blue cursor bar, `->` on rows that open a page, a tick or an empty
  box on switches. Up and Down move and wrap, a letter jumps to the next row
  that starts with it, Enter or Right opens a row or flips a switch, Left or
  Backspace goes up a page on every page, and Esc or F11 closes the menu from any page. A keyboard with no
  F11, such as a real BBC or Electron keyboard, uses Alt+M or holds BREAK
  for two seconds, which opens the menu and, held again, closes it. BREAK
  holds the machine still while it is down: a short press resets it on
  release (SHIFT+BREAK and CTRL+BREAK work), a two second hold resets
  nothing. Pause is BREAK too. Errors and notices
  appear in a framed box that any key dismisses. Under ROMs and RAM the menu
  scans the card (the `roms` folder, or the one `rom_folder` names in
  `config/acorn.ini`, and the folders below it, the card's root
  and the folders of the configured ROMs) and lists the system, character and
  sideways ROM images it finds by their titles. `roms/INDEX.TXT`, which the
  card builder writes, holds what is known about each ROM, so only files not in
  it are read; the Pi rewrites it when it finds new ones. Long scans show a
  status line and keep the remote display served; "Sideways ROMs/RAM" shows what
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
  reading the motherboard RAM. The Main RAM page of the Model B and B+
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
  and 2 (banks 2 and 3), with no Plus 1 needed, and takes the Ramtop MasterSD's 16 KB of RAM; its battery-backed banks are
  kept in `nvram/master128-<banks>.bin`.
  The Master's cartridges do not model the ABR lock registers (an ABR there
  is plain RAM that locks only through `,wp`), the MasterSD is its 16 KB of
  RAM without the SD interface, and FRED and JIM are not routed to the
  cartridges.
  The Electron's Expansions page also fits a Ramtop ElkSD64 (not with the Plus 1):
  32 KB of RAM in banks 12 and 13 and an SD card on &FC71 and &FC72, backed
  by the same card image as the AP5's user port. Its flash ROMs go in banks 14
  and 15 like any other ROM. The ElkSD128 (one or the other) has 128 KB of
  RAM in banks 0 to 7 and a byte-wide SPI engine at &FC80 to &FC81; banks 6 and
  7 lock through &FC82, and the Plus 1's joystick ADC answers idle.
