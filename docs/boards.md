# Board capabilities

What each Raspberry Pi board has been measured to do, at its standard clock and
at each [Pi clock](user-guide.md#pi-clock) step. The limits the emulator
enforces ([Display options and boards](user-guide.md#display-options-and-boards))
come from these figures. A row with no figure has not been measured.

A field is 20 ms. "Busiest" is the longest time the emulator took to produce
one field; the limit for offering an option is 17 ms (85%). A resync is the
loop giving up catching up, which shows as a dropped picture; an underrun is a
gap in the sound.

## Boards measured

| Board | Case and cooling | Standard clock | Display | Measured |
| --- | --- | --- | --- | --- |
| Pi 3B+ | RetroFlag MEGAPi, heatsink | 1400 MHz | 1280x720, 50 Hz | 2026-12-29, 2026-12-30 |
| Pi 4B | Geekworm NASPi V2.0, fan on GPIO 18 | 1500 MHz | 1280x720, 50 Hz | 2026-12-29, 2026-12-30 |
| Pi 4B (4 GB, revision c03114) | RetroFlag NESPi 4 | 1500 MHz | 1280x720, 50 Hz | 2027-01-02 |
| Pi 400 | | | | not measured |
| Pi 500 (8 GB) | built in, passive | 2400 MHz | 1280x720 frame buffer on a 1920x1080 screen, one page, timer paced | 2026-12-31, trial kernel: see Pi 500 below |
| Pi 5 | | | | not measured |
| Pi 3A+ | | | | not measured |
| Zero 2 W | | | | not measured |

## Pi 500

Measured on 2026-12-31 with a trial kernel that keeps to one display page.
The kernel on `main` asks for two pages, and the Pi 500's firmware halts the
board on that request at the hand-over from the boot screen, so `main` does
not reach a prompt on this board yet.

- Working: all four cores, the SD card, the built-in keyboard, a USB mouse,
  Ethernet, the network clock and HDMI sound.
- Display faults: the firmware sometimes gives no frame buffer at start
  (`hdmi_force_hotplug` is not honoured), the 1280x720 buffer is shown unscaled
  in the top-left of a 1080p screen, two pages cannot be had, and the loop runs
  on its timer.
- Every case below held 50.0 fields a second with no field dropped and no
  sound underrun, at 24 to 31 C.

| Case | Busiest field |
| --- | --- |
| Model B idle | 1.81 ms |
| B+ idle | 1.88 ms |
| Master 128 idle | 1.76 ms |
| Electron idle | 4.72 ms (first window after the machine was built) |
| Model B, MODE 2 `PLOT 85` loop, 4:3 | 1.65 ms |
| the same, stretch | 1.94 ms |
| the same, whole | 1.81 ms |
| the same, overclock 2x | 2.76 ms |
| the same, overclock 4x | 4.40 ms |
| the same, overclock 8x | 7.29 ms |
| the same, overclock max | 7.25 ms |

Core 0 sleeps 92% of the time with the Model B idle.

### CPU overclock at 1920x1080

Measured on 2027-01-02 with the display filling a 1920x1080 screen from one
16-bit page, timer paced, and the overclock steps above 8x unlocked for the
run. These figures set the Pi 5 limit, 16x for the BBC models and 32x for the
Electron; they predate the leaner extra ticks and have not been retaken with
them. The loop is the MODE 2 `PLOT 85` program, which changes the
whole screen every field; generic display, status bar on. Busiest field in ms.

| Loop | off | 2x | 4x | 8x | 16x | 32x | 64x |
| --- | --- | --- | --- | --- | --- | --- | --- |
| Model B, 4:3 | 4.1 | 5.0 | 6.3 | 9.0 | 13.6 | overruns | overruns |
| Master 128, 4:3 | 4.1 | 5.0 | 6.4 | 9.0 | 13.7 | | |
| Electron, 4:3 | 3.4 | 3.7 | 4.2 | 5.0 | 6.5 | 9.2 | 14.9 |
| Model B, stretch, strong scanlines | 5.9 | | | 10.7 | 15.4 | | |
| Master 128, stretch, strong scanlines | 5.9 | | | 10.8 | 15.5 | | |
| Electron, stretch, strong scanlines | 5.2 | | | | 8.3 | 11.0 | 16.7 |

With the overclock off the same loop takes 5.5 ms at whole numbers. Against a
Pi 4B running the same loop on the same code (Model B 5.3, 8.0, 11.9 and
18.7 ms at off, 2x, 4x and 8x; Electron 3.5, 4.6, 5.4 and 8.5 ms), each
overclock tick costs the Pi 500 between 1/2.6 and 1/3.2 of what it costs the
Pi 4B.

Released games; each run reached the screen named, checked from captures.
| Model B, Boulder Dash in play, 4:3 | off | 3 | 13.3 | 1.8 | none | 0 | 0 |
| Model B, Boulder Dash in play, 4:3 | 16x | 10 | 17.3 | 7.4 | none | 0 | 0 |
| Model B, Boulder Dash in play, stretch, strong scanlines | 16x | 10 | 14.3 | 9.5 | none | 0 | 0 |
| Model B, Boulder Dash in play, stretch, strong scanlines | 8x | 8 | 9.6 | 5.6 | none | 0 | 0 |
| Electron, Elite title (the ship turning), 4:3 | off | 1 | 2.8 | 2.5 | none | 0 | 0 |
| Electron, Elite title, 4:3 | 8x | 1 | 5.0 | 5.0 | none | 0 | 0 |
| Electron, Elite title, 4:3 | 16x | 1 | 7.3 | 7.3 | none | 0 | 0 |
| Electron, Elite title, 4:3 | 32x | 18 | 11.6 | 11.5 | none | 0 | 0 |
| Electron, Elite title, 4:3 | 64x | 1 | 19.7 | 19.7 | 1 to 2 ms every field | 0 | 0 |
| Electron, Snapper in play, 4:3 | 16x | 4 | 3.7 | 3.6 | none | 0 | 0 |
| Electron, Snapper in play, 4:3 | 32x | 4 | 13.1 | 5.7 | none | 0 | 0 |
| Electron, Snapper in play, 4:3 | 64x | 4 | 10.2 | 10.0 | none | 0 | 0 |

The board holds 16x on the BBC models and 32x on the Electron. At 64x the
Electron holds in Snapper and in the loop, and Elite fills the field with
nothing to spare. Elite costs 0.27 ms for each step of the ratio against the
loop's 0.18 ms.

With the overclock off Boulder Dash has one 13.3 ms field as a game starts, in
both runs made; whether the 17.3 ms field at 16x is the same one was not
checked, and its cause has not been traced.

Second processors and 1 MHz bus devices, measured on 2027-01-01 with the
same display stopgap and no display attached, so nothing was drawn. "Scrolling"
is the BASIC loop described under
[Second processors and 1 MHz bus devices](#second-processors-and-1-mhz-bus-devices).
The parasite ran on core 1, which stayed over 90% idle, and no run had a
resync or an underrun.

| Machine | Fitted | Idle | Scrolling |
| --- | --- | --- | --- |
| Model B | nothing | 1.80 ms | 1.82 ms |
| Model B | 65C02 3 MHz | 2.30 ms | 2.34 ms |
| Model B | 65C02 8 MHz | 2.19 ms | 2.52 ms |
| Model B | ARM2 8 MHz | 2.37 ms | |
| Model B | Z80, waiting for a CP/M disc | 2.03 ms | |
| Model B | Music 5000, BeebSID and 16 MB of JIM RAM | 1.80 ms | |
| Model B | those three and the 65C02 3 MHz | | 2.34 ms |
| Electron | Plus 1, Plus 3, AP5 | 1.15 ms | |
| Electron | and the 65C02 3 MHz | 1.39 ms | 1.49 ms |
| Electron | and Music 5000 and BeebSID | 1.72 ms | |
| Master 128 | nothing | 1.74 ms | |
| Master 128 | 65C102 | 2.20 ms | 2.32 ms |
| Master 128 | 65C102, Music 5000 and BeebSID | 2.20 ms | |

### Display types by picture size at 1920x1080

The busiest field in ms on a Model B with the status bar shown, for the same
two loops as the 1280x720 table below, the median of five windows. Measured
2027-01-02 from one 16-bit page, timer paced.

| Loop, picture | Generic | Light scanlines | Strong scanlines |
| --- | --- | --- | --- |
| MODE 2, 4:3 | 4.1 | 4.1 | 4.1 |
| MODE 2, whole numbers | 5.5 | 5.5 | 5.5 |
| MODE 2, stretch | 5.7 | 5.7 | 5.7 |
| MODE 7, 4:3 | 3.1 | 3.1 | 3.1 |
| MODE 7, whole numbers | 4.3 | 4.3 | 4.3 |
| MODE 7, stretch | 4.5 | 4.5 | 4.5 |

A display type costs nothing that shows. The picture size costs what it
writes: whole numbers and stretch take 1.2 to 1.6 ms more than 4:3, which
fills less of the screen. One MODE 2 window read 9.1 ms.

In two of the eighteen runs one field started 87 ms late and the sound ran dry
twice. Sixty more windows of the same cases had no late field, and the cause is
not traced; the time is spent outside the field's own work.

A file written to the card through the control port holds the loop up on every
board. Fields started up to this late during a 2.7 MB `put` and a delete,
measured 2027-01-02 with the Model B at its prompt:

| Board | `put` | Delete | Sound underruns |
| --- | --- | --- | --- |
| Pi 3B+ | 17 ms | 7 ms | 0 |
| Pi 4B | 37 ms | 19 ms | 5 |
| Pi 500 | 43 ms | 37 ms | 0 |

A screen capture costs nothing, and applying the settings costs one field of
8 to 15 ms on the Pi 500.

## Host clock steps

Fifteen minutes of a game (Boulder Dash) on the Model B at 4:3 with strong
scanlines, a key pressed now and then, 170 samples. The emulated CPU ran at 2x
on the Pi 3B+ and 4x on the Pi 4B, the most each board offers at 4:3.

| Board | Step | Clock reported | `config.txt` | Busiest worst | Busiest median | Temperature | Throttled | Resyncs | Underruns |
| --- | --- | --- | --- | --- | --- | --- | --- | --- | --- |
| Pi 3B+ | standard | 1400 MHz | none | 15.7 ms | 11.8 ms | 47 to 48 C | never | 0 | 0 |
| Pi 3B+ | mild | 1450 MHz | `arm_freq=1450`, `over_voltage=2` | 14.6 ms | 10.9 ms | 47 to 50 C | never | 0 | 0 |
| Pi 3B+ | medium | 1500 MHz | `arm_freq=1500`, `over_voltage=4` | 14.1 ms | 10.5 ms | 48 to 50 C | never | 0 | 0 |
| Pi 4B | standard | 1500 MHz | none | 13.8 ms | 10.0 ms | 53 to 57 C | never | 0 | 0 |
| Pi 4B | mild | 1800 MHz | `arm_boost=1` | 12.5 ms | 8.4 ms | 50 to 60 C | never | 0 | 0 |
| Pi 4B | medium | 1900 MHz | `arm_freq=1900`, `over_voltage_delta=25000` | 12.1 ms | 7.9 ms | 48 to 60 C | never | 0 | 0 |
| Pi 4B | high | 2000 MHz | `arm_freq=2000`, `over_voltage_delta=50000` | 11.8 ms | 7.6 ms | 49 to 60 C | never | 0 | 0 |

Every step booted first time and the firmware reported the clock asked for.
The Pi 400, Pi 5 and Pi 500 steps are from the Raspberry Pi documentation and
are not tested. The cost limits below are judged at the standard clock at every
step: a raised clock buys margin, not more options.

## What each machine is offered

As the running kernel answers on each board at its standard clock.

| Board | Machine | 4:3 | Whole numbers | Stretch | Scanlines | Status bar | 2x | 4x | 8x | max |
| --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- |
| Pi 3B+ | Model B, B+, Master 128 | yes | yes | yes | yes | yes | yes | no | no | yes |
| Pi 3B+ | Electron | yes | yes | yes | yes | yes | yes | yes | no | yes |
| Pi 4B | Model B, B+, Master 128 | yes | yes | yes | yes | yes | yes | yes | no | yes |
| Pi 4B | Electron | yes | yes | yes | yes | yes | yes | yes | yes | yes |

The B+ is judged as a Model B and was not measured on its own. With scanlines on, a
stretched picture at 720p keeps the whole screen and each row is dimmed by its
cover of the dark half of its scanline; 4:3 and whole numbers have whole bright
and dark rows.

## Field times behind the limits

The busiest field in ms with a BASIC program filling MODE 2 with triangles,
strong scanlines on every row but the first, status bar off. Measured
2027-01-02 at the standard clocks; the median of three statistics windows,
none with a late field or an underrun.

| Picture, CPU overclock | Pi 3B+ Model B | Pi 3B+ Master 128 | Pi 3B+ Electron | Pi 4B Model B | Pi 4B Master 128 | Pi 4B Electron |
| --- | --- | --- | --- | --- | --- | --- |
| 4:3, no scanlines, off | 7.4 | 7.5 | 5.2 | 4.9 | 4.8 | 3.6 |
| stretch, off | 8.5 | 8.6 | 6.0 | 6.2 | 6.2 | 4.5 |
| whole numbers, off | 8.5 | 8.2 | 5.6 | 5.5 | 5.7 | 4.0 |
| 4:3, 2x | 11.0 | 12.2 | 6.3 | 6.9 | 7.4 | 4.4 |
| stretch, 2x | 12.1 | 12.6 | 7.3 | 8.4 | 9.1 | 5.3 |
| whole numbers, 2x | 12.0 | 12.1 | 6.8 | 7.8 | 7.9 | 4.7 |
| 4:3, 4x | 15.4 | 16.9 | 7.9 | 10.1 | 10.4 | 5.5 |
| stretch, 4x | 16.4 | 16.6 | 8.8 | 12.3 | 12.4 | 6.6 |
| 4:3, 8x | overruns | overruns | 10.4 | 16.4 | 16.5 | 7.9 |
| stretch, 8x | | | 11.4 | | | 8.4 |
| 4:3, 16x | | | 15.7 | overruns | overruns | 11.3 |
| stretch, 16x | | | 16.7 | | | 12.9 |
| 4:3, 32x | | | | | | 17.7 |
| stretch, 32x | | | | | | 19.2 |
| 4:3, max | | | | 10.9 | 10.5 | |

The rows a board is refused were run with the `host` override. Where a row
overruns, its first window ran 24 to 28 ms with fields 9 to 11 ms late and the
overrun guard stepped the rate down one ratio within ten seconds. `max`
settled at 4x on the Pi 4B's BBC models. Before the extra ticks were made
leaner the Pi 3B+ Model B read 12.4 ms at 2x and 19.0 ms at 4x (2026-12-29),
and this Pi 4B 11.9 ms at 4x and 18.7 ms at 8x (2027-01-02, status bar on).

The Pi 4B figures here are from the board in the NESPi 4 case (revision
c03114). The figures of 2026-12-29 came from another Pi 4B, which read 4.0 ms
(Model B) and 2.2 ms (Electron) with the overclock off; the build of that day
reads 4.7 and 3.1 ms on this board at the same 1500 MHz, so figures from the
two boards do not compare. The limits are set from this one, the slower.

Released games at the steps nearest each limit, the same day, strong
scanlines, status bar off; each run reached the screen named, checked from
captures. No run had a late field, a resync or an underrun except the one
marked.

| Board | Machine and screen | Picture | Rate | Minutes | Busiest worst | Busiest median |
| --- | --- | --- | --- | --- | --- | --- |
| Pi 3B+ | Model B, Boulder Dash in play | stretch | 2x | 15 | 13.4 | 10.6 |
| Pi 3B+ | Model B, Boulder Dash in play | 4:3 | 2x | 6 | 13.2 | 10.8 |
| Pi 3B+ | Model B, Boulder Dash in play | 4:3 | 4x | 8 | 17.3 | 14.0 |
| Pi 3B+ | Electron, Elite docked | stretch | 4x | 6 | 11.9 | 11.0 |
| Pi 3B+ | Electron, Elite docked | 4:3 | 8x | 8 | 15.8 | 15.7 |
| Pi 3B+ | Electron, Elite docked | stretch | 8x | 5 | 15.8 | 15.7 |
| Pi 3B+ | Electron, Elite docked | 4:3 | 16x | 6 | 24.4, fields 8 ms late, stepped down to 8x | 15.5 |
| Pi 3B+ | Electron, Snapper in play | 4:3 | 8x | 6 | 17.2 | 8.6 |
| Pi 4B | Model B, Boulder Dash in play | stretch | 4x | 10 | 11.4 | 9.5 |
| Pi 4B | Model B, Boulder Dash in play | 4:3 | 8x | 6 | 16.5 | 13.1 |
| Pi 4B | Electron, Elite docked | 4:3 | 16x | 10 | 16.9 | 15.7 |
| Pi 4B | Electron, Elite docked | stretch | 16x | 8 | 17.5 | 15.8 |
| Pi 4B | Electron, Snapper in play | stretch | 8x | 5 | 11.0 | 6.5 |
| Pi 4B | Electron, Snapper in play | 4:3 | 16x | 6 | 20.1 | 8.2 |
| Pi 4B | Electron, Snapper keys screen | stretch | 16x | 6 | 18.7 | 17.3 |

A step is offered when a game holds it with a tenth to spare. The Pi 3B+
keeps the BBC models at 2x and the Electron at 4x; the Pi 4B 4x and 8x. The
loop alone fits one step higher on each (15.4 ms, 10.4 ms, 16.4 ms and
11.3 ms), which the games do not.

## Display types by picture size

The busiest field in ms on a Model B at 1280x720 with the status bar shown, for
the MODE 2 triangle loop and a MODE 7 loop printing text as fast as the screen
scrolls. Measured 2027-01-02 at the standard clocks; no window had a late field
or an underrun. The Pi 3B+ figures are the busier of two windows and the Pi 4B's
the median of five, where single windows read up to 8.0 ms.

| Loop, picture | Pi 3B+ generic | Pi 3B+ light | Pi 3B+ strong | Pi 4B generic | Pi 4B light | Pi 4B strong |
| --- | --- | --- | --- | --- | --- | --- |
| MODE 2, 4:3 | 7.8 | 8.5 | 8.7 | 4.6 | 5.0 | 4.8 |
| MODE 2, whole numbers | 8.3 | 9.3 | 8.5 | 5.6 | 5.6 | 6.3 |
| MODE 2, stretch | 9.0 | 8.9 | 9.3 | 6.2 | 6.2 | 7.2 |
| MODE 7, 4:3 | 10.2 | 10.2 | 10.2 | 6.7 | 6.8 | 6.8 |
| MODE 7, whole numbers | 10.5 | 10.4 | 10.4 | 7.2 | 7.2 | 7.3 |
| MODE 7, stretch | 10.9 | 11.1 | 11.1 | 8.2 | 8.2 | 8.2 |

A stretched picture costs 0.4 to 1.2 ms a field over 4:3 on the Pi 3B+ and
about 1.5 ms on the Pi 4B: every picture size is drawn sixteen pixels at a
time, and a stretch writes a third more pixels than 4:3. Scanlines on a
stretched picture cost at most 0.3 ms on the Pi 3B+ and nothing that shows on
the Pi 4B in MODE 7; its strong MODE 2 windows ranged from 6.2 to 7.5 ms. An
idle stretched screen costs nothing extra.

## Reading the display figures

`health` (and the 5-second serial line) reports how the picture reached the
display: `pages=2` when fields are swapped in blanking, `sync=vsync` when the
display's sync paces the loop, and `vsync_period_us`, the measured time between
syncs (20000 on a 50 Hz mode). The counts run from the start of the live loop.

- `swaps` is the pages put on show, `shown_twice` the syncs that repeated the
  last field on purpose (a display faster than 50 Hz), `dropped` the fields
  that were not drawn in time for their sync, so the previous one stayed on
  show and the late one was drawn over by the next. Over ten minutes on a 50 Hz display `shown_twice` and `dropped` should
  both be 0 and `swaps` about 30000.
- `swap_latency_max_us` is the longest time from asking for a swap to a sync
  the loop waited for. The swap is asked for when the field is drawn, so the
  figure is under one period (20000); a larger one means the firmware's wait
  returned a sync late.
- On a Pi 3B+ (1400 MHz, 1280x720 at 50 Hz, Model B) the loop holds 50.0
  fields a second with `dropped` and `underruns` not rising, idle and under
  a MODE 2 drawing loop; the busiest field is 8.95 ms idle against 8.86 ms
  without pages, and core 0 sleeps 30% of the time against 31%. Fifty
  control logins in a row and a VNC viewer drop no field; with the viewer and
  the MODE 2 loop the busiest field is 9.28 ms.
- On a Pi 4 (1500 MHz, same mode and machine) the loop holds 50 fields a
  second with `dropped` at 0 and `late_ms` at 0.00 from start-up, the busiest
  field 4.7 to 6.5 ms and core 0 asleep 81% of the time, also through fifty
  logins and a viewer. Before serial text was queued the 5-second statistics
  line held the loop for 17.8 ms and dropped one field in every 250.
- Tearing is judged by eye: vertical lines scrolled sideways by a character
  a field (MODE 0, screen start moved after `*FX19`) stay whole on both
  boards, and do not stutter while a control client logs in and out.
- While the display paces the loop `dropped` counts fields that missed their
  sync and `late_ms` is the most any of them was past it; `resyncs` counts
  only timer-paced passes that fell five fields behind. `underruns` must
  not rise against a build without pages.
- The busiest-field figures include the draw into the back page but not the
  wait for the sync.
- Each page is two fields stale, so a present redraws the rows that changed in
  either of the last two fields. Under `make qemu-perf` the cost is +0.0 to
  +0.4% instructions per field for unscaled scenarios and +1.8 to +2.0% where
  the picture is stretched; MODE 2 stretch is +4.0%. At the report's assumed
  0.8 instructions per cycle on a Pi 3B+ at 1.4 GHz the largest rises are
  0.315 ms (MODE 2 stretch, from 7.88 ms) and 0.311 ms (MODE 7 with scanlines,
  from 15.87 ms), against a budget of 0.3 ms: over it by about 0.015 ms, which
  is inside the estimate's error and unmeasured on a board. The Model B's
  busiest field in the 8.7 ms class (MODE 2 graphics) rises by under 0.04 ms.
  Baselines for the stretch scenarios moved because the count is
  deterministic; the move is the cost, not an allowance for it.
- QEMU has no vertical sync: its wait fails, the start-up probe finds no
  period and the loop stays on its timer (`sync=timer`). `make qemu-menu`
  checks that the second page was given and that the swap counter rises, which
  proves the page tracking and the swap calls run. It cannot show that a swap
  lands in blanking, that nothing tears, or the sync pacing; those need a
  board.

## ROM carriers

Measured on 2026-12-31. With no carrier fitted the Model B's busiest field is
unchanged: 8.95 ms on the Pi 3B+ and 4.8 to 4.9 ms on the Pi 4B. With
Inter-Word and AMX Design on carriers it is 10.6 ms while typing in
Inter-Word's MODE 0 editor and 9.3 ms on AMX Design's drawing screen on the
Pi 3B+, and both boards show the same picture.

## Games and loaders

| Board | Machine | Load | Clock | Busiest | Resyncs | Underruns |
| --- | --- | --- | --- | --- | --- | --- |
| Pi 3B+ | Model B | Boulder Dash, stretch, strong scanlines, 2x, 15 minutes (forced) | standard | 18.7 ms worst, 12.7 ms median | 0 | 0 |
| Pi 4B | Model B | Boulder Dash, stretch, strong scanlines, 4x, 15 minutes | standard | 13.3 ms worst, 10.2 ms median | 0 | 0 |
| Pi 3B+ | Model B | raster-bar loader with a tune, from disc | standard | 14.3 ms | 0 | 0 |
| Pi 3B+ | Electron | the same, from an ADFS disc | standard | 5.9 ms | 0 | 0 |
| Pi 4B | Model B | the same, from disc | standard | 4.5 ms | 0 | 0 |
| Pi 4B | Electron | the same, from an ADFS disc | standard | 3.2 ms | 0 | 0 |
| Pi 3B+ | Electron | repeated 8K `*LOAD` from a DFS disc (Plus 3, DFS 2.20) | standard | 11.5 ms | 0 | 0 |
| Pi 3B+ | Electron | repeated 8K `*LOAD` from an ADFS disc (Plus 3, Plus 1 and AP5 fitted) | standard | 8.8 ms, 9.1 ms in the first window | 0 | 0 |
| Pi 4B | Electron | repeated 8K `*LOAD` from a DFS disc | standard | 5.1 ms | 0 | 0 |
| Pi 3B+ | Model B | BASIC scrolling text, no client | standard | 9.6 ms | 0 | 0 |
| Pi 3B+ | Model B | the same with a remote display viewer attached | standard | 10.7 ms | 0 | 0 |
| Pi 3B+ | Model B | idle, a control client connecting five times a second | standard | 8.9 ms, as idle | 0 | 0 |
| Pi 4B | Model B | idle, a control client connecting five times a second | standard | 4.8 ms against 4.7 ms idle | 0 | 0 |
| Pi 4B | Model B | idle with a remote display viewer attached | standard | 5.5 ms | 0 | 0 |
| Pi 3B+ | Model B | loading from tape (ROM filing system) | standard | 12.1 ms, loop 5 to 9 ms late | 0 | 0 |
| Pi 3B+ | Electron | loading from tape | standard | 8.3 ms | 0 | 0 |
| Pi 4B | Model B | loading from tape | standard | 5.6 ms | 0 | 0 |

### Electron ADFS load, instruction counts

The Pi rows above are board figures. These are QEMU instruction counts per
field (`make qemu-perf`, scenario `electron-adfs-load`, repeated 8 KB `*LOAD`
from ADFS 1.00 through the Plus 3), with the estimated Pi 3B+ time at the
assumed IPC of 0.8, so only the change between rows carries over to a board.

| Build | Instructions per field | Estimated Pi 3B+ | Source |
| --- | --- | --- | --- |
| Electron idle at the BASIC prompt | 6.93 M | 6.2 ms | QEMU |
| Before the interrupt resolver change | 9.35 M | 8.3 ms | QEMU |
| Core leaves the resolver while IRQ is masked | 8.14 M | 7.3 ms | QEMU |

The "before" row was taken once in QEMU with the core as it stood before the
change; `make qemu-perf PERF_ARGS="--scenario electron-adfs-load"` on that
commit reproduces it, and the baseline file holds only the current figure.
The Pi 3B+ column assumes an IPC of 0.8, which the board does not bear out, so
the estimate is a ranking, not a prediction.

The load polls the 1770 under SEI with the ULA's IRQ pending. On the board the
same load measures 8.8 ms a field with a Plus 1 and an AP5 fitted beside the
Plus 3, inside the aim of under 12 ms. The AP5's VIA and the 1 MHz bus run to
their due times whatever the ULA's line says, so they keep time through a
transfer.

### Event-driven device ticking, instruction counts

QEMU instruction counts per field (`make qemu-perf`), before and after the
VIAs, the AP5, the 1 MHz bus and the Tube's interrupt line were run to a due
time instead of every cycle. The Pi columns are the busiest field in ms on
the board, before and after, for the rows timed there (2027-01-01, at the
prompt).

| Scenario | Before | After | Change | Pi 3B+ | Pi 4B |
| --- | --- | --- | --- | --- | --- |
| Model B at the MODE 7 prompt | 7.99 M | 7.35 M | -8.1% | 8.8 to 8.2 | 4.7 to 4.4 |
| Model B, MODE 2 loop | 8.46 M | 7.88 M | -6.9% not timed | not timed |
| Master 128 at the prompt | 8.32 M | 7.54 M | -9.4% | 8.7 to 8.1 | 4.6 to 4.5 |
| Model B, disc load | 8.70 M | 8.18 M | -6.0% not timed | not timed |
| Model B, Music 5000 playing | 13.56 M | 13.02 M | -4.0% not timed | not timed |
| Model B, BeebSID playing | 13.55 M | 13.01 M | -4.0% not timed | not timed |
| Master 128, 65C02 second processor | 15.18 M | 13.13 M | -13.5% | 10.2 to 8.9 | 5.6 to 4.9 |
| Model B, 6502 second processor | new | 11.94 M |  | 10.1 to 9.1 | 5.5 to 5.0 |
| Electron, Plus 1, AP5 and Plus 3 at the prompt | new | 7.60 M |  | 7.8 to 6.4 | 4.7 to 3.8 |

The bare Electron rows read 2.3% above the old baseline because that baseline
was already out of date: the commit before these changes measures the same
figure. Each row is reproduced with
`make qemu-perf PERF_ARGS="--scenario NAME"`, the names being `mode7-idle`,
`mode2-graphics`, `master-idle`, `disc-load`, `music5000-play`, `beebsid-play`,
`parasite-65c02`, `bbc-6502-tube` and `electron-plus1-ap5-plus3`.

## Second processors and 1 MHz bus devices

Measured on 2027-01-01 at 720p and 4:3 with each board's saved display options
(Pi 3B+: strong scanlines; Pi 4B: light scanlines and the status bar). The
busiest field in ms, idle at the prompt and with a BASIC loop printing text as
fast as the screen scrolls (`REPEAT:PRINT"HELLO WORLD ";:UNTIL FALSE`, which
runs in the parasite and sends every character through the Tube). In steady
running no window had a late field, a resync or an underrun. The parasite is
on core 1 and the synths on core 2.

| Machine | Fitted | Pi 3B+ idle | Pi 3B+ scrolling | Pi 4B idle | Pi 4B scrolling |
| --- | --- | --- | --- | --- | --- |
| Model B | nothing | 8.2 | 9.5 to 9.9 | 4.4 | 6.4 to 6.8 |
| Model B | 65C02 3 MHz | 9.1 | 11.1 to 11.6 | 5.0 to 5.8 | 7.1 to 7.2 |
| Model B | Z80, waiting for a CP/M disc | 7.9 to 8.4 | | 5.0 to 5.2 | |
| Model B | ARM2 8 MHz | 9.0 (forced) | | 4.8 to 5.0 | |
| Model B | 65C02 8 MHz | 9.6 to 10.5 (forced) | 13.1 to 13.5 (forced) | 4.7 | 8.8 to 9.1 |
| Model B | Music 5000, BeebSID and 16 MB of JIM RAM | 8.3 | | 4.4 | |
| Model B | those three and the 65C02 3 MHz | | 10.8 to 10.9 | | 7.2 to 7.6 |
| Electron | Plus 1, Plus 3, AP5 | 6.4 to 6.6 | | 3.8 to 4.9 | |
| Electron | and the 65C02 3 MHz | 6.8 to 7.2 | 7.3 to 7.8 | 4.5 to 4.8 | 4.9 to 6.4 |
| Electron | and Music 5000 and BeebSID | 6.0 to 6.6 | | 4.3 to 4.5 | |
| Master 128 | nothing | 8.1 to 9.0 | | 4.5 to 5.2 | |
| Master 128 | 65C102 | 8.9 | 10.8 to 11.0 | 4.9 to 5.1 | 7.4 to 7.6 |
| Master 128 | 65C102, Music 5000 and BeebSID | 8.9 to 9.0 | | 4.9 | |

"Forced" rows were run with `host = pi4` set on the Pi 3B+, which lifts the
limit: the 8 MHz 65C02 and the ARM2 are not offered there, though both held
50 Hz in these runs with core 1 half idle. The limits come from instruction
counts in QEMU and have not been redrawn from these figures.

A parasite that shares core 0 costs far more. Measured on the Pi 4B with the
65C02 3 MHz on core 0: 9.1 to 10.2 ms idle and 11.5 to 12.2 ms scrolling on
the Model B, 12.3 to 12.6 ms scrolling with the Master's 65C102. On the
Pi 3B+, forced onto core 0 beside the three bus devices, 13.8 to 14.8 ms idle
and 15.6 ms scrolling. A parasite therefore takes core 1 whenever a board has
one to spare.

A BASIC program in the parasite that saves 8 KB to a DFS disc, clears it,
loads it back and compares it, over and over, found no wrong byte in any run.
The host holds each data access until the parasite has run to it, so the
busiest field follows how fast core 1 runs the parasite:

| Board | Machine and parasite | Busiest |
| --- | --- | --- |
| Pi 3B+ | Model B, 65C02 3 MHz | 11.9 |
| Pi 3B+ | Master 128, 65C102 | 12.0 |
| Pi 3B+ | Model B, 65C02 8 MHz (forced) | 12.5 |
| Pi 4B | Model B, 65C02 3 MHz | 7.2 |
| Pi 4B | Master 128, 65C102 | 7.1 |
| Pi 4B | Model B, 65C02 8 MHz | 8.2 |

Elite for the 6502 second processor on the Pi 3B+, Model B, from its own
disc: the title's turning ship, then in flight outside the station at Lave.
No field was late and the sound never ran dry.

| Parasite | Title | In flight | Parasite more than 1 ms behind |
| --- | --- | --- | --- |
| 65C02 3 MHz | 9.1 to 9.3 | 9.1 to 9.7 | never |
| 65C02 8 MHz (forced) | 10.6 to 11.2 | 10.9 to 11.8 | about 70 times a second |

At 8 MHz core 1 ran the parasite at its full 8.00 MHz over each 5 seconds
and was idle half the time, but fell behind the host by more than 1 ms in
short bursts.

Not covered: the 6809 (no client ROM on the cards), the 80186, a second
processor running a program that does not print, and the synths while they
play.

## Not yet measured

- 1080p output.
- The Pi 400, Pi 5, Pi 3A+ and Zero 2 W, and the Pi 500 beyond the cases above.
