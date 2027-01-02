# Architecture

How the emulator is built and the hardware it models: BBC Model B, B+,
Master 128 and Electron, with Tube second processors and 1 MHz bus devices.

## Scope and terms

| Term | Meaning |
| --- | --- |
| Host | The machine being emulated: its CPU and I/O hardware. |
| Parasite, coprocessor | A second processor on the Tube. |
| Field | One 50 Hz picture period, 20 ms. "50 fps" here means one new emulated field is presented every 20 ms. |
| Base machine | The Master 128. The Master Turbo and Master 512 are built by changing the fitted coprocessor, memory size or storage hardware. |

### Models in scope

| Model | Host | Coprocessor | Notes |
| --- | --- | --- | --- |
| Model B | 6502 at 2 MHz | 65C02, Z80, 6809 or ARM2 | Intel 8271 floppy controller; 16 or 32 KB RAM |
| Model B+ | 6502 at 2 MHz | 65C02, Z80, 6809 or ARM2 | WD1770; 64 KB RAM, or 128 KB as the B+128; shadow screen RAM |
| Electron | 6502 at 2 MHz | 65C02, Z80, 6809 or ARM2, through the AP5 | Own ULA; Plus 1, Plus 3 and expansion boards |
| Master 128 | 65C12 at 2 MHz | None | 128 KB DRAM, 128 KB system ROM, four 16 KB sideways RAM banks as stock |
| Master Turbo | 65C12 at 2 MHz | 65C102 at 4 MHz, 64 KB | Internal Tube; 65SC12 opcode set |
| Master 512 | 65C12 at 2 MHz | Intel 80186 at 10 MHz, 16 KB ROM | DOS Plus and GEM through the Tube; 512 KB RAM, up to 1 MB |

The "512" is a Master 128 with a 512 KB coprocessor board. It is not a
512 KB host. The host always has 128 KB of DRAM.

Acorn's Master 512 literature gives the 80186 clock as 10 MHz. At least one
shipping board has been recorded at 8 MHz. The coprocessor clock is a
configuration value, defaulting to 10 MHz.

### Design decisions

| Area | Design | Reason |
| --- | --- | --- |
| Languages | C17 portable core; C++17 only in the Circle platform shell; no assembly. GPLv3-compatible release. | C gives predictable codegen with no runtime overhead. Circle needs C++17 and is GPLv3. |
| Models | Master 128 is the base machine; Turbo and 512 are configurations of it. | Matches the real product range with one host implementation. |
| Memory | The 128 KB DRAM is one physical pool behind a memory controller. Shadow, HAZEL, ANDY and sideways RAM are views of it. | Mid-frame ACCCON effects depend on the shared pool. |
| Sideways slots | All 16 slots take ROM or RAM, including 32 KB pairs. | View, ViewSheet and other support ROMs must run with unmodified MOS paging. |
| Display rate | 50 Hz is a real 50.000 Hz HDMI mode, and its vertical sync paces the emulation. | A 50 fps timer on a 60 Hz display does not reproduce the machine, and a timer beside a display clock drifts and tears. |
| Cores | Core 0: machine, video presenter and network task. Core 1: Tube parasite. Core 2: 1 MHz bus synths. Core 3: hard disc, MMC card, card write queue and VNC encoding. Only core 0 changes machine state. | A single writer, with the spare cores taking work that would otherwise lengthen a field. |
| Tube and 1 MHz bus | PiTubeDirect-lineage coprocessors and Pi1MHz-lineage 1 MHz bus devices run on the same Pi as the machine, connected in memory. There is no external Tube or 1 MHz bus. | No GPIO bus timing; works on every supported Pi. |
| GPIO header | Not used by the emulated buses. The firmware drives the pins of an optional fan and of a case's buttons, LED and power latch, checked against one pin table. | The buses never leave the Pi. |
| Coprocessors | The 65C02 and 65C102 run on qe6502; the 80186, Z80, 6809 and ARM2 come from PiTubeDirect. | Existing cores that boot the target software. |
| Host CPU | The 6502-family cores run on qe6502 and are accepted only after functional and cycle-timing tests. There is no JIT. | CPU accuracy underpins video, Tube and timing-sensitive software. |
| Display targets | Pi 4 at 1280x720p50; the Pi 3B+ runs in QEMU only. The Pi 5 kernel builds but has not been run, and the Pi 500 is untried; neither has 50 Hz HDMI until bare-metal mode setting works. | Circle cannot set the HDMI mode on a Pi 5. |
| ROMs and media | Copyrighted ROMs and software are never stored in the repository or built images. Tests use open ROMs or a private asset pack. | Keeps the project distributable. |
| Testing | One C17 scenario engine runs headless on a PC and bare metal on the Pi, with a Python host runner and a private asset pack. | The whole machine is tested the same way on both targets. |
| MMC | The unmodified MMFS 1.60 user-port builds (`MMFS/U/MMFS.rom` for the B and B+, `MMFS/U/MAMMFS.rom` for the Master) on a card at the User VIA, backed by a virtual FAT32 volume holding the `BEEB.MMB` named by `mmb` in the configuration. | The ROM already implements SD, FAT32 and MMB access; the emulated machine never sees the Pi's own filesystem. |

## Physical architecture of the Master 128

### Main components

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
| IC6 | 6522 user VIA | User port, printer port and other User VIA devices |
| IC16 | CF30047 keyboard encoder | Scans the 93-key matrix and interrupts through system VIA CA1 |
| IC11 | 146818 RTC/CMOS | Clock, calendar and 50 bytes of battery-backed CMOS RAM |
| IC12 | SN76489 | Three tone channels and one noise channel |
| IC3 | WD1770 | Floppy disc controller for DFS and ADFS |
| IC49 | uPD7002 | Four-channel analogue-to-digital converter |
| IC45/48 | 6850 ACIA + serial ULA | RS423 and cassette serial path |
| IC24 | 128 KB system ROM | Fixed MOS plus sideways banks 9-15 |
| PL5 | 1 MHz bus | FRED/JIM pages and interrupts; hard discs and other expansion |
| PL6 | Tube | External second processor; internal coprocessors use SK1/SK2 |

### Clocks and bus timing

- The master crystal is 16 MHz. The Video ULA divides it into the CPU and
  pixel clocks.
- CPU and fast ROM/RAM, plus the internal Tube, run at 2 MHz: 500 ns per CPU
  cycle, 40,000 cycles in a 20 ms field.
- CRTC, VIAs, ACIA, ADC and the external 1 MHz bus are slow-bus devices. On
  the Master the CPU clock is not switched to 1 MHz. The peripheral bus
  controller inserts slow bus cycles / wait states. Software can observe this
  cost, and the emulator reproduces it.
- The CRTC fetches from DRAM in alternate slots to the CPU. Video fetch and
  refresh are part of the same memory scheduler. This gives
  mid-frame effects and correct contention.
- The external 1 MHz bus is selected by ACCCON IFJ clear. The cartridge bus can
  replace it at FRED/JIM with IFJ set; internal cartridge accesses then run at
  the faster 2 MHz rate.
- The internal Tube and external Tube use the same Tube ULA protocol, but only
  one is selected by ACCCON ITU at a time.

### Physical DRAM organisation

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

### ACCCON at `&FE34`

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

Notes on the bits:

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
  Acorn's manuals do not state this; it comes from real-Master test reports.
- ACCCON is a 2 MHz fast-bus access. Acorn's Master Reference Manual lists
  the CRTC and Video ULA (including the palette) on the slow bus at 1 MHz;
  real-Master tests report unstretched 2 MHz palette writes to `&FE21`.

### ROMSEL at `&FE30`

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
| 8 | IC27 16 KB socket; may be empty or hold a support ROM such as ANFS |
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

The slots behave as follows:

- A read from `&8000-&BFFF` returns the selected bank, except `&8000-&8FFF`
  when ROMSEL bit 7 is set.
- A write to a ROM bank is ignored. A write to a RAM bank changes it.
- ROMSEL reads back the selected value on the Master (unlike the write-only
  Model B register). The MOS also keeps its own copy at `&F4`; direct writes
  to `&FE30` can make that copy stale.
- A selected bank may be executed as language code, called as a service ROM,
  read by OSRDRM, or scanned for ROM headers. All 16 banks support this.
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

### Subsystems

#### Video

The CRTC supplies addresses and sync. The CRTC multiplexer maps
display addresses into base RAM or LYNNE according to mode and D. The Video
ULA serialises bytes into 1, 2 or 4 bits per pixel, applies the 16-entry
palette and flash, and inserts border. The SAA5050 handles MODE 7 attributes
and teletext graphics. The Master has modes 0-7 and shadow modes 128-135.
The renderer follows CRTC registers, not a fixed mode table, so hardware
scrolling, split screens, mid-line mode changes, cursor and interlace work.
The digital RGB output is the reference. Analogue composite fringing and UHF
artefacts are out of scope.

The BBC machine keeps a log of video changes for each frame
(`bbc_vidlog.h`): the CRTC, video ULA, palette, screen wrap and display-bank
state at the frame start, then every write that changed one of them, stamped
with its CPU cycle offset into the frame. The log of the frame just finished
and the one in progress swap at each frame start. An unchanged write is not
logged, and a frame with more than 4096 changes is marked incomplete. The log
also holds a copy of the display memory its registers reach, as it stood at
the frame start (from the screen base or the start address up to &7FFF, in
the bank on show; 1 KB for MODE 7), and the picture is drawn from that copy.
A register change in the picture copies what it newly reaches. A program
that scrolls by moving the start address and then clears and prints into the
old top row does not change the picture that was in progress. Writes to
display memory during a picture show in the next one.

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
registers as they stand. One with changes is drawn by
`bbc_video_render_log`, which replays the counters from the snapshot a scan
line at a time and applies each logged change at the character after the one
on the beam when the write landed: one character clock, 8 or 16 pixels, the
finest step the 6845 and the ULA share. Palette, ULA control (clock, pixel
rate, cursor width, flash), screen wrap and the display bank take effect in
the span after the write. CRTC writes go to the counters, so R12 and R13 are
taken at the start of the next CRTC frame as on the part, and a frame cut
short by R4 (vertical rupture) starts a second screen part way down the
picture. The display delay (R8 bits 5:4) shifts a bitmap picture right by
whole characters when the field carries logged writes (the whole-field path
does not apply it); a teletext picture ignores it, as MODE 7 sets one.
Interlace sync and video shows both the even and the odd raster of each
counter line, as a whole-frame picture does, so a picture is the same height
with or without a logged change. R0 to R11 read back as 0 and R12 to R15 as
written, as on the part; R16 and R17 are the light pen latch:
`bbc_crtc_light_pen` latches an address (the part has no status register).
Nothing in the machine strobes the pen input, so they read 0. The horizontal
sync position and width (R2, R3 bits 3:0) are not used by the counters; the
renderer reads them through `bbc_crtc_hsync_start` and
`bbc_crtc_hsync_width`. The memory view of the debugger shows the values
last written to R0 to R11. The picture keeps the width it started with;
lines with fewer characters are padded with black. A line's length uses the
character clock in force at its end, so a clock change part way along
rescales the whole line. Display memory is read from the log's copy, so a
CPU write to screen RAM during the picture is not placed on the beam. A
teletext picture is replayed row by row with the SAA5050 state carried
across the character spans of each line, so a CRTC change inside it applies
where it happens; a picture that switches between teletext and bitmap uses
the whole-field renderer. Teletext flash follows the SAA5050's six bit
counter: text is hidden for 16 fields of 64; b-em uses 32 and 16. No test
pins the glyph rounding; the glyph sits in columns 1 to 5 of its cell, as in
b-em and beebjit.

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
whether the high half of memory is the shadow bank, the cursor blink phase in
use, the teletext flash phase when the screen holds a flash code, the font, and a
copy of the display bytes the picture reads (the whole 1 KB for teletext).
Where the bytes live is not part of it: a picture is drawn from the copy its
log holds, and two logs alternate. `bbc_frame_t.drawn` counts the pictures drawn rather than
found unchanged; a still screen leaves it alone. A logged picture is
compared the same way when its events are all palette writes: the events and
the counter snapshot join the key, and the window covers both the CRTC start
address and the snapshot's. Anything else renders and is stamped.

A teletext picture that changed keeps the rows it can. Each row remembers the
codes it was drawn from, whether it is the lower half of a double height pair,
the flash phase when it holds a flash code, and the cursor column and blink
phase when the cursor is on it. A row that matches is not drawn again and its
lines are not stamped; a row that is drawn is stamped only where its pixels
differ. Any change to the registers, ULA, shadow flag or font draws every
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
against 0.10 ms uncached. Row hashes are 64 bit: a collision would leave one row stale until it
next changes. Keys are compared as bytes, so everything copied into one must
hold no padding (`bbc_crtc_t` is asserted to have none).

A bitmap picture that changed redraws only the character rows whose display
bytes differ from the last picture's, when the registers, palette, memory
views and blink phase are the same; the rest keep their pixels and stamps.

#### Sound

The SN76489 (`src/emulator/bbc/sn76489.c`) is written through the
system VIA slow data bus and the addressable latch on Port B: latch bit 0
going low writes the Port A byte, and Port A writes while it stays low are
written too. It has three tone generators and one noise generator, clocked
at 250 kHz. The chip runs lazily, catching up to the CPU at each write and
at the end of each run. Its 250 kHz output passes through two 7.2 kHz
Butterworth low-pass stages, as beebjit does, so tones too high to hear
do not alias; it is then averaged into 48 kHz samples, 960 a field, through
a DC blocker. While every channel is at attenuation 15 and the filters
have settled, the chip steps its counters to the next expiry in one move and
only the DC blocker runs; the samples are the same as ticking one by one.
Audio is mixed at 48 kHz in emulation. The 1 MHz bus audio input is
an optional extra mixer input. Cassette and RS423 data are digital streams and
do not need to pass through the audio mixer.

#### Keyboard

The 93-key keyboard uses a modified 8 x 13 matrix. The encoder
scans it in free-run mode and raises system VIA CA2 on a key press (CA1 is
vertical sync); a release raises nothing. With scanning off (latch bit 3 low),
a write to port A sets CA2 only if a key is down in that column. The MOS
selects rows and columns through the slow data bus. Shift and Control do not
generate the interrupt. `bbc_machine_set_key_ghosting` makes three keys at the
corners of a matrix rectangle read the fourth as down, as the physical matrix
does (SHIFT and CTRL are on separate wires and never ghost); it is off by
default so that a USB keyboard's chords do not type phantom keys, and
`elk_machine_set_key_ghosting` does the same for the Electron's 4 by 14
matrix, where every key takes part and a column reads a row through any
chain of held keys, not only a rectangle. `key_ghosting` in `config/acorn.ini` sets
both through `acorn_machine_set_key_ghosting`. The emulator feeds the raw matrix, not
translated characters; MOS auto-repeat, Shift/Ctrl behaviour and key scanning
stay in the emulated ROM.

#### VIAs, RTC and ADC

Both 6522 VIAs need timers, shift registers, control
lines and interrupt flags. The system VIA also drives the slow data bus and the
screen-start latch.

A VIA is advanced to a cycle count (`via6522_run_to`): between events only the
counters move, in closed form, and the cycles that flag, reload, shift or end a
pulse run through the same one-cycle code. The machine keeps one due time
(`via_due`) for both; a register access or an outside edge brings the VIA to
the current cycle first and works the due time out again.

The 146818 supplies time and 50 bytes of CMOS, persisted in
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
inputs, so DDRB decides; PB6 and PB7 float high with no speech chip.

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

#### RS423 serial

The 6850 ACIA at `&FE08-&FE0F` has status/control and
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

#### Cassette

Cassette uses the same 6850 ACIA and serial ULA. Cassette data is
a digital stream after the ULA's data/clock separator, not audio sent through
the 48 kHz mixer. The emulator models the motor relay, the 1200 Hz cassette
tone path, input comparator edges and output tone transitions. The MOS tape
format and 300-baud encoding stay in the ROM. Tape input is a UEF, CSW or captured
waveform read through `tape_src`. Tape output is recorded as UEF data chunks
and appended to the inserted UEF. Out-of-range motor and select bits are
kept as documented by the serial ULA model.

#### Printer

The User VIA drives the parallel printer. Port A (`&FE61`) carries
the 8 data lines through the output buffer. CA2 is the strobe output and CA1 is
the acknowledge input. Port B and CB1/CB2 belong to the user port, not the
printer. The emulator captures bytes when a strobe edge occurs and can assert
acknowledge or hold busy. `*PRINT`, VDU output and printer stream selection
are handled by MOS; the model does not interpret printer control languages.

#### Floppy

`src/emulator/shared/disc_track.c` holds a track as the controllers see it:
the data bytes of one turn after clock removal, a flag byte for each (address
mark, weak), and a scan of the sector headers and data fields with their CRC
results. A bitcell or flux source fills the same structure. Both chips read
and write through it.

Both chips find a sector by its recorded header, not by position: a header
with a bad CRC is never matched (the WD1770 reports CRC with record not found,
and Read Address returns it with CRC set), the same ID twice is served in the
order the copies pass, a deleted data mark ends a read with the data, and a
bad data CRC ends it with the CRC error. The 8271 Read ID returns the real
headers from the first after the index. The 8271 reads the length the command
names, whatever the header says, and a length that is not the field's ends the
command with the CRC error after delivering the bytes. Verify reports what a
read would without transferring, and Write deleted data lays the deleted mark.
Format builds the whole track from the ID fields the CPU sends, gap 1 first
and then each sector back to back with its data filled with 0xE5, and stores
it: a standard 10-sector track lands in the sector image, any other shape is
kept as the track under the head. Read Track on the WD1770 returns the track's
bytes from the index. Write Track interprets the stream the way the chip does
(F5 and F6 are A1 and C2 with a missing clock, F7 writes the CRC, F8 to FE are
FM marks), builds the track it describes and stores it the same way.

`disc_cells.c` converts between a track and a bitcell stream: each byte is 16
cells of clock and data, MFM or FM, and a mark is found by its missing clock
after a run of sync (three A1 or C2 in MFM, a zero byte in FM). `disc_hfe.c`
reads and writes `.hfe` files over it: the header, the track list and the two
sides of a track interleaved in 256-byte blocks. A track written back is
re-encoded into the space it already has, so the file buffer never moves.
Only double-density tracks of one turn at 300 rpm are read.
Version 3 files are read too: their opcodes set the index point, skip cells
and mark weak bytes, which the controllers read with a different value each
pass. A bit rate change is ignored.

`disc_fsd.c` reads `.fsd` files, which list each track's sectors as recorded
(logical track, head, sector and size, the bytes read, an error byte). A track
is built from the list when the head arrives: deleted marks, bad data CRCs,
data cut short and unreadable tracks (filled with 0xE5) come through, and the
fuzzy sectors of the two discs that need them are flagged weak. The image is
single sided, FM and read only.

`disc_open.c` tells an HFE or FSD file from a sector image by its contents, so
`acorn_machine_insert_disc` takes either. A sector image that is given a track
it cannot hold (a format to another shape, a deleted mark, a bad CRC) becomes
an HFE file in a spare buffer the platform supplies per drive
(`acorn_machine_set_disc_spare`, `disc_hfe_size` bytes); `take_disc_dirty` then
returns 2 and the platform saves `acorn_machine_disc_image` as a new file under
a free name, after saving the original with the writes made before the change.
Without a spare buffer the store returns `DISC_SHAPE`: the controller drops its
cached track and ends the command with a write fault (1770) or write protect
result (8271), and the image keeps what it had. The boot option check reads
the first two sectors through `disc_image_head`, so it works on any image.

Changing a disc (insert or eject, which the menu, the control port, autoboot
and a write-protect change all go through) drops the controller's cached track
for that drive, ends a command running on it with not ready (the 1770 has no
ready line: it ends a read, write or format with record not found and a seek
with no error flag, and writes nothing to the new disc), and holds the drive
not ready for `DISC_CHANGE_TIME` (one second). The 8271 reports it in its drive
status and fails a command with drive not ready; the 1770 gets no index
pulses, so a command that waits for an index pulse waits until the window has
passed. The 8271 also latches the change: its drive status shows the drive not
ready until a Read Drive Status has reported it once the window has passed, so
DFS sees a swap however long it waits before its next command. The window and
the latch survive a chip reset and are cleared when the machine's clock
restarts from zero (a cold reset).
DFS tells a swapped disc by the drive's ready line dropping, so a swap with no
such gap leaves it serving its cached catalogue. A disc present when the
machine starts is ready at once.

`disc_image.c` holds a whole disc and hands out one track at a time. A sector
image (`.ssd`, `.dsd`, `.adf`, `.adl`) becomes a standard track when the head
arrives, with sector n starting n slots of a turn along. A track written back
goes into the sector buffer only if it still has the image's shape: the same
sector numbers, size, no deleted marks and no bad CRCs. Anything else returns
`DISC_SHAPE`.

The WD1770 (`src/emulator/shared/wd1770.c`) sits at `&FE28-&FE2B`,
mirrored at `&FE2C-&FE2F`, with the drive control latch at `&FE24`: bits 0
and 1 select drive 0 or 1, bit 2 low holds the chip in reset, bit 4 picks
the side and bit 5 selects single density. INTRQ and DRQ are ORed onto NMI,
and the filing system moves every byte in its NMI handler. The chip works on
sector images turned into tracks: DFS images are FM with 10 sectors a
track, ADFS images MFM with 16, and a read in the wrong density finds no sectors, which is how DFS
and ADFS tell a disc's format. Two-sided images, `.dsd` and `.adl` alike,
interleave the sides track by track, as beebjit and b-em store them, even
though ADFS numbers an L disc's sectors through side 0 before side 1. Spin-up waits for six index pulses, and an
empty drive gives none, so a command on an empty drive waits until a disc
goes in or Escape is pressed, as on a real Master. Images are stored as files on the SD card.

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

#### Cartridges and expansion

Cartridge slots 0-3 are two sockets of two 16 KB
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
ROMFS calls stay in MOS. Econet (68B54) is not fitted to the stock Master and
is not emulated.

### SHEILA I/O map used on the Master

| Address | Device |
| --- | --- |
| `&FE00-&FE07` | 6845 CRTC, address at `&FE00`, data at `&FE01` |
| `&FE08-&FE0F` | 6850 ACIA serial |
| `&FE10-&FE17` | Serial ULA |
| `&FE18-&FE1F` | uPD7002 ADC (Master), mirrored every 4 bytes |
| `&FE20-&FE23` | Video ULA control and palette |
| `&FE24-&FE27` | Floppy drive control |
| `&FE28-&FE2F` | WD1770 floppy controller |
| `&FE30-&FE33` | ROMSEL |
| `&FE34-&FE37` | ACCCON |
| `&FE38`, `&FE3C` | Network NMI off/on |
| `&FE40-&FE5F` | System VIA |
| `&FE60-&FE7F` | User VIA |
| `&FE80-&FE8F` | Expansion (the Master AIV's SCSI controller is not emulated) |
| `&FEA0-&FEBF` | 68B54 Econet ADLC (not emulated) |
| `&FEE0-&FEFF` | Tube ULA, registers 1-4 at `&FEE1`, `&FEE3`, `&FEE5`, `&FEE7` |

Unimplemented or absent devices read as the floating bus value, not as zero,
because some software probes for hardware in this way.

### MMC and MMFS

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

### Electron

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
side, bit 3 single density and bit 5 low resets the chip. Only INTRQ drives
NMI; DRQ is left to polling, as on the Plus 3 board, because Electron ADFS
polls it and an NMI per byte would cost it more than the 32 us a byte allows.
Its ADFS ROM goes in a sideways slot. The config build fits the boot set's
`ELKADFS.ROM` when the Plus 3 is on and no loaded slot is titled ADFS
(`bbc_config_fit_plus3_rom`), so the menu, acorn.ini and the control port share
one rule; a missing ROM is the `plus3_no_rom` problem. With `plus3_dfs` on,
`bbc_config_fit_plus3_dfs` also fits `ELKDFS.ROM` as non-volatile sideways RAM
in bank 0 (the 1770 DFS ROM pages itself back in bank 0 and writes inside its
own bank, so a ROM slot does not work); the saved RAM banks are loaded first so
the image is always the ROM's. The model is the Plus 3 latch and 1770 only: the ACP DFS 2.20 touches
`&FCC0`, `&FCC4` and `&FCC7` and nothing else, and the Elkulator reference
decodes the same `&FCC0` block for any Plus 3, so no separate AP4 control latch
is modelled. Both ROMs may be fitted at once, as with the AP4. A save to a write-protected
ADFS disc just mounted ends in "Disc protected". On a disc where ADFS has
already met an error it restores first, writes its own copy of the track
register back (4 after a restore) and seeks from head 0; the verify then fails
and ADFS reports "Disc error 50" (seek error with write protect) after about
0.9 s of emulated time per failed seek. The 1770 does what the data sheet
describes there; whether a real Plus 3 reaches the same state is not
confirmed. `tools/qa/qemu_perf.py` measures
repeated 8 KB `*LOAD` from an ADFS disc (`electron-adfs-load`) and 4 KB from the
Plus 3 DFS (`electron-dfs-load`, skipped without `ELKDFS.ROM`); figures are in
[boards.md](boards.md). The model reuses `wd1770.c` and the disc image paths of
the BBC.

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
(every second tick, by the shared `via6522_run_to`), with T1, T2, the shift register and its interrupt joined
to IRQ. Port B and CB1/CB2 are the user port, wired as on the BBC: an SD card
(`sdcard.c`, `mmc_volume.c`) sees MOSI on PB0, the clock on PB1 and CB1, and
returns MISO on CB2, so the "U" MMFS build works by bit banging or through
the shift register. The Tube connector at `&FCE0` to `&FCEF` (the eight registers twice) answers
when a second processor is fitted and reads `&FF` otherwise; its Q interrupt
joins IRQ. The machine steps the parasite every 16 ticks and before each Tube
access. A cold reset sets bit 5 of the Plus 1 support ROM's workspace byte at
`&0D6D`, the Tube switch that ROM keeps over BREAK. The VIA is the shared
`via6522`, as on the BBC.

The AP5's VIA and the bus devices hold their interrupt level in `elk_exp_t`
until one has something due (`elk_ap5_due`, `bus1m_due`) or a register is
accessed, so an idle expansion costs one compare a tick; the Tube's line is
read every tick through a cached level (below).

## Sideways ROM and RAM design

Sideways support is a memory-controller feature, not a file-loader feature.

- Each of the 16 slots has a type: absent, ROM or RAM, and a size of 16 KB or
  one half of a 32 KB pair.
- The default Master 128 profile is: slots 0-3 empty cartridge, slots 4-7 RAM,
  slot 8 empty, slots 9-15 from the system ROM.
- A configuration file can replace any slot with a ROM image, make a slot
  writable RAM, or pair two slots into one 32 KB image. An 8 KB image appears
  twice in its 16 KB slot, as on the real board.
- A 128 KB system ROM dump is taken with the fixed MOS first or last:
  `bbc_machine_load_system_rom` finds it from the reset vector and refuses an
  image whose vector is below `&C000`.
- A ROM larger than 16 KB can sit on a carrier board: a PAL that watches reads
  of &8000 to &BFFF and chooses the 16 KB bank the CPU sees. `bbc_carrier.c`
  holds the image and the bank for a slot of kind `SLOT_CARRIER`; every read
  of the slot goes through it, so the dispatcher's own reads of the switching
  zone take effect. The Inter-Word type (`cciword`) swaps the two halves of a
  32 KB image; `ccibase` has four banks of a 64 KB image, picked by reads of
  &BF80, &BFA0, &BFC0 and &BFE0, and repeats a 32 KB image; `ccispell` has eight banks, left bank 0 only by
  a zone and returned to it by a read of exactly &BFE0; the `pal*` boards keep
  the low 8 KB fixed and bank the high 8 KB (Quest Paint, Wapping Editor, TED)
  or switch two 16 KB banks (the BASIC Editors); `palmo2` takes a bank
  number 0 to 15 from a read in &A000-&A00F and ORs it into the image address
  above bit 12. A power-on clears the bank and a BREAK leaves it, as MAME models
  the boards. The host scenarios show that BREAK restarts both AMX Design and
  Inter-Word from either bank; they do not show what the hardware does. Slot reads go through `slot_read`, which tests one range of kinds for
  RAM and ROM; absent and carrier slots take the out-of-line path, so a
  machine with no carrier fitted runs the same instructions as before.
  `bbc_carrier_identify` finds the board from the image size and CRC-32
  (`bbc_carriers.inc`, generated by `tools/gen_carriers.py`, names and hashes
  only; no SHA-1 is kept). The ROM list reads the first 32 KB of a file, so
  for a 64 KB or 128 KB image `bbc_carrier_identify_head` matches the size and
  the CRC-32 of those 32 KB, kept in the table beside the whole-image CRC-32;
  slot fitting always checks the whole image. The menu has no control for the
  carrier override: `slotN_carrier` is set in `acorn.ini` only. The Electron's slots take no carrier: the parts in the MAME list are BBC
  parts.
- Writes to a ROM slot are ignored. Writes to a RAM slot are stored and read
  back. There is no separate "load ROM" path that bypasses bank semantics.
- SWR contents survive a soft BREAK but not a power cycle, as on real
  hardware. Battery-backed boards keep theirs in `nvram/` (see Battery RAM).
- Sideways RAM used as a language or service ROM is executed in place. ROMs
  that detect RAM and refuse to run behave as they do on hardware.
- Application ROMs such as View and ViewSheet come from the system ROM and
  run from their normal banks. ViewSheet in particular uses bank paging and
  service calls.
- Support ROMs are ordinary 16 KB images in a free ROM slot (commonly slot 8
  or a replaced bank 4). No ROM is special-cased.

### RAM boards, cartridges and SD interfaces

`bbc_board.c` is the catalogue: each board has the models it fits, a kind,
the banks it provides as RAM and which of them keep a battery. One rule
(`bbc_board_fits`) decides what the menu offers and what the build accepts,
so a config file cannot fit what the menu would refuse. Boards that do not
fit are noted and left out of the build.

#### Model B and B+ boards

Sideways boards (Solidisk, Ramamp, ATPL, Watford,
Peartree and others) make banks RAM, optionally write protected or battery
backed. Main-RAM boards (Watford 32K, Aries B20, Memex, Raven-20) replace
&3000 to &7FFF through a latch; they use the `bx` memory path, which only
those machines take, so the stock path keeps its speed. The 16K Model B
mirrors its two 16K halves. The Watford 32K card answers &FFFC (whole 32K),
&FFFE (motherboard) and &FFFF (board RAM from &3000); it ignores &FFFD, as MAME does. No
documentation for the card was found, so that behaviour is unverified.

#### Cartridges

The Electron's two sockets need the Plus 1: rear is banks 0
and 1, front 2 and 3. The Master's slots 1 and 2 are banks 0, 1 and 2, 3.
Each cartridge holds two banks. The ABR keeps both on battery and locks them
through &FCDC to &FCDF. The AQR is a 256 KB store (`shared/aqr.h`) behind a
page register at &FCFC, with unlock at &FCFD and lock at &FCFE (MAME's
cart/aqr.cpp is the only source, so the register map has medium
confidence). The two banks hold a copy of the selected page; a write to
either goes to both and to the store, and the store follows the battery
rule in the nvram file after the 16K banks. The ElkSD Plus 1 keeps its ROM in the first bank
with RAM from &B600 up (`open_from`).

#### Edge boards

The ElkSD64 is 32 KB of RAM in banks 12 and 13 and a
bit-banged SD card on &FC71 and &FC72. The ElkSD128 is 128 KB in banks 0 to 7
with a byte engine at &FC80 and &FC81 and a lock at &FC82 (bank 6 locks on a
set bit, bank 7 on a clear one, opposite polarities as the hardware has
them). The cards use `sdcard_t` and `mmc_volume`, as the BBC user-port MMC
does; the engine runs lazily from the cycle count when a register is touched.

#### Battery RAM

`nvram/<model>-<banks>.bin` on the card, named by the mask
of battery-backed banks the machine reports (plus the stream size when it
is not 16K a bank, as with the AQR), is loaded when the machine is
built and written back by the live loop a couple of seconds after a bank
changes and before a menu reset, never on the memory path. Pulling the
power can lose the last interval of changes, as with discs.

#### Master cartridges

The Master takes the cartridges as RAM or ROM banks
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

#### Elkulator

A fork of Elkulator can force RAM into any bank
(`-noram6` drops the stock bank 6 RAM, which is not hardware) and its
control channel can peek the paged bank, so plain RAM banks can be
compared byte for byte; it has no locks or cartridge registers.

## Tube and coprocessors

The Tube is built from `tube_ula.c`, `tube_run.c` and one file for each
processor. The Master Turbo and Master 512 are a Master 128 with the 65C102 or
80186 second processor fitted internally.

The Tube ULA has four byte registers in each direction, each with status and
control bits. Register 1 from parasite to host is a 24-byte FIFO. Registers 3
and 4 have special two-byte and interrupt behaviour. The host side is at
`&FEE0-&FEE7`; control bits are set with bit 7 and cleared with bit 7 clear.
Parasite reset is held while the P control bit is set and released when it is cleared. The host tests for
a Tube by trying to change the control bits. The probe succeeds when a
coprocessor is configured and fails cleanly when none is fitted.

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

### Master Turbo

- 65SC102 (called the 65C102 co-processor) at 4 MHz with 64 KB RAM, on the
  internal Tube.
- The opcode set is the 65SC12's: the 65C02 additions without the Rockwell bit
  instructions (RMB, SMB, BBR, BBS). See [cpu-accuracy.md](cpu-accuracy.md).

### Master 512

- Intel 80186 at 10 MHz by default, with the 16 KB client ROM. The board has
  512 KB of RAM, the default size; the model takes up to 1 MB.
- The parasite is the PiTubeDirect 80186 core (`tube_80186.c`) with the client
  ROM repeated at the top of the address space, the Tube on I/O ports `&80` to
  `&8E` (status and data pairs for registers 1 to 4, register 3 data at `&8A`),
  a one-channel DMA stepped by the Tube NMI, and the Tube IRQ on interrupt 12.
  The 80186 timers and chip selects are not modelled. The client ROM runs as
  supplied, without patches.
- The Master 128 remains the I/O processor. DOS Plus and GEM output reach the
  Master screen through the Tube, so the 50 Hz Master video path is unchanged.

On the real board, LMCS decodes only the bottom 256 KB, so `80000-BFFFF`
aliases the upper 256 KB of RAM, and UMCS repeats the 16 KB ROM through
`C0000-FFFFF`. PCS1 selects the Tube ULA, INT0 is driven by Tube PIRQ, DMA0 by
Tube DRQ, Timer 0 refreshes the DRAM and Timer 1 drives the NMI. A 1 MB variant
disconnects LMCS and restricts UMCS to the top 64 KB with a two-byte ROM patch.

### Coprocessor cores

- The 65C02 and 65C102 run on qe6502 with the 65C12 profile, one bus cycle
  per tick; a 65C02 clocked above 3 MHz uses the WDC profile. They sit behind
  the Tube ULA model in `src/emulator/shared/tube_ula.c`. The parasite sees
  64 KB of RAM, the ULA at `&FEF8-&FEFF` and a 2 KB boot ROM at `&F800` until
  its first access to the ULA. `tube_run.c` ties the parasite's clock (3 MHz
  for the 6502 second processor, 4 MHz for the 65C102) to the host's 2 MHz
  cycle count.
- The 80186 is the 80x86 core of PiTubeDirect (Faux86/Fake86 lineage), in
  `src/cpu/cpu80186/` and `tube_80186.c`.
- The Z80, 6809 and ARM2 are the PiTubeDirect simulators in `src/cpu/yaze/`,
  `src/cpu/mc6809nc/` and `src/cpu/mame_arm/`, behind `tube_z80.c`,
  `tube_6809.c` and `tube_arm2.c`. All run on the Model B, B+, Master and
  Electron. Each simulator keeps its registers in static variables, so one
  of each kind runs at a time.
- The 32016, 65816, PDP-11, OPC, F100 and RISC-V parasites are not built.

## The 1 MHz bus and BeebSCSI

The bus, JIM RAM, the SCSI hard disc adapter, the Music 5000 and BeebSID are
emulated. The BeebSCSI services port, VFS and LV-DOS volumes and Domesday (the
VP415 LaserDisc player) are not.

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
with every access, may supply `run`, `irq`, `due` and `reset` hooks and, if it makes
sound, an `audio` hook that adds its frames to the field's stereo mix. `due`
says when `run` and `irq` next have anything to do; only the SCSI adaptor
has the first two, and it is due while a block waits on its backing. The synths
and JIM RAM are never due.

The devices are:

- JIM RAM (`bus_jim.c`), 1 to 16 MB behind the window. The Pi takes the
  memory from the top of its heap (`bbc_platform_alloc_big`).
- BeebSCSI-style SCSI hard discs (`bus_scsi.c`) behind the Acorn host
  adapter at `&FC40`, using `.dat` images with an optional `.dsc` geometry
  file, eight units. The Pi opens an image in place on the card and reads and
  writes a sector at a time on core 3, and the adapter answers busy until the
  sector is there, so a slow card never holds up a field (each write is
  synced before it completes). With the secondary cores off, the access runs
  in the bus call and a write can cost a field. QEMU's card is too fast to
  show either; the disc's cost on core 0 is unmeasured.
- Music 5000 (`bus_music5000.c`), a shadow device over JIM pages `&30` to
  `&3F`. Register writes are logged against the host clock and replayed as
  the field's 48 kHz frames are rendered, so a note starts where the program
  wrote it.
- BeebSID (`bus_beebsid.c`), the FastSID model at `&FC20` to `&FC3F`,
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

Floppy images do not use the bus: they go through the WD1770 and 8271.

## USB input mapping

USB is handled by the Pi. The emulated machine never sees a USB stack:
keyboard events become key-matrix state, and gamepads and keyboard joysticks
become joystick state (see Joysticks).

### Keyboard mapping

- Circle reads a boot-protocol USB HID keyboard. Hubs and hot-plug are
  supported by the platform USB stack.
- `bbc_keymap_usb` (`src/frontend/bbc_keymap.c`) maps each USB usage to a BBC
  key number. The map is a fixed UK physical layout. F1 to F10 map to f1 to f9
  and f0, F12 and Pause are BREAK, and the USB keypad is not mapped.
- The matrix stores pressed keys. Auto-repeat is the MOS's: the emulator holds
  the matrix state and the MOS produces the repeats.
- BREAK resets the host CPU and peripherals but not DRAM, matching hardware.
  Power-on reset is a separate action.
- Viewer keys arrive as X11 keysyms and map by character
  (`src/frontend/bbc_keysym.c`).

## Emulator structure

```text
+----------------------------------------------------------------------+
| Platform layer (src/platform_circle: Circle + HAL)                   |
| boot, MMU/caches, cores, timers, USB HID, SD/FAT, HDMI, audio, net   |
+----------------------------------------------------------------------+
| Frontend (src/frontend)                                              |
| config, ROM scan, menu, presenter, remote display, control port,     |
| notices, cost model                                                  |
+----------------------------------------------------------------------+
| Machine cores, no Circle dependency (src/emulator)                   |
| bbc: Model B, B+, Master 128          electron                       |
| shared: VIAs, WD1770, SD card, tape, 1 MHz bus, Tube ULA             |
| Tube parasites: 6502 family, 80186, Z80, 6809, ARM2                  |
| 1 MHz bus devices: JIM RAM, SCSI hard disc, Music 5000, BeebSID      |
+----------------------------------------------------------------------+
| Host build of the same cores for the scenario harness and tests      |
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
| `bbc/` | the BBC Micro family (Model B, B+ and Master 128 in one core), its video, the 8271 and the SN76489; `bbc_machine_internal.h` holds the core's private state for the files that implement it, `bbc_timing.h` the 1 MHz hold on the slow device ranges, `bbc_rtc.c` the Master 128 clock and CMOS RAM, `bbc_sound.c` the sound chip catch-up, `bbc_cassette.c` the cassette bit timing, `bbc_serial.c` the 6850 ACIA and RS423 port, `bbc_keyboard.c` the key matrix, key queue and typed text, `bbc_rom.c` the ROM slots, the system ROM, the no-ROM stub mode, the text snapshot, `bbc_memmap.c` the Master 128 SHEILA register map, `bbc_media.c` the discs, the MMC card and the printer capture, `bbc_amx.c` the AMX mouse's pending counts and buttons and `bbc_amx_port.c` its wiring to the user VIA |
| `electron/` | the Electron core, its ULA, keyboard, cassette and expansions |

A chip or module moves to `shared/` once a second machine uses it. Each folder
is on the include path, so headers are included by name alone.

### Core 0: machine, presenter and network

Core 0 runs the machine, renders and presents each field and runs the network
task. It owns all machine-visible state and is the only core that changes it.
The other cores take work that can stall or wait: the Tube parasite (core 1),
the 1 MHz bus synths (core 2) and card, hard disc and VNC work (core 3).
Without a spare core that work runs on core 0.

Time is the 2 MHz cycle count, 40,000 to a BBC field (the Electron's field is
39,936). At each bus access the machine compares the count with the next video
event (`video_due`) and with device deadlines, so there is no master-clock
loop. CPU bus cycles are stretched for the slow peripherals, and VIA timers,
the RTC and Tube FIFO events are resolved against the same count.

The memory controller resolves every CPU or CRTC address through the current
ACCCON, ROMSEL and IFJ state in one path: base RAM, LYNNE, HAZEL, ANDY,
sideways ROM/RAM, FRED/JIM/SHEILA and the MOS ROM. There is no second video
memory copy. A D-bit change is visible to the next CRTC fetch; an E-bit access
depends on the previous opcode fetch. This is what makes mid-frame tricks work.

### Core 1: Tube coprocessor

Core 1 runs the parasite on every board with a spare core (`bbc_addon.c`):
beside the host it lengthens core 0's field by 4 to 6 ms, on its own core by
under 2 ms. Any of the Tube processors can run there: the 6502 family, 80186,
Z80, 6809 and ARM2.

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
line the worker reads, every 16 cycles and on each Tube access. A host access
to a data register also waits until the worker has run the parasite to that
cycle: transfers through register 3 are paced in host cycles with no
handshake, and core 0 runs a field in a burst several times faster than the
host's own clock, so without the wait a fast board overruns the register
(the 65C102 client did not reach its prompt on a Pi 4B). Status reads do not
wait. Each side reads the other's interrupt inputs through `line_gen`, a counter
the ULA bumps after every write to a control bit or ring index: the 65C02
worker and both hosts keep the IRQ and NMI levels and ask for them again only
when it has moved. The wait ends if the worker is parked, and a worker that
stops making progress for 4 ms of wall time (read through the platform clock)
costs that one wait and none after it. The worker's marker carries the
generation of the host's count, so after a reset or state load moves the count
back no access passes on a marker from before the move. The 65C02 worker's loop costs about 25 ns a parasite
cycle on a desktop PC (`-O2`), against about 37 ns when it asked the ULA for
both levels every cycle. With a 65C02 at its prompt
all of this is 0.7 ms a field on a Pi 4B and 1.9 ms on a Pi 3B+
([boards.md](boards.md#second-processors-and-1-mhz-bus-devices)); QEMU shows
none of it, and the cost table charges core 0 nothing for an own-core
parasite. A worker more than 1 ms behind runs flat out and counts the event.
When the published time stops (menu open) the worker sleeps until the next
publish wakes it. The clock is exact in the long run; the phase against the
host is not repeatable. Reset, ROM load, a write that clears the ULA's
registers, and removal park the worker first. The simulators keep their
registers in statics and take their machine from the first run, so a second
parasite can be built while the first is live.

The Master 512 parasite is described under Master 512. Its cost is estimated
from QEMU instruction counts and has not been measured on a Pi.

### Display output

The machine renders each field into a `bbc_frame_t` on core 0
(`bbc_video_render` and its variants), and the presenter scales it into the
Circle frame buffer (`bbc_scale_plan`, `bbc_present_rows`). Both run on core 0,
so the presenter never reads emulated RAM while the CPU runs.

The frame rate is set by the display mode, not by an internal sleep: pixel
clock divided by total pixels times total lines gives exactly 50.000 Hz, as
74.25 MHz / (1980 x 750) does for 1280x720p50. Scanline shading is a
presentation filter only; the default is a clean, sharp 4:3 image.

On the Pi 3B+ and Pi 4 the HDMI mode is selected by firmware in `config.txt`
(`hdmi_group=1`, `hdmi_mode=19` for 720p50, with `hdmi_force_hotplug=1` so
the frame buffer exists without a display; written by `tools/make_card.py`).
On Pi 5 the mode cannot be set; see Pi 5 display limit. The live presenter does
not depend on the mode: it takes the frame buffer's size, depth and pitch as
granted, scales by whole numbers and centres.

#### Pages

Drawing into the page being scanned shows half an old row and half a new one,
and because the emulation clock and the display clock differ slightly the tear
drifts up or down the picture. So when the live loop starts it replaces the
console's frame buffer with one of twice the height (`bbc_display`,
`src/platform_circle/display.cpp`): two pages the size of the screen, the
virtual offset selecting the one on show. A field, with the frame rate
counter, log pane, status bar, menu and keyboard overlay, is drawn into the
page that is not on show. `swap()` sets the virtual offset and waits for the
vertical sync that the firmware takes it at, so the picture changes only in
blanking; the page that was on show is then free to draw into.

A page is drawn every other field at best, so a row that did not change this
field can still be out of date in the page being drawn. `bbc_track_t` records,
for each page, the picture serial it last drew (rows are redrawn when they
changed since that serial, not since the last field), and a generation for
each overlay (menu or panel, status bar, log pane); an overlay that changed is
drawn into each page in turn, over two swaps. A held machine and a menu left
open are drawn once into each page and then not swapped again. A layout
change invalidates both pages.

If the firmware will not give two pages the loop keeps the console's single
buffer and draws into it as before (the log line `live: display has one
page`).

The picture is one display period (20 ms) older than the emulated field when
it appears, which is what swapping in blanking costs.

### Core 3: card, hard disc and VNC encoding

Core 3 runs the work that can block on file I/O:

- hard disc sector access (`hd_worker`);
- the MMC card job and the ordered card write queue (`card_worker`);
- encoding remote display updates (see Remote display).

USB input and audio are interrupt driven: Circle's USB reports arrive from the
interrupt handler, and the HDMI sound interrupt pulls audio from the ring (see
Frame and audio pacing).

Work reaches the secondary cores through a table of eight workers
(`bbc_circle_add_worker_on` names the core and a context pointer;
`bbc_circle_add_worker` means core 3). A core calls its workers in a loop and
sleeps until an event when none found work. Removing a worker waits for two
passes of its core, so the caller can then free what the context points to.

File access that can stall is moved off core 0 where a worker exists: hard
disc sectors, the MMC card and card writes. Disc images are held in memory and
written back through the card queue below.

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

### Frame and audio pacing

- Where the display gives vertical syncs at a plausible rate, the sync is the
  tick: one pass of the loop per sync (see Vertical sync pacing below). When it
  does not (the menu or a paused machine, fast forward, QEMU, a board whose
  firmware gives no second page), the tick source is a free-running Pi system
  timer. Frame starts are then scheduled on absolute 20 ms boundaries, not
  "20 ms after the last frame finished", so error does not accumulate.
- Each frame gets one new field and one new audio block of 960 samples at
  48 kHz. Audio and video share the same 50 Hz frame boundary.
- The normal target is to finish frame work before the next boundary with
  margin. If a frame overruns, the emulator still completes the next frame;
  it does not drop emulated time and does not silently skip video. Missed
  deadlines, worst frame time and audio ring low water are counted and logged.
- A 60 Hz-only monitor cannot show true 50 fps: it repeats fields (below).

#### Vertical sync pacing

`bbc_pace` (`src/frontend/bbc_pace.c`) is fed the time of every vertical sync
the loop waits for and keeps the measured sync period; the first interval sets
it, so any display from 25 Hz to 250 Hz is measured. Within 0.5% of 20 ms
for 16 syncs in a row the display is locked: every sync runs one emulated
field, so the display's clock is the machine's and the two cannot drift apart.
On any other rate the pacer keeps a credit of display time and runs a field
whenever it has 20 ms of it, so whole fields are repeated (60 Hz: five fields
in every six, 75 Hz: three in four) or, below 50 Hz, every sync runs one.

A pass of the loop in this mode:

1. The pacer says run or repeat. A repeat emulates nothing, draws nothing and
   pushes no sound; the display keeps showing the page it has.
2. A run emulates, renders and draws into the page not on show, as in
   Display output.
3. The loop asks for the swap as soon as the field is drawn, then sleeps
   until the predicted sync. One sync in sixteen is waited for through the
   firmware to correct the prediction; the loop wakes 4 ms early for it,
   because the firmware's wait entered later than about 2 ms before a sync
   can return a whole period late (measured on a Pi 3B+: 0.6 ms of lead
   halved the field rate). A field that ends with under 3 ms in hand is
   never waited for, so a busy field costs no extra period. The period is
   measured between syncs waited for and divided among the syncs timed in
   between; an interval that is not that many periods long, as after a
   machine change or a stall, is not used. Eight of those in a row mean the
   display has changed rate, and the next 24 syncs are all waited for to
   measure it again.

A field not drawn by its sync is counted as dropped. It is not shown: the
next field runs at once and is drawn over it, so the display keeps the
previous picture for one more sync and the machine loses no time. A second
late field in a row is shown, a sync late, so a machine too slow for the
board still shows a picture. Sound is pushed once per run, 960
frames, so it advances at 50 fields a second of display time whatever the
display rate. On the Pi's own 50.000 Hz mode the HDMI audio clock and the
sync share a source, and the ring's one-sample trim absorbs what is left. A
display locked a little off 50 Hz (50.2 Hz is inside the 0.5%) runs the
machine that much fast, and the trim, one sample a field, is smaller than the
drift at 48 kHz: the ring's lateness and underrun counters show it. Passes that are not paced by the
display (menu, pause, keyboard overlay, fast forward) use the timer and swap
only when a page needs drawing: the swap is asked for before the pass yields
and waits out its field, and the wait for the sync happens only if less than
a period has gone by when the next pass is about to draw, so the network and
USB tasks are not held for a field. The overclock steps change only how long a
field takes. The loop does not use the sync if it could not read a steady
period at start (QEMU, and a Pi 5 until its sync is tried), and falls back to
the timer if a sync wait fails. The loop also stays on the timer for a period
outside 4 to 40 ms.

Audio output path:

- All boards: HDMI audio through Circle's direct HDMI sound device
  (`CHDMISoundBaseDevice`, no VCHIQ), 48 kHz in chunks of 1920 words. On the
  Pi 4 it drives HDMI0 only. The Pi 5 has no analogue jack; I2S is optional.
- The mixer runs at 48 kHz, 16-bit stereo. The live loop writes 960 sample
  frames per field into a ring that the HDMI sound interrupt drains in
  1920-word chunks. The machine's own sound is mono and is copied to both
  sides; 1 MHz bus synths add their left and right frames to it
  (`acorn_machine_take_audio_stereo`). They render on core 2 and join the mix
  one field later.

### Hot path

An idle BBC spends about 8M AArch64 instructions per 50 Hz field, three
quarters of it inside `bbc_machine_run_cycles` (74%, then `mem_read_b` 7.5%,
the dispatcher 2%): the CPU step, the device ticks and the IRQ line, once per
CPU cycle. The CPU core itself is a few percent. The Electron spends 45% in
`elk_machine_run_field` and 32% in `draw_to`.
`make qemu-perf PERF_ARGS='--lines 20'` ranks the source lines, and the changes
are chosen from that list. Each keeps every trace, golden and scenario
bit-identical.

- The IRQ line is updated once per cycle, after the devices have ticked.
- The floppy controllers' interrupt tests are inline in the cycle loop.
- The sound chip skips its filters while every channel is muted and the filter
  state is at rest, and steps its counters in bulk.
- Picture and Electron row comparisons use `acorn_bytes_equal`, which compares
  64-bit words; the kernel's `memcmp` is byte-wise.
- Builtins are off in the Pi build, so a hot path that needs an inlined copy
  spells it `__builtin_memcpy`.
- The copy to the display is Circle's assembly `memcpy`, one row at a time and
  only for rows that changed.
- The Pi kernels are built with `-flto`. Circle links with `ld`, so
  `tools/build_pi_phase0.sh` loads gcc's LTO plugin into it and sets the
  environment the gcc driver would. `PI_LTO=0` builds without, and a
  toolchain with no plugin falls back to that. On QEMU's instruction count LTO
  saves 6% on the MODE 7 and MODE 2 scenarios and 13% on the Electron.

### CPU cores

The 6502 family runs on `src/cpu/qe6502`: the NMOS profile for the Model B, B+
and Electron; the 65C12 profile for the Master 128, the 3 MHz 6502 second
processor and the 65C102; and the WDC profile for a 65C02 clocked above 3 MHz.
The 80186, Z80, 6809 and ARM2 run on the PiTubeDirect simulators. All sit
behind a narrow bus interface. Each is checked for function and cycle timing
before it is used for video or Tube work; the tests are described in
[cpu-accuracy.md](cpu-accuracy.md).

While an interrupt line is asserted the core runs each tick through its
interrupt resolver. With only IRQ asserted and I set, as in a polling loop under
SEI, nothing can be taken, so the core drops back to its plain path until CLI,
PLP, RTI or a status setter clears I (`irq_unmasked`). Electron ADFS polls the
1770 this way with the ULA's IRQ pending, and the resolver cost it
about 14% of a field's instructions.

### Configuration, runtime menu and media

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
particular programs. `config/acorn.ini` holds the selected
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
slot 15 unless the section fills that slot. The [user guide](user-guide.md)
lists every key.

#### Runtime menu

F11 or Alt+M opens a text menu, drawn by the presenter over the
paused machine; F11 closes it, and so does Escape on the main page. The menu logic
(`src/frontend/bbc_menu.c`) is plain C, tested on the host, and draws into an
80 by 32 character grid; the Pi side (`src/platform_circle/live.cpp`) feeds it
USB keys, reads folders through FatFs and carries out its actions. It has the
look and keys of the VICE text menu: a stack of pages (Machine, Storage,
Memory and ROMs, Internal upgrades, Expansions, Reset, Speed, Display and remote, Joysticks, Settings management),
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
What may be fitted with what is decided in one place, `bbc_compat.c`: a table
of every board, cartridge and add-on with the machines that have it, where it
plugs in, what it needs and what it cannot share a machine with. The menu
greys a row from `bbc_compat_check` and shows the reason, `config set` refuses
an item it rejects, the settings loader reads every line and then settles the
set with `bbc_config_resolve` (items in table order, each that does not fit
with those kept is left out and reported), and `bbc_board_fits` takes its
item-level answers from it; only bank arithmetic stays in `bbc_board.c`.
The grid's 8 by 16 pixel glyphs fill the 640 by 512 remote canvas and fit
720p at one-to-one.
The Memory and ROMs pages list what a scan of the card finds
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
cannot start, the old one carries on. Each option applies in one of two
ways:

| Applies | Options |
| --- | --- |
| Immediately | Disc and tape insert/eject, tape rewind, write protect, picture size, display type, status bar, FPS counter, joystick mapping, notices |
| Apply and reset | Machine, sideways ROM and RAM slots, RAM size, expansions, the Tube processor, clock and fit, 1 MHz bus devices |

#### Tape

Storage has a Cassette tape page of its own: insert
(file browser on `software/tapes`), eject and rewind. `tape` in
`bbc_config_t` holds the path; `BBC_MENU_TAPE` and `BBC_MENU_TAPE_REWIND`
reach `load_tape()` in `live.cpp`, which reads the file and calls
`acorn_machine_load_tape()`; the format is sniffed there and a refusal comes
back as text for the menu status. That call restarts the tape at its first
edge, so rewind is a reload; an empty image ejects. `BBC_MENU_TAPE_NEW`
writes a blank UEF. Output the machine records (`tape_write.c`) is appended
to the inserted UEF by `write_back_tape()` once the motor has been off for
`WRITE_BACK_FIELDS`. Apply and the first build load the saved path as they load discs.

#### Picture size

"Picture size" on the Display page (`picture = 4:3`,
`stretch` or `whole`, default 4:3) applies at once. `bbc_scale_plan()`
(`src/frontend/bbc_scale.c`, plain C, host-tested) turns the frame size, line
repeat and screen size into the picture's size, position, horizontal scale
and rows per source line. 4:3 uses one whole scale for both axes. Whole
numbers picks each axis's own whole multiple. Stretch fills the screen: the
presenter builds each output line through a column map (`bbc_colmap_t`, built
when the picture size changes), and picks the source line for each output row.
A screen width that is a whole multiple of the picture's is a pixel repeat,
the same path as whole numbers. Any other ratio draws sixteen output pixels a
step from the map's per block source offset and byte shuffle. Whole-number
scales repeat each source pixel in a loop per scale, with no divide
(`bbc_present_line()`, `src/frontend/bbc_present.c`, host-tested). On AArch64
scales 1 to 8 and the shuffled stretch expand sixteen pixels a step with a table
lookup per colour byte plane; the host test runs those paths over a scalar copy
of the few intrinsics and compares them with the column map, pixel for pixel.
The presenter dims a scanline row through its palette: a pixel is one of eight
colours, so the row converts from the source with eight dimmed colours and
there is no second pass over the line.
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

#### Display type and scanlines

"Display type" on the Display page (`display_type = generic`, `rgb_light` or
`rgb_strong`, default `generic`) names the end display the picture is made
for; `bbc_display.c` holds the presets (name, scanline level, cost in k, and
where each figure comes from). Generic is pure RGB output and adds no work.
The RGB monitor types add scanlines. The monochrome types map the eight
physical colours to their luminance (ITU-R BT.601) in a phosphor tint once, in
the presenter's colour table, so they add no work per pixel. All apply at once
on HDMI only; the remote display keeps its colours. A source line is shown
in `lines` output rows (its line repeat times the scale); the lower half of
those rows is dark, so the bright part stays centred on the line, and a
doubled-line picture at scale 1 alternates bright and dark rows. A scanline
is one source line, or two rows of a frame taller than one field (MODE 7).
`bbc_scale_shades()` gives each output row the 64ths of its code value it
loses. Where the height is a whole number of rows to a scanline (4:3, whole
numbers, and any exact fit) the dark rows are the last half of them and lose
the level's full depth. Otherwise (stretch) each row's light is the mix of a
bright and a dark row's in proportion to how much of it the dark halves cover.
A display shows light as about code value to the power 2.2, so the mix is in
light, not code values: `bbc_scale_light[]` holds the light of each 64th, and
each row takes the step that brings the running total nearest the running
ideal. The rounding is carried down the screen, so no run of rows is off by
more than a step and no band moves down the picture (the ripple for each screen
is in `display-types.md`). The table is built once when the picture's
signature changes, and the presenter looks a row's shade up.
`bbc_scale_scan_drawn()` needs two output rows to a scanline; without them
nothing is dark and `machine info` reports `scanlines_size none`.
A graded plan (`bbc_scale_graded()`) dims the eight colours of the palette with
`bbc_scale_dim16/32()`, keeping (64 - s)/64 of each channel, rounded. A plan
with whole dark rows uses `bbc_scale_trim16/32()`, which keep the level's
sixteenths by shifts, truncated. With scanlines off
the presenter does one extra compare per row and no other work. The remote
display sends 8-bit palette indices that a viewer scales itself, so dimmed
rows would need extra palette entries and would be blurred by the viewer: it
is not supported there.

#### Status bar

`statusbar = off`, `on` or `activity` (default on) turns on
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
ratio, `THR` when the SoC holds the clock down, `OVR` while the overrun guard
holds the overclock lower, `WARP` above real time and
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
yellow for the lamps, since the canvas palette has no other.
`activity` shows the bar while a drive, the tape
motor or the card is lit and for 2 s after, then clears it. The notice
levels do not silence it. It is hidden while the menu or the keyboard
overlay is up.

#### Cost of the display options

`src/frontend/bbc_host.c` describes the
board (family, cores, clock, instructions per clock) and `bbc_cost.c` judges
whether it holds 50 Hz with an option on. Units are thousands of AArch64
instructions per 20 ms field. A board's budget is 85% of one core
(`clock x IPC x 20 ms`); an option fits when `16300 + 1.1 x cost` is within
it, where 16300 is the busiest option-free machine (a peak in a real game: the
test loops measured 8.4M to 10.9M on a Pi 3B+) and 1.1 is the margin on the
option's own cost. Options that cost nothing are never held back.

| Board | Clock, IPC | Budget | Source |
| --- | --- | --- | --- |
| Zero 2 W, unknown | 1.0 GHz, 0.8 | 13.6M | assumed, not measured |
| Pi 3A+, 3B, 3B+ | 1.4 GHz, 0.8 | 19.0M | measured on a 3B+, 2026-12-29 |
| Pi 4, 400, CM4 | 1.5 GHz, 1.5 | 38.3M | measured on a Pi 4, 2026-12-29 |
| Pi 5, 500, CM5 | 2.4 GHz, 2.0 | 81.6M | assumed, not measured |

Both boards ran the same three machines through the option sets on a MODE 2
loop, 1280x720 on HDMI. The matrix test converts each measured row to instructions with the board's
own clock and IPC and requires the rule to predict at least that. Converted with the table's clock and IPC the two agree
within 15% (Pi 4 over Pi 3B+, 0.96 to 1.15 on the BBC rows).

| Option | Cost | Source |
| --- | --- | --- |
| Stretch | 0.5M | instructions counted in QEMU: 0.45M over 4:3 on `mode7-stretch`, 0.10M on MODE 2. Vector loads and shuffles count as one instruction each, so the board time of the vector path is not yet measured; see `boards.md` |
| Whole number | 0.3M | 0.2 ms on both boards |
| Display type, RGB light | 0.25M | counted in QEMU: 0.20M over `mode7-stretch`; board times are in `boards.md` |
| Display type, RGB strong | 0.25M | counted in QEMU: 0.20M over `mode7-stretch` |
| Stretch with scanlines | the sum | |
| Status bar, on or on activity | 0.04M | 34k measured under QEMU (disc loop, `disc-bar-on`); idle it adds 1k (`mode7-bar-on`) |

The frame buffer is 720p on every card (`cmdline.txt`), so the figures are not
scaled for another size; one would scale them by pixel count.

`make qemu-perf` measures the options on a scrolling screen and finds less
than the table for whole number (0.23M). Scanlines on the stretched MODE 7
loop cost 0.20M (light and strong).
A Pi 3B+ is offered stretch with strong scanlines and the bar on these
counts alone, with under 1% of its budget to spare, until the board is timed.

The Zero 2 W, Pi 5 and Pi 500 are unmeasured; their IPC is an assumption. The Electron's 2x, extrapolated from the Pi 3B+, fits the Zero 2 W budget on that basis (12.6M of 13.6M).
Stretch, whole numbers, scanlines and the status bar need a Pi 3B+ or later
(a 3B at 1.2 GHz holds none of them), and 4:3 any board. The bar is judged last, with the
picture and scanlines that resulted; a board that cannot hold it runs with it
off and logs one line.

Other options were looked at the same way and are not held back. The frame
rate counter costs 0.28M instructions a field (2.8%, `fps-on`). The
keyboard overlay and the notice line draw a text panel only while shown. The
armed control port costs 2.7M more than an idle one (`control-armed`), set
by a user who is debugging, as are `profile` and `trace`, which run the debug loop and cost 3.0M and 3.1M more (`control-profile`, `control-trace`); a board whose budget is below the base cost is
already short without it. The remote display encodes on another core and
draws a fixed 640x532 canvas (the 640x512 picture and a 20-row status bar under it) whatever the picture options say.

On a Pi 4 the firmware may allow less than the table's 1.5 GHz; the lower
clock is used, so the budget follows it. A higher one is not counted. A scenario that needs an option the
board would refuse sets `host = pi4` in `acorn.ini` (QEMU's board reports a
Pi 3B).

#### Add-ons

`src/frontend/bbc_addon.c` lists the second processors and 1 MHz
bus devices with a cost per field and applies the same budget. The machine's
base load (`bbc_cost_base_k`: 16300 for the BBC range, 9800 for the
Electron) plus the display options in force sit on core 0. A parasite runs
on core 1, where the whole budget is free, whenever the platform can run it
there and its cost fits a core; only without a spare core does it share
core 0. A synth whose cost, with the margin, fits what is left on core 0 runs
there, otherwise on core 2. A machine that cannot hold 50 Hz alone, a BBC model on
a Zero 2 W, is given no add-ons. The menu lists only the add-ons that fit and
names the rest in one line (`bbc_addon_left_out`).

#### Overclock

`overclock = 2x`, `4x`, `8x`, `16x`, `32x`, `64x` or `max` in a machine's section turns it on. The extra ticks
run in a lean loop that leaves out the interrupt resync, the stub tests and the
I/O path, all of which an extra tick cannot reach (a device access ends the
burst), and the differential test (`make ocdiff`) holds it state for state
against the reference path. On the host harness (x86-64 instruction counts,
16x minus 2x, a synthetic program) an extra tick fell from 114 to 70
instructions on a Model B and from 93 to 62 on the Electron, 39% and 33%
fewer. The aim was half; it was not reached. The CPU core alone is 33. The
rest is the memory map for three models (ROM, RAM, shadow and paged banks),
the text hook and the fetch bookkeeping, which a tick needs whenever it
touches memory. Under QEMU an extra tick costs 47 AArch64 instructions in a
MODE 2 BASIC loop on a Model B, 49 in a machine-code loop in RAM and 71 at
the BASIC prompt; the Electron's cost 15 and 20. Those figures divide a
field's growth by 40,000 ticks; the host harness's Electron makes only about
14,000 hardware cycles a field, so its per-tick count there is about three
times the divided figure. Only figures on one scale compare.

On the boards (2027-01-02, [boards.md](boards.md)) the lean loop took the
MODE 2 loop on a Pi 3B+ Model B from 12.4 to 11.0 ms at 2x and from 19.0 to
15.4 ms at 4x, and on a Pi 4B from 18.6 to 16.4 ms at 8x. The cost rule is
drawn from the Pi 4B, the dearer of the two in its own figures: the
overclocked loop adds 1.75M host instructions a field, plus 3.56M for each
step of the ratio (2x adds 5.3M, 4x 12.4M and 8x 26.7M), so
`bbc_cost_overclock_k()` grows with the ratio. It is judged per machine: the
Electron's loop costs 0.32 to 0.36 of a BBC's at the same step, but Elite
costs half as much again as the loop, so the Electron is charged 9.8M and
55% of the BBC figure; the Model B, B+ and Master 128 differ by under 2% and
share a row. A step is offered when a released game holds it with the margin,
not when the loop alone fits: a Pi 4B runs the BBC loop at 8x in 16.4 ms and
the Electron's at 16x in 11.3 ms, but Boulder Dash peaks at 16.5 ms and
Elite at 16.9 ms there, so the BBC models stop at 4x and the Electron at 8x.
A Pi 3B+ holds the Electron to 4x (Snapper peaks at 17.2 ms at 8x) and the
BBC models to 2x. That 2x row is judged on its measured field,
`MEASURED_2X_K` plus the display options with the margin, because the base
peak plus the 2x term puts it out of reach: Boulder Dash at 2x peaked at
13.2 ms at 4:3 and 13.4 ms stretched. The rule offers a Pi 5 (a Pi 500
measured against a Pi 4B: 2.4 instructions a clock at 2400 MHz) 16x for the
BBCs and 32x for the Electron; the Zero 2 W is unmeasured. Overclock is judged after the display options and added to them: a rate that fits alone but
not beside a stretched picture is lowered to the next rate that does, with
the same one-time log line and dim menu text. `max` is offered when 2x fits;
the live loop then picks the ratio itself, starting at 2x, which is the
figure charged to the add-on budget. `bbc_governor_field()` judges
the host time of each field over windows of 50: above 85% of 20 ms it halves
the ratio (never under 2x) and waits ten windows, under 40% it doubles it, up
to `bbc_cost_overclock_ceiling()` (at most 64x). It is idle while fast
forwarding.

The cost table decides what is offered; `src/frontend/bbc_guard.c` covers
what it got wrong (a `host` override, a hot board, a heavier title than the
base). The live loop counts a resync when it is five fields behind. A
statistics window (250 fields) with three or more resyncs is bad, and so is
one whose busiest field ran over 20 ms with no resync at all, since the loop
resyncs only when 100 ms behind. Two bad windows of the same kind in a row
(10 s) step the overclock down one ratio (64x to 32x, ... 4x to 2x,
2x to off; `max` steps from the ratio the governor had reached and its
ceiling follows). The next two windows are not judged, so the new rate is
measured on its own. The cap lasts until the configured rate or the machine
changes; one log line says what happened and the status bar shows `OVR`. A
lone SD stall gives one resync; before the guard stepped down one ratio at a time,
a Pi 3B+ at 8x gave 28 a window and at 4x ran 19 to 23.5 ms fields with none. A resync window and a slow window do not
add together. A window that is not judged (menu open, fast forward) breaks
either run; a judged window under the limits does too. The busiest field
judged is the busiest one in which the machine ran, so menu fields and
write-back stalls outside a run do not count. Between fields the loop yields
once to the network and control tasks when it is behind, and sleeps in
yields only when it is not: a board far over budget gives them one pass per
field, which is why the guard has to act. The guard runs once per window, not per field (the busiest field is kept for `health`
anyway), needs no control port, and is idle while the overclock is off or
fast forward runs.

#### Keyboard overlay

The overlay draws the keyboard that is connected,
picked by `bbc_input_source_t` (`bbc_kbdlay.h`). A USB keyboard (the only source)
is drawn by `src/frontend/bbc_pckbd.c`: an ISO-UK main block
(ANSI once `bbc_pckbd_variant()` has seen the US backslash and not the UK
keys) and the navigation cluster, no keypad because the key map sends
nothing from it. Each key shows its cap and, under it, the machine function:
`bbc_keymap_usb()` gives the BBC key and the BBC legends in
`src/frontend/bbc_kbdlay.c` name it (Shift and Ctrl are the modifier keys).
On the Electron, keys it lacks (`elk_key_from_bbc_ikn()`) show `-`. The
emulator's own keys come from `bbc_hotkeys[]` (`src/frontend/bbc_hotkey.h`)
and are marked. A remote viewer maps by character, so its keys can differ from the drawing.

The main menu row "Show keyboard" (`BBC_MENU_SHOW_KEYBOARD`), Scroll Lock
(USB 0x47, or the X11 keysym 0xFF14 from a viewer) or Alt+K
(`bbc_chord_alt_k()`, the same chord from a viewer) in `live.cpp` renders
the 80 by 32 grid and draws it as a menu-sized panel without blacking the
screen (`presenter::draw_panel`); the remote canvas gets the same panel on a
cleared canvas, which it nearly fills. While it is open the picture and the frame rate
counter are not redrawn and every key is swallowed: the first new
press closes it. Held keys are released on opening and ignored on closing, as
for the menu. No setting is needed.

#### Joysticks

`src/frontend/bbc_joy.c` turns host input into the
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

#### Boot screen

`src/platform_circle/boot_screen.cpp` draws the owl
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

#### Start-up problems

`src/frontend/bbc_problems.c` holds a fixed list of
problems found while reading `acorn.ini`, building the machine and loading
images, each a code with a file, a line and a detail; the texts and fixes are
in one table. `bbc_report.c` lays the list out as pages of the menu's grid.
The live loop shows it before the machine runs: it times out when a machine
exists and waits for a key when none does. A clean start adds nothing and
draws nothing. Without a
system ROM the machine does not start and the page is the first-run page, `bbc_report_firstrun()`, which also
shows the remote display address as soon as the network has one.

#### Notices

Every message about what the machine and its surroundings are
doing has a kind (`src/frontend/bbc_notice.c`): `viewer`, `control`, `disc`,
`card`, `network`, `menu`, `timing`, `input`, `machine` and `error`. Each
kind has a level in `config/acorn.ini` as `notice.<kind> = show`, `log` or
`quiet`. Show and log both write the line to ACORN.LOG and the on-screen log; quiet
does neither. The defaults show `viewer`, `disc` and `network` and
log the rest. `error` is always shown and the parser refuses any other level
for it. Only the levels that differ from the default are written. Nothing is
drawn over the picture or on the status bar. `bbc_layout_make()`
(`src/frontend/bbc_layout.c`) places the frame rate counter in the margins
round the picture: the top right of the screen beside the picture, else the
top margin on the picture's right edge. Only when no margin is big enough
does it fall back onto the picture, at its top right corner (never over the
bar); the presenter then leaves that area out of the frame copy, so it does
not flicker. A slot the counter has left is cleared to black. The layout
also names a `surround` rectangle, the whole screen. The remote canvas picture area is 640x512 with no margin, so the counter falls back there.

#### Log column

`src/frontend/bbc_logpane.c` keeps the last 32 lines of
console text in a ring (120 characters a line, control characters dropped) and
wraps them to a width when they are read, so a margin that changes with the
picture re-wraps. `bbc_logpane_fit()` places it in the left margin of the
layout, above the bar and below a counter that sits in the margin, and gives
nothing when the margin holds fewer than eight cells. Once the boot screen
ends, `bbc_circle_console_pane()` makes `write_all_console()` put text on the
serial port and into a queue (`src/frontend/bbc_logq.c`, a flag-guarded byte
ring, entered with interrupts masked, so any core, task or interrupt may write) instead of `CScreenDevice::Write()`;
while the live loop runs the serial text is queued too (a 4096-byte ring in
`kernel.cpp`, under a spin lock) and the loop sends from it at the UART's own
rate, at most its 16-character buffer a pass, because a direct write waits
87 us a character once that buffer is full: the 5-second statistics line held
the loop for 17.8 ms on a Pi 4. A line the ring has no room for is lost whole.
A panic or a restart sends what is queued before it goes on;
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

#### Frame rate counter

"FPS counter" in the menu (`fps = on` or `off` in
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

Above the reading a line gives the clocks, from `bbc_hudclk_format`:
the emulated 6502 clock (2 MHz times the overclock ratio in force, which is
the governor's ratio under Max and the guard's step-down when it has acted)
and the ARM clock from `bbc_circle_cpu_status`, as `2.00 MHz  Pi 1400`, or
the first part alone when the ARM clock is unreadable. `hud_clock` in live.cpp
refreshes `bbc_fps_t.text2` after each field; `bbc_fps_lines` and
`bbc_fps_chars` size the panel and the layout slot (two cells high, the width
of the longer line), so the margin slot grows and the picture is not touched.
Electron turbo boards are not folded into the figure.

The counter (`src/frontend/bbc_fps.c`) is plain C, tested on the host: it
turns each field's presented and late flags into a reading, and draws it with
the menu's font into a surface of 1, 2 or 4 bytes per pixel, the 16 or 32 bit
frame buffer or the 8 bit remote canvas. The panel is drawn a line at a time
in cached memory and copied out, a few hundred pixels a field, from the
system timer that the loop already reads, with no mailbox call.

#### Disc images

The menu browses the SD card and mounts images into the
emulated drives: `.ssd` and `.dsd` (DFS), `.adf`, `.adl` and `.adm` (ADFS), and the track images `.hfe` and `.fsd`.
A double-sided image occupies both surfaces of one drive, so the DFS sees
drives 0 and 2. An image can be in only one drive at a time. Writes go back
to the image file two seconds after the last one, and before an eject or a
new machine: the file is written under a new name and then renamed over the
old one, so a failed write leaves the old file whole and the changes stay in
memory to be tried again. A write-protected image rejects writes as a real
disc would.

#### Remote display

With `remote = on` the Pi serves the screen over VNC on
port 5900, so it can run headless on the network:

```ini
remote = on
remote_password = acorn
hostname = acorn
# ip, netmask, gateway and dns fix the address; DHCP otherwise
```

The RFB server (`src/frontend/rfb_server.c`) is a byte-stream state machine
with no sockets, tested on the host. It speaks RFB 3.3, 3.7 and 3.8. With
`remote_password` set (at most 8 characters) it asks for VNC authentication,
with the challenge drawn from the hardware RNG; without one it offers no
security. Encodings are Raw and Hextile; any true-colour pixel format and
colour-map mode are accepted, and only the 16x16 tiles that changed are sent.
The frame is a 640x532 canvas (picture and status bar rows) of palette indices
(`src/frontend/bbc_canvas.c`): the eight BBC colours, five ink colours and
three paper colours for the menu, which the remote viewer sees too.

On the Pi (`src/platform_circle/remote.cpp`) Circle's network stack runs as a
cooperative task on core 0, which the emulation loop yields to once a field.
The loop draws the canvas only when the viewer has taken the last frame and
has asked for another (`bbc_remote_wants_frame`), so a viewer that is slow or
has nothing outstanding costs the emulation core no canvas work. The loop bumps
a frame counter; the network task copies the canvas and hands it to core 3,
which encodes the update while core 0 emulates the next field. The copy runs
on core 0 between passes of the loop, never while the loop is drawing the
canvas, so every update is one whole field; the control port's `screen shot
frame` is such a copy too, and `screen shot display` copies the page on show.
If core 3 is still busy the update waits and the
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
(`net_wait`, `net_wait_timeout`) on the boot screen's status line. `tools/circle-patches/net-watch.patch` adds
the Circle hooks it uses; the calls are compiled out when the Circle tree
lacks them (`CIRCLE_NET_WATCH`).

Viewer keys arrive as X11 keysyms and map by character
(`src/frontend/bbc_keysym.c`): the mapping picks the BBC key and forces
SHIFT on or off as the character needs, so `"` types `"` whatever the
viewer's layout. Clipboard text is typed through the same path as the menu's
text entry. Sound is not sent.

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

### Language and runtime

The core is portable C17 with no Circle dependency. C++17 is used only in
`src/platform_circle`, which Circle requires; it calls the core through a C
interface. There is no assembly: `bbc_present.c` uses NEON intrinsics on
AArch64. The host build uses `-std=c17 -O3 -flto`.

Cycle accuracy comes from counting every bus cycle, slow-bus wait state and
CRTC slot, not from the language.

### Pi clock

The Pi clock is the host's ARM clock, raised by lines in `config.txt` that
`tools/make_card.py` writes from its `PI_CLOCK` table, one section per board
(a Pi 400 matches `[pi4]` as well, so `[pi400]` follows it). The kernel takes
whatever maximum the firmware reports: Circle's `CCPUThrottle` asks for it, the
board record keeps it as `arm_max_mhz`, and `bbc_host_make()` uses it as the
clock of the cost budget, capped at the family's stock clock because the option costs are measured there.
It is not the CPU overclock, which speeds up the emulated 6502.
`bbc_thermal_power_new()` turns the firmware's throttle flags into once-only
log lines and the `LOW V` status item. The firmware ends an overclock on its
own under a weak supply or above its temperature limit.

### Fast forward

`fastfwd = 2x`, `4x` or `unlimited` (default `off`) turns on fast forward, which runs the whole machine faster than real time: the CPU, video,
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

## Raspberry Pi targets and platform limits

Circle 51.x supports the Pi 3B+, Pi 4 and Pi 5. On the Pi 5 it is AArch64
only, has IRQ but not FIQ, and its framebuffer support is limited: Circle
relies on firmware display support, and the firmware cannot set most
`config.txt` display modes on the Pi 5. The maintainer states that a Linux KMS
display driver port is not available for Circle.

| Board | Host emulation | Status | 50 Hz HDMI |
| --- | --- | --- | --- |
| Pi 3B+ | 1.4 GHz quad A53 | Runs in QEMU's raspi3b; not tried on hardware | 720p50 |
| Pi 4 | Same source, more headroom | Tried on hardware | 720p50 |
| Pi 5, 500 | AArch64 port, 2.4 GHz quad A76 + RP1 | Pi 5 kernel builds, not run; Pi 500 not tried | No bare-metal HDMI mode-setting path |

The Tube and 1 MHz bus devices run inside the Pi on every board.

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

### Pin plan

`bbc_pins.c` is the one table of header GPIO lines and who may use them. A
fan pin is checked against it (`bbc_fan_pin_refusal` calls
`bbc_pins_refusal`), so every user of the header shares one set of rules.

| GPIO | Use |
|---|---|
| 0, 1 | HAT ID EEPROM: refused |
| 2, 3 | I2C: refused |
| 7 to 11 | SPI: refused |
| 14 | Serial log transmit: a fan or case takes it and the log is released |
| 15 | Serial log receive: refused |
| 4 to 6, 12, 13, 16 to 27 | Free for a user-assigned pin |
| 45 | Pi 5 fan header: the only pin a Pi 5 fan may use |

The 1 MHz bus and the Tube are emulated in memory and use no pin. The firmware
has no DPI video output, so `case_start` passes format 0 to `bbc_case_check`;
the DPI claims are in the table for the day a 15 kHz RGB output exists and are
covered by the host tests only.

`bbc_pins_case_refusal` is the same rule for a case pin with GPIO 2 and 3
allowed (the RetroFlag boards wire their buttons there); a Pi 5 takes no case
pins. `bbc_pins_plan_t` records one user per pin, and `bbc_case_check` claims
the fan, then the case power, reset, hold, second hold and LED pins in that
order, after the pins of a DPI video mode (`bbc_pins_claim_dpi`: format 2 takes
GPIO 0 to 19, 5 takes 0 to 21, 3 0 to 24, 4 and 6 0 to 25, 7 0 to 27). A pin
the table forbids, or one already claimed, refuses its later user and the
reason names both: "GPIO 14: case LED and fan". A refused hold pin is not
half-driven: the platform leaves the case off its power latch.

### Case

`bbc_case.c` holds the case presets (RetroFlag, GPi, Geekworm X-C1, Argon ONE,
Pi 5, plain fan, custom) and the pins each fills in. In `bbc_config`, the
parser stores each `case_*` value as given and records which keys the user
set in `case_set`; `bbc_config_case_fix` then fills `case_` from the preset
and lays the user's keys over it, so a key wins over the preset in either
order. A preset also supplies the fan pin unless `fan_pin` is given. The
writer emits `case` and only the keys that differ from the preset, so a
file round-trips. The menu's `bbc_config_case_select` drops the user's keys.

`bbc_case_step` is the decision logic: it takes debounced raw input levels and
a millisecond time and returns at most one action. A short reset press is
BREAK down and up, a press held for 1 s is a power-on reset (BREAK is
released first). A momentary power button held for 500 ms is a shutdown. A
pulse-width board (the X-C1) is read by the length of the press: 200 to 600 ms
is a reboot request, which is a power-on reset of the machine, and reaching
600 ms is a shutdown. A latching switch is read once, 50 ms after start: that
level means run, and a later change is the shutdown. The Argon ONE preset sets
no pins: its button pulses last 20 to 50 ms, below the debounce. After a shutdown action nothing more is
returned. `bbc_case_led` gives the LED level: on while running, a 4 Hz flash
while the card is busy, off after a shutdown. The module has no clock and no
Circle types.

`case_start` in live.cpp runs `bbc_case_check`, names each refused pin in an
error notice, leaves both hold pins undriven if either is refused, releases
the serial log for a pin on GPIO 14, then claims the pins through
`bbc_circle_pin_input`, `bbc_circle_pin_output` (kernel.cpp): the hold pin
first, driven active (`bbc_case_hold_active`), then the second hold pin, idle,
the inputs (pull-up for an active-low pin, else pull-down) and the LED. Each
pin is claimed on its own: one that will not start is dropped from the case
and never read as a held button. The card builder also writes `gpio=N=op,dh`
to config.txt for a preset's hold pin, so the firmware holds it from the first
moment; a pin set in acorn.ini is driven only once the kernel runs. `case_poll` reads the inputs from the field loop and
its wait, at most every 5 ms; a level must hold for 3 samples before
`bbc_case_step` sees it, the first reading included. A press from the control
port that is never released ends after 30 s. BREAK actions go through `break_key` as source
`BBC_BREAK_SRC_CASE`, so a press resets on release and the BREAK hold chord
is unchanged; a power-on reset drops that source and resets cold. Nothing
here touches the control port. `machine info` lists `case`, `case_power`,
`case_reset`, `case_hold`, `case_hold2` and `case_led` as `off` or `pin:level`;
the hold levels are the pins' present state. Real pins
cannot be tested in QEMU; the host tests cover the decisions.

A shutdown (`case_shutdown`) flushes every disc, the MMB and the CMOS, saves
the log, closes the card queue to new writes, waits up to 10 s for it to
empty, unmounts the card
(`bbc_circle_sd_unmount`), shows "Safe to power off", waits 1.5 s so the
screen is read, then drops the hold pin (the case cuts power) and idles. The
LED stays lit until then: on a RetroFlag board it is the serial transmit pin.
A case with a second hold pin, the X-C1, waits a further 3 s (4.5 s in all) before the drop,
as a halting board would, and first holds the second pin active for 4 s when
the shutdown came from the control port and not the board's own button. In
pulse mode a power-on reset drops the hold pin for 1 s, which the board waits
for before it reads its button again. A
queue that will not empty keeps the hold pins up and shows "Card busy", so
power is never cut under a write. With no hold pin the board idles on the
message.

### Idle

A field needs about 6 ms of its 20 ms, so the live loop sleeps for the rest
instead of spinning: Circle has no idle task, and a core that polls the clock
runs as hot as one that works. `bbc_circle_sleep_until` (kernel.cpp) arms
Circle's user timer (the system timer's compare channel 1; on the Pi 5, which has
none, the virtual counter's compare) for 300 us before the next field, executes WFI with IRQs masked, so a wake cannot be lost, and
returns once the timer or any other interrupt arrives. The last 300 us are
spun, so a field starts on time. USB, audio DMA and the
network are interrupt driven, so they wake the core and are served. The user timer is tested once at start-up; if it does not fire,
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

The Pi 5 and 500 are not 50 Hz HDMI hosts: Circle has no bare-metal HDMI
mode-setting path for them, so the picture can follow the display's own
refresh rate. If its frame buffer gives two pages and vertical syncs the loop
paces by them like any other display; otherwise emulation is paced by the
system timer at 50 fields a second and the single page can tear.

### GPIO header

The Tube and 1 MHz bus run inside the Pi and never use the GPIO header. The
only GPIO the firmware drives is the optional fan pin (`fan_pin`; see Fan).

## Sources

Primary Acorn documents:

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
- Kieran Connell's BBC hardware wiki and real-Master test notes:
  cycle-level details and measured edge cases, including CRTC below `&3000`
  with D set and palette write timing. These are not primary Acorn
  specifications.
- MAME `bbcm.cpp`, MDFS SHEILA address list, BeebWiki and beebium: cross-checks
  for ROMSEL readback, ACCCON and device addresses.
- PiTubeDirect wiki: Tube timing, coprocessors and 65C102/80x86 support.
- beebjit README, EXAMPLES and design notes: timing and behaviour cross-checks.
- Pi1MHz and BeebSCSI documentation: 1 MHz bus devices and hard discs.
- Circle README, Pi 5 appendix and discussion 651: Pi 5 support and HDMI
  limits.
- MMFS 1.60 `README.txt` and the `MMFS/U/MMFS.log` listing: user-port MMC
  interface, BEEB.MMB container and platform
  build mapping.
- Raspberry Pi legacy `config.txt` documentation: CEA HDMI mode numbers.
