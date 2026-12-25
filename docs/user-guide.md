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
