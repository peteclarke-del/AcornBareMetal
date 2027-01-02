# Control port

A text protocol on TCP port 6500 for looking inside the running machine and
driving it: registers, memory, breakpoints, watchpoints, stepping and a
disassembler. It shares the network with the remote display, so it follows
the same link rules (see `network.md`). It is off by default.

## Switching it on

The control port is a development aid and never a dependency. With `control = off`, the default, every machine, expansion, menu page, save and load, disc, tape, sound, VNC and network feature works with no client attached, and the port's hooks cost one untaken branch: they allocate nothing until a client arms them and give everything back when the last client leaves.

In `config/acorn.ini`:

```ini
control = on
control_password = at-least-8-characters
```

| Key | Meaning |
| --- | --- |
| `control` | `on` opens the port once the network is up. |
| `control_password` | 8 to 32 characters, stored in clear like the VNC one. |
| `control_open` | `on` accepts clients with no password. The serial log warns about it. |
| `control_firmware` | `on` lets clients touch firmware files on the card. |
| `control_evict_seconds` | Whole seconds, 5 to 3600, default 30. See below. Read at start-up. |

The Display and remote page of the F11 menu has a Control port switch and a
line saying what the port is doing. Without a password (and without
`control_open`) the port stays shut and the line reads `control: set a
password`. The password is set in `acorn.ini` only.

Anyone who logs in can read all emulated memory and stop the machine. The
traffic is not encrypted, so use it on a network you trust. The password never
crosses the network: `hello` returns a random nonce and `auth` sends
HMAC-SHA256 of the nonce keyed with the password, but anyone who captures
the handshake can guess the password offline, so pick a long one. Five failed logins from one
address close the connection and refuse that address for a minute; each
further five failures within the hour double the refusal, up to an hour. An
unauthenticated connection has five seconds to log in. A silent peer is
dropped so dead connections cannot fill the four slots: 30 seconds into a
command line, 60 seconds without 256 bytes during a `put` or `basic put` (the
partial file is discarded and the writer is released), and 10 minutes between
commands. A client with events on or a `wait` parked is not dropped for
silence, but with all four slots held a new connection makes the one that
has been quiet longest (over `control_evict_seconds`, 30 by default, not
mid-transfer) leave. A peer that stops reading its replies is dropped after
30 seconds. A successful login
clears the address's failure count only when a password was checked; the
remote display shares the count.

## Logging

A client arriving, leaving or timing out is written to `ACORN.LOG` and the
serial console and never drawn on the display, whatever `notice.control` is
set to. A script that opens a connection per command would otherwise
redraw the log column in every field. An address is logged once when it first
arrives; later sessions from it are counted, and a line with the count
follows once it has been quiet for ten seconds. A failed login is an error
and always shows. The log column redraws at most every ten fields, a band of
scanlines at a time, whatever the source.

## Command line client

`tools/acorn_remote.py` speaks the protocol from a shell, and `tools/acorn_ctl.py`
is the Python library behind it. The host comes from `--host`, `ACORN_HOST` or
`acorn.local`; the password from `--password-file` or `ACORN_PASSWORD`.

```sh
export ACORN_PASSWORD=...
tools/acorn_remote.py pause
tools/acorn_remote.py regs
tools/acorn_remote.py dis C000 8
tools/acorn_remote.py bp add 0E00
tools/acorn_remote.py put game.ssd discs/game.ssd
tools/acorn_remote.py syncdir ./discs discs
tools/acorn_remote.py disc insert 0 discs/game.ssd
tools/acorn_remote.py reset shift
tools/acorn_remote.py machine info
tools/acorn_remote.py pause
tools/acorn_remote.py basic put game.bas --run
tools/acorn_remote.py basic get game.bas
tools/acorn_remote.py type 'PRINT 6*7'
tools/acorn_remote.py wait text 42 2000
tools/acorn_remote.py screen text
tools/acorn_remote.py screen shot png frame.png
tools/acorn_remote.py menu state
tools/acorn_remote.py config set picture whole
tools/acorn_remote.py health
```

`syncdir` (or `sync` with two arguments) sends the files under a local folder
that differ in size or CRC from the card's copy; `sync` alone waits for the
card's pending writes. `acorn_remote.py COMMAND --help` and `help` print the
usage, and every port command in the tables below can be typed as it is.
Every command exits non-zero with the `err N text` line when the Pi refuses it.

Labels work on the command line. `--symbols FILE` (repeatable) or
`ACORN_SYMBOLS` names BeebAsm label files, ld65 debug or `-Ln` files and plain
`name = &ADDR` files. A word that starts with `&`, `$` or `0x` is always hex,
so `dis &DEAD` reads the address even when a label is called `DEAD`. A label
names an address only within 1 KB above it. The address arguments of `bp add`, `watch`, `dis`,
`peek`, `poke`, `find`, `run`, `mem`, `trace range`, `wait pc` and `reg PC` may then be a name
or `name+N` (N in hex), and so may the labels in the condition of `bp add`,
`watch add` and `eval`. `dis`, `trace get`, `regs`, `status`, `bp list`,
`watch list`, `find` and `watched` print `<label+N>` after each address. A name
defined at two addresses is refused. `acorn_ctl.Client.symbols` does the same
for the Python client.

`acorn_remote.py profile get [N]` prints the profile as a table of count,
share of the total, address (`ADDR/BANK` in a sideways slot) and the label
with offset (flat-map rows only: label files carry no bank); run `profile on`, exercise the program, then `profile get`.

`acorn_remote.py basic put` and `basic send` check the listing first, and
`basic check FILE` does only that (`tools/basic_check.py`, also usable on its
own). Line numbers above 32767 or out of order, an unnumbered line among
numbered ones and a line over 251 characters are errors that stop the send; a
string left open is a warning. When `build/basictool` (or `ACORN_BASICTOOL`)
exists, the tokeniser also reports what only it can see, such as a line too
long once tokenised. `--no-check` sends anyway. Problems print as
`FILE:LINE: error: text`.

Memory moves to and from a PC file with `acorn_remote.py mem save ADDR LEN FILE`
and `mem load ADDR FILE`; the client uses `peek` and `poke` in pieces.

## Protocol

One command per line, up to 255 bytes; replies are one line unless noted.
`ok ...` and `err N text` answer commands. Lines starting `! ` are events,
sent only after `events on`: `! stopped reason=R pc=PPPP ...` and
`! resumed`. A payload reply is `data N`, N raw bytes, then a newline.

Before login only `hello`, `auth`, `ping` and `quit` work. The Elkulator test
channel commands keep their replies (`regs`, `peek`, `poke`, `key`, `shot`,
`watch`, `watched`).

| Command | What it does |
| --- | --- |
| `hello`, `version` | Name, protocol, firmware, build id, machine, CPU and capabilities as `key=value`. The build id is the git description and build time of the kernel. `firmware=1` means the card allows firmware files and `reboot`, as a development card does. |
| `auth HEX` | Log in. |
| `status` | State (`running` or `paused`), PC, field count. |
| `health` | The last 5-second figures as `key=value`: `fields`, `busiest_ms`, `late_ms`, `resyncs`, `underruns`, `clock_mhz`, `temp_c`, `throttled` (the firmware flags, read once a window), `free_kb`, `uptime_s`, `window`, `changed_fields` (fields of the window whose picture differed from the one before) and `build`, then `display` (the frame buffer, `WxH`, or `none` when headless) and `field_hz` (emulated fields per second over the last window, not the display's refresh rate), then the idle-power figures: `core_idle` (percent asleep in the window, cores 0 to 3), `core_wakes` (wakes of cores 1 to 3 in the window; core 0 reports 0), and `temp_history` (Celsius), `clock_history` (ARM MHz) and `idle_history` (core 0 percent asleep), each up to 60 comma-separated samples 5 seconds apart, newest last. `pages` (2 when fields are swapped in blanking, else 1), `sync` (`vsync` when the display's vertical sync paces the loop, else `timer`), `swaps`, `shown_twice` (syncs that repeated the last field), `dropped` (fields not ready for their sync), `vsync_period_us` and `swap_latency_max_us` (the longest time from a swap request to the sync that took it), all counted from the start of the live loop, not per window. `window` counts the 5-second windows: the figures change only when it does, so a reader polling faster than 5 s keeps each window once. `resyncs`, `underruns`, `busiest_ms` and `late_ms` cover one window, not the run. On the host server only `fields` is live and the idle-power figures are synthetic. |
| `screen shot [frame\|display] [ppm\|png]` | The emulated picture (`frame`, the default) or the composed output with overlays and menu (`display`) as an image. The reply is `data N w=W h=H fmt=F` and the image follows in slices, so the machine is never held up. One capture is held at a time (error 6 for a second). PNG is uncompressed. Both forms are copies taken between fields, so the image is one field's picture whether or not the machine is paused. The host test server offers `frame` only. |
| `screen burst N [frame\|display] [ppm\|png]` | N copies (1 to 16) taken at N consecutive fields with no pause (caps token `screen-burst`), so flicker between fields shows. The copies are held in memory until all are taken, then the reply is one `data N w=W h=H fmt=F field=K` header and image per copy, each followed by a newline; `K` is the field the copy was taken at, so a client can tell a dropped or repeated field from a still picture. A copy that cannot be held (no memory) sends `err` instead of the first header. |
| `screen text` | The characters on the emulated screen as `data N`, one line per row with trailing spaces removed. MODE 7 is read from screen memory. The other modes are read from the characters the MOS printed, found by following the vector at WRCHV when it points into the operating system (`&C000` to `&FBFF`, re-read once per field). Text a program pokes into screen memory directly, text printed through a sideways ROM's own WRCHV, and text printed with the VDU disabled is not seen; use `screen shot` for those. |
| `menu state` | The menu page on show. The reply is `data N open=0` when it is closed, else `data N open=1 cursor=C rows=R first=F shown=S`, and the payload is the page title, then one line per row, `INDEX<TAB>FLAGS<TAB>LABEL<TAB>VALUE`. FLAGS are letters: `s` the cursor, `o` on, `d` disabled, `h` heading, `t` toggle, `r` radio choice, `m` opens a page. At most 30 rows come back, from a window round the cursor; `rows` is the page total and `first` the first row sent. |
| `menu open`, `menu close`, `menu key NAME...` | Open or close the menu as F11 does, or press up to 8 menu keys: `up down left right enter esc back delete pgup pgdn home end space` or one character. A key goes through the same path as the keyboard, so Enter on Apply and reset does reset the machine. Keys on a closed menu are refused (error 10). |
| `config get KEY`, `config set KEY VALUE`, `config list [PREFIX]`, `config apply`, `config save`, `config load`, `config defaults` | Read and change settings as the menu does. KEY is a global `acorn.ini` key (`machine`, `fps`, `picture`, `display_type`, `statusbar`, `tape`, `drive0`, `drive1`, `drive0_protect`, `drive1_protect`, `mmb`, `mmb_protect`, `rom_folder`, `autoboot`, `key_ghosting`, `host`, `notice.KIND`), or `MODEL.KEY` for one machine's section (`modelb.tube`, `master128.slot4`; MODEL is `modelb`, `bplus`, `master128` or `electron`). `get` replies `data N` with the value (empty when the file would not hold the key). `set` runs the value through the parser the menu loads with and refuses with error 2 when the key is not offered or the value is bad, or when an expansion cannot be fitted with what the machine has (the reply names the reason, such as "needs the Plus 1") or is needed by another one. Display, tape, drive and key ghosting settings take effect at once, as in the menu; `host` (`zero2w`, `pi3`, `pi4`, `pi5`, or `detected` to drop it) does too, and re-judges the picture size, display type, status bar and overclock as that board would, which is how a refused option is measured on a slower board; the machine, ROM, slot and board settings wait for `apply`, which always rebuilds the machine as Apply and reset does, even when nothing is waiting. `save`, `load` and `defaults` are the menu's Save, Load saved settings and Restore defaults rows: `save` writes `acorn.ini` with the settings the menu holds, staged changes included, through the writer the menu uses (the reply means the write is queued; the menu's status line reports the result), `load` replaces the menu's settings with the saved file (error 10 when there is none) and `defaults` with the factory defaults, network settings kept; both leave the result staged for `apply`. `set` does not save: it edits the settings the menu holds, which stay staged (also when the menu is closed and reopened) until `apply`, the menu's Discard, Load saved settings or Restore defaults (or until they match the running settings), and only Save, the menu's or `config save`, writes `acorn.ini`, with the staged changes. A path value (`tape`, `drive0`, `drive1`, `mmb`, `rom_folder`, and a machine's `system_rom`, `font_rom`, `tube_rom`, `rom`, `slotN`, `cartN_rom` and `bus_harddisc_imageN`) takes the checks `disc insert` takes: it is refused with error 2 when it is absolute, has `..`, or names `config/` or a file in it. A path to `config/` that an edited `acorn.ini` holds is dropped at start-up and listed as a problem, and `apply` refuses one in the waiting settings. Passwords, the control port and the network settings are not offered, and a `MODEL.KEY` is parsed as a key of that machine's section only, so a global key such as `control_password` is refused there. `list` is cut at 3600 bytes; give a PREFIX such as `modelb.` to narrow it. |
| `regs [full]`, `reg NAME VALUE` | Read the registers; write A X Y S P PC while stopped. |
| `peek`, `poke` | Memory by space: `ram:`, `shadow:`, `andy:`, `hazel:`, `mos:`, `io:` (read only, no side effects), `romN:`, `@N:` (sideways slot N). A `peek` whose reply does not fit the unread output answers `err 6` (read replies, then repeat it). |
| `find ADDR LEN HEX` | Up to 16 addresses where the byte pattern occurs in LEN bytes (at most 64 KB) from ADDR. `acorn_remote.py find` also takes text (`text:dead` forces text where the word is valid hex), and the debug console takes quoted text. |
| `hw [via\|crtc\|ula\|paging\|all]` | Hardware registers, read only, with no side effects and no cost until sent (caps token `hw`). The reply is `data N` and one `group.name=HEX` line per register. BBC: `sysvia.` and `uservia.` (`orb ora ddrb ddra t1 t1l t2 sr acr pcr ifr ier`), `crtc.r0` to `crtc.r17` and `crtc.addr`, `ula.control` and `ula.p0` to `ula.p15` (the palette as written), `paging.romsel`, `paging.acccon`, `paging.drive` and `paging.s0` to `paging.s15` (each sideways slot: 0 empty, 1 ROM, 2 RAM, 3 write-protected RAM, 4 AQR RAM). Electron: `ula.status enable comms mode motor caps divider start addr` and `ula.p0` to `ula.p7`, `paging.rompage`, `paging.expansions` and the slots. `via` gives both VIAs; a group the machine does not have gives an empty payload. |
| `trace on\|off`, `trace get [N]`, `trace size N`, `trace range LO HI\|off` | Record every executed instruction in a ring (1024 entries unless sized; this arms the slower debug loop, so keep it off otherwise). `get` returns the last N (up to 256), oldest first, as `PC A X Y S P ROM` hex lines. `size` takes a power of two from 64 to 16384 and empties the ring. `range` keeps only instructions fetched in LO..HI (hex), so the ring holds the code of interest. |
| `trace dev fdc\|via\|tape\|acia\|all on\|off`, `trace dev get [N]` | Record device events in a ring of 1024, stamped with the machine's cycle count (caps token `trace-dev`). `fdc` logs the 8271 and 1770 commands (command byte, first parameter), results (result, status) and disc changes (drive, disc present); `via` the writes to the VIA control registers, ACR to IER (high byte 0 system or 1 user, register, value); `tape` the motor and UEF chunks; `acia` the serial control, transmit and receive bytes. `get` returns the last N (default 64, up to 256), oldest first, as `CYCLE SOURCE EVENT A B` lines with A and B in hex. A source that is off costs one untaken branch per hook; the ring is made by the first `on`, and freed when every source is off or the last client leaves. |
| `profile on\|off\|clear\|free`, `profile get [N] [bank=B]` | Count executed addresses (caps token `profile`). Addresses in &8000..&BFFF count per sideways slot, all others in one flat map. While on, the machine runs the debug loop, which calls the table once per instruction, as `trace` does: 3.0M more instructions a field than an idle client (+37%, measured in QEMU, `control-profile`; `trace` adds 3.1M, +39%). Off, nothing is paid. The counters (about 1.3 MB) are allocated on the first `on` and kept until `free`; `bp clear` zeroes them. `get` scans the 256-address pages that hold a count, once (0.4 ms on a PC when a fifth of all pages are in use, 2 ms with every page full; the Pi is several times slower, and the live loop waits meanwhile), and returns `total=COUNT` (with ` saturated` when a counter stopped at 2^32 - 1, so shares are low), then the top N (default 32, up to 256) as `ADDR BANK COUNT` lines, highest first, BANK `-` for the flat map. `bank=B` lists only that slot. `clear` zeroes the counts. |
| `pause`, `resume`, `step [N]`, `stepover`, `stepout` (or `finish`), `run [ADDR]` (with ADDR: run to that address), `wait [MS]` | Run control. A plain `wait` takes at most 30000 ms (default 5000). |
| `wait text STRING MS`, `wait pc ADDR MS`, `wait fields N [MS]`, `wait idle [MS]` | Park until the screen shows STRING (1 to 64 characters, quote it if it holds spaces), the program counter reads ADDR, N more fields have run, or every typed key has been taken. The reply is `ok`, or `err 14 timeout` after MS (at most 600000, default 5000). The conditions are checked between fields by the control task, never in the field loop. `pc` samples, so it catches a program sitting at ADDR (an idle loop), not one passing through. A stop does not end these waits. One wait is parked per connection. |
| `bp add\|del\|list\|enable\|disable` | Breakpoints with ids, hit counts and conditions. |
| `watch add\|del\|list\|clear` | Stopping watchpoints on reads or writes: `watch add ADDR [LEN] r\|w\|rw [rom] [bank=N] [ignore=N] [if EXPR]`. With caps token `wcond` the condition is judged on the Pi for each access in range, and an access that fails it is not a hit (it neither counts nor stops, and `ignore` counts only the accesses that pass). `list` shows ` cond=EXPR`. |
| `watch ADDR [LEN] [rom]`, `watched` | The Elkulator form: record writes to the range without stopping, replacing any earlier one. `watched` answers `TOTAL` and the last 8 hits as `ADDR:PC:VALUE` hex words, oldest first. |
| `key CODE\|NAME 0\|1` | Press (1) or release (0) a key of the emulated machine. NAME is one character, or one of `return space shift ctrl escape delete copy capslock left right up down`. A BBC adds `tab`, `shift_lock` and `f0` to `f9` (`f10` is f0, where a PC keyboard has it). The Electron adds `func`, its function key. |
| `shot FILE` | Save the screen; the Pi image does not provide it and answers with an error. |
| `ping`, `quit`, `events on\|off` | Test the link, close it, and switch the `! stopped` and `! resumed` events on or off. |
| `eval EXPR`, `dis ADDR [N]` | Evaluate a condition expression; disassemble. |

Conditions use `A X Y S PC P ROM` (ROM is the sideways slot paged at &8000), `V` and `ADDR` (the byte and the address of the access a watch condition judges; 0 in a breakpoint), `@ADDR`, numbers (bare digits are hex, `#` is
decimal), `== != < > <= >=`, `& | ^ + -`, `&& ||` and parentheses. A condition may be up to 191 characters and 96 terms.

## Machine control

| Command | Effect |
| --- | --- |
| `reset break\|power\|ctrl\|shift` | `break` is a soft BREAK. `power` is a power-on reset that clears RAM. `ctrl` is BREAK with CTRL held for two seconds of machine time, as CTRL+BREAK. `shift` is SHIFT+BREAK: SHIFT is held until the filing system has read the disc, with no check on the disc (use `boot` for that). |
| `joy PORT X Y BUTTONS` | Drive joystick port 1 or 2 with a stick: X and Y run -32768 to 32767 with 0 at the centre (right and down are positive), BUTTONS is 0 to 3 (bit 0 fire 1, bit 1 fire 2). Ports on `auto` or `remote` follow it. `joy PORT off` gives the port back to its configured source. |
| `mouse move DX DY` | Move the AMX mouse on the user port by DX and DY counts, -32768 to 32767 each (right and down are positive). Fails with `err 13` when no mouse is fitted (`user_port = amx_mouse`). |
| `mouse button N down\|up` | Press or release mouse button 1 (left), 2 (middle) or 3 (right). |
| `rtc` | Report the Master 128 clock as `ok date=YYYY-MM-DD time=HH:MM:SS source=S`, where `S` is `network` (set by SNTP), `hand` (set with `rtc set`) or `default`. `rtc set YYYY-MM-DD HH:MM:SS` sets it (2000 to 2099) and, on the Pi, the board clock too, so a rebuilt machine keeps the time. Both fail with `err 13` on a machine with no clock. On the Pi the clock starts from the board's clock plus `timezone` when the network or `rtc set` has set it, else at 2000-01-01; the host scenario harness always starts at 2000-01-01. A machine rebuild restarts it, so set it after a reset. |
| `case press\|release power\|reset [MS]` | Press or release a case input as if its pin changed, for testing the case settings without the case. The press holds until released, or for 30 s on the Pi. On the Pi time passes for real and MS is ignored; it fails with `err 13` when the case has no such pin. The host test server simulates a RetroFlag case, runs the clock for MS milliseconds, and reports `case` and `case_shutdown` in `machine info`. A short reset press is BREAK, a press over a second is a power-on reset, and the power switch moving is a shutdown. |
| `boot` | Reset with SHIFT held, as SHIFT+BREAK, so the disc in drive 0 starts its `!BOOT`. The Master and B+ also hold `D` or `A` to choose DFS or ADFS from the image, and the Electron holds `D` for a DFS image. With no disc in drive 0 and an MMB attached, MMFS boots the disc the MMB mounts in drive 0. Refused (`err 10`) with a reason when there is neither, the disc has boot option 0 (set it with `*OPT 4,n`) or no fitted ROM can read it. `disc insert` accepts `boot` for drive 0 only. The reset ends when the filing system has read the disc, so keys typed afterwards are the user's own. |
| `disc insert DRIVE PATH [ro\|rw] [boot]` | Mount the disc image at card path PATH in drive 0 or 1, any other is refused (`.ssd`, `.dsd`, `.adf`, `.adm`, `.adl`, `.hfe`, `.fsd`). The same image cannot be in two drives, and a machine that cannot read ADFS refuses an ADFS image, as in the menu. With `boot` and drive 0 the disc is booted after it is inserted, as `boot` does. |
| `disc eject DRIVE` | Empty the drive. |
| `disc protect DRIVE on\|off` | Set write protect on the disc in the drive. |
| `tape insert PATH`, `tape eject`, `tape rewind` | Put the UEF, CSW, WAV or text capture at card path PATH in the deck, wound to its start; eject it; or wind it back. |
| `machine info` | `data N` and `KEY=VALUE` lines: `board` (the Pi family: `zero2w`, `pi3`, `pi4`, `pi5` or `unknown`), `machine`, `ram_kb`, `drives`, `disc0`, `protect0`, `disc1`, `protect1`, `tape`, `autoboot` (`on` or `off`), `menu`, `picture` (`4:3`, `stretch` or `whole`), `display_type` (`generic`, `rgb_light`, `rgb_strong`, `mono_green`, `mono_amber` or `mono_white`; `scanlines_size none` follows when the type has scanlines but the picture has under two output rows to a scanline, so none are drawn), `statusbar` (`off`, `on` or `activity`) and `overclock` (`off`, `2x`, `4x`, `8x`, `16x`, `32x`, `64x` or `max`), each as in force on this board, so a refused option reads as what runs; when the setting asked for differs, `picture_wanted`, `display_type_wanted`, `statusbar_wanted` or `overclock_wanted` gives it (the overclock also differs while the overrun guard holds it lower), `fastfwd` (`off`, `2x`, `4x` or `unlimited`), `expansions` (hex mask of the Electron boards), `turbo` (the Electron turbo board number) and `slots` (one character per sideways slot: `R` ROM, `W` RAM, `-` empty) and `clock_source` (`network`, `hand` or `default`). On the Pi also `clock_mhz` and `temp_c` (the ARM clock and SoC temperature, 0 where the board cannot say) and `throttled` (`1` when the clock is below the board's maximum because the SoC is hot) and `fan` (`on`, `off`, or `none` when no fan pin is set). Also `case` (the preset), and `case_power`, `case_reset`, `case_hold`, `case_hold2` and `case_led`, each `off` or the pin and its level as `pin:level`. Works with the menu open. |
| `speed` | `overclock=N fastfwd=MODE pct=P` as one `data` line: the CPU ticks per hardware cycle in force (1 when off), the fast forward mode, and the speed cell as a percentage. |
| `speed overclock off\|2x\|4x\|8x\|16x\|32x\|64x\|max` | Set the CPU overclock of the running machine. A board that cannot hold the rate beside the display options replies `err 10 board cannot hold 16x` and changes nothing. Refused with the menu open. |
| `speed fastfwd off\|2x\|4x\|unlimited` | Set the fast forward mode. The sound is muted while it runs. Refused with the menu open. The mode is the configured one: the next menu save writes it to `acorn.ini`. |
| `log get [N]` | The last N lines (default 40, up to 200) of the kernel's log, as `data N`, as much as fits in 3600 bytes. This is the log the card keeps in ACORN.LOG, read live. |
| `log last [clear]` | The record a panic left in CRASH.TXT on the card: `cause:`, `build:`, `uptime_s:`, `fields:` and the last 1500 bytes of the log. `err 7` when there is none. With `clear` the record is deleted after it is read (caps token `log-crash`). The kernel writes it from the panic handler as a best effort: if the card driver cannot run in that state the record is not made, and the serial port still has the end of the log. It does not restart the board. |
| `problems` | `data N` and one line per start-up problem, or `ok` when there are none. Each line has tab-separated fields: `error` or `warn`, the source (`config`, `build`, `media`, `card`, `network`, `input`), the code (such as `rom_system_missing`), the file, the line number (0 when none) and the text. Works with the menu open and with no machine. A final `more` line says how many problems did not fit. An unread crash record is listed as `crash_record` (source `card`) until `log last clear`. |

`reset`, `disc` and `tape` act on a running machine: reading or writing a disc image on the card takes the Pi several fields, so `pause` first when a clean frame rate matters.

The menu shows what was mounted. The commands answer `err 6 busy` while the on-screen menu is open.

When the last client leaves, or control is switched off, the machine gets back what clients held: a paused or stepping machine runs again, breakpoints, watchpoints, trace and profile are cleared and freed, keys and mouse buttons clients held are released, a joystick driven with `joy` returns to its configured source, and the debug table is freed. The table is made by the first command that needs it.

## Card files

`ls`, `stat`, `get`, `crc`, `put`, `rm`, `rmdir`, `mv`, `mkdir`, `df` and `sync`
work on the SD card. Paths are relative to the card root with `/`
separators. A path is refused (error 10) if it has a leading `/`, a drive
letter, `..` or `.` components, a backslash, control characters, `~`, a
trailing dot or space, or ends in `.part`, `.putold` or `.putnew`.

| Command | Reply |
| --- | --- |
| `ls [PATH [SKIP]]` | A payload of `NAME<TAB>SIZE<TAB>f\|d` lines after a `# next=N` line; N is the SKIP to ask for more, or 0. A name over 63 bytes is listed by its short alias (with a `~`), which no command accepts, so the entry is at least visible; an exFAT card has no alias, so such a name is not listed. |
| `stat PATH` | `ok size=N type=f\|d` |
| `get PATH [OFFSET [LENGTH]]` | `data N`, the bytes, a newline. |
| `crc PATH` | `ok crc=HHHHHHHH size=N` (CRC-32). |
| `put PATH SIZE [CRC]` | `ok go`; send SIZE bytes; then `ok size=N crc=HHHHHHHH`. |
| `mv FROM TO`, `rm PATH`, `rmdir PATH`, `mkdir PATH` | `ok` |
| `df` | `ok free=BYTES` |
| `sync` | `ok` once pending card writes are done. |
| `reboot` | `ok`, then the connection closes and the board restarts with every pending write and the log saved. Needs `control_firmware = on`. |

`put` writes `PATH.part` and, when the sizes and the optional CRC match,
renames the old file to `PATH.putold`, the new one into place and deletes the
old one, so a dropped transfer or a power cut leaves a whole file: the old one,
the new one, or the old one under its `.putold` name. Control paths ending in
`.part`, `.putold` or `.putnew` are refused. The firmware replaces its own
files (`acorn.ini`, saved disc and tape images, NVRAM) the same way, writing
`PATH.putnew` first. At start-up, before the settings are read, the Pi looks
through the card (four folders deep) for `.putold` and `.putnew` files: a
`.putold` with no original beside it is renamed back, one with an original is
deleted, and every `.putnew` is deleted. Each restore logs `control: recovered
X from X.putold`. Other files, including `.old` and `.part` files left by other
tools or an interrupted put, are never touched.
A `put` onto a folder and a `mv` of a folder into itself are refused (error 10).
The CRC on `put` is optional. Without it the port cannot check the transfer, so compare the `crc=` it replies with against the file you sent.
One put runs at a time. A disc image mounted in a drive, or the MMB, cannot be
replaced, removed or renamed (error 6): eject it first. `get` of a mounted
disc saves its pending writes first. `config/wpa_supplicant.conf` and
`config/acorn.ini`, and the `config` folder itself, cannot be read, written,
moved or removed over the port. Boot files
(`kernel*.img`, `config.txt`, `cmdline.txt`, `*.bin`, `*.dat`, `*.dtb`,
`armstub*`, `overlays/`, `firmware/`) cannot be changed unless
`control_firmware = on`.

Each pass of a transfer reads or writes at most 2 KB, between the machine's
fields, so a transfer never holds the machine up for more than one card access.

While the machine is stopped the picture stays as it was, the sound is silent,
and the menu and the remote display keep working. Switching the control port
off, or changing the machine, clears all breakpoints and releases a stopped
machine.

## BBC BASIC

The Pi tokenises and detokenises BBC BASIC itself, so any client can send a
plain text listing.

| Command | Reply |
| --- | --- |
| `basic info [ii\|iv]` | `ok basic=2\|4 page=HHHH top=HHHH lomem=HHHH vartop=HHHH himem=HHHH` |
| `basic get [A-B] [ii\|iv] [raw]` | `data N`, the listing, a newline. |
| `basic put SIZE [force] [run] [ii\|iv] [raw]` | `ok go`; send SIZE bytes of listing; then `ok page=HHHH top=HHHH bytes=N`. |
| `basic type TEXT` | Type TEXT and Return, as key presses. |
| `basic line TEXT` | As `type`, but `err 6` while earlier keys are still queued, so a client can feed a listing at the keyboard's pace. |
| `basic new`, `basic run` | Type `NEW` or `RUN` and Return. |

A listing has one numbered line per line, ending in LF, CR LF or CR. REM and
DATA keep the rest of the line as written, as BASIC stores them. Blank
lines and a number with no text are skipped. Line numbers must rise and stay
at or below 32767, and a line may hold 251 bytes once tokenised. The text
after the number is kept as written, so `10PRINT` and `10 PRINT` list
differently, as on the machine. BASIC IV (the Master) is the default on the
Master 128 and BASIC II elsewhere; `ii` and `iv` override it.

`get` and `put` carry bytes a text file cannot hold, those below `&20` and
above `&7E`, as `{&NN}` and a `{` before `&` as `{&7B}`. `raw` turns that
off.

`put` writes the program at PAGE, sets TOP, LOMEM, VARTOP and the BASIC stack
and clears the variable heads, so the machine must be stopped (`pause`) or the
client must say `force`. The program is refused if it would come within 256
bytes of HIMEM. `get` reads PAGE to TOP and refuses memory that does not hold
a program ending in `&0D &FF`.

The clients load a program into a running machine themselves: `acorn_remote.py
basic put FILE` (and the extension) pause the machine only when BASIC is at its
input prompt, that is five stops 30 ms apart that all sit in the MOS ROM within
`&800` bytes, as in the keyboard poll, and PAGE and TOP describe a program
(`&0D` at PAGE, `&0D &FF` before TOP). A game or menu waiting in the same poll
fails the second test and is left running. A program that is still running gets one
ESC after a second. If the prompt is not reached in 3 s the command fails with
`err 14` and the machine keeps running. `basic send FILE [--run]` types the
listing in line by line with `basic line`; it needs no tokeniser and works from
any language that accepts typed lines.

`make basictok` builds `build/basictool tok|detok IN OUT`, the same
tokeniser for use without a Pi.

## VS Code

`tools/vscode-debug` is a VS Code extension with a debug type `acorn-pi`. Its
adapter speaks this protocol, so a program can be debugged in the editor:
line, function, instruction and data breakpoints (a data breakpoint watches a
range for reads, writes or both) with conditions, hit counts and logpoints,
step in, over and out, jump to cursor, registers, flags, zero page, the stack
and labels as editable variables, a call stack from the `JSR` return
addresses, disassembly and a hex view of memory that refreshes at each stop.
BBC BASIC listings get a grammar, line breakpoints and a variables scope.
Symbols come from ld65 debug and label files, BeebAsm label files and plain
`name = &ADDR` files ([labels.md](labels.md)).

Around the debugger the extension has a live screen panel with keyboard input
and copy of the screen text (`screen shot`, `screen text`, `key`), views of
the instruction trace (`trace`) and of the hardware registers (`hw`), a status
bar item with the model, run state and field rate (`machine info`, `status`,
`health`), and machine actions from the command palette: reset, pause, model
switch (`config set machine` and `config apply`), close the menu, disc and
tape insert and eject from the workspace, and building an SSD with
`tools/make_ssd.py`. It reads the `caps` of `hello` and tells the developer
when the target lacks a command (the speed actions need the `media` token, which carries `speed`). A
lost link ends or reconnects the session with a message; none of these
hangs the editor.

```sh
make vscode-deps   # npm ci in tools/vscode-debug
make test-vscode   # builds and tests the adapter against the host server
```

A `launch` configuration sends a disc image and files to the card, mounts the
disc, resets with SHIFT held and attaches with the symbols, using the commands
in "Machine control" above; `attach` leaves the machine as it is. The
extension's README has both configurations. The extension reads the password from
VS Code secret storage or a prompt, never from a configuration or a workspace
file. Stops are
sent as `! stopped` events, so the adapter does not poll a running machine.
`make qemu-ctl` attaches the adapter to the Pi image in QEMU.

## Developing on a PC

A worked path from nothing to a debugged program, with the Pi untouched after
the first step.

1. Put `control = on` and a `control_password` in `config/acorn.ini` on the
   card, boot, and note the address (`acorn.local` or the IP). Keep the
   password in a file readable only by you and point `ACORN_PASSWORD` or
   `--password-file` at it; the clients never take it on the command line.
2. `tools/acorn_remote.py status` checks the link. A wrong password answers
   `err 11`.
3. Build on the PC. The examples in `tools/vscode-debug/examples` assemble
   with BeebAsm or cc65, write a disc image and a symbol file, and have tasks
   and a `launch` configuration that send, mount, boot and attach; the third
   is a BBC BASIC program with an assembler block. Copy one.
4. Run it. From VS Code, press F5 on the `launch` configuration. From a shell:
   `put build/game.ssd discs/game.ssd`, `disc insert 0 discs/game.ssd`,
   `reset shift`.
5. Debug. Breakpoints on source lines need real line data (ld65 `--dbgfile`);
   BeebAsm gives only labels, so a breakpoint goes on a line that defines
   one. Watches take labels, registers and the BASIC and MOS workspace names.
   `find`, `trace` and `mem save` and `mem load` cover memory and history.
6. BASIC needs no build: `basic put game.bas --run` loads a listing into the
   running machine, and the extension's "Send this BASIC file and run" does
   the same from the editor. `basic send` types it in for languages that
   have no tokeniser to load into.
7. Restart repeats step 4 on the same connection. The machine refuses every
   change while the on-screen menu is open, so close it first.

If a `put` is cut short by a power loss, the card is repaired at the next
boot (see "Card files"). The port never changes `config/` or the Wi-Fi file.

## Hardware tests

`tools/pi_test.py` sends a kernel to a development card, restarts the board and
runs the checks on it:

```sh
tools/pi_test.py --host acorn.local --password-file ~/.acorn-pw --suite quick
```

The card needs `control = on`, a password and `control_firmware = on`
(`make_card.py --control-password-file --control-firmware`); `hello` reports
`firmware=1` on such a card, and the tool refuses any other before sending
anything. Without `--kernel` it builds the kernel for the board that
`machine info` names (`board=`) with `make pi-kernels`. It keeps the old image as `<name>.prev`, puts the new one on the
card, checks its CRC (a mismatch puts the old one back), sends `reboot`, waits for the control port to return, and
compares the build id the board reports with the one compiled into the image.
A kernel that does not boot leaves no control port: copy `<name>.prev` back
over the kernel on another machine. `--no-kernel` skips the send and the restart and runs the suite on the kernel
already there. Whatever a run puts on the card goes under `pitest/` and is
removed afterwards; settings it changes are put back. On a failure the card's
`ACORN.LOG` is saved under `pi_test_logs/`. The exit status is 0 when every
check passed, 1 when one failed and 2 when the card was refused or the board
did not come back.

The `quick` suite boots to the BASIC prompt on each machine whose system ROM is
on the card (a machine without one is skipped), types and runs a BASIC line,
lists a synthetic DFS disc and loads a synthetic UEF tape, checks a frame
capture of the prompt, opens and closes the menu, and watches 60 seconds for
245 or more fields every 5 seconds with no resyncs or underruns. The discs and
tapes are built by the tool from `tools/make_mmb.py` and `tools/make_tapes.py`;
no commercial software is used.

The `full` suite adds a 65C02 second processor (PAGE reads `&800` on the Tube;
skipped without the Tube client ROM), the Music 5000 (a write to its register
RAM in a JIM page reads back) and the three picture sizes (each draws a
different display and none costs a resync or an underrun).

`pi_test.py --perf [--only NAME,...] [--out FILE]` runs the BASIC programs of the
`make qemu-perf` scenarios that need no network client or extra ROMs, reads
each 5-second `health` window for 20 seconds each, and prints a table of the
fewest fields, the worst busiest and late times, and the resyncs and underruns
summed over the windows. It measures; the instruction counts of `make qemu-perf` remain the
gate.

`pi_test.py --soak MINUTES` (15 is usual) runs the MODE 7 scrolling program for
that long and reads every 5-second window. It fails on a firmware throttle or
under-voltage flag in force, fewer than 245 fields in a window, a field more
than 5 ms late or any resync, and prints the windows, the peak temperature and
each fault. Every case of a normal run also reports the board's temperature
and throttle flags after it.

## Cost

With nothing armed the machine runs the same loop as without the port. The
port itself is a few scheduler tasks that sleep until a client sends
something. `make qemu-perf` measures a logged-in idle client (no cost),
armed breakpoints and watchpoints (2.7M a field, about 34% of an idle
screen), a BASIC line breakpoint (`basic4-bp`: a conditional breakpoint in the
BASIC statement loop, tested at every statement, and a step condition armed in
the same place, each about 2.5M a field, 18% over the same program without it)
and a looping `get` of
a large file (about 2% on average).

A screen view takes `screen shot frame png` between fields, so the capture is
a copy and the field loop is never held. `tools/qa/screen_load.py` compares
the field rate of a running machine with and without a client taking pictures
(`--connect HOST:PORT --password PW` for a Pi or QEMU). The VS Code panel
defaults to 4 pictures a second and takes no new picture while the machine is
paused.
