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

## Current state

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
- Cassette tapes load and save through the serial ULA and ACIA (1200 and 300
  baud) and the Electron's ULA (1200), with carrier detect and motor control.
  UEF (plain or gzip), CSW and WAV tapes load (a WAV is decoded as it plays
  from the card, tolerant of level, polarity and offset), and `SAVE` and `*SPOOL` append to a
  UEF on the card; see `docs/tapes.md` for the chunks read and what is not
  done. The menu (Disc drives, Cassette tape) inserts an image from
  `software/tapes/`, rewinds it, ejects it, shows the position and makes a
  new blank tape at once on all four machines; `tape = path` in `acorn.ini`
  keeps it between runs and an applied machine starts with it in the deck.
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
  its Tube connector takes a second processor at `&FCE0` to `&FCEF`; the
  Plus 1 support ROM (RetroHardware 1.33b, which holds the Tube host) starts
  BASIC on it.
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
  banks are read from `nvram/<model>-<banks>.bin` on the card (an AQR adds its stream size to the name) when the machine
  is built (one file for each set of banks, so changing the board never loads
  another board's contents) and written back about two seconds after they
  change, and when the menu resets or applies.
  The Electron with its Plus 1 has two cartridge sockets, front (banks 2 and
  3) and rear (0 and 1), on the same page: a ROM cartridge (its image is the
  `cart1_rom` or `cart2_rom` setting, or the ROM image row on its page), Ramtop EMRAM32, ARA III Just RAM or
  Retro Hardware ABR, whose banks keep their contents in `nvram/electron-<banks>.bin`
  and lock and unlock through &FCDC to &FCDF; a power cycle clears the locks.
  The P.R.E.S. AQR cartridge has 256 KB in 16 pages of 16 KB: a write to &FCFC
  picks the page both of its banks show, &FCFD unlocks writes and &FCFE locks
  them. The pages are file-backed like the other battery-backed boards
  (the real card's battery is unconfirmed), and the page register and the
  lock are cleared by a power cycle.
  A ROM already put in one of those banks is left out, and the sideways ROM
  lists offer banks 0 to 3 only where a cartridge is fitted.
  The Ramtop ElkSD Plus 1 cartridge (ROM image from `cart1_rom` or `cart2_rom`)
  keeps the ROM in its first bank with RAM from &B600 up, 16 KB of RAM in the
  second and an SD card on the same SPI engine as the ElkSD128; only one fits.
  The Master 128 has the same two cartridges in its slots 1 (banks 0 and 1)
  and 2 (banks 2 and 3), with no Plus 1 needed, and takes the Ramtop MasterSD's 16 KB of RAM; its battery-backed banks are
  kept in `nvram/master128-<banks>.bin`.
  With IFJ set (ACCCON bit 5) FRED and JIM go to the cartridge
  that ROMSEL bit 0 picks, where an ABR answers its lock registers at &FCDC to
  &FCDF and an AQR its page and lock registers at &FCFC to &FCFE; with IFJ clear they stay on the 1 MHz bus. An empty slot reads &FF where the real
  bus floats. The MasterSD is its 16 KB of RAM without the SD interface: its
  card registers are not documented and no copy of its ROM is available to read
  them from.
  Every machine's Expansions page has a Tube coprocessor group: None, then
  each second processor built in that suits the machine and that the board can
  run and still hold 50 Hz, the Master's connector (internal or external), and
  the client ROM to boot, chosen from the ROMs the scan recognises as Tube
  client ROMs (the card builder unpacks MAME's `bbc_tube_*.zip` sets from
  the ROM tree for this). A Pi 3 runs a second processor on its own core
  (core 1), which a Pi 4 or 5 does too when core 0 would be too full; the log
  shows its speed and how often it fell behind. One dim line names what the
  board left out. The Master has the Tube host in its MOS. The B and B+ have it in a
  filing system ROM, as on the real machines: DNFS, an Acorn or compatible
  DFS 2.xx, or ADFS 1.30; the default ROM sets (DNFS on the B, DFS 2.23 on the
  B+) already have one. The scan finds such a ROM by its Tube register
  accesses and its service call &FE and &FF handling; with none fitted the page
  says which ROM is needed and the saved setting is kept. The Electron needs the AP5 switched on for a Tube, and a ROM
  carrying the Tube host code (the RetroHardware Plus 1 support ROM) in the
  Plus 1 slot; without one the Tube is left out and the log says so. Only the
  Z80 1.20 and 80186 1.01 client ROMs are patched to reach the Tube at &FCE0
  there; other Z80 and 80186 clients are not fitted on the Electron. The
  32016, 65816, PDP-11, OPC, F100 and RISC-V parasites are not built.
  Below it a 1 MHz bus group fits JIM RAM of 1 to 16 MB, paged through &FCFE and
  &FCFF into the &FD00 window; the Electron's bus sits behind the AP5, which
  can be set to pass only the narrow window of ranges some boards decode.
  BeebSID (`bus_beebsid = on`) puts a SID chip at &FC20 to &FC3F, played by
  FastSID.
  The Music 5000 synthesiser (`bus_music5000 = on`, `music5000_gain`) answers
  JIM pages &30 to &3F, ahead of any JIM RAM, and plays in stereo through the
  same mix. On a Pi with a spare core the synths render on core 2, a field
  behind the picture.
  An ADFS hard disc is the Acorn SCSI adapter at &FC40 with up to eight
  `.dat` images (`bus_harddisc_image0` to `7` in the config, each with an
  optional `.dsc` geometry file beside it; the Hard disc images page of the
  Expansions page browses for each one); the images stay on the card and are
  read and written a sector at a time, on core 3 where the Pi has one. The
  services port (VFS, LV-DOS volumes) is not built. Sound from 1 MHz bus devices is mixed
  with the machine's into a stereo HDMI output.
  The Electron's Expansions page also fits a Ramtop ElkSD64 (not with the Plus 1):
  32 KB of RAM in banks 12 and 13 and an SD card on &FC71 and &FC72, backed
  by the same card image as the AP5's user port. Its flash ROMs go in banks 14
  and 15 like any other ROM. The ElkSD128 (one or the other) has 128 KB of
  RAM in banks 0 to 7 and a byte-wide SPI engine at &FC80 to &FC81; banks 6 and
  7 lock through &FC82, and the Plus 1's joystick ADC answers idle.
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

Host builds need a C17 compiler and Python 3.

```sh
make host        # build/bbc-harness
make phase0      # CPU and platform checks, report in build/phase0-host.json
make scenarios   # machine scenarios, report in build/scenarios-host.json
make smoke       # synthetic ROM smoke test
make test-qa     # Python tests for the runner and asset tools
make elkulator-check  # sideways RAM against Elkulator (ELKULATOR=path to the test-control build)
```

Run one scenario:

```sh
python3 tools/qa/run.py --suite scenarios \
    --scenario test/scenarios/boot/master128_basic.scn
```

Build the Pi image with Circle, for one board or for all three:

```sh
make pi-phase0 CIRCLEDIR=/path/to/circle   # the board CIRCLEDIR is configured for
make pi-kernels                            # Pi 3B+, Pi 4 and Pi 5/500, building Circle as needed
make release-kernels                       # the same three, without the Wi-Fi driver, in build/release/
make qemu-pi4                              # start the Pi 4 image in QEMU's raspi4b
```

`make pi-kernels` and `make card` build kernels that include Circle's Wi-Fi
driver, which is GPL-2-only code (see [Licence](#licence)). Those kernels and
any card built from them are for your own use. For a kernel or card to give to
others, use `make release-kernels` or `tools/make_card.py --no-wifi-driver`;
both leave the driver out. `make release-kernels` also checks the
built ELF for the driver's symbols. Every kernel logs
`network: Wi-Fi driver built in` or `not built in` at start-up.

[docs/pi-phase0.md](docs/pi-phase0.md) covers the toolchain, SD card layout
and running the checks on the board.

### Making a card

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

`--status-bar off|on|activity` writes `statusbar = ...` for the bar along the
bottom of the screen (see the Status bar entry above); without it the card
leaves the key out and the bar stays off.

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

### Graphical installer

`installer/acorn-pi-installer` (or `make installer`) is a small GTK 4 window
for the same job, one question at a time: the machine that starts at boot
(only machines whose ROMs are present), the remote display, the network
(Ethernet or Wi-Fi), the ROMs and MMB disc collection, and the card. A summary
follows, then the build with its log and the result. Back and Next are on every
page; Next stays off until the page is valid and says why. Enter is Next and
Escape is Back. The last answers are remembered, except passwords and the card.

![The machine page](docs/images/installer-machine.png)

Disks that cannot be written are listed under "Not offered" with the reason and
cannot be chosen, and the card can be left alone by saving an image file
instead. The network page carries the GPL-2-only note for Circle's Wi-Fi driver;
turning the driver off builds kernels that can be shared and leaves Wi-Fi out.

![The network page](docs/images/installer-network.png)

Before writing, the window names the disk, its size and its model and asks for
confirmation. The build runs as you; only the write runs as root, through
`pkexec` and a small helper that makes the same checks as `--device` and then
verifies the card. See [docs/installer.md](docs/installer.md). `make
install-installer` adds a launcher entry for your user. It needs `python3-gi`,
GTK 4 and libadwaita.

![The confirmation before a card is erased](docs/images/installer-confirm.png)

### Testing on a Pi 4 and a Pi 500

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

### MMFS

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

### Control port

`control = on` and a `control_password` of at least 8 characters in
`config/acorn.ini` open a text protocol on port 6500 for debugging the running
machine; the Display and remote page of the menu has a switch for it. The
port stays shut without a password. [docs/control.md](docs/control.md) has the
settings, the login, the commands and a walk-through for building on a PC and
running on the Pi. `make_card.py --control-password-file FILE` switches it on
from the start, and `--control-firmware` makes a development card: a client
may then replace the kernels and restart the board with `reboot`, so a new
build is tried without taking the card out. `make qemu-ctl` logs in to the Pi
image in QEMU, stops and steps it, moves files and BASIC with the command line
client, mounts a disc, resets, traces, and attaches and launches from the VS
Code adapter.

### Remote display

The remote display is on by default. With `remote = off` in `config/acorn.ini`
(or "Remote display" in the menu, or `--remote off` to `make_card.py`) it stays
off. When it is on the Pi brings up its network in a background task and
serves the screen over VNC (RFB 3.3 to 3.8) on port 5900, through Wi-Fi when
the card holds a network (WPA2-PSK), else through the USB Ethernet of the 3B+
or the on-board Ethernet of the Pi 4, 5 and 500; `link = auto|ethernet|wifi`
chooses (see [docs/network.md](docs/network.md), which also covers setting
up Wi-Fi and what is untested). Set `remote_password` (1
to 8 characters) to require VNC authentication; without one any viewer on
the network gets in. The address comes from DHCP unless `ip`, `netmask`,
`gateway` and `dns` are set, and the machine announces itself by mDNS as
`acorn.local` (change it with `hostname`). The Display and remote page shows
the link in use and its address once the network is up. Ten seconds and a
minute after the machine starts, and each time the menu opens, the Pi writes
`ACORN.LOG` to the card: Circle's messages since boot
(USB, SD card, network, DHCP) and a last line with the state of the link,
which is the place to look when a viewer cannot connect. The log is also
written when the network first comes up and when a wait or the watchdog gives
up on it.

A task watches the network device twice a second and logs every change: link
up (with speed and duplex), the address with its mask, gateway, DNS and lease,
and how long it took. While there is no address it restarts the DHCP exchange
after 8, 16 and 32 s and every 30 s after that (once per outage, at the third
restart, it also renegotiates the Ethernet link), and says "still waiting" every
10 s for the first minute and every 30 s after. When the address arrives a
notice shows `Network up: 192.168.0.16, acorn.local` (kind `network`, so the
notice settings apply), and a minute without a network gives one `Network
still down` notice. Services are announced by mDNS again each time the address
is back.

With `net_wait = on` (or "Wait for network at boot" on the Display and remote
page, or `--net-wait` to `make_card.py`) the boot screen holds the start until
the network is up, counting "Waiting for the network, 7 s". It gives up after
`net_wait_timeout` seconds (20 by default, 1 to 120) and starts the machine
anyway; any key press skips the wait. When the device cannot start (no
Ethernet, Wi-Fi without firmware or a network) it gives up at once and the
notice says why. The wait is off by default and adds
nothing to a boot when it is off.

#### The network did not come up

1. Read `ACORN.LOG` on the card. The `net:` lines say how far it got: `no
   network device` (the board has no usable Ethernet or the driver failed),
   `network link down` (cable or switch), `waiting for an address` (link but
   no DHCP answer) or `network up`.
2. Try the address, not the name. mDNS names come and go; the `network up:`
   line holds the address for a viewer or `ssh` tunnel.
3. A link with no address usually means the switch has not started forwarding
   or DHCP is slow. The watchdog keeps restarting the exchange, so waiting a
   minute often is enough; set `net_wait = on` so the machine does not start
   until the network is there, or give the board a fixed `ip`.
4. If the log shows `Master/Slave resolution failed`, the gigabit link did not
   negotiate; the driver restarts negotiation, and a different cable or a
   100 Mbit switch port is the quick check.

The restarts need `tools/circle-patches/net-watch.patch`, which
`tools/build_circle.sh` applies: rebuild Circle after pulling it. The Pi 4
link handling in the patch can only be confirmed on a Pi 4; everything else is
checked by `make unit` and `make qemu-net`.

VNC traffic is not encrypted, so reach the Pi from elsewhere through an SSH
tunnel to a host on its network:

```sh
ssh -L 5900:acorn.local:5900 user@gateway-host
vncviewer localhost:5900
```

Viewer keys map by character, not position: typing `"` gives `"` whatever
the viewer's layout. F1 to F9 are f1 to f9, F10 is f0, F12 and Pause are
BREAK, End is COPY, and F11, Alt+M or a two second hold of BREAK opens the
menu, which works from the viewer as it does on the Pi. Clipboard text
pasted into the viewer is typed into the machine, with newlines as RETURN.
Sound stays on the Pi's HDMI.

Encoding runs on core 3; the emulation loop only draws the frame into a
canvas and hands it over, skipping a field when core 3 is still busy, and
the network task gets a short turn once a field. The serial log prints a line every 250 fields with the busiest field
time and the worst start delay; `resyncs` above zero there means the machine
fell behind real time.

The same image runs in QEMU's `raspi3b` machine, so most Pi testing can be
done on the PC with the screen shown in a window. With the `aarch64-none-elf`
toolchain on `PATH`:

```sh
make qemu-phase0       # platform checks in the Pi image
make qemu-scenarios    # scenarios in the Pi image, build/scenarios-qemu.json
make qemu-live         # the Model B in a QEMU window, ROMs from the asset index
make qemu-menu         # drive the run-time menu with keys sent through QEMU
make qemu-vnc          # log in over VNC, type, paste and open the menu
make qemu-net          # boot with the network down and check the wait and the recovery
make qemu-perf         # instructions per field in fixed scenarios, against a baseline
```

`make qemu-live` writes `build/live-sd.img` with the ROMs and boots it. The
keyboard maps by position on a UK layout: F1 to F9 are f1 to f9, F10 is f0,
F11 or Alt+M opens the menu, F12 and Pause are BREAK (held for two seconds
they open it too) and End is COPY. QEMU emulates the Pi well
below full speed, so the machine runs slower than a real one there.

`make qemu-vnc` needs a QEMU whose dwc2 USB host controller completes NAKed
transfers, as Circle expects; with stock QEMU 10.2 the USB Ethernet never
gets a reply. `tools/build_qemu.sh` builds one into `build/qemu` (about ten
minutes; it needs glib, SDL2, ninja and a C compiler), and `run_qemu.sh`
uses it from then on. `QEMU_BIN` names another build.

`make qemu-perf` is the speed check that works without a Pi. QEMU's frame
rate is not a measure of the Pi, but under `-icount` the instructions the
image runs per emulated field are exact. It runs an idle MODE 7 prompt, a
MODE 2 graphics loop, a sound loop, a disc load and an idle Master, prints the
average, median and worst instructions per field with the busiest functions
and an estimated time per field on a Pi 3B+ and a Pi 4 (from an assumed IPC,
so only a guide), and fails when an average is more than 2% over
`test/perf/baseline.json`. After a change that moves the cost on purpose,
refresh the baseline with `make qemu-perf PERF_UPDATE=1`.

Stretching the picture to fill the 720p screen costs about 4.8 million
instructions a field more than the 4:3 picture, 31% at the MODE 7 prompt and
16% in the MODE 2 loop (`mode7-stretch`, `mode2-stretch`), so a board
with little room left cannot hold it at 50 Hz, and the Display page does not
offer it there (see "Display options and boards" for which boards get which options).
Whole numbers cost about 2.4 million a field at MODE 7 (+15%,
`mode7-whole`); 4:3 costs nothing extra. Stretch costs the same on a Master
(`master-stretch`), and the frame rate counter 0.4% (`fps-on`).
Scanlines cost about 236 thousand instructions a field (1.7%) in the MODE 2
loop at the default picture, which has two rows to a source line at 720p
(`mode2-scan-light`, `mode2-scan-strong`; light and strong cost the same). A
stretched MODE 7 picture has 1.4 rows to a source line, so scanlines darken
nothing there and add nothing (`mode7-scan-light`).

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
