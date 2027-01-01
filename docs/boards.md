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
| Pi 3B+ | Model B, B+, Master 128 | yes | yes | yes | yes | yes | at 4:3 only | no | no | at 4:3 only |
| Pi 3B+ | Electron | yes | yes | yes | yes | yes | yes | yes | no | yes |
| Pi 4B | Model B, B+, Master 128 | yes | yes | yes | yes | yes | yes | yes | no | yes |
| Pi 4B | Electron | yes | yes | yes | yes | yes | yes | yes | yes | yes |

The B+ is judged as a Model B and was not measured on its own. At 720p a
stretched picture gives each source line 2.8 rows, so its scanlines fall 2 or 3
rows apart; 4:3 and whole numbers are even.

## Field times behind the limits

The busiest field in ms with a BASIC program filling MODE 2 with triangles,
strong scanlines on every row but the first. Measured 2026-12-29 at the
standard clocks.

| Picture, CPU overclock | Pi 3B+ Model B | Pi 3B+ Master 128 | Pi 3B+ Electron | Pi 4B Model B | Pi 4B Master 128 | Pi 4B Electron |
| --- | --- | --- | --- | --- | --- | --- |
| 4:3, no scanlines, off | 7.5 | 7.6 | 4.8 | 4.0 | 4.0 | 2.2 |
| stretch, off | 9.0 | 8.6 | 5.0 | 4.4 | 4.3 | 2.4 |
| whole numbers, off | 7.7 | 7.8 | 4.9 | 4.1 | 4.2 | 2.3 |
| 4:3, 2x | 12.4 | 12.4 | 6.6 | 6.8 | 6.9 | 3.3 |
| stretch, 2x | 14.1 | 13.9 | 7.1 | 7.5 | 7.5 | 3.6 |
| 4:3, 4x | 19.0 | 19.2 | 9.9 | 10.8 | 10.9 | 5.2 |
| stretch, 4x | 23.5 | | | 12.0 | 11.8 | 5.8 |
| 4:3, 8x | 32.5 | | | 18.6 | 18.5 | 8.9 |
| 4:3, max | | | | 10.8 | 10.8 | 8.9 |

The rows a board is refused were run with the `host` override. A Pi 3B+ forced
to 8x fell behind and stopped answering on the network; forced to 4x at stretch
the overrun guard now steps it down to 2x within ten seconds.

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
| Pi 3B+ | Electron | repeated 8K `*LOAD` from an ADFS disc | standard | 18.9 ms, 24.1 ms worst | 0 | 1 in the worst window |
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
The Pi 3B+ column assumes an IPC of 0.8, which the board does not bear out: this
load measured 18.9 ms on the board against 8.3 ms estimated for the same
build. The estimate is therefore a ranking, not a prediction.

The load polls the 1770 under SEI with the ULA's IRQ pending, which kept the
core in its interrupt resolver on every tick. The aim of under 12 ms for an
ADFS load on the Pi 3B+ is neither met nor measured: the board has not been
run with the change, and the busiest field there may still be set by the
mount and the first read rather than the polling.

## Not yet measured

- Second processors and 1 MHz bus devices on any board: their costs are
  estimated from instruction counts in QEMU.
- 1080p output.
- The Pi 400, Pi 5, Pi 3A+ and Zero 2 W, and the Pi 500 beyond the cases above.
