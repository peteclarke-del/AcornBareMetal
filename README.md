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

- Picture size ("Picture size" on the Display page, `picture = 4:3`,
  `stretch` or `whole` in `config/acorn.ini`) sets how the picture fills the
  HDMI screen. 4:3 is the largest whole multiple of 640x512 that fits.
  Whole numbers scales each axis by its own whole multiple and so changes the
  shape. Stretch fills the screen with nearest-neighbour sampling. The remote
  display always sends the 640x512 canvas and the viewer scales it.
- Scanlines ("Scanlines" on the Display page, `scanlines = off`, `light` or
  `strong`, off by default) darken the lower half of each source line's rows
  on HDMI for a CRT look, to 3/4 or 3/8 brightness. They need at least two
  rows per scanline: a 50 Hz mode with doubled lines, or any picture at a
  scale of 2 or more. MODE 7 is drawn with two rows for each of its 250
  scanlines and the second is the dark one, so it has scanlines at 720p too.
  At one row per scanline they do nothing. The remote display is not affected.
- A board too slow to hold 50 Hz with an option on does not use it: the
  picture falls back to 4:3 and scanlines to off, and one line says so in
  `ACORN.LOG`. `acorn.ini` keeps what it asked for, so the same card works in
  a faster Pi. See "Display options and boards" below for which board needs
  what.
- `host = zero2w`, `pi3`, `pi4` or `pi5` in `config/acorn.ini` makes the
  emulator treat the board as that one when it decides which display options
  it can offer. It is a test setting and is not on any menu page.
- The keyboard overlay ("Keyboard overlay" on the Display page, `keyboard =
  on`, off by default) lets Scroll Lock, on a USB keyboard or from a remote
  viewer, show the running machine's keyboard over the picture, each key with
  the USB keyboard key that presses it, from the live USB key map (the first
  key that sends it; Shift and Ctrl are fixed labels). A viewer maps by
  character, so its keys can differ from the labels. Any key closes it and is not
  passed to the machine. The machine keeps running; the picture under the
  overlay is not redrawn until it closes.
- The boot screen is a text-art owl with one status line under it, shown
  from the moment the screen starts until the machine runs, and for at least
  four seconds so a display has time to lock on. Console text
  while it is up (the board line, reading settings, building the machine,
  loading discs) replaces the status line. A card with no live machine, and
  any error that stops the boot, still get the plain text console.
- Notices are the short messages about a remote viewer or control client
  arriving or leaving, discs and the MMC card being saved, the network
  coming up, and the like. Each belongs to a kind, and the Notices page under
  Display and remote sets each kind to Show (a line over the bottom of the
  picture for four seconds, and in ACORN.LOG), Log only (ACORN.LOG alone) or
  Quiet (neither), as `notice.<kind> = show`, `log` or `quiet` in
  `config/acorn.ini`. Viewer, control, disc and network notices show by
  default; card, menu, timing, keyboard and machine notices are logged only.
  Errors are always shown. The serial console still prints every line.
- The frame rate counter ("FPS counter" in the menu, `fps = on` in
  `config/acorn.ini`) shows the frames presented in the last second at the
  top right of the picture, such as `50.0`, on HDMI and on the remote
  display. It turns red for a second in which a field was late. It is drawn
  over the output after the machine has run, so the emulated machine and the
  scenarios never see it.
- The status bar ("Status bar" on the Display page, `statusbar = off`, `on`
  or `activity` in `config/acorn.ini`, off by default) is one row of lights
  along the bottom of the screen, on HDMI and on the remote display, in the
  manner of VICE: power, the CAPS and SHIFT LOCK lights, each disc drive with
  its head track and a letter for reading or writing, the tape position and
  motor, the SD card, and on the right the speed and frame rate, a muted
  sound and who is connected (viewer, control client, debugger). A machine
  shows only what it has. Activity lights hold for a moment so a short read
  is seen. "Only on activity" shows the bar while a drive, the tape or the
  card is busy and for two seconds after. On HDMI the bar goes under the
  picture, moving it up if needed; on the remote display it covers the last
  16 rows of the canvas. Notice levels do not affect it, and the menu hides it.
- The Pi can run headless as a remote machine: a VNC server over Ethernet
  or Wi-Fi shows the screen and takes the keyboard and pasted text. Core 3
  encodes the updates, so a viewer does not disturb the 50 Hz machine. One
  viewer is served at a time; a new one takes over from the one connected,
  once it has passed the password check when one is set.
- A control port (off by default, password protected) lets a client on the
  network stop the machine, step it, set breakpoints and watchpoints, and read
  and write registers and memory, move files on the SD card, and load or
  read back a BBC BASIC program as text; reset the machine and change its
  discs and tape; search and save memory and trace instructions. A command
  line client and a VS Code debugger extension (`tools/vscode-debug`, with
  `launch`, BeebAsm and ld65 symbols and build-and-run examples) use it; the
  developer walk-through is in [docs/control.md](docs/control.md).
- MMFS 1.60 runs unmodified on the B, B+ and Master 128 against a virtual SD
  card on the user port, which serves a `BEEB.MMB` container through a
  generated FAT32 volume. The scenario harness mounts one with `insert mmc`;
  `tools/make_mmb.py` builds a container from `.ssd` images. On the Pi the
  container stays on the SD card, is read a disc at a time and has its
  changes written back in place (see [MMFS](#mmfs)).
- A scenario test harness runs the same C engine on the host and in the Pi
  image, and the Circle build for the Pi 3B+ runs the platform checks: HDMI
  720p50 timing, 48 kHz HDMI audio, USB HID hotplug, SD/FAT and multicore
  timers.

Not modelled yet: the BBC's ADC and joysticks, the AMX mouse, SCSI hard
discs, the Tube and the 1 MHz bus, the B+ 128K, the other machines,
named configurations and blank discs in the menu.

Planned for a later release, beyond anything Acorn made: a "super Electron"
with a faster CPU, enhanced video and sound, and perhaps a second processor
for sound or graphics.

## Boards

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
[docs/network.md](docs/network.md)). Circle's HDMI sound drives HDMI0 only, the connector beside the
USB-C power socket on the Pi 4, so use that one. The picture is drawn
straight into the 16-bit frame buffer the firmware gives, at whatever size
it grants, and timed by the emulator's own 50 Hz clock, so it needs neither
the frame buffer's palette, page flipping nor vertical sync.

### Display options and boards

Options that cost emulation time are offered only on a board that can still
make every 20 ms field with them on. The Display page greys a row the board
cannot hold and says why; a saved `acorn.ini` that asks for more falls back
to 4:3, no scanlines and no status bar at boot and at Apply, logs one line,
and keeps its keys, so the same card works in a faster Pi. The figures behind
this are in [docs/architecture.md](docs/architecture.md), "Cost of the display
options".

| Option | Zero 2 W | Pi 3A+, 3B, 3B+ | Pi 4, 400, CM4 | Pi 5, 500, CM5 |
| --- | --- | --- | --- | --- |
| Picture 4:3 | yes | yes | yes | yes |
| Picture whole numbers, stretch | no | no | yes | yes |
| Scanlines | no | yes (not a 3B at 1.2 GHz) | yes | yes |
| Stretch with scanlines | no | no | yes | yes |
| Status bar | no | yes (not a 3B at 1.2 GHz) | yes | yes |
| FPS counter, keyboard overlay, notices | yes | yes | yes | yes |
| Control port | yes | yes | yes | yes |

The Pi 3 and Zero 2 W rows are scaled estimates, not measurements, and a Pi
running below its usual clock counts for less. A board the firmware does not
identify counts as a Zero 2 W. The remote display ignores both options. The
FPS counter costs 0.4%, the keyboard overlay and notices draw only text while
shown, and the armed control port costs 4.9% more than an idle one, so none
of those is held back.

Tested so far:

- All three kernels build without warnings, and `make unit` and
  `make test-qa` pass.
- The Pi 4 kernel starts in QEMU's `raspi4b` (`make qemu-pi4`) and reports a
  Pi 4 Model B with the BCM2711. QEMU's Pi 4 has no USB or SD controller the
  kernel can use, so nothing beyond the start-up runs there.
- The Pi 3 kernel runs the whole machine, menu and remote display in QEMU's
  `raspi3b` (`make qemu-menu`, `make qemu-vnc`).

Not tested on a board: the Pi 4 and the Pi 5 or 500 picture, sound, USB
keyboard, SD card, Ethernet and clock; the Pi 5's 50 Hz output (Circle's Pi 5
frame buffer is limited and the firmware may choose its own display mode,
which would leave the picture at the display's refresh rate); and the
`[pi500]` and `[pi5]` filters picking `kernel_2712.img` on a Pi 500. Circle
lists the Pi 500 as untested.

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
