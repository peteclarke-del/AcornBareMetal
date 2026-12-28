# BBC Master architecture map and emulator design

This document maps the real BBC Master hardware first, then the emulator
design that reproduces it.

## 1. Scope and terms

- **Host** means the Master's own 65C12 and its I/O hardware.
- **Parasite** or **coprocessor** means a second processor on the Tube.
- **Field** means one 50 Hz picture period, 20 ms. "50 fps" here means
  one new emulated field is presented every 20 ms.
- **Base machine** is the Master 128. The other models are built by changing
  the fitted coprocessor, memory size or storage hardware.

### Models in scope

| Model | Host | Coprocessor | Notes |
| --- | --- | --- | --- |
| Master 128 | 65C12 at 2 MHz | None | 128 KB DRAM, 128 KB system ROM, four 16 KB sideways RAM banks as stock |
| Master Turbo | 65C12 at 2 MHz | 65C102 at 4 MHz, 64 KB | Internal Tube; 65SC12 opcode set |
| Master 512 | 65C12 at 2 MHz | Intel 80186 at 10 MHz, 512 KB plus 16 KB ROM | DOS Plus and GEM through the Tube; 1 MB expansion is an option |
| Master AIV (Domesday) | 65C12 at 2 MHz | 65C102 at 4 MHz | Adds SCSI, VFS ROM and a Philips VP415 LaserDisc player. Later stage |

The "512" is a **Master 128 with a 512 KB coprocessor board**. It is not a
512 KB host. The host always has 128 KB of DRAM.

Acorn's Master 512 literature gives the 80186 clock as 10 MHz. At least one
shipping board has been recorded at 8 MHz. The coprocessor clock is a
configuration value, defaulting to 10 MHz.

### Design decisions

| Area | Design | Reason |
| --- | --- | --- |
| Languages | C17 portable core; C++17 only in the Circle platform shell; AArch64 assembly only for measured hot paths. GPLv3-compatible release. | C gives predictable codegen with no runtime overhead. Circle needs C++17 and is GPLv3. |
| Models | Master 128 is the base machine; Turbo and 512 are configurations of it. | Matches the real product range with one host implementation. |
| Memory | The 128 KB DRAM is one physical pool behind a memory controller. Shadow, HAZEL, ANDY and sideways RAM are views of it. | Mid-frame ACCCON effects depend on the shared pool. |
| Sideways slots | All 16 slots take ROM or RAM, including 32 KB pairs. | View, ViewSheet, AMX and other support ROMs must run with unmodified MOS paging. |
| Display rate | 50 Hz is a real 50.000 Hz HDMI mode, paced by a 20 ms field deadline. | A 50 fps timer on a 60 Hz display does not reproduce the machine. |
| Cores | Core 0: host scheduler and CPU. Core 1: Tube parasite. Core 2: audio synthesis. Core 3: hard disc, VNC encoding and the MMB. Only core 0 changes Master state. | Uses all four Pi 3B+ cores with a single writer. |
| Tube and 1 MHz bus | PiTubeDirect-lineage coprocessors and Pi1MHz-lineage 1 MHz bus devices run on the same Pi as the Master, connected in memory. There is no external Tube or 1 MHz bus. | No GPIO bus timing; works on every supported Pi. |
| GPIO header | Free for peripherals that need real pins, such as RS423 on the UART. | The emulated buses never leave the Pi. |
| Coprocessors | Master 512 uses the PiTubeDirect-lineage 80x86 core; 65C102 reuses PiTubeDirect work. | Both are known to boot the target software. |
| Host CPU | The 65C12 core is accepted only after functional and cycle-timing tests. No JIT. A faster core or assembly hot path is used only if measurement shows the C core cannot hold the 20 ms field on a Pi 3B+. | CPU accuracy underpins video, Tube and timing-sensitive software. |
| Display targets | Pi 3B+ and Pi 4 at 1280x720p50. The Pi 5 kernel builds but has not been run, and the Pi 500 is untried; 50 Hz HDMI is not claimed until bare-metal mode setting works. | Circle cannot yet set the HDMI mode on a Pi 5. |
| ROMs and media | Copyrighted ROMs and software are never stored in the repository or built images. Tests use open ROMs or a private asset pack. | Keeps the project distributable. |
| Testing | One C17 scenario engine runs headless on a PC and bare metal on the Pi, with a Python host runner and a private asset pack. | The whole machine is tested the same way on both targets. |
| MMC | The unmodified MMFS 1.60 user-port builds (`MMFS/U/MMFS.rom` for the B and B+, `MMFS/U/MAMMFS.rom` for the Master) on a card at the User VIA, backed by a virtual FAT32 volume holding the `BEEB.MMB` named by `mmb` in the configuration. | The ROM already implements SD, FAT32 and MMB access; the emulated machine never sees the Pi's own filesystem. |

## 2. Physical architecture of the Master 128

### 2.1 Main components

| Ref | Device | Function |
| --- | --- | --- |
| IC14 | 65C12 | CMOS 6502-family CPU, 2 MHz, with 65C02 extensions and 65C12 timing |
| IC20 | CF30058 memory switch | Main/shadow RAM, sideways banking and HAZEL/ANDY mapping |
| IC15 | CF30050 I/O controller | Address decode for peripherals |
| IC21 | CF30049 peripheral bus controller | Separates fast CPU/ROM/RAM bus from slow and external buses |
| IC22 | HD6845 SP CRTC | Raster timing, screen fetch addresses, cursor and light pen |
| IC31 | CF30048 CRTC multiplexer | Maps CRTC addresses to the correct DRAM area |
| IC42 | VC2069 Video ULA (VIDPROC) | Pixel serialiser, palette, mode and flash control |
| IC32 | SAA5050 | Teletext character generator for MODE 7 |
| IC40 | CF30060 chroma generator | Analogue composite colour. Internal RGB path is what matters here |
| IC8 | 6522 system VIA | Slow data bus, keyboard, sound, RTC/CMOS, screen start, VSync interrupt |
| IC6 | 6522 user VIA | User port, printer port, AMX mouse and other User VIA devices |
| IC16 | CF30047 keyboard encoder | Scans the 93-key matrix and interrupts through system VIA CA1 |
| IC11 | 146818 RTC/CMOS | Clock, calendar and 50 bytes of battery-backed CMOS RAM |
| IC12 | SN76489 | Three tone channels and one noise channel |
| IC3 | WD1770 | Floppy disc controller for DFS and ADFS |
| IC49 | uPD7002 | Four-channel analogue-to-digital converter |
| IC45/48 | 6850 ACIA + serial ULA | RS423 and cassette serial path |
| IC24 | 128 KB system ROM | Fixed MOS plus sideways banks 9-15 |
| PL5 | 1 MHz bus | FRED/JIM pages and interrupts; hard discs and other expansion |
| PL6 | Tube | External second processor; internal coprocessors use SK1/SK2 |

### 2.2 Clocks and bus timing

- The master crystal is 16 MHz. The Video ULA divides it into the CPU and
  pixel clocks.
- CPU and fast ROM/RAM, plus the internal Tube, run at 2 MHz: 500 ns per CPU
  cycle, 40,000 cycles in a 20 ms field.
- CRTC, VIAs, ACIA, ADC and the external 1 MHz bus are slow-bus devices. On
  the Master the CPU clock is not switched to 1 MHz. The peripheral bus
  controller inserts slow bus cycles / wait states. Software can observe this
  cost, so it must be modelled.
- The CRTC fetches from DRAM in alternate slots to the CPU. Video fetch and
  refresh are part of the same memory scheduler. This is required for
  mid-frame effects and correct contention.
- The external 1 MHz bus is selected by ACCCON IFJ clear. The cartridge bus can
  replace it at FRED/JIM with IFJ set; internal cartridge accesses then run at
  the faster 2 MHz rate.
- The internal Tube and external Tube use the same Tube ULA protocol, but only
  one is selected by ACCCON ITU at a time.

### 2.3 Physical DRAM organisation

The 128 KB DRAM is one physical pool. It is **not** a set of independent
buffers for "main", "shadow" and "sideways". The memory controller overlays
and banks views of it.

| Physical region | Size | Logical view when selected |
| --- | --- | --- |
| Base RAM | 32 KB | `&0000-&7FFF` for CPU, screen and workspace; `&0000-&2FFF` is always base RAM |
| ANDY | 4 KB | `&8000-&8FFF` when ROMSEL bit 7 is set; otherwise hidden behind the selected sideways slot |
| HAZEL | 8 KB | `&C000-&DFFF` when ACCCON Y is set; otherwise MOS VDU driver is there |
| LYNNE | 20 KB | Shadow screen at `&3000-&7FFF` for VDU writes and/or CRTC display |
| Sideways RAM | 4 x 16 KB | Banks 4, 5, 6 and 7 when the links select RAM instead of ROM |

The 64 KB main region is 32 KB of base RAM followed by 32 KB that holds ANDY,
HAZEL and LYNNE. The other 64 KB is the four sideways RAM banks. That is the
full 128 KB.

The logical 64 KB CPU map is:

```text
&FFFF +--------------------------------------+
      | MOS vectors, reset and IRQ entries  |
&FF00 +--------------------------------------+
      | MOS ROM (fixed)                     |
&E000 +--------------------------------------+
      | MOS / VDU code, or HAZEL overlay    |
&C000 +--------------------------------------+
      | Selected sideways ROM/RAM (0-15)    |
      | ANDY overlay at &8000-&8FFF if set  |
&8000 +--------------------------------------+
      | Main screen, or LYNNE at &3000-7FFF |
&3000 +--------------------------------------+
      | Base RAM, user RAM, MOS workspace   |
&0000 +--------------------------------------+
```

FRED (`&FC00-&FCFF`), JIM (`&FD00-&FDFF`), SHEILA (`&FE00-&FEFF`) and the
MOS vectors (`&FF00-&FFFF`) sit over the top of the ROM map in the usual BBC
way.

### 2.4 ACCCON at `&FE34`

| Bit | Name | Set | Clear |
| --- | --- | --- | --- |
| 7 | IRR | Force an IRQ to the CPU | Normal |
| 6 | TST | `&FC00-&FEFF` read the MOS ROM | Normal |
| 5 | IFJ | FRED/JIM routed to cartridge sockets | FRED/JIM routed to 1 MHz bus |
| 4 | ITU | Internal Tube selected | External Tube selected |
| 3 | Y | HAZEL overlay at `&C000-&DFFF` | MOS VDU code at `&C000-&DFFF` |
| 2 | X | CPU always sees LYNNE at `&3000-&7FFF` | CPU sees main RAM |
| 1 | E | VDU-write auto-shadow | CPU sees main RAM, unless X is set |
| 0 | D | CRTC displays LYNNE | CRTC displays main RAM |

Important behaviours to reproduce:

- **D** selects the display source, not the CPU source. A write to D takes
  effect at the character being fetched; it can split the screen part way
  through a line.
- **E** redirects a CPU access to `&3000-&7FFF` to LYNNE only when the previous
  fetch was an opcode fetch from `&C000-&DFFF` and the current access is not
  an opcode fetch. This matches the flowchart in the Master Series Service
  Manual. It lets the MOS VDU driver write to shadow RAM without trapping
  user code.
- **X** redirects every CPU access, including opcode fetches and reads.
- **Y** pages HAZEL over the VDU driver. Software must clear Y before calling
  the VDU driver again.
- With D set, a CRTC address below `&3000` reads ANDY/HAZEL, not base RAM.
  Acorn's manuals do not state this. Real-Master tests (November 2026) report
  it, so model it as a hardware-verified edge case and pin the exact address
  translation in the memory-paging tests, not as a primary-documented rule.
- ACCCON is a 2 MHz fast-bus access. Acorn's Master Reference Manual lists
  the CRTC and Video ULA (including the palette) on the slow bus at 1 MHz;
  real-Master tests report unstretched 2 MHz palette writes to `&FE21`, so
  the Video ULA access timing has its own test.

### 2.5 ROMSEL at `&FE30`

| Bit | Use |
| --- | --- |
| 7 | Map ANDY into `&8000-&8FFF` |
| 6-4 | Reserved, zero |
| 3-0 | Sideways bank 0-15 in `&8000-&BFFF` |

The 16 sideways slots are:

| Slot | Content on a stock Master 128 |
| --- | --- |
| 0-3 | Two cartridge sockets, two 16 KB banks per socket: rear socket is slots 0/1, front (nearest keyboard) socket is slots 2/3 |
| 4-7 | Four 16 KB sideways RAM banks as stock; LK19 selects slots 4/5 between RAM and IC37 (32 KB ROM), LK18 selects slots 6/7 between RAM and IC41 (32 KB ROM) |
| 8 | IC27 16 KB socket; may be empty or hold a support ROM such as AMX mouse or ANFS |
| 9 | DFS, ROM ID 9 |
| 10 | ViewSheet, ROM ID 10 |
| 11 | EDIT, ROM ID 11 |
| 12 | BASIC IV, ROM ID 12 |
| 13 | ADFS, ROM ID 13 |
| 14 | VIEW, ROM ID 14 |
| 15 | MOS extras and Terminal, ROM ID 15 |

The fixed MOS image at `&C000-&FFFF` plus slots 9-15 is the 128 KB system ROM.
ROM 8 is a separate socket, not part of the system ROM. A 32 KB physical ROM
in a paired position appears as two consecutive logical banks.

Software must see full ROM semantics:

- A read from `&8000-&BFFF` returns the selected bank, except `&8000-&8FFF`
  when ROMSEL bit 7 is set.
- A write to a ROM bank is ignored. A write to a RAM bank changes it.
- ROMSEL reads back the selected value on the Master (unlike the write-only
  Model B register). The MOS also keeps its own copy at `&F4`; direct writes
  to `&FE30` can make that copy stale.
- A selected bank may be executed as language code, called as a service ROM,
  read by OSRDRM, or scanned for ROM headers. All 16 banks must support this.
- Sideways RAM banks 4-7 can be allocated for direct (ROM-style) use or data
  (pseudo) use. `*SRDATA` and `*SRROM` set each bank's allocation;
  `*SRREAD` and `*SRWRITE` (and their OSWORD 5 and 6 equivalents) copy between
  main RAM and sideways RAM using the selected addressing mode. Pseudo
  addressing aliases the four banks as a 64 KB data space, with the ROM-header
  gaps reserved. Banks also support the usual in-place ROM execution when
  selected directly.
- OSBYTE `&44` reports sideways RAM presence (`&0F` on a stock Master with
  all four banks fitted). OSBYTE `&45` reports which of banks 4-7 are in
  pseudo/data use; bits clear mean direct/ROM use.

### 2.6 Subsystems

**Video.** The CRTC supplies addresses and sync. The CRTC multiplexer maps
display addresses into base RAM or LYNNE according to mode and D. The Video
ULA serialises bytes into 1, 2 or 4 bits per pixel, applies the 16-entry
palette and flash, and inserts border. The SAA5050 handles MODE 7 attributes
and teletext graphics. The Master has modes 0-7 and shadow modes 128-135.
The renderer must follow CRTC registers, not a fixed mode table, so hardware
scrolling, split screens, mid-line mode changes, cursor and interlace work.
The digital RGB output is the reference. Analogue composite fringing and UHF
artefacts are out of scope.

The BBC machine keeps a log of video changes for each frame
(`bbc_vidlog.h`): the CRTC, video ULA, palette, screen wrap and display-bank
state at the frame start, then every write that changed one of them, stamped
with its CPU cycle offset into the frame. The log of the frame just finished
and the one in progress swap at each frame start. An unchanged write is not
logged, and a frame with more than 4096 changes is marked incomplete.

Vertical sync comes from a model of the 6845 counters (`bbc_crtc.c`) that
steps a scan line at a time: R0 sets the line length, R4, R5 and R9 the
frame, R7 and R3 the sync position and width, and interlace sync and video
adds half a line to each field. Sync raises and drops CA1 of the system VIA
at the line it starts and ends, and the PCR chooses the edge that sets the
flag. The machine looks up the next event on a copy of the counters, so it
pays one compare per tick, and the counters catch up only when a register
that changes them is written. While R0 or R4 is zero the frame keeps the
40000 cycle period.

A picture runs from one vertical sync to the next, and the log starts there.
A picture with no logged change is drawn by `bbc_video_render` from the
registers as they stand. One with changes is drawn by `bbc_video_render_log`,
which replays the counters from the snapshot a scan line at a time and
applies each logged change at the character after the one on the beam when
the write landed: one character clock, 8 or 16 pixels, the finest step the
6845 and the ULA share. Palette, ULA control (clock, pixel rate, cursor
width, flash), screen wrap and the display bank take effect in the span after
the write. CRTC writes go to the counters, so R12 and R13 are taken at the
start of the next CRTC frame as on the part, and a frame cut short by R4
(vertical rupture) starts a second screen part way down the picture. The
display delay (R8 bits 5:4) shifts a bitmap picture right by whole
characters when the field carries logged writes (the whole-field path does not
apply it); a teletext picture ignores it, as MODE 7 sets one. Interlace sync
and video shows both the even and the odd raster of each counter line, as a whole-frame picture does, so a picture is the same
height with or without a logged change. R0 to R11
read back as 0 and R12 to R15 as written, as on the part; R16 and R17
are the light pen latch: `bbc_crtc_light_pen` latches an address (the part
has no status register). Nothing in the machine
strobes the pen input yet, so they read 0. The horizontal sync position and
width (R2, R3 bits 3:0) are not used by the counters; the renderer reads them
through `bbc_crtc_hsync_start` and `bbc_crtc_hsync_width`. The memory
view of the debugger shows the values last written to R0 to R11. The
picture keeps the width it started with; lines with fewer characters are
padded with black. A line's length uses the character clock in force at its
end, so a clock change part way along rescales the whole line. Display memory is read when the picture is drawn, so a CPU
write to screen RAM during the picture is not placed on the beam. A
teletext picture is replayed row by row with the SAA5050 state carried across
the character spans of each line, so a CRTC change inside it applies where it
happens; a picture that switches between teletext and bitmap uses the
whole-field renderer. Teletext flash follows the SAA5050's six bit counter:
text is hidden for 16 fields of 64; b-em uses 32 and 16. The glyph rounding
was compared by hand with beebjit's smoothed glyphs and no test pins it; the
glyph sits in columns 1 to 5 of its cell, as in b-em and beebjit.

The machines draw through `bbc_video_render_cached` and
`bbc_video_render_log_cached`, and the Electron through a row compare. Each
render advances `bbc_frame_t.serial` and stamps every row whose pixels
changed with it (`row_serial`), and a change of picture size with
`geom_serial`. A reader keeps the serial it last drew and asks
`bbc_frame_row_changed_since` or `bbc_frame_changed_since`, so a field it
skipped is caught up on its next draw. The stamps sit after the pixels, so a
copy of the header and picture leaves them out.

A render whose inputs match the last one draws nothing. The inputs are the
CRTC registers R0 to R15, the ULA control and palette, the screen size latch,
the memory views, the cursor blink phase in use, the teletext flash phase
when the screen holds a flash code, the font, and a copy of the display
bytes the picture reads (the whole 1 KB for teletext). A logged picture is
compared the same way when its events are all palette writes: the events and
the counter snapshot join the key, and the window covers both the CRTC start
address and the snapshot's. Anything else renders and is stamped.

A teletext picture that changed keeps the rows it can. Each row remembers the
codes it was drawn from, whether it is the lower half of a double height pair,
the flash phase when it holds a flash code, and the cursor column and blink
phase when the cursor is on it. A row that matches is not drawn again and its
lines are not stamped; a row that is drawn is stamped only where its pixels
differ. Any change to the registers, ULA, memory views or font draws every
row.

A bitmap row expands each display byte through a 256 entry table of
character pixels for the ULA control and palette in force. Entries are filled
on first use and the table is emptied when either changes, so a palette
written on every scan line costs only the bytes each line draws. The cursor
inverts its characters after the row is expanded, found from the cursor
address rather than tested per character.

A picture that changes every field pays for the key, the window compare and a
row hash of the whole frame on top of the render. On the host, MODE 0 with all
of display memory rewritten each field costs about 0.15 ms a field cached
against 0.10 ms uncached, and 9 times less than the per-pixel expander it
replaced. Row hashes are 64 bit: a collision would leave one row stale until it
next changes. Keys are compared as bytes, so everything copied into one must
hold no padding (`bbc_crtc_t` is asserted to have none).

A bitmap picture that changed redraws only the character rows whose display
bytes differ from the last picture's, when the registers, palette, memory
views and blink phase are the same; the rest keep their pixels and stamps.

**VideoNuLA.** Design, not built. An optional replacement Video ULA, configurable on every BBC
model (A, B, B+, Master 128 and Master Compact). With it fitted, `&FE22` and
`&FE23` stop mirroring `&FE20` and `&FE21`:

- `&FE23` is a 4096-colour auxiliary palette. Two writes set one entry: colour
  index and red, then green and blue, 4 bits each; the entry changes on the
  second write. Physical colours map through it by default; in MODE 7 only
  colour 0 is remapped and stays black.
- `&FE22` takes a control code in the top nibble and a parameter below it:
  1 palette mode (physical or logical mapping), 2 horizontal scroll offset
  (0-7 bits, not MODE 7), 3 left blanking (0-15 bytes, not MODE 7), 4 reset
  extended features, 5 disable extended features until power-on (the A1 line
  is ignored again), 6 attribute modes, 7 8-colour attribute text modes, 8 and
  9 flash flags for colours 8-11 and 12-15.
- Attribute modes run the pixel clock at 6 or 12 MHz and take the low two bits
  of each byte as a colour attribute. Spectrum- and Thomson-style layouts are
  also selectable.
- The registers are write-only; all state resets at power-on. A second
  processor reaches them through OSBYTE 151.

The renderer applies the auxiliary palette after the original palette, so
palette writes within a scanline take effect at the right pixel. The
VideoNuLA support ROM and test discs come from the VideoNuLA pack.

**Sound.** The SN76489 (`src/emulator/bbc/sn76489.c`) is written through the
system VIA slow data bus and the addressable latch on Port B: latch bit 0
going low writes the Port A byte, and Port A writes while it stays low are
written too. It has three tone generators and one noise generator, clocked
at 250 kHz. The chip runs lazily, catching up to the CPU at each write and
at the end of each run. Its 250 kHz output passes through two 7.2 kHz
Butterworth low-pass stages, as beebjit does, so tones too high to hear
do not alias; it is then averaged into 48 kHz samples, 960 a field, through
a DC blocker. Audio is mixed at 48 kHz in emulation. The 1 MHz bus audio input is
an optional extra mixer input. Cassette and RS423 data are digital streams and
do not need to pass through the audio mixer.

**Keyboard.** The 93-key keyboard uses a modified 8 x 13 matrix. The encoder
scans it in free-run mode and raises system VIA CA2 on a key press (CA1 is
vertical sync); a release raises nothing. With scanning off (latch bit 3 low),
a write to port A sets CA2 only if a key is down in that column. The MOS
selects rows and columns through the slow data bus. Shift and Control do not
generate the interrupt. `bbc_machine_set_key_ghosting` makes three keys at the
corners of a matrix rectangle read the fourth as down, as the physical matrix
does (SHIFT and CTRL are on separate wires and never ghost); it is off by
default so that a USB keyboard's chords do not type phantom keys. The emulator will feed the raw matrix, not
translated characters; MOS auto-repeat, Shift/Ctrl behaviour and key scanning
stay in the emulated ROM. The encoder's rollover limit is part of the keyboard
model, not a USB limitation.

**VIAs, RTC and ADC.** Both 6522 VIAs need timers, shift registers, control
lines and interrupt flags. The system VIA also drives the slow data bus and the
screen-start latch. The 146818 supplies time and 50 bytes of CMOS, persisted in
a file. `bbc_rtc_clock.c` runs the clock from emulated cycles (one second is
2,000,000): seconds carry through to the year with leap years, BCD or binary
and 12 or 24 hour as register B selects, alarms with `&C0` don't-care bytes,
the periodic rate from register A, UIP in the 244 us before an update, and the
register C flags. The divider (register A bits 6:4) must read 010 for it to
run, and SET holds the update. The clock advances on each register access and
once per video event, so its IRQ reaches the CPU at field granularity. A new machine starts at 2000-01-01 00:00:00; the Pi build then sets it
from the board clock (`bbc_circle_wall_clock`) when that has been set, through
`acorn_machine_rtc_set_unix`. The uPD7002 ADC is at `&FE18-&FE1B` on the Master (not `&FEC0`, which
is the BBC B/B+ address). `bbc_adc.c` models the four channels as two
sticks (`acorn_machine_set_stick`): a write to the control register starts a
conversion of 4 ms (8-bit) or 10 ms (12-bit; the times are the BBC user
guide's and not checked on hardware), the status register shows busy,
then complete with the top two result bits, and the system VIA's CB1 is high
while busy and falls at the end. The machine checks one compare per cycle for
the completion time. Fire 1 of each stick is system VIA PB4 and PB5. System VIA port B reads the latch for output bits and the pins for the
inputs, so DDRB decides; PB6 and PB7 float high with no speech chip. A USB
mouse does not use the ADC in AMX mode.

The shift registers implement all eight modes, including the VIA-driven CB1
clock. On the user VIA, PB1 and CB1 are one wire. A user-port peripheral
(`bbc_user_port_t`) is told whenever the effective PB levels, the clock wire
or CB2 change, and drives CB2 and an external CB1 through
`bbc_machine_via_pin`. IRB on the user VIA reads latch bits for outputs and
pin levels for inputs. With ACR bit 7 set, PB7 reads the Timer 1 output: low
after a T1C-H write, then toggling at each underflow in free run or high
after the underflow in one-shot. With ACR bit 5 set Timer 2 counts falling
edges on PB6, which a user-port peripheral supplies through
`bbc_machine_via_pin(BBC_VIA_PIN_PB6)`. ACR bits 0 and 1 hold the port A and
B inputs at the active CA1 or CB1 edge, and reads return the held value.
CA2 and CB2 as inputs flag the edge PCR selects, both for the normal and the
independent modes. An ORA or ORB access clears the CA1/CB1 flag and clears
the CA2/CB2 flag only when PCR does not make it an independent interrupt;
register &F (ORA without handshake) touches no flag. CA2 and CB2 output
modes (handshake, one-cycle pulse, manual low and high) are driven by the
VIA, and the printer strobe is a rising CA2 after a low output.

**RS423 serial.** The 6850 ACIA at `&FE08-&FE0F` has status/control and
transmit/receive data registers, overrun, framing and parity status, and an
IRQ output. The write-only serial ULA at `&FE10` selects RS423 or cassette,
selects receive and transmit clocks, and controls the cassette motor. RS423
transmit data goes to a host byte stream sink. RS423 receive data comes from a
host byte stream source. RTS, CTS, DCD and break are modelled as line state.
The baud clock and word format drive the ACIA shift timing and status flags.
Tape frames are checked against the word format: a wrong parity bit sets PE
and a low stop bit sets FE, both held with the character until RDR is read; a
frame arriving with RDR full sets OVRN and is lost. Host bytes carry no parity
or framing errors.
MOS stream selection (`OSBYTE 2`, `3`, `205`), interrupt handling and flow
control stay in the emulated ROM. No physical serial port is required.

**Cassette.** Cassette uses the same 6850 ACIA and serial ULA. Cassette data is
a digital stream after the ULA's data/clock separator, not audio sent through
the 48 kHz mixer. The emulator models the motor relay, the 1200 Hz cassette
tone path, input comparator edges and output tone transitions. The MOS tape
format and 300-baud encoding stay in the ROM. Tape input is a UEF, CSW or captured
waveform read through `tape_src`. Tape output is recorded as UEF data chunks
and appended to the inserted UEF. Out-of-range motor and select bits are
kept as documented by the serial ULA model.

**Printer.** The User VIA drives the parallel printer. Port A (`&FE61`) carries
the 8 data lines through the output buffer. CA2 is the strobe output and CA1 is
the acknowledge input. Port B and CB1/CB2 belong to the user port, not the
printer. The emulator captures bytes when a strobe edge occurs and can assert
acknowledge or hold busy. `*PRINT`, VDU output and printer stream selection
are handled by MOS; the model does not interpret printer control languages.

**Floppy.** The WD1770 (`src/emulator/shared/wd1770.c`) sits at `&FE28-&FE2B`,
mirrored at `&FE2C-&FE2F`, with the drive control latch at `&FE24`: bits 0
and 1 select drive 0 or 1, bit 2 low holds the chip in reset, bit 4 picks
the side and bit 5 selects single density. INTRQ and DRQ are ORed onto NMI,
and the filing system moves every byte in its NMI handler. The chip works on
sector images: DFS images are FM with 10 sectors a track, ADFS images MFM
with 16, and a read in the wrong density finds no sectors, which is how DFS
and ADFS tell a disc's format. Two-sided images, `.dsd` and `.adl` alike,
interleave the sides track by track, as beebjit and b-em store them, even
though ADFS numbers an L disc's sectors through side 0 before side 1. Spin-up waits for six index pulses, and an
empty drive gives none, so a command on an empty drive waits until a disc
goes in or Escape is pressed, as on a real Master. Images are stored as
files on the SD card or read from a real drive through a Greaseweazle
(section 7.7).

The Model B has an Intel 8271 at `&FE80-&FE9F` instead (`src/emulator/bbc/i8271.c`),
which DFS 1.20 drives in non-DMA mode: every data byte and the final result
raise INT, wired to NMI. DFS reads the 8271 status at reset and disables
itself if the chip is missing. Drive select comes from the command's top two
bits and the side from bit 5 of the drive control output port, so DFS drive
2 is side 1 of drive 0. The chip works on sector images of 10 x 256-byte
sectors per track; sectors pass the head at the rate of a 300 rpm disc, so a
load takes as long as it did on a real drive. The image buffer belongs to the
frontend, which writes it back to the card when the machine marks it
changed.

The B+ keeps the Model B's map and adds 32 KB of RAM. 20 KB of it is a
shadow screen at `&3000-&7FFF`: bit 7 of `&FE34` makes the video read it,
and while that bit is set, accesses to `&3000-&7FFF` from code running in
`&C000-&DFFF` (the MOS VDU driver) reach it instead of main RAM. The
emulator decides this per access from the address of the last opcode
fetch, as it does for the Master's HAZEL-fetch shadow rule. The other 12
KB is paged RAM at `&8000-&AFFF`, switched in over the sideways bank by bit
7 of ROMSEL; code running in its last 4 KB also reaches the shadow screen.
Acorn's WD1770 interface sits at `&FE80-&FE9F`: the chip at `&FE84-&FE87`
and a write-only latch at `&FE80` with bits 0 and 1 for the drive, bit 2
for the side, bit 3 for single density and bit 5 low for reset. MOS 2.00
comes in a 32 KB ROM with BASIC, which the machine splits into the MOS and
slot 15.

**Cartridges and expansion.** Cartridge slots 0-3 are two sockets of two 16 KB
banks each: the rear socket is slots 0/1 and the front socket is slots 2/3.
Each socket can hold a 32 KB pair, or RAM instead of ROM. The connector exposes
only two 16 KB banks per socket: ROMQA (ROMSEL bit 0) selects the lower or upper
bank of the socket. Acorn's cartridge interface exposes A0-A13 plus ROMQA and
does not provide extra bank address lines. Larger cartridges, such as 128 KB
ones built around a 27513-style device, switch their own 16 KB blocks with an
internal latch driven by writes to cartridge space; they are optional
extensions, not base hardware. With ACCCON IFJ set,
FRED and JIM (`&FC00-&FDFF`) route to the cartridge sockets at the 2 MHz rate
instead of the external 1 MHz bus. Empty cartridge space and absent FRED/JIM
devices return the floating bus value. Cartridge ROM service, language and
ROMFS calls stay in MOS. Econet (68B54) is an optional module and is not part
of the stock Master. It can be a later plugin.

### 2.7 SHEILA I/O map used on the Master

| Address | Device |
| --- | --- |
| `&FE00-&FE07` | 6845 CRTC, address at `&FE00`, data at `&FE01` |
| `&FE08-&FE0F` | 6850 ACIA serial |
| `&FE10-&FE17` | Serial ULA |
| `&FE18-&FE1F` | uPD7002 ADC (Master), mirrored every 4 bytes |
| `&FE20-&FE23` | Video ULA control and palette; `&FE22-&FE23` are the VideoNuLA control and auxiliary palette when fitted |
| `&FE24-&FE27` | Floppy drive control |
| `&FE28-&FE2F` | WD1770 floppy controller |
| `&FE30-&FE33` | ROMSEL |
| `&FE34-&FE37` | ACCCON |
| `&FE38`, `&FE3C` | Network NMI off/on |
| `&FE40-&FE5F` | System VIA |
| `&FE60-&FE7F` | User VIA |
| `&FE80-&FE8F` | Master AIV SCSI controller (AIV only); otherwise expansion |
| `&FEA0-&FEBF` | 68B54 Econet ADLC (optional) |
| `&FEE0-&FEFF` | Tube ULA, registers 1-4 at `&FEE1`, `&FEE3`, `&FEE5`, `&FEE7` |

Unimplemented or absent devices must read as the real floating bus value, not
as zero. Some software probes for hardware in this way.

### 2.8 MMC and MMFS

The user supplies the unmodified MMFS 1.60 release. The B, B+ and Master all
use the user-port builds, `MMFS/U/MMFS.rom` and `MMFS/U/MAMMFS.rom`, so the
card sits on the User VIA: PB0 is MOSI, PB1 and CB1 share the clock line, and
CB2 is MISO. Card select is tied active. The ROM performs SD initialisation,
command handling, FAT32 lookup and MMB disc access itself. The emulator does
not replace the MMFS filing system or interpret `*CAT`, `*LOAD` or `*SAVE`.

MMFS drives the card two ways. Commands and responses are bit-banged through
PB0 and PB1 with the shift register in mode 0, which still shifts CB2 in on
each rising CB1 edge. Data bytes release PB1 and use shift register mode 2,
where the VIA clocks CB1 and sets IFR bit 2 after eight shifts. The clock line
idles high when no VIA output drives it. `bbc_machine_attach_mmb` hooks a card
to the user port and `bbc_machine_detach_mmb` removes it; the card sees every
change of PB0 or the clock wire, and a cold reset powers it down.

The card model (`src/emulator/shared/sdcard.c`) is an SDHC card in SPI mode, driven
one clock edge at a time. It samples MOSI on the rising edge and changes MISO
after the falling edge. It finds a command by its start bit and sends
responses as a bit stream, so MMFS can mix 1-bit, 7-bit and 8-bit clock
groups. A write's data token is found as a whole byte, counted from the end
of the command, and a command byte where the token is due abandons the write;
a reset of the machine drops any block in progress, so an abandoned write
never reaches the store. It answers CMD0, 8, 9, 10, 12, 16, 17, 18, 24, 25, 55 and 58 and
ACMD41, rejects CMD1, and answers anything else with an illegal-command R1.
It has no clock or random source: it leaves idle on the second ACMD41, so a
run is repeatable. With the write-protect flag set, block writes are refused.

A block store may answer that a block is not ready. A read then leaves MISO
high where the data token would come, as a card does while it fetches a block,
and asks again at each byte boundary; MMFS already polls for the token. A
write that is not ready is acknowledged at once and MISO is held low, the busy
signal, until the store has taken it.

The emulated card is a virtual FAT32 volume. It holds one fixed-size file,
`BEEB.MMB`, in its root directory. File data sectors map directly to offsets
in the file; FAT and directory sectors are generated in memory, with a single
cluster chain for the file. A fixed-size MMB does not change its cluster
chain when MMFS writes to a disc inside it, and the volume rejects any write
that would change the file system itself. The emulated machine never sees the
Pi's real FAT filesystem or any other file on the card.

The file's backing store is a pair of read and write callbacks, so the
machine does not care where the bytes live. The scenario harness mounts an
in-memory copy of the asset with `insert mmc` and the runner hashes the
original again afterwards. On the Pi (`src/platform_circle/live.cpp`) the
file, which can be 100 MB, is opened in place on the SD card and never loaded
whole, read-only when `mmb_protect` is set. The 8 KB header and each 200 KB
disc are read on first access into a cache of twelve, evicting the least
recently used clean one. Card access is one job at a time on core 3, in steps
of 32 KB, through the worker hook that the VNC encoder also uses; the file has
a fragment table, so seeks do not walk the FAT. While a slot loads, the card
model answers not ready and the emulation core carries on. Without a worker
the same jobs run on the emulation core.

Writes land in the cache and mark the 512-byte blocks they touch. Once no
write has come for 100 fields (two seconds), the marked blocks of that slot
are written back into the file and synced, one slot per field at most; the
file never changes size, so a failed write cannot damage the rest. Opening
the menu, resetting the machine and applying a new one bring the write-back
forward to the next fields. A failure is logged at most every ten seconds,
shown as "NOT SAVED" or "READ ERROR" on the menu's card row, and retried later
with the data kept in memory. A full cache of unsaved slots saves the oldest
one first. Changing the card waits for the writes to reach it, and a card
whose writes cannot be saved stays in place and stays attached to the new
machine. Power taken away before the write-back leaves the last changes
unsaved.

The `mmb` and `mmb_protect` keys of `config/acorn.ini` name the file and
whether MMFS may write; the menu's "MMC card" and "Write protect" rows edit
them, and a change takes effect with "Apply and reset", which rebuilds the
machine and reattaches the card. The MMFS ROMs go in sideways slots like any
other ROM.

Other MMFS builds in the release package (`M`, `T`, `E`, `P`, `G` and the
Pi1MHz `1` build) drive other physical interfaces and are not emulated.

MMFS in a slot above DFS is the filing system at boot, but it also claims
`*DISC`, `*DISK` and `*DRIVE`, so DFS can no longer be reached. The cards
`make_card.py` writes keep DFS above MMFS, as on the Master: the machine boots
to DFS and `*MMFS` selects the card.

### 2.9 Electron

The Electron is a separate core, `src/emulator/electron/elk_machine.c`, sharing the
6502 core, the harness and the audio ring with the BBC models. `acorn_machine.c`
puts both families behind one handle, so the scenario runner, the
configuration code and the live loop drive either.

Timing is in 2 MHz ticks. A scan line is 128 ticks and a field is 312 lines,
39936 ticks, 50.08 Hz; the live loop still paces a field at 20 ms. The ULA
holds the CPU before each bus cycle (`elk_cycle_ticks` in `elk_timing.c`):

| Access | Cost |
| --- | --- |
| ROM, OS, BASIC, expansion ROM | 1 tick |
| RAM, modes 4 to 6 | 1 MHz: 2 ticks, 3 from an odd tick |
| RAM, modes 0 to 3, in the first 80 ticks of a line with pixels | wait for tick 80, then a 1 MHz cycle |
| Keyboard (ROM page 8 or 9) and the 1 MHz bus at `&FC00` to `&FDFF` | 1 MHz |
| ULA registers at `&FE00` | 2 MHz (`ELK_ULA_REGISTERS_1MHZ`) |

`tools/qa/elk_cycles.py` is an independent model of a RAM loop under these
rules and checks the counts the contention scenario prints.

The ULA (`elk_ula.c`) holds the interrupt, ROM page, mode, palette and screen
address registers and draws into a 640 by 256 plane as the beam moves. The
beam covers one screen byte a tick (8 pixels in the 80 byte modes, 16 in the
40 byte modes), so a write to the mode or a palette register splits the line
at the byte after the one being fetched: the pixels already drawn keep the old
colours and the rest of the line takes the new ones. A mode change moves the
display end interrupt, which compares against the mode's line count at its
tick. Modes 0 to 6 are drawn; there is no teletext. The real time clock interrupt comes at the start
of line 100 and the display end interrupt at tick 112 of the last line with
pixels. These positions are not checked against hardware: Elkulator
raises the real time clock one line earlier, puts the display end at the
start of the line after the last one drawn, and alternates fields of 312 and
313 lines where this model keeps 312. The renderer returns the plane with `line_repeat` 2, so the canvas,
frame rate counter and remote display need no change.

The keyboard is read through ROM address space: for a read in page 8 or 9,
every column whose address line is low puts its pressed keys on D0 to D3
(`elk_keys.c`). Machine key numbers are 4 * column + row. PC keys reach the
Electron by BBC key number and the legend on the key.

Sound is the ULA's single square wave, `1 MHz / (32 * (divider + 1))`, in
48 kHz samples. The Electron has no text screen in memory, so scenarios read
`acorn_text.c`, a character grid built from the bytes passed to the OSWRCH
routine. The BBC uses the same grid for every mode but MODE 7: it follows a
fetch at the address WRCHV holds (refreshed each field), and MODE 7 is read
from screen memory. Text a program writes straight to screen memory in the
other modes is not in the grid.

The Electron is the `electron` model in `config/acorn.ini`; its default
system ROM is `ELECTRON.ROM`, the 32 KB image holding BASIC 2 and OS 1.00
(BASIC in the first 16 KB). Sideways ROM and RAM go in slots 0 to 7 and 12 to
15; slots 8 to 11 are the keyboard and BASIC.

Turbo boards give the CPU static RAM that the ULA cannot see, so those accesses
run at 2 MHz and are never held off, and a screen cannot live in the shadowed
range. The Slogger Master RAM Board in turbo mode shadows `&0000` to `&2FFF`,
the RAM below the mode 0 screen. In 64K mode it shadows all of `&0000` to
`&7FFF` except while the CPU is fetching from the MOS in `&C000` to `&DFFF`, so
the MOS still draws on the motherboard RAM; the board is mapped from reset, so
the Acorn OS gets the speed-up, and a write to `&FC7F` sets or clears the
mapping with bit 7 (set unmaps). MAME uses the same 12K; no measurement from a
real board is available. The OSTC's static RAM answers `&0000` to `&2FFF`
whatever the switch, as in its Verilog; with the switch off those accesses stay
at 1 MHz and held off by the ULA, which never fetches below `&3000`, so the
model treats the card as absent. The switch is fixed at start, so a mid-run
change that would swap two RAMs on a real card is not modelled.
`unrestricted_2mhz` is not real hardware: all RAM is fast and never held
off. The boards sit in `elk_machine.c` as a RAM redirect plus a cycle class;
the mode switch and the OSTC switch are configuration, read at start.

The keyboard has no FUNC chord path from text input: pasted or scripted text
drops `{`, `}`, `~`, `` ` `` and `\`, which need FUNC with another key, and
nothing is reported. Keys are ORed per column, so matrix ghosting is not
modelled.

Cassette is the ULA's own 1200 baud interface (`elk_tape.c`). It frames the
bytes itself: a start bit, eight data bits and a stop bit, a 0 as one cycle of
1200 Hz and a 1 as two cycles of 2400 Hz. The receiver follows a capture's
edge list, finds a frame at the first 1200 Hz half cycle after high tone and
counts the transitions in each bit cell; about 40 half cycles of high tone
raise the high tone interrupt. In output mode the transmitter idles in high
tone and records its transitions, so scenarios can capture a save and replay
it. Every tape format reaches the receiver as edge times from `tape_src.c`
(UEF, CSW or the BBC's text capture in `tape.c`); see `docs/tapes.md`.

Expansion boards sit on the 1 MHz bus at `&FC00` to `&FDFF`
(`elk_exp.c`). The Plus 3 has a WD1770 at `&FCC4` and a drive control latch at
`&FCC0` with the B+ bit layout: bits 0 and 1 select the drive, bit 2 the
side, bit 3 single density and bit 5 low resets the chip. INTRQ and DRQ drive
NMI. Its ADFS ROM goes in a sideways slot; the model reuses `wd1770.c` and the
disc image paths of the BBC.

The Plus 1 has an ADC at `&FC70` (four channels, two joysticks, a conversion
takes 160 ticks), a Centronics port at `&FC71` and a status register at
`&FC72`: bit 7 printer busy (always ready here), bit 6 conversion running,
bits 5 and 4 the fire buttons, low when pressed. Its ROM is an ordinary
sideways ROM in slot 12; the cartridge sockets are slots 0 and 1 (rear) and 2
and 3 (front), and a 16 KB cartridge shows in both slots of its socket. A ROM
smaller than 16 KB repeats to fill its slot. Bytes sent to the port are
collected for scenarios. Bit 6 of the status register follows Elkulator and the
Plus 1 ROM, which waits on it going low before reading the result; MAME has the
opposite sense. The channel byte picks the
channel in bits 0 to 1 and, in bits 2 to 3, the input it is measured against
(the neighbouring axis, nothing, or stick 1's Y), as Elkulator computes it.
The axes are negated, so right and down read low. The Pi's pad and
keyboard joystick code sets them with `elk_machine_set_stick` (through
`acorn_machine_set_stick`); with nothing mapped they read centre with no fire.

The First Byte joystick interface (`ELK_EXP_FIRSTBYTE`) is one read-only
register at `&FCC0`: bits 0 to 4 are up, down, left, right and fire, low when
active, from stick 0 with a dead band of a quarter of the travel. The Plus 3's
drive control and the ElkSD128 use the same address and take it first; the
configuration leaves the interface out when either is fitted.

The AP5 (`elk_ap5.c`) has one 6522 at `&FCB0`, run from the 1 MHz bus clock
(every second tick), with T1, T2, the shift register and its interrupt joined
to IRQ. Port B and CB1/CB2 are the user port, wired as on the BBC: an SD card
(`sdcard.c`, `mmc_volume.c`) sees MOSI on PB0, the clock on PB1 and CB1, and
returns MISO on CB2, so the "U" MMFS build works by bit banging or through
the shift register. The Tube connector at `&FCE0` to `&FCEF` (the eight registers twice) answers
when a second processor is fitted and reads `&FF` otherwise; its Q interrupt
joins IRQ. The machine steps the parasite every 16 ticks and before each Tube
access. A cold reset sets bit 5 of the Plus 1 support ROM's workspace byte at
`&0D6D`, the Tube switch that ROM keeps over BREAK. The VIA
code is a compact copy of the BBC user VIA's timer and shift register logic.

## 3. Sideways ROM and RAM design

Sideways support is a memory-controller feature, not a file-loader feature.

- Each of the 16 slots has a type: absent, ROM or RAM, and a size of 16 KB or
  one half of a 32 KB pair.
- The default Master 128 profile is: slots 0-3 empty cartridge, slots 4-7 RAM,
  slot 8 empty, slots 9-15 from the system ROM.
- A configuration file can replace any slot with a ROM image, make a slot
  writable RAM, or pair two slots into one 32 KB image. 8 KB and 16 KB images
  are accepted; smaller images are repeated in the 16 KB window as real
  devices would be, but the loader warns.
- The system ROM is loaded as a set of segments with a manifest. A 128 KB dump
  can be arranged as fixed MOS plus slots 9-15, or in another common dump
  order. The loader checks size, reset vector plausibility and ROM headers
  before accepting it. It must not silently place banks in the wrong slot.
- Writes to a ROM slot are ignored. Writes to a RAM slot are stored and read
  back. There is no separate "load ROM" path that bypasses bank semantics.
- SWR contents survive a soft BREAK but not a power cycle, as on real
  hardware. An optional persistence file can save them on shutdown. The
  default keeps the hardware behaviour.
- Sideways RAM used as a language or service ROM is executed in place. ROMs
  that try to detect RAM and refuse to run are expected to behave as they do
  on hardware; if a known ROM is installed in a RAM slot, any required
  configuration is the user's responsibility.
- Application ROMs such as View and ViewSheet come from the system ROM and
  must run from their normal banks. ViewSheet in particular uses bank paging
  and service calls.
- Support ROMs such as AMX mouse are ordinary 16 KB images in a free ROM slot
  (commonly slot 8 or a replaced bank 4). They need working Event and Keyboard
  vectors, User VIA interrupts and the real User VIA port. No special case is
  added for AMX beyond the mouse signal model.

### 3.1 RAM boards, cartridges and SD interfaces

`bbc_board.c` is the catalogue: each board has the models it fits, a kind,
the banks it provides as RAM and which of them keep a battery. One rule
(`bbc_board_fits`) decides what the menu offers and what the build accepts,
so a config file cannot fit what the menu would refuse. Boards that do not
fit are noted and left out of the build.

- **Model B and B+ boards.** Sideways boards (Solidisk, Ramamp, ATPL, Watford,
  Peartree and others) make banks RAM, optionally write protected or battery
  backed. Main-RAM boards (Watford 32K, Aries B20, Memex, Raven-20) replace
  &3000 to &7FFF through a latch; they use the `bx` memory path, which only
  those machines take, so the stock path keeps its speed. The 16K Model B
  mirrors its two 16K halves. The Watford 32K card answers &FFFC (whole 32K),
  &FFFE (motherboard) and &FFFF (board RAM from &3000); it ignores &FFFD, as MAME does. No
  documentation for the card was found, so that behaviour is unverified.
- **Cartridges.** The Electron's two sockets need the Plus 1: rear is banks 0
  and 1, front 2 and 3. The Master's slots 1 and 2 are banks 0, 1 and 2, 3.
  Each cartridge holds two banks. The ABR keeps both on battery and locks them
  through &FCDC to &FCDF. The AQR is a 256 KB store (`shared/aqr.h`) behind a
  page register at &FCFC, with unlock at &FCFD and lock at &FCFE (MAME's
  cart/aqr.cpp is the only source, so the register map has medium
  confidence). The two banks hold a copy of the selected page; a write to
  either goes to both and to the store, and the store follows the battery
  rule in the nvram file after the 16K banks. The ElkSD Plus 1 keeps its ROM in the first bank
  with RAM from &B600 up (`open_from`).
- **Edge boards.** The ElkSD64 is 32 KB of RAM in banks 12 and 13 and a
  bit-banged SD card on &FC71 and &FC72. The ElkSD128 is 128 KB in banks 0 to 7
  with a byte engine at &FC80 and &FC81 and a lock at &FC82 (bank 6 locks on a
  set bit, bank 7 on a clear one, opposite polarities as the hardware has
  them). The cards use `sdcard_t` and `mmc_volume`, as the BBC user-port MMC
  does; the engine runs lazily from the cycle count when a register is touched.
- **Battery RAM.** `nvram/<model>-<banks>.bin` on the card, named by the mask
  of battery-backed banks the machine reports (plus the stream size when it
  is not 16K a bank, as with the AQR), is loaded when the machine is
  built and written back by the live loop a couple of seconds after a bank
  changes and before a menu reset, never on the memory path. Pulling the
  power can lose the last interval of changes, as with discs.
- **Master cartridges.** The Master takes the cartridges as RAM or ROM banks
  0 to 3. FRED and JIM (&FC00 to &FDFF) go to the cartridge ROMSEL bit 0 picks
  when ACCCON IFJ is set, and read as the floating bus (&FF) otherwise; the
  ABR's lock registers (&FCDC to &FCDF) and the AQR's (&FCFC to &FCFE) are the
  devices behind them, and their locks clear on a cold reset. The MasterSD (revision 2) adds an SD interface at &FC80
  (SPI data) and &FC81 (status), behind the same IFJ gate, on the SPI engine the
  ElkSD uses (`shared/sd_spi.c`). The cartridge's MMFS is the sideways RAM
  build, which keeps its workspace in its own bank, so its image is loaded into
  the cartridge's RAM bank and put back by a cold reset. The engine works only
  when a register is touched, so it adds nothing to the per-field cost. Revision 1's registers are
  not known and are not modelled.
- **Elkulator.** A fork of Elkulator can force RAM into any bank
  (`-noram6` drops the stock bank 6 RAM, which is not hardware) and its
  control channel can peek the paged bank, so plain RAM banks can be
  compared byte for byte; it has no locks or cartridge registers.

## 4. Tube and coprocessors

Built: `tube_ula.c`, `tube_run.c` and one file for each processor. The
text below also describes the hardware of the Master Turbo and Master 512,
which the 65C102 and 80186 second processors model.

The Tube ULA has four byte registers in each direction, each with status and
control bits. Register 1 from parasite to host is a 24-byte FIFO. Registers 3
and 4 have special two-byte and interrupt behaviour. The host side is at
`&FEE0-&FEE7`; control bits are set with bit 7 and cleared with bit 7 clear.
Parasite reset is held while the P control bit is set and released when it is cleared. The host tests for
a Tube by trying to change the control bits. That probe must work when a
coprocessor is configured and fail cleanly when none is fitted.

Only one Tube is active at a time. MOS selects internal or external with
ACCCON ITU and `*CONFIGURE INTUBE/EXTUBE`. Both may be fitted, but only the
selected one appears to the host. The host MOS still handles keyboard, screen,
sound and filing systems while the coprocessor runs a language or program.

### Tube host code

The Master's MOS holds the Tube host code. On the Model B and B+ it is in a
filing system ROM that answers service calls `&FE` (Tube present?) and `&FF`
(Tube initialisation). The ROM scan flags an image as a Tube host when the
hash of its first 32 KB is in a short list in `bbc_romscan.c`: DNFS 1.20, the
Acorn 1770 DFS 2.xx family, Watford, Solidisk and Slogger DFS ROMs and a few
others, each checked by booting a 6502 second processor with it fitted. A ROM
that merely looks like a host is not trusted, since many do not answer. ADFS
1.30 is not on the list: it did not start the Tube in the same check. The
flag is stored in the ROM index. Configuration and the Expansions page use the
same test and offer a Tube on the B and B+ only when a fitted ROM has it; the
Electron needs the host ROM in the Plus 1 slot. The setting stays in
`acorn.ini` when it is left out.

### 4.1 Master Turbo

- 65C102 at 4 MHz with 64 KB RAM, on the internal Tube.
- CPU profile is 65C02 plus the Rockwell bit instructions used by the 65C102
  (BBR/BBS/RMB/SMB), with the instruction timing used by that part.
- The banner "Acorn TUBE 65C102 Co-Processor" and Tube-aware language start
  are acceptance tests.

### 4.2 Master 512

- Intel 80186 at 10 MHz default, 512 KB RAM and 16 KB ROM. 1 MB expansion is
  an optional memory size.
- Memory map: `00000-3FFFF` is the lower 256 KB; `40000-7FFFF` is the upper
  256 KB; `80000-BFFFF` aliases the upper 256 KB because LMCS decodes only the
  bottom 256 KB and the bank split is not driven by A18; `C0000-FFFFF` is ROM,
  repeated every 16 KB because UMCS is active in the top 256 KB and the ROM is
  16 KB. The 1 MB variant needs LMCS disconnected so A18/A19 address the two
  512 KB banks, plus a two-byte ROM patch that restricts UMCS to the top
  64 KB (`F0000-FFFFF`). DOS Plus 2.1 supports memory expansion; this is an
  optional configuration from the 512 technical sources, not the default.
- Tube registers are in 80186 I/O space at even ports `80h-8Eh` (status/data
  pairs for registers 1-4; register 3 data is `8Ah`) because PCS1 selects the
  Tube ULA. INT0 is driven by Tube PIRQ (80186 interrupt `Ch`), and INT1 is
  wired to PCS0. INT2 and INT3 are unconnected. Tube NMI is not connected.
  DMA0 is driven from DRQ0 by Tube DRQ for register 3 transfers; DMA1 has DRQ1
  tied high. Timer 0 output refreshes DRAM RAS/CAS and Timer 1 output drives
  the 80186 NMI. The 80186 timers, interrupt controller, DMA and chip-select
  setup are required. A generic 8086-only core is not sufficient.
- The Master 128 remains the I/O processor. DOS Plus and GEM output still
  reach the Master screen through the Tube, so the 50 Hz Master video path is
  unchanged.

### 4.3 Coprocessor choices

- **65C02 and 65C102:** run on qe6502 in its WDC model, one bus cycle per
  tick, behind the Tube ULA model in `src/emulator/shared/tube_ula.c`. The
  parasite sees 64 KB of RAM, the ULA at `&FEF8-&FEFF` and a 2 KB boot ROM at
  `&F800` until its first access to the ULA. `tube_run.c` ties the parasite's
  clock (3 MHz for the 6502 second processor, 4 MHz for the 65C102) to the
  host's 2 MHz cycle count.
- **80186:** the 80x86 core of PiTubeDirect (Faux86/Fake86 lineage), in
  `src/cpu/cpu80186/` and `tube_80186.c`. It has the 80186 instruction set,
  up to 1 MB of RAM with the 16 KB client ROM repeated at the top, the Tube on
  I/O ports `&80` to `&8E`, and a one-channel DMA that the Tube's NMI steps by
  a byte.
- **Z80, 6809 and ARM2:** the PiTubeDirect simulators in `src/cpu/yaze/`,
  `src/cpu/mc6809nc/` and `src/cpu/mame_arm/`, behind `tube_z80.c`,
  `tube_6809.c` and `tube_arm2.c`. All run on the Model B, B+, Master and
  Electron. Each simulator keeps its registers in static variables, so one
  of each kind runs at a time.
- The 32016, 65816, PDP-11, OPC, F100 and RISC-V parasites are not built. They
  can be added behind the same Tube endpoint.

## 5. 1 MHz bus, BeebSCSI and Domesday

Built: the bus, JIM RAM, the SCSI hard disc adapter, the Music 5000 and
BeebSID. Not built: the BeebSCSI services port, VFS and LV-DOS volumes, and
Domesday support.

The external 1 MHz bus exposes:

- FRED: `&FC00-&FCFF`, decoded by NPGFC.
- JIM: `&FD00-&FDFF`, decoded by NPGFD. `&FCFE` (high) and `&FCFF` (low) hold
  the JIM page, which makes the 256-byte window address up to 64K pages
  (16 MB); `&FCFD` holds a device select that devices may read.
- IRQ and NMI lines, reset, read/write, 1 MHz clock and two address lines for
  the page selects.

`src/emulator/shared/bus1m.c` is the registry. A device lists the FRED
addresses and JIM pages it answers; the registry refuses an overlap (a JIM
device marked as a shadow may sit over another's pages and wins them), routes
accesses, and answers the paging registers once any device is fitted. The BBC
range reaches it for `&FC00-&FDFF` (on the Master only when IFJ is clear); the
Electron reaches it through the AP5, which can pass the whole range or only
the narrow window some boards decode. Each device gets the host cycle count
with every access, may supply `run`, `irq` and `reset` hooks and, if it makes
sound, an `audio` hook that adds its frames to the field's stereo mix.

The devices are:

1. **JIM RAM** (`bus_jim.c`), 1 to 16 MB behind the window. The Pi takes the
   memory from the top of its heap (`bbc_platform_alloc_big`).
2. **BeebSCSI-style SCSI hard discs** (`bus_scsi.c`) behind the Acorn host
   adapter at `&FC40`, using `.dat` images with an optional `.dsc` geometry
   file, eight units. The Pi opens an image in place on the card and reads and
   writes a sector at a time on core 3, and the adapter answers busy until the
   sector is there, so a slow card never holds up a field (each write is
   synced before it completes). With the secondary cores off, the access runs
   in the bus call and a write can cost a field. QEMU's card is too fast to
   show either; the disc's cost on core 0 is unmeasured.
3. **Music 5000** (`bus_music5000.c`), a shadow device over JIM pages `&30` to
   `&3F`. Register writes are logged against the host clock and replayed as
   the field's 48 kHz frames are rendered, so a note starts where the program
   wrote it.
4. **BeebSID** (`bus_beebsid.c`), the FastSID model at `&FC20` to `&FC3F`,
   with the same write log.

Both synths keep two logs (`bus_wlog.h`). The host side logs writes as they
happen; `audio_post`, called on the machine's thread, hands them to the synth
side and fixes the field's output window, and `audio` then touches only the
synth's own state. On a board with a spare core the live loop calls
`bus1m_audio_async` and a worker on core 2 runs `bus1m_audio_step`, so the
synths render while the next field runs and the mix is one field behind. A
field the worker has not started is rendered by the machine thread, and a reset
or a machine change finishes the field in flight first. If the host log
overflows within a field the synth takes the device's current state at the
next post instead of replaying the lost writes.

Floppy images go through the WD1770 and 8271 as before. VFS / LV-DOS read-only
volumes for Domesday-style software are not built.

Domesday scope is split:

- **Stage A:** Master Turbo + SCSI hard disc + VFS ROM, reading Domesday data
  volumes and F-code media data at the SCSI level. v1 includes this stage.
- **Stage B:** emulate the VP415 media side, including F-code handling and
  genlocked LaserDisc video overlay onto the Master display. This is a later
  project. It is not required for the first release.

## 6. USB input mapping

USB is handled by the Pi. The emulated Master never sees a USB stack. USB HID
keyboard and mouse events are converted into the electrical behaviour of the
original devices.

### 6.1 Keyboard

- A boot-protocol USB HID keyboard is read by Circle. Hubs and hot-plug are
  supported by the platform USB stack.
- Each USB key is mapped to a Master matrix row and column. Host layouts can
  be selected. Default is a UK physical layout with the Master's key positions.
- The matrix stores pressed keys. The encoder's 2-key rollover and ghosting
  behaviour are modelled; extra simultaneous keys do not make the machine
  appear to have unlimited rollover.
- Auto-repeat is generated by the MOS and the keyboard encoder, not by USB.
  To emulate the encoder's repeat, the emulator holds the matrix state and lets
  the keyboard encoder produce repeated key events.
- BREAK is mapped to a configurable key (for example Pause or End) and has a
  CTRL+BREAK combination. BREAK resets the host CPU and peripherals but not
  DRAM, matching hardware. Power-on reset is a separate action.
- The numeric keypad, cursor keypad and all ten function keys are part of the
  matrix.

### 6.2 AMX mouse on the User VIA

Design, not built: the emulator has no mouse.

The AMX mouse is a three-button quadrature device on the User Port. From the
AMX pinout:

| Signal | User VIA connection |
| --- | --- |
| X pulse | CB1 |
| Y pulse | CB2 |
| X direction | PB0 |
| Y direction | PB2 |
| Left button (active low) | PB5 |
| Middle button (active low) | PB6 |
| Right button (active low) | PB7 |

PB1, PB3 and PB4 are left alone, as the AMX documentation says. A USB HID
relative mouse maps:

- Horizontal movement to X pulse and X direction.
- Vertical movement to Y pulse and Y direction.
- Left, middle and right buttons to PB5, PB6 and PB7.

Movement is accumulated in fractional steps so a high-resolution mouse does
not lose or gain distance. A quadrature rate limiter prevents overrunning the
6522 interrupt handling, as the SmallyMouse2 adapter does for real BBC
machines. The pulse edge, not a timer poll, drives CB1/CB2. Only one User Port
device can be active at a time; enabling the AMX profile connects the mouse
model to the User VIA.

The AMX mouse ROM is a normal sideways ROM. It sets up the User VIA, hooks the
Event and Keyboard vectors and counts CB1/CB2 interrupts. No AMX-specific
shortcut is placed in the emulator.

The Master 512 uses a two-button Acorn mouse on the same User Port, with a
different pin profile. The same quadrature engine has selectable `amx3` and
`acorn2` profiles. Wheel and extra USB buttons are ignored unless explicitly
mapped.

## 7. Emulator structure

```text
+----------------------------------------------------------------------+
| Pi platform layer (Circle + HAL)                                     |
| boot, MMU/caches, cores, timers, USB HID, SD/FAT, HDMI, audio, GPIO  |
+----------------------------------------------------------------------+
| Front end and services                                               |
| config, ROM loader, media images, input mapper, presenter, audio     |
| mixer, HDD service, diagnostics, frame/deadline counters             |
+----------------------------------------------------------------------+
| Portable emulation core (no Circle dependency)                       |
| Master128 machine                                                    |
|   scheduler + memory controller + 65C12                              |
|   CRTC + Video ULA + SAA5050                                         |
|   SN76489 + system VIA + user VIA + RTC/CMOS + ADC + serial          |
|   keyboard encoder + WD1770 + cartridges + 1MHz bus + Tube ULA       |
| Tube endpoint -> 65C102 (Turbo) or 80186 (512)                       |
| 1MHz devices -> BeebSCSI SCSI + VFS volumes + JIM                    |
+----------------------------------------------------------------------+
| Host build of the same core for automated tests and trace tools      |
+----------------------------------------------------------------------+
```

The core is a library with no direct hardware access. The platform layer is
replaceable. This lets the same code run headless on a PC for regression tests
and on the Pi for real use.

The core's source is split by machine under `src/emulator/`, with unit tests
under `test/emulator/` in the same layout:

| Folder | Holds |
| --- | --- |
| `shared/` | code more than one machine uses: the machine handle (`acorn_machine.c`), the CPU interrupt line helpers (`acorn_cpu.h`), the 6522 VIA core (`via6522.c`), the key event queue (`keyq.c`, behind both keyboards), the SHIFT+BREAK disc boot (`acorn_boot.c`: holds SHIFT until the first disc command or MMB card block, then a field or two more; `acorn_machine_boot` refuses an empty drive 0, a boot option of 0 or a missing filing system ROM, and holds `D` or `A` with SHIFT where the filing system is chosen by key), the WD1770, the SD card and its FAT volume, the SPI byte engine in front of it for the ElkSD128, ElkSD Plus 1 and MasterSD (`sd_spi.c`), cassette bit timing, tape formats (`tape_src.c` over `tape_uef.c`, `tape_csw.c`, `tape_wav.c` (through the `tape_pcm.c` audio decoder) and `inflate.c`; `tape_write.c` and `tape_file.c` for saving) and the audio sample ring |
| `bbc/` | the BBC Micro family (Model B, B+ and Master 128 in one core), its video, the 8271 and the SN76489; `bbc_machine_internal.h` holds the core's private state for the files that implement it, `bbc_timing.h` the 1 MHz hold on the slow device ranges, `bbc_rtc.c` the Master 128 clock and CMOS RAM, `bbc_sound.c` the sound chip catch-up, `bbc_cassette.c` the cassette bit timing, `bbc_serial.c` the 6850 ACIA and RS423 port, `bbc_keyboard.c` the key matrix, key queue and typed text, `bbc_rom.c` the ROM slots, the system ROM, the no-ROM stub mode, the text snapshot, `bbc_memmap.c` the Master 128 SHEILA register map, and `bbc_media.c` the discs, the MMC card and the printer capture |
| `electron/` | the Electron core, its ULA, keyboard, cassette and expansions |

A chip or module moves to `shared/` once a second machine uses it. Each folder
is on the include path, so headers are included by name alone.

### 7.1 Core 0: deterministic host scheduler

Core 0 owns all Master-visible state and is the only core that changes it.
Time is counted in 16 MHz master ticks. One field is exactly 320,000 ticks.

The scheduler is event-driven, not a 16 MHz busy loop. The fundamental events
are:

- CPU bus cycles at 2 MHz, stretched for slow peripherals.
- CRTC character cycles at 1 MHz, with 8-dot serialisation inside each
  character. MODE 7 uses the SAA5050's 6 MHz dot timing.
- 1 MHz bus cycles when FRED/JIM is selected.
- VIA timers, RTC ticks and tube FIFO events.
- Start-of-frame and VSync deadlines.

At each event the memory controller resolves the CPU or CRTC address through
the current ACCCON/ROMSEL/IFJ state. This single path handles base RAM, LYNNE,
HAZEL, ANDY, sideways ROM/RAM, FRED/JIM/SHEILA and the MOS ROM. There is no
second "video memory" copy. A D-bit change is visible to the next CRTC fetch;
an E-bit access depends on the previous opcode fetch. This is what makes
mid-frame tricks work.

Core 0 produces a video event stream for the rasteriser and an audio sample
stream for the mixer. It also exposes the Tube ULA host registers and the
1 MHz bus registers to the device models.

### 7.2 Core 1: Tube coprocessor

Built, in `tube_run.c` and `live.cpp`.

When a coprocessor is enabled, core 1 runs the parasite:

- 65C102 at 4 MHz for Master Turbo.
- 80186 at 10 MHz for Master 512.

The Tube ULA endpoint is shared between core 0 and core 1. Each direction uses
single-producer/single-consumer FIFO state with acquire/release operations.
The status bits, register sizes, interrupt behaviour and reset handshake
follow the Tube ULA, not a generic socket.

The parasite runs in one of two modes (`tube_run.c`). In same-core mode the
host machine runs it from its own bus accesses, so a run is exact and
repeatable; the harness and the scenarios use it. In own-core mode core 0 only
publishes its 2 MHz cycle count, and a worker on core 1 runs the parasite up to
that time plus a lead of 16 host cycles, in slices of 32 parasite cycles. The
publish and the worker's sleep flag are sequentially consistent, so a worker
cannot sleep through a publish. Core 0 pays an atomic store and a load on a
line the worker reads, every 16 cycles and on each Tube access. QEMU shows
none of that cache traffic and it is not yet measured on a Pi, so the cost
table charges core 0 nothing for an own-core parasite. A worker more than
1 ms behind runs flat out and counts the event; the host never waits for it.
When the published time stops (menu open) the worker sleeps until the next
publish wakes it. The clock is exact in the long run; the phase against the
host is not repeatable. Reset, ROM load, a write that clears the ULA's
registers, and removal park the worker first. The simulators keep their
registers in statics and take their machine from the first run, so a second
parasite can be built while the first is live.

For the Master 512, the 80186 timers, interrupt controller, chip selects and
DMA0/Tube DRQ path are part of the parasite model. The Master 512 ROM is run
as supplied, not patched for our convenience (except the optional 1 MB
configuration described in the 512 technical sources).

If the 80186 cannot hold full speed on the Pi 3B+ alongside the host work, the
80186 core is optimised on its own core. Reducing the coprocessor clock is a
diagnostic option, not the default. The 80186 load is measured on a Pi 3B+
first.

### 7.3 Core 2: video presenter

Core 2 receives the scanline/character stream from core 0, converts it to
pixels, scales and presents it. Core 0 performs the real CRTC/DRAM fetches, so
core 2 never reads emulated RAM and cannot race the CPU.

Output format:

- Primary: 1280x720 progressive at 50 Hz exact. The 4:3 BBC raster is fitted
  into a 960x720 pillarboxed area with nearest-neighbour or sharp scaling.
- Fallbacks: 1920x1080p50 (1440x1080 pillarbox) and 720x576p50 (full 4:3).
- Frame rate is set by the display mode, not by an internal sleep. Pixel clock
  divided by total pixels x total lines gives exactly 50.000 Hz:
  - 1280x720p50: 74.25 MHz / (1980 x 750) = 50 Hz.
  - 1920x1080p50: 148.5 MHz / (2640 x 1125) = 50 Hz.
  - 720x576p50: 27 MHz / (864 x 625) = 50 Hz.
- The image is double buffered. Core 2 renders the next field into the back
  buffer and flips at the host VSync boundary.
- Interlaced emulated modes produce 50 fields per second. On a progressive
  display each field is presented as one 50 Hz frame; bob or weave is a
  configurable presentation choice, not a change to emulation.
- Optional scanline shading and sharp-bilinear scaling are presentation
  filters only. The default is a clean, sharp 4:3 image.

On Pi 3B+ and Pi 4 the HDMI mode is selected by firmware in `config.txt`
(`hdmi_group=1`, `hdmi_mode=19` for 720p50, with 31 or 17/18 as fallbacks).
On Pi 5 the mode cannot yet be set; see section 8. The live presenter does
not depend on the mode: it takes the frame buffer's size, depth and pitch as
granted, scales by whole numbers and centres, and is paced by the 50 Hz
emulation clock rather than by vertical sync.

### 7.4 Core 3: services and I/O

Core 3 handles everything that can block on wall-clock or file I/O:

- Circle USB HID polling and hot-plug events, pushed into a lock-free input
  queue for core 0.
- SD/FAT file access, ROM loading after boot, floppy and hard-disc sector
  reads and writes.
- Feeding the audio ring from the mixer and refilling cleared buffers.
- Logging, telemetry and persistent CMOS writes.
- Encoding remote display updates (section 7.7).

Work reaches the secondary cores through a table of eight workers
(`bbc_circle_add_worker_on` names the core and a context pointer;
`bbc_circle_add_worker` means core 3). A core calls its workers in a loop and
sleeps until an event when none found work. Removing a worker waits for two
passes of its core, so the caller can then free what the context points to.

No file operation runs on core 0. A WD1770 or SCSI command is turned into a
sector request. Core 3 completes it asynchronously and posts a completion with
an emulated bus time. Core 0 raises the controller interrupt when the
emulated operation time expires. This keeps disc latency plausible and keeps
core 0 deterministic even if the SD card stalls.

Card writes made while a machine runs go through an ordered queue
(`src/frontend/card_queue.c`). Core 0 hands over a copy of the data and
carries on; the core 3 worker runs the writes one at a time in the order they
were queued, ahead of the MMC card's job, and core 0 collects each result
once a field and calls the completion callback, so notices and problems are
raised on core 0 only. A queued write that has not started is replaced by a
newer write of the same file. Eight writes can wait; when the ring is full or
the copy cannot be allocated, the write runs on core 0 after the earlier
writes of that file, and fails with "card queue busy" if those do not finish
within a quarter of a second. With no worker the write runs inline. Restarting the
board waits up to ten seconds for the queue to empty. FatFs is guarded by a
lock held by one core at a time, so core 0 reads and core 3 writes cannot
overlap: a menu listing or disc load on core 0 waits for a write in progress
(up to about 100 ms for a log, tape or disc), and the MMC card's reads wait
behind it the same way. A control port operation on a file with a write
pending waits for that write. The tape job reads without yielding, as the
scheduler has no per-core state. Halt and power-off do not drain the queue;
only a restart and a disc flush do. The log (`ACORN.LOG`), the disc images, the battery-backed RAM and
the ROM index are saved this way, and so is the tape's output: a job on core 3
reads the tape file, joins the output to it and writes it back, and core 0
loads the joined data without reading the file again. An eject, a reset and a
control port file operation on a mounted image wait for their image to reach
the card, and refuse if it cannot.

### 7.5 Frame and audio pacing

- The tick source is a free-running Pi system timer. Frame starts are scheduled
  on absolute 20 ms boundaries, not "20 ms after the last frame finished", so
  error does not accumulate.
- Each frame gets one new field and one new audio block of 960 samples at
  48 kHz. Audio and video share the same 50 Hz frame boundary.
- The normal target is to finish frame work before the next boundary with
  margin. If a frame overruns, the emulator still completes the next frame;
  it does not drop emulated time and does not silently skip video. Missed
  deadlines, worst frame time and audio ring low water are counted and logged.
- An optional 60 Hz display fallback uses 5:6 cadence (five new fields in six
  display refreshes) and is clearly reported as non-50 Hz. It is not the
  acceptance mode.
- The display must accept 50 Hz. A 60 Hz-only monitor cannot show true 50 fps
  without judder or frame repetition.

Audio output path:

- All boards: HDMI audio through Circle's direct HDMI sound device
  (`CHDMISoundBaseDevice`, no VCHIQ), 48 kHz in chunks of 1920 words. On the
  Pi 4 it drives HDMI0 only. The Pi 5 has no analogue jack; I2S is optional.
- The mixer runs at 48 kHz, 16-bit stereo. Core 3 keeps the output ring full;
  core 0 produces exactly 960 samples per field. The machine's own sound is
  mono and is copied to both sides; 1 MHz bus synths add their left and right
  frames to it (`acorn_machine_take_audio_stereo`).

### 7.6 CPU core strategy

The CPU is the highest-risk accuracy component, especially the 65C12.

- **65C12:** start with a small bus-cycle 65C02 core (qe6502 is the first
  candidate: small, MIT-licensed, explicit one-bus-cycle interface, Rockwell
  and WDC profiles). Add a 65C12 profile and verify it. Required differences
  include 65C02 opcodes, fixed `JMP (ind)` taking 6 cycles, BRK/IRQ clearing
  decimal mode, +1 cycle for decimal ADC/SBC, 65C12 read-modify-write timing,
  no undefined-opcode traps and correct flag behaviour. If the candidate
  cannot pass the 65C12 timing corpus, switch to a proven 65C12 core such as
  the one tested in beebjit. The rest of the emulator talks only to a CPU bus
  interface, so this choice is replaceable.
- **65C102:** the 65SC12 control store of the qe6502 core, at 4 MHz.
- **80186:** use the PiTubeDirect 80x86 core lineage (Faux86/Fake86).

All three CPU models have C cores as the primary path and are linked through
a narrow C bus interface. CPU acceptance is not "it boots BASIC". Each model
must pass functional and cycle-timing tests, including bus-cycle traces,
before it is used for video or Tube work.

### 7.7 Configuration, runtime menu and media

The SD card holds a text configuration, ROM images and media:

```text
/config/acorn.ini     saved configuration
/roms/<folder>/       ROM images; the folder name says which machines a ROM suits
/software/discs/      disc images, where the menu's file browser opens
/software/tapes/      cassette images
/software/mmc/        MMFS MMB container named by `mmb`, read and written in place
                      through the emulated MMC card
/nvram/               battery-backed RAM kept between runs
```

A new installation starts as a BBC Model B with BASIC 2 and DNFS;
the Master and the other machines are chosen from the runtime menu.

A configuration describes the machine as hardware: model, RAM size, slot
contents and write permissions, and disc images. It contains no patches for
particular programs. Coprocessor, VideoNuLA, mouse and joystick settings are
planned. `config/acorn.ini` holds the selected
model and the disc drives, then one section per model with its system ROM,
character ROM and every filled sideways slot, so each model keeps its own
ROM set (`src/frontend/bbc_config.c`):

```ini
machine = master128
drive0 = discs/games/elite.ssd
drive0_protect = 1
mmb = software/mmc/BEEB.MMB
mmb_protect = 0

[modelb]
system_rom = OS12.ROM
font_rom = SAA5050.ROM
slot15 = BASIC2.ROM
slot14 = DNFS.ROM

[bplus]
system_rom = BPOS2.ROM
font_rom = SAA5050.ROM
slot14 = DFS223.ROM

[master128]
system_rom = MOS320.ROM
font_rom = SAA5050.ROM
slot4 = ram
```

The Master's own sideways RAM (slots 4 to 7) and the ROMs in its 128 KB
system ROM (slots 9 to 15) are present whatever the file says; a slot entry
there replaces them. In the same way the B+ system ROM brings BASIC into
slot 15 unless the section fills that slot.

**Runtime menu.** F11 opens a text menu, drawn by the presenter over the
paused machine; F11 closes it, and so does Escape on the main page. The menu logic
(`src/frontend/bbc_menu.c`) is plain C, tested on the host, and draws into an
80 by 32 character grid; the Pi side (`src/platform_circle/live.cpp`) feeds it
USB keys, reads folders through FatFs and carries out its actions. It has the
look and keys of the VICE text menu: a stack of pages (Machine, Disc drives,
ROMs and RAM, Expansions, Reset, Speed, Display and remote, Joysticks, Settings management),
each built row by row on demand, with a framed message box for errors. Up
and Down wrap, Left, Backspace or Esc goes up a page, and F11 or Esc on the
main page closes the menu. Closing goes through `bbc_menu_close_request()`:
with a machine change waiting (`pending()`: machine, MMB, per-model
configuration, which holds the Tube) it opens the prompt page instead, with
Apply and reset, Keep for later (cursor here) and Discard. Keep sets
`menu->keep`, and the next `bbc_menu_open()` puts the waiting fields back on
top of the running configuration, so settings applied at once since are not
undone. Esc on the prompt returns to the main page. Show keyboard keeps the
waiting changes the same way.
The key that closes the menu or the keyboard overlay is held back by
`bbc_keyhold`: the USB usages down in the last report and the viewer keysym
that closed it are stripped from what the machine sees until each has been
released, so Escape does not reach the BBC.
Settings management saves the settings, loads the saved ones or restores the
defaults into the copy being edited; Apply puts them to use. A page of choices
opens with the cursor on the current one.
The grid's 8 by 16 pixel glyphs fill the 640 by 512 remote canvas and fit
720p at one-to-one.
The ROMs and RAM pages list what a scan of the card finds
(`src/frontend/bbc_romscan.c` classifies images by their headers and vectors;
the scan starts in `rom_folder`, default `roms`, and takes files whose path
and size match a line of `roms/INDEX.TXT` from that index without reading them
(`bbc_romindex.c`; `tools/romindex.c` writes it for the card builder, and the
menu hands a changed index to the platform to write back; a line is trusted when path and size match, so a ROM replaced by one of the same size keeps its old title until `INDEX.TXT` is deleted); it decides which machines
each image works on from the catalogue `bbc_romcat.inc`, generated by
`tools/gen_romcat.py`, and failing that from the folder name), ask which slot a sideways
ROM goes in using the one slot rule in `bbc_config.c` (`bbc_config_slot_check`:
banks that only a fitted cartridge provides, such as the Electron's 0 to 3,
banks a board holds as RAM, the B+'s slot 15 when its 32K system ROM holds
BASIC, and, for a 32K image, an odd slot or a locked one above it are not
offered, and the build skips a ROM aimed at one), and show the
main RAM size of each machine from a table in `bbc_menu.c` (16K or 32K on
the Model B, 64K or the B+128 on the B+). It selects the machine (Model B, B+, Master 128 and
Electron), its ROM and RAM slots and its disc images, and saves the
settings. Changes that need a reset are held as pending until "Apply and
reset", which builds the new machine and powers it on; if the new machine
cannot start, the old one carries on. Each option applies in one of three
ways:

| Applies | Options |
| --- | --- |
| Immediately | Disc and tape insert/eject, tape rewind, write protect, picture size, scanlines, status bar; later VideoNuLA, mouse and joystick mapping, audio volume |
| Apply and reset | Machine, sideways ROM and RAM slots, RAM size, expansions, the Tube processor and clock, 1 MHz bus devices |

Named configurations and blank disc images in the menu are still to come.

**Tape.** The Disc drives page ends with a Cassette tape block: insert
(file browser on `software/tapes`), eject and rewind. `tape` in
`bbc_config_t` holds the path; `BBC_MENU_TAPE` and `BBC_MENU_TAPE_REWIND`
reach `load_tape()` in `live.cpp`, which reads the file and calls
`acorn_machine_load_tape()`; the format is sniffed there and a refusal comes
back as text for the menu status. That call restarts the tape at its first
edge, so rewind is a reload; an empty image ejects. `BBC_MENU_TAPE_NEW`
writes a blank UEF. Output the machine records (`tape_write.c`) is appended
to the inserted UEF by `write_back_tape()` once the motor has been off for
`WRITE_BACK_FIELDS`. Apply and the first build load the saved path as they load discs.

**Picture size.** "Picture size" on the Display page (`picture = 4:3`,
`stretch` or `whole`, default 4:3) applies at once. `bbc_scale_plan()`
(`src/frontend/bbc_scale.c`, plain C, host-tested) turns the frame size, line
repeat and screen size into the picture's size, position, horizontal scale
and rows per source line. 4:3 uses one whole scale for both axes. Whole
numbers picks each axis's own whole multiple. Stretch fills the screen: the
presenter builds each output line through a column map held in a table, and
picks the source line for each output row, so the per-pixel work is one table
load. Whole-number scales repeat each source pixel in a
loop per scale, with no divide (`bbc_present_line()`, `src/frontend/bbc_present.c`,
host-tested). On AArch64 scales 1 and 2 expand sixteen source pixels a step
with a table lookup per colour byte plane; the host test runs that path over a
scalar copy of the few intrinsics and compares it with the plain loop.
The presenter keeps the render serial it last drew and a signature of the
layout (plan, depth, picture, scanlines, bar and panel rectangles,
frame geometry). With the same signature it builds and copies only the output
rows whose source row `bbc_frame_row_changed_since` reports, and none when
`bbc_frame_changed_since` is false; anything else, or an `invalidate()`,
redraws every row. The row loop is `bbc_present_rows()` in
`src/frontend/bbc_present.c`, host-tested against a full redraw for each
picture mode, scanline setting and depth, with a panel hole and a
status bar. The line buffer caps the width at 4096 pixels. The remote display is
not affected: its canvas is a fixed 640x532 and the viewer does the scaling.

**Scanlines.** "Scanlines" on the Display page (`scanlines = off`, `light` or
`strong`, default off) applies at once on HDMI only. A source line is shown
in `lines` output rows (its line repeat times the scale); the lower half of
those rows is dark, so the bright part stays centred on the line, and a
doubled-line picture at scale 1 alternates bright and dark rows.
`bbc_scale_row_dark()` decides per output row and `bbc_scale_dim16/32()`
build one dimmed copy of the line per source line, with shifts and masks:
light keeps 1/2 + 1/4 of each channel, strong 1/4 + 1/8. With scanlines off
the presenter does one extra compare per row and no other work. The remote
display sends 8-bit palette indices that a viewer scales itself, so dimmed
rows would need extra palette entries and would be blurred by the viewer: it
is not supported there.

**Status bar.** `statusbar = off`, `on` or `activity` (default on) turns on
one row of lights along the bottom of the screen, on HDMI and on the remote
display. `acorn_machine_status()` reads the front panel from state the
machine already keeps, with no side effects: the lock LEDs (the BBC latch
bits 6 and 7, active low; the Electron's caps LED), the cassette motor and
tape position, each fitted drive's motor, head track and side, and the card.
The disc controllers and the SD card count the data bytes or blocks they
move; `bbc_status_update()` turns a change of count into a light that stays
lit for 120 ms, so a one sector read is seen. `bbc_status_items()` lays the
reading out as items placed in font cells, each with a legend, and both back
ends draw from that list with `bbc_statusbar_paint()`. A machine shows only
what it has: the Electron has no shift light, drives only with a Plus 3 and
a joystick interface only with a Plus 1 or Plus 3.

The items form one row centred in the bar. First the machine: a lamp each for
power (green), CAPS LOCK (red) and SHIFT LOCK (amber), as on the keyboard;
each drive with its number and head track, its lamp amber while the motor
runs, green reading and red writing; the tape position and motor, with
`PLAY` while the motor runs; the SD card (green reading, red writing); a
Tube lamp when a second processor is fitted (it stays dim: Tube activity is not reported); and the two joystick ports
as a cross of four squares and a fire button, lit as the stick was last
sent to the machine. Then the host: a
lamp each for a viewer (`VNC`) and a control client (`CTL`), lit while one
is connected. These items are centred and keep their places whatever their
state; the tape item is as wide as its longest legend. After them, only
while they apply and without moving the rest: `MUTE`, `OC` with the clock
ratio, `THR` when the SoC holds the clock down, `WARP` above real time and
`PAUSE` while a debugger holds the machine. Speed and frame
rate are not on the bar; the frame rate counter shows them. Nothing on the
bar is a message. When the bar is too narrow the least useful item goes
first, in the order mute, overclock, control, viewer, Tube, the sticks, the
card, tape, the lock lamps, the drives, then warp, throttle, power and pause.

On HDMI, `bbc_statusbar_layout()` puts the bar at the bottom edge. It is
the font's cell height plus four rows, doubled on screens 1440 wide or more,
and spans the screen's width in whole cells. If the picture leaves less room
than that it moves up as far as it can; a picture that fills the screen
(stretch) has no bar rather than one over it. The presenter skips the rows
under the bar and repaints only the items that differ from what is on the
screen, rebuilding the list only when the status changed. The remote display
is a fixed canvas, 640x512 for the 4:3 picture plus the bar rows, and a viewer may
ignore a size change, so the canvas is always 640x532: the picture's 512 rows
and 20 rows under them for the bar, black when the bar is off. It uses the BBC red, green and
yellow for the lamps, since the canvas palette has no other. With the bar off
the canvas is as before. `activity` shows the bar while a drive, the tape
motor or the card is lit and for 2 s after, then clears it. The notice
levels do not silence it. It is hidden while the menu or the keyboard
overlay is up.

**Cost of the display options.** `src/frontend/bbc_host.c` describes the
board (family, cores, clock, instructions per clock) and `bbc_cost.c` judges
whether it holds 50 Hz with an option on. Units are thousands of AArch64
instructions per 20 ms field. A board's budget is 85% of one core
(`clock x IPC x 20 ms`); an option fits when `16300 + 1.3 x cost` is within
it, where 16300 is the busiest option-free machine (Master at the BASIC
prompt, measured) and 1.3 is the margin on the option's own cost. Options
that cost nothing are never held back.

| Board | Clock, IPC | Budget | Source |
| --- | --- | --- | --- |
| Zero 2 W, unknown | 1.0 GHz, 0.8 | 13.6M | scaled |
| Pi 3A+, 3B, 3B+ | 1.4 GHz, 0.8 | 19.0M | scaled |
| Pi 4, 400, CM4 | 1.8 GHz, 1.5 | 45.9M | scaled |
| Pi 5, 500, CM5 | 2.4 GHz, 2.0 | 81.6M | scaled |

| Option | Cost | Source |
| --- | --- | --- |
| Stretch | 10.8M | 4.8M measured at 720p (MODE 7), x2.25 for 1080p |
| Whole number | 5.4M | 2.38M measured at 720p (MODE 7), x2.25 |
| Scanlines, light or strong | 1.0M | 0.24M measured at 720p (MODE 2), x4 |
| Stretch with scanlines | the sum | stretch dims no extra rows at 720p |
| Status bar, on or on activity | 0.08M | 34k measured at 720p (disc loop, `disc-bar-on`), x2.25; idle it adds 1k (`mode7-bar-on`) |

The IPC figures are assumptions: only a Pi 4 and a Pi 500 are available to
test. The 1080p scaling is not measured either, since QEMU draws at 720p.
Stretch and whole numbers therefore need a Pi 4 or later, scanlines and the
status bar a Pi 3 or later, and 4:3 any board. The bar is judged last, with the
picture and scanlines that resulted; a board that cannot hold it runs with it
off and logs one line.

Other options were looked at the same way and are not held back. The frame
rate counter costs 68 thousand instructions a field (0.4%, `fps-on`). The
keyboard overlay and the notice line draw a text panel only while shown. The
armed control port costs 0.77M more than an idle one (`control-armed`), set
by a user who is debugging, as are `profile` and `trace`, which run the debug loop and cost 1.7M more (`control-profile`, `control-trace`); a board whose budget is below the base cost is
already short without it. The remote display encodes on another core and
draws a fixed 640x532 canvas (the 640x512 picture and a 20-row status bar under it) whatever the picture options say.

On a Pi 4 the firmware may report less than the table's 1.8 GHz; the lower
clock is used, so the budget follows it. A scenario that needs an option the
board would refuse sets `host = pi4` in `acorn.ini` (QEMU's board reports a
Pi 3B).

**Add-ons.** `src/frontend/bbc_addon.c` lists the second processors and 1 MHz
bus devices with a cost per field and applies the same budget. The machine's
base load (`bbc_cost_base_k`: 16300 for the BBC range, 12500 for the
Electron) plus the display options in force sit on core 0. An add-on whose
cost, with the margin, fits what is left runs there. Otherwise a parasite
runs on core 1 and a synth on core 2, where the whole budget is free, if the
platform can run them. A machine that cannot hold 50 Hz alone, a BBC model on
a Zero 2 W, is given no add-ons. The menu lists only the add-ons that fit and
names the rest in one line (`bbc_addon_left_out`).

**Overclock.** The overclocked loop costs about 1.1 M instructions a field
plus 4.6 M for each extra CPU tick per hardware cycle (measured at the MODE 7
prompt: 5.7 M at 2x, 33 M at 8x; a Master at 4x takes 13 M), so
`bbc_cost_overclock_k()` grows with the ratio. A Pi 4 holds up to 4x, a Pi 5
holds 8x, and a Pi 3 and a Zero 2 W hold none. It is
judged after the display options and added to them: a rate that fits alone but
not beside a stretched picture is lowered to the next rate that does, with
the same one-time log line and dim menu text. `max` is offered when 2x fits;
the live loop then picks the ratio itself, starting at 2x, which is the
figure charged to the add-on budget. `bbc_governor_field()` judges
the host time of each field over windows of 50: above 85% of 20 ms it halves
the ratio (never under 2x) and waits ten windows, under 40% it doubles it, up
to `bbc_cost_overclock_ceiling()` (at most 64x). It is idle while fast
forwarding.

**Keyboard overlay.** The overlay draws the keyboard that is connected,
picked by `bbc_input_source_t` (`bbc_kbdlay.h`). A USB keyboard, the only
source today, is drawn by `src/frontend/bbc_pckbd.c`: an ISO-UK main block
(ANSI once `bbc_pckbd_variant()` has seen the US backslash and not the UK
keys) and the navigation cluster, no keypad because the key map sends
nothing from it. Each key shows its cap and, under it, the machine function:
`bbc_keymap_usb()` gives the BBC key and the BBC legends in
`src/frontend/bbc_kbdlay.c` name it (Shift and Ctrl are the modifier keys).
On the Electron, keys it lacks (`elk_key_from_bbc_ikn()`) show `-`. The
emulator's own keys come from `bbc_hotkeys[]` (`src/frontend/bbc_hotkey.h`)
and are marked. A real Acorn keyboard on a GPIO matrix would use
`bbc_kbdlay_render()`, which draws the BBC or Electron keys themselves. A
remote viewer maps by character, so its keys can differ from the drawing.

The main menu row "Show keyboard" (`BBC_MENU_SHOW_KEYBOARD`), Scroll Lock
(USB 0x47, or the X11 keysym 0xFF14 from a viewer) or Alt+K
(`bbc_chord_alt_k()`, the same chord from a viewer) in `live.cpp` renders
the 80 by 32 grid and draws it as a menu-sized panel without blacking the
screen (`presenter::draw_panel`); the remote canvas gets the same panel on a
cleared canvas, which it nearly fills. While it is open the presenter,
counter is skipped and every key is swallowed: the first new
press closes it. Held keys are released on opening and ignored on closing, as
for the menu. No setting is needed.

**Joysticks.** `src/frontend/bbc_joy.c` turns host input into the
`joy_stick_t` the machines take (`acorn_machine_set_stick`). The platform
normalises a pad into a `bbc_pad_t` (left stick, right stick, d-pad bits and
buttons by number); `bbc_joy_stick_from_pad()` then applies the dead zone,
which is cut off and the rest rescaled so full travel stays full, the choice
of stick or d-pad, the per-port inversion and the two fire buttons. A
keyboard joystick is six USB usages (cursor keys, right Ctrl and right Alt by
default; modifiers are usages 0xE0 to 0xE7). `bbc_joy_keys_strip()` removes
them from a report so they do not also press matrix keys. The module has no
hardware code and is covered by `test/frontend/joy_test.c`. The Joysticks
page (`PAGE_JOYSTICKS`, with `PAGE_PADKEYS` under it) edits `config.joy`; the
`BBC_MENU_JOYSTICK` action makes the live loop copy it, and the live loop
feeds the pads' state to `bbc_menu_set_joy()` while the menu is open.
`bbc_joy_nav()` turns a pad's reports into menu keys (edge detected, with
repeat); the live loop feeds it every field so Start works with the menu
shut, and sends its keys to the menu while it is open.

**Boot screen.** `src/platform_circle/boot_screen.cpp` draws the owl
(`src/frontend/owl.png`, dark ink on a transparent background; the build
runs `tools/owl_to_c.py`, which crops it to its ink, scales it to 600 lines
and writes one brightness byte a pixel to `bbc_owl_art.inc` in the build
folder, and a host test checks the result fits a 720-line screen) straight
into the frame buffer as soon as the screen starts, white on black, at the
largest whole zoom that fits. One status line in the console font sits below
it. While it is up `write_all_console()` sends text to the status
line instead of the screen; the serial port still gets everything.
`bbc_boot_end()` clears the screen. It is called before the first frame is
drawn, and when the live loop returns for a card with no live machine, so
the runner's and any fatal error's text starts on a clean console.

**Start-up problems.** `src/frontend/bbc_problems.c` holds a fixed list of
problems found while reading `acorn.ini`, building the machine and loading
images, each a code with a file, a line and a detail; the texts and fixes are
in one table. `bbc_report.c` lays the list out as pages of the menu's grid.
The live loop shows it before the machine runs: it times out when a machine
exists and waits for a key when none does. A clean start adds nothing and
draws nothing. With no machine for want of a
system ROM the page is the first-run page, `bbc_report_firstrun()`, which also
shows the remote display address as soon as the network has one.

**Notices.** Every message about what the machine and its surroundings are
doing has a kind (`src/frontend/bbc_notice.c`): `viewer`, `control`, `disc`,
`card`, `network`, `menu`, `timing`, `input`, `machine` and `error`. Each
kind has a level in `config/acorn.ini` as `notice.<kind> = show`, `log` or
`quiet`. Show and log both write the line to ACORN.LOG and the on-screen log; quiet
does neither. The defaults show `viewer`, `control`, `disc` and `network` and
log the rest. `error` is always shown and the parser refuses any other level
for it. Only the levels that differ from the default are written. Nothing is
drawn over the picture or on the status bar. `bbc_layout_make()`
(`src/frontend/bbc_layout.c`) places the frame rate counter in the margins
round the picture: the top right of the screen beside the picture, else the
top margin on the picture's right edge. Only when no margin is big enough
does it fall back onto the picture, at its top right corner (never over the
bar); the presenter then leaves that area out of the frame copy, so it does
not flicker. A slot the counter has left is cleared to black. The layout
also names a `surround` rectangle, the whole screen, for a later bezel. The
remote canvas picture area is 640x512 with no margin, so the counter falls back there.
**Log column.** `src/frontend/bbc_logpane.c` keeps the last 32 lines of
console text in a ring (120 characters a line, control characters dropped) and
wraps them to a width when they are read, so a margin that changes with the
picture re-wraps. `bbc_logpane_fit()` places it in the left margin of the
layout, above the bar and below a counter that sits in the margin, and gives
nothing when the margin holds fewer than eight cells. Once the boot screen
ends, `bbc_circle_console_pane()` makes `write_all_console()` put text on the
serial port and into a queue (`src/frontend/bbc_logq.c`, a flag-guarded byte
ring, entered with interrupts masked, so any core, task or interrupt may write) instead of `CScreenDevice::Write()`;
Circle's own logger writes only to its in-memory sink. The live loop empties the queue into the
ring at the start of each field. `presenter::draw_log()` repaints the margin
from the ring, from the top, only when a line arrived or the presenter
cleared the whole screen since the last paint (an epoch counter); the menu,
report and overlay do not draw it, and the clear that follows their closing
brings it back. Before the boot screen ends the console writes to the screen;
the live loop never returns, so the pane stays on. The remote canvas has no margin and no column.

`bbc_circle_notice()` (live.cpp) is the one entry: the platform layer's log
lines, the remote display and the control port all post through it, and
ACORN.LOG gets every notice that is not quiet, and the control and remote
notices reach the log column only when their kind shows. The serial console is not
filtered. The Notices page under Display and remote cycles each kind and
applies at once.

**Frame rate counter.** "FPS counter" in the menu (`fps = on` or `off` in
`config/acorn.ini`, off by default) shows a small readout at the top right of
the screen, outside the picture when there is a margin and on its corner
when there is none, on HDMI and on the remote canvas. It applies at once and is not
held for "Apply and reset". It is drawn over the output after the field has
been rendered, so the machine never sees it and the scenario harness and
host/Pi parity are unaffected. While the menu is open it is hidden and its
count restarts when the menu closes.

Once a second the reading is the machine's speed and the frame rate, as
`SPD 100%  50.0 fps`. The speed is the emulated fields run in that second
against the 50 a real machine runs; the rate is the fields presented divided
by the time they took, to one decimal place. A field is presented when
the live loop has copied it to the frame buffer. The reading is drawn in
white, or in red if any field in that second was late. A field is late when
any of these holds:

- it started more than `FIELD_LATE_US` (2 ms) after its scheduled 20 ms
  boundary, measured when the loop's wait ends;
- the loop was five or more fields behind and restarted its timing (a
  resync, counted in the statistics line);
- it was not presented.

The counter (`src/frontend/bbc_fps.c`) is plain C, tested on the host: it
turns each field's presented and late flags into a reading, and draws it with
the menu's font into a surface of 1, 2 or 4 bytes per pixel, the 16 or 32 bit
frame buffer or the 8 bit remote canvas. The panel is drawn a line at a time
in cached memory and copied out, a few hundred pixels a field, from the
system timer that the loop already reads, with no mailbox call.

Design, not built: removing VideoNuLA at run time makes `&FE22`/`&FE23` mirror `&FE20`/`&FE21`
again and drops its palette and attribute state, as unplugging it would.

**Disc images.** The menu browses the SD card and mounts images into the
emulated drives: `.ssd` and `.dsd` (DFS), `.adf`, `.adl` and `.adm` (ADFS).
A double-sided image occupies both surfaces of one drive, so the DFS sees
drives 0 and 2. An image can be in only one drive at a time. Writes go back
to the image file two seconds after the last one, and before an eject or a
new machine: the file is written under a new name and then renamed over the
old one, so a failed write leaves the old file whole and the changes stay in
memory to be tried again. A write-protected image rejects writes as a real
disc would. The write-back runs on the emulation core for now; it moves to
core 3 later.

**Remote display.** With `remote = on` the Pi serves the screen over VNC on
port 5900, so it can run headless on the network:

```ini
remote = on
remote_password = acorn
hostname = acorn
# ip, netmask, gateway and dns fix the address; DHCP otherwise
```

The RFB server (`src/frontend/rfb_server.c`) is a byte-stream state machine
with no sockets, tested on the host. It speaks RFB 3.3, 3.7 and 3.8, with no
security or VNC authentication (challenges from the hardware RNG), Raw and
Hextile encodings, any true-colour pixel format and colour-map mode, and it
sends only the 16x16 tiles that changed. The frame is a 640x532 canvas (picture and status bar rows) of
palette indices (`src/frontend/bbc_canvas.c`): eight BBC colours plus four
five ink and three paper colours for the menu, which the remote viewer sees too.

On the Pi (`src/platform_circle/remote.cpp`) Circle's network stack runs as a
cooperative task on core 0, which the emulation loop yields to once a field.
The loop draws the canvas and bumps a frame counter; the network task copies
the canvas and hands it to core 3, which encodes the update while core 0
emulates the next field. If core 3 is still busy the update waits and the
next one carries the later frame, so a slow viewer drops frames rather than
slowing the machine. Received keys go through a ring that the loop drains
once a field, at most one key change every other field so the MOS keyboard
scan sees each press.

`src/frontend/bbc_netwatch.c` is the state of the network as pure code: no
device, link down, waiting for an address, up. `src/platform_circle/netwatch.cpp`
polls Circle's net device and subsystem twice a second from a task, feeds the
state, logs each change, and acts on the schedule it returns (log a "still
waiting" line, restart the DHCP exchange, restart link negotiation). It posts
the up and down notices, asks the live loop to save `ACORN.LOG` when the
network first comes up or a wait gives up, and runs the optional wait at boot
on the boot screen's status line. `tools/circle-patches/net-watch.patch` adds
the Circle hooks it uses; the calls are compiled out when the Circle tree
lacks them (`CIRCLE_NET_WATCH`).

Viewer keys arrive as X11 keysyms and map by character
(`src/frontend/bbc_keysym.c`): the mapping picks the BBC key and forces
SHIFT on or off as the character needs, so `"` types `"` whatever the
viewer's layout. Clipboard text is typed through the same path as the menu's
text entry. Sound is not sent.

**Greaseweazle.** Design, not built. A Greaseweazle on a Pi USB port reads real BBC and Electron
floppies. Core 3 speaks the Greaseweazle USB protocol, captures flux and
decodes it: FM for single-density DFS (10 sectors of 256 bytes) and MFM for
ADFS and double-density DFS (16 sectors of 256 bytes). Two modes are offered:

- copy the whole disc into an image on the SD card, then mount it;
- mount the physical drive directly. Tracks are read on first access and
  cached, so the emulated WD1770 sees normal sector timing after the first
  read of each track.

Writing back to a real disc comes later and needs explicit confirmation in the
menu. The protocol follows Greaseweazle's own host tools (public domain). The
Acorn format table follows AcornFileForge's Greaseweazle layer (MIT).
Circle's USB CDC serial support has to be confirmed on the Pi 3B+ before this
work starts.

The Master's system ROM is mandatory for boot. Without it the firmware shows a
clear diagnostic on screen and serial console; it does not pretend to be a
Master with missing ROMs.

### Control port and debugger

The control port is a line protocol for stopping, stepping, inspecting and
editing the running machine, moving files on the card and loading BBC BASIC.
It is C17 with no sockets, so the host tests drive it over a fake transport.

- `src/emulator/shared/acorn_debug.c` holds the breakpoint, watchpoint and
  stop state. While nothing is armed the machines run their ordinary loops;
  arming selects a second loop that checks at each instruction fetch, so the
  idle cost is a pointer test per field.
- `src/frontend/ctl_proto.c` parses lines and frames replies; `ctl_machine.c`,
  `ctl_debug.c`, `ctl_files.c` and `ctl_basic.c` register the commands, and
  `ctl_auth.c` checks the HMAC-SHA256 login. `ctl_session.c` runs the machine
  operations and the pause state, and is shared by the Pi and the host server
  `build/ctl-host-server`.
- `src/platform_circle/control.cpp` is the listener task and one task per
  connection. The live loop runs the paused-field routine instead of
  `acorn_machine_run_field` while the port is on, so a stopped machine redraws
  once and stays silent.
- `src/frontend/basic_tok.c` and `basic_tokens.c` tokenise and detokenise
  listings, and `ctl_basic.c` loads the program into the machine's memory
  directly.
- `tools/acorn_ctl.py` and `tools/acorn_remote.py` are the Python client and
  command line; `tools/vscode-debug` is a VS Code extension whose debug adapter
  speaks the same protocol and reads ld65, BeebAsm and plain symbol files;
  `tools/make_ssd.py` builds a DFS disc image from a folder.

[docs/control.md](control.md) has the commands and the settings.

### 7.8 Language and runtime efficiency

The main language is C17. Circle is C++17, so C++ is used only for the platform
shell. AArch64 assembly is reserved for measured hot paths.

- **Core:** freestanding C17 with no runtime, no dynamic allocation and no
  C++ objects. Hot state lives in one cache-friendly structure. Memory is a
  flat array of fixed regions with direct pointer tables for banked views.
  Bus access is inlined where the compiler does better without a call.
- **Platform:** C++17 is required by Circle and is limited to boot, MMU,
  caches, GPIO, USB, SD, audio and framebuffer. It calls the core through a C
  ABI. No C++ virtual call or exception is on a CPU, bus or pixel hot path.
- **CPU cores:** the primary cores for all three CPU models are C. The
  existing cores are reused rather than rewritten. PiTubeDirect's 65tube
  assembly core may be reused as an optional 65C102 core, but it is existing
  proven code, not a new rewrite.
- **Assembly:** hand-written AArch64 code is used only for a CPU, scaler or
  mixer kernel that profiling proves is a bottleneck. NEON intrinsics are preferred where they give the
  same gain.
- **No JIT in v1:** a JIT is a performance option, not an accuracy feature.
  At 2 MHz and 10 MHz the expected limit is scheduler and video work, not
  instruction decoding. beebjit's JIT is a strong reference, but it also
  keeps a C interpreter for cases the JIT cannot handle. The CPU interface is
  kept small so a JIT can be added later without changing devices or timing.
- **Compiler:** `-std=c17 -O3 -flto`, per-model `-mcpu`, no `-ffast-math`,
  and no undefined behaviour in timing code. Computed-goto dispatch is a
  measured option, not a default.

Cycle accuracy comes from counting every bus cycle, slow-bus wait state and
CRTC slot in the scheduler. It does not come from the language. A faster
language cannot fix a core that does not expose bus cycles or a device that
counts time at the wrong point. The performance test is therefore: the cycle
model passes its traces, and one 20 ms field completes inside its deadline on
the Pi 3B+.

### Fast forward

Fast forward runs the whole machine faster than real time: the CPU, video,
timers, sound chip, disc and tape all advance together, so a tape load or a
long computation takes less wall time. It is not the CPU overclock, which
changes the machine and leaves the hardware at real time.

For each presented field the live loop runs `bbc_fastfwd_fields()` emulated
fields back to back, then renders and presents the last one, so the display
and the keys stay at 50 Hz. The 2x and 4x modes run that many fields; unlimited
runs as many as fit in `BBC_FASTFWD_BUDGET_US` (17 ms of the 20 ms field) at
the cost per field the loop last measured, up to `BBC_FASTFWD_MAX_FIELDS`. A
mode is cut back to what fits, and a burst stops early when another field
like those run would pass the budget. The cost per field is measured on every
presented field, so the first burst after a change runs from a short default. Sound is muted
while it runs, and a held machine (debugger) or a held BREAK runs no extra
fields. The speed cell counts the emulated fields, so 4x reads 400% when the board
holds it, and less when it does not. The
scenario harness has no wall clock, so `run_until_text` always runs unpaced;
the tape scenarios show a load at that speed is unchanged.

## 8. Raspberry Pi targets and platform limits

Circle 51.x supports the Pi 3B+, Pi 4 and Pi 5. On the Pi 5 it is AArch64
only, has IRQ but not FIQ, and its framebuffer support is limited: Circle
relies on firmware display support, and the firmware cannot set most
`config.txt` display modes on the Pi 5. The maintainer states that a Linux KMS
display driver port is not available for Circle. This is a platform constraint,
not an emulator bug.

The Tube and 1 MHz column is the target; neither is built.

| Target | Host emulation | Internal Tube / 1 MHz | 50 Hz HDMI | GPIO header |
| --- | --- | --- | --- | --- |
| Pi 3B+ | Base target, 1.4 GHz quad A53 | Required; 80186 load measured on the board | Required: 720p50 | Free for peripherals |
| Pi 4 | Same source, more headroom | Required | Required | Free for peripherals |
| Pi 5, 500 | AArch64 port, 2.4 GHz quad A76 + RP1 | Required | Not yet: no bare-metal HDMI mode-setting path | Free for peripherals |

### One card, three kernels

`config.txt` has a section for each board (`[pi3]`/`[pi3+]`, `[pi4]`, `[pi5]`
and `[pi500]`), after Circle's `config64.txt`, and the firmware loads the
kernel named there: `kernel8.img`, `kernel8-rpi4.img` or `kernel_2712.img`.
The Pi 4 also loads Circle's ARM stub, `armstub8-rpi4.bin`, built from
Circle's `armstub8.S`. The Pi 5 boots from its EEPROM and needs only its
device trees and `overlays/bcm2712d0.dtbo`. Each kernel is built from the
same source against a Circle tree configured for its board
(`tools/build_circle.sh pi3|pi4|pi5`); only `RASPPI` differs, and code in
`src/platform_circle/` that depends on it is under `#if RASPPI`.

At start-up `board.cpp` reads the model, revision, SoC, RAM and clock range
from Circle's `CMachineInfo` and `CCPUThrottle`, and warns when the SoC is
not the one the kernel was built for. What differs by board, and who
handles it:

| Area | Pi 3B+ | Pi 4 | Pi 5, 500 |
| --- | --- | --- | --- |
| USB host | `CDWHCIDevice` | `CXHCIDevice` | `CUSBSubSystem` (xHCI behind the RP1) |
| Ethernet | LAN7800 USB driver | `CBcm54213Device` | `CMACBDevice` |
| HDMI sound | `CHDMISoundBaseDevice`, same class and chunk size | HDMI0 only | same class |
| Frame buffer | firmware, 16-bit | firmware, 16-bit, display 0 | firmware, "limited" in Circle's terms |
| ARM clock | `CCPUThrottle` to the firmware maximum | same | same |

`CNetSubSystem` creates the Pi 4 and Pi 5 Ethernet drivers itself, so the
remote display needs no board-specific code, and `CUSBHCIDevice` is an alias
for the right USB class. The remote display's random number generator is
created when the display starts, because the Pi 4's RNG registers are not in
QEMU's `raspi4b`.

### Temperature

`CCPUThrottle` holds the ARM at its firmware maximum and drops it to the
minimum above `socmaxtemp` (cmdline.txt; Circle's default is 60 C, its range
40 to 78 C) until the SoC is 3 C below it. The card sets 78 C, the most Circle
allows. On a 3B+ the firmware
separately holds the clock at 1.2 GHz from `temp_soft_limit` (default 60 C,
at most 70), so `[pi3+]` sets 70. `temp_soft_limit` applies to the 3A+ and 3B+ only. The Pi 4 and Pi 5
firmware throttle from about 80 C (hard limit 85 C), so the 78 C limit acts
first on them. Circle checks every 4 s and the SoC warms slowly, so the 2 C
margin holds. The step is all or nothing, 1500 to 600 MHz on a Pi 4, which
doubles the busiest field.

`bbc_thermal_update` compares the clock with the board's maximum every 250
fields. Below it, the log line ends the temperature with "(throttled)", the
status bar shows THR, `machine info` reports `throttled=1`, and a notice
"CPU throttled at N C" is logged once until the clock is back at the maximum.

### Fan

`bbc_fan.c` holds the pin rules (which header pins a fan may use, and that the
Pi 5 only has pin 45, active low) and the hysteresis: a fan that runs until its
first reading, then comes on at `fan_on` and goes off at `fan_off`, and runs
whenever a reading fails. `fan_start` in live.cpp takes the pin once the
settings are read; `bbc_circle_fan_start` and `bbc_circle_fan_set` in
kernel.cpp drive it through `CGPIOPin`. The 5-second statistics block gives it
a temperature reading. Circle's own `gpiofanpin=` is not used: it stops the
clock throttle and has one threshold. A fan on GPIO 14 releases the serial
port (`bbc_circle_serial_release`) because the UART owns that pin. Pi 5: Circle
names pin 45 for the fan header and treats it active low; nothing else in its
sources drives the fan, so the same is done here.

### Idle

A field needs about 6 ms of its 20 ms, so the live loop sleeps for the rest
instead of spinning: Circle has no idle task, and a core that polls the clock
runs as hot as one that works. `bbc_circle_sleep_until` (kernel.cpp) arms
Circle's user timer (the system timer's compare channel 1; on the Pi 5, which has
none, the virtual counter's compare) for 300 us before the next field, executes WFI with IRQs masked, so a wake cannot be lost, and
returns once the timer or any other interrupt arrives. The last 300 us are
spun, so a field starts as punctually as before. USB, audio DMA and the
network are interrupt driven, so they wake the core and are served as they
were. The user timer is tested once at start-up; if it does not fire,
only the 100 Hz kernel tick wakes the core, and it sleeps only while that
tick is certain to come before the spin margin.

`bbc_idle.c` holds the plan (sleep, spin or done) and the accumulator behind
the "idle N%" figure in the 5-second log line: the share of the window core 0
spent inside WFI. The sleep is timed with the generic counter, converted at
a rate measured against the system timer at start-up (`CNTFRQ_EL0` is not
trusted); the 5-second line adds `counter N MHz` when the two differ by over
2%.

Cores 1 to 3 run `CProofMultiCore::Run`. A core with a worker loops over its
workers; when none had work it masks IRQs, checks its wake flag and executes
WFI, so a wake sent after the check makes WFI return at once. Wakes are
inter-processor interrupts (`CMultiCoreSupport::SendIPI`, `IPI_USER`): the
sender sets the target's flag and sends the interrupt only if the core has
announced a sleep (`s_core_since`, stored before the flag is checked, both
sequentially consistent), so a running core takes none; the handler does
nothing, the loop looks. `bbc_circle_wake_core` (from the Tube, bus audio,
disc and encoder hand-offs) wakes only the core named, and only if it has an
active worker. `add_worker`, `remove_worker` and the release at start-up and
shutdown kick cores regardless. `SEV` is
not used: it does not wake a core in WFI with IRQs masked. The Pi 5 uses the
same calls and has not been tried on hardware.

A core's idle share counts a sleep still in progress, so a parked core reads
close to 100%. The 5-second line also shows `wakes A/B/C` for cores 1 to 3.
`bbc_stats_line` (bbc_stats.c) formats the line into a buffer that holds its
longest possible form and cuts only between fields.

`health` on the control port returns the last window's per-core idle and wakes
and 60 samples, 5 seconds apart, of temperature, ARM clock and core 0 idle
(`bbc_history_t`).

### ARM clock

`bbc_eco.c` chooses the clock for `cpu_clock = automatic`: from the busiest
field time of a window and the clock it ran at, the lowest 100 MHz step that
keeps that field within 60% of 20 ms, assuming a fixed cycle count per field
(memory stalls do not shrink with the clock, so the estimate is high). The load is
the larger of core 0's busiest field and each worker core's busy share of the
window (`bbc_eco_load_us`), or a full field when a Tube coprocessor fell
behind. A field over 70% of the budget raises the clock to the maximum at once
(`bbc_circle_cpu_raise`); a fall needs three windows in a row. Circle's `CCPUThrottle` knows only its minimum and maximum,
so `kernel.cpp` sets the clock with the firmware's set-clock-rate tag
(`bbc_circle_cpu_set_mhz`) and, while the mode is on, does not call
`CCPUThrottle::Update`: it applies the same rule itself every 4 seconds
(the minimum above `socmaxtemp`, the requested clock again 3 C below it); with
a fan pin set `CCPUThrottle` drives the fan and the mode is refused. Turning
the mode off restores the maximum, or the minimum while over the limit. The
option is offered only where the board's budget holds the busiest machine
(`bbc_cost`). Default `maximum`.

### Pi 5 display limit

The Pi 5 is not listed as a 50 Hz HDMI host until one of these exists:

1. A bare-metal way to force a 50 Hz HDMI mode on the Pi 5, or
2. A small, maintained Pi 5 display mode-set path for the project.

If neither is available, Pi 5 can still run the emulator and internal
Tube/1 MHz services, and can be paced to 50 emulated fields per second.
DSI or DPI panels could be investigated separately, but are not assumed.

### GPIO header

Tube coprocessors and 1 MHz bus devices run on the same Pi as the Master, so
the Tube and 1 MHz bus never appear on the GPIO header and no bus timing has to
be met in real time. The header is left for peripherals that need real pins:
RS423 on the PL011 UART first, and later user port, printer or analogue inputs
through suitable buffering.

## 9. What is included and what is later

This is the target scope. It is not what is built: [the README](../README.md#what-works-today) lists what works.

**Version 1 scope**

- Master 128, Turbo and 512 configurations.
- All standard Master chipset, memory map, ROM/RAM slots, video and sound.
- VideoNuLA as a configuration option.
- USB keyboard and AMX/Acorn mouse profiles.
- WD1770 floppy, internal 1 MHz bus, BeebSCSI SCSI and VFS/Domesday data
  volumes.
- Internal 65C102 and 80186 Tube coprocessors on the same Pi.
- Pi 3B+ and Pi 4 at 1280x720p50. Pi 5 subject to the display limit in section 8.
- User-supplied ROMs including View, ViewSheet, EDIT, AMX mouse ROM, VFS and
  MMFS 1.60.
- MMC/SD storage through MMFS and a `BEEB.MMB` container; RS423, cassette and
  printer interfaces; cartridge ROM/RAM and FRED/JIM routing.

**Later**

- Master AIV VP415 media and LaserDisc overlay.
- Econet module, the other PiTubeDirect CPU types, cartridge hardware beyond
  ROM/RAM, speech (not fitted to the Master) and analogue video artefacts.

## 10. Sources

Primary Acorn documents used for this map:

- Acorn Master Series Service Manual (Part 0443,004 Issue 1, April 1986):
  memory map, RAM split, LYNNE/HAZEL/ANDY, ACCCON and ROMSEL, LK18/LK19,
  system ROM slots, Tube and 1 MHz bus pinouts, parts list.
- Acorn Master Series Hardware Specification: the same memory, ACCCON, ROMSEL,
  Tube and 1 MHz bus definitions.
- Master Reference Manual Part 1: ROMSEL/ACCCON and memory map (F.2), OSBYTE
  68/69 (`&44`/`&45`) and sideways RAM commands (C/D/G), SHEILA device list
  and access speeds (F.6).
- New Advanced User Guide (Master): ROM IDs 8-15, OSBYTE `&44`/`&45`, sideways
  RAM, ADC, 1 MHz bus and cartridge interface.
- Acorn Support Group Application Note 035, "BBC Master 128 Cartridge
  Interface": connector pinout, A0-A13, ROMQA as ROMSEL bit 0, and nINFC/nINFD.
  It provides no extra bank address lines.
- Acorn Support Group Application Notes 049 and 050: Master 512 DOS Plus
  memory use and host/parasite protocols.

Independent technical references and cross-checks:

- Cows Are Not Purple, "The BBC Master 512" and Master 512 Technical Guide
  (Dabs Press, with Acorn co-operation): board-level analysis of LMCS, UMCS,
  PCS1, the 512 KB bank aliases, ROM mirror, Tube ports, DRQ/DMA0, INT0,
  Timer 0/1 wiring and the 1 MB modification.
- Acorn Service Manual and Support Group Note 042 for LK18/LK19 and IC41/IC37;
  some Acorn manual reprints contain errata in their link/slot tables.
- 8BS "Mapped Master 128": chip list, keyboard, connectors and PL4/PL5/PL6
  pinouts.
- Kieran Connell's BBC hardware wiki and real-Master test notes (2026):
  cycle-level details and measured edge cases, including CRTC below `&3000`
  with D set and palette write timing. These are hardware leads, not primary
  Acorn specifications; verify disputed cases on a real Master.
- MAME `bbcm.cpp`, MDFS SHEILA address list, BeebWiki and beebium: cross-checks
  for ROMSEL readback, ACCCON and device addresses.
- PiTubeDirect wiki: Tube timing, coprocessors and 65C102/80x86 support.
- beebjit README, EXAMPLES and design notes: JIT execution and its C
  interpreter fallback; useful context for keeping accuracy separate from the
  execution engine.
- Pi1MHz and BeebSCSI documentation: 1 MHz bus hard discs, VFS and Domesday.
- VideoNuLA User Guide (February 2018 pack): `&FE22`/`&FE23` registers,
  control codes, attribute modes and fitting on each BBC model.
- SmallyMouse2, MAME BBC pointer and MDFS mouse pinouts: AMX quadrature
  signals and rate limiting.
- Circle README, Pi 5 appendix and discussion 651: Pi 5 support and HDMI
  limits.
- MMFS 1.60 `README.txt` and the `MMFS/U/MMFS.log` listing: user-port MMC
  interface, BEEB.MMB container and platform
  build mapping.
- Raspberry Pi legacy `config.txt` documentation: CEA HDMI mode numbers.
