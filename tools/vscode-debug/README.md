# Acorn Pi debugger

A VS Code debugger for the program running on the Acorn emulator on a
Raspberry Pi. It speaks the emulator's control port (see `docs/control.md`), so
the machine keeps running at full speed until you stop it.

## Getting started

1. Turn the control port on. In `acorn.ini` on the card set `control = on` and
   a `control_password`, boot the Pi and note its address (`acorn.local` or the
   IP). `docs/control.md` has the settings.
2. Install the extension. From this folder run `npm ci` and `npm run package`,
   then in VS Code choose Extensions, the "..." menu, Install from VSIX, and
   pick `acorn-pi-debug.vsix`. The `.vsix` is not committed. To run the
   extension from the source instead, open this folder and press F5.
3. Point it at the Pi. In settings, `acornPi.host` (and `acornPi.port` if you
   changed it). Run `Acorn: Set control password` to store the password in VS
   Code secret storage, or enter it when asked.
4. First breakpoint. Open `examples/beebasm` or `examples/cc65`, run `make`
   (the first needs BeebAsm, the second cc65 and BeebAsm), and press F5 on
   "Run on the Pi". The extension sends the disc, mounts it, boots it and
   attaches. Click in the gutter of a line of `main.asm` that starts with
   `.loop` (or any code line of `main.s`) and the machine stops there.
   Registers, the stack and the hardware are in the Run and Debug sidebar.
5. First BASIC program. Open `examples/basic/main.bas`, run "Acorn: Send this
   BASIC file and run", and watch it on "Acorn: Show screen". Send it without
   running, attach with "Attach to the Pi" and put a breakpoint on a numbered
   line to stop the program there and see its variables.

A target that lacks a feature the extension offers says so (it reads the
capabilities the Pi reports in its `hello` reply) and the rest keeps working.

Build the extension without packaging with `npm run build`; `npm test` runs the
tests against the host server (`make test-vscode` from the repository root
builds that first).

## Debugging

Add a launch configuration:

    {
      "type": "acorn-pi",
      "request": "attach",
      "name": "Acorn Pi",
      "host": "acorn.local",
      "port": 6500,
      "symbols": ["build/game.dbg", "build/game.lbl"],
      "sourceRoot": "${workspaceFolder}",
      "stopOnAttach": true
    }

The password is never stored in settings, in `launch.json` or in any
workspace file. The extension reads it only from VS Code secret storage,
keyed by host and port (`Acorn: Set control password`), or from a prompt that
offers to remember the answer. When neither gives one it refuses and says
what to do. A launch configuration with `password`, `passwordFile` or
`passwordEnv` is rejected with a message to remove it. The settings
`acornPi.passwordFile` and `acornPi.passwordEnv` no longer exist; if one is
still set the extension says so when it starts. The extension does not read
`ACORN_PASSWORD`; only the adapter run on its own (and a client that sends
`password` in its attach arguments) does.

`Acorn: Forget stored password` removes the stored entry.

### Connection

Every request has a reply timeout (`timeoutMs`, default 10000) and an idle
link is probed with `ping`, so a dead link ends the session with a message
instead of hanging. A refused connection, a wrong or missing password, an
address locked out after repeated wrong passwords and a silent target each
say so. A target without the `debug` capability is refused with the list of
what it does have.

The Pi serves a few clients at once and takes one login at a time from an
address, so the extension keeps the number of connections small: the debug
session, the screen view and its keys each have one, and the status bar,
machine actions and BASIC commands share one. Logins are queued. The screen
view stops on a wrong password instead of retrying, so it cannot lock the
address out; a stored password the target refuses is forgotten and asked for
again.

An attach session that loses the link reconnects (`reconnect`, default true:
six tries over about 15 seconds), then sets again any breakpoint or
watchpoint the target no longer holds, which is the case after a board
restart. A launch session ends instead, because a restarted board has lost
the deployed disc. Reads answer `err 6 busy` while the on-screen menu is
open; they are retried, and a step that is refused leaves the session
stopped with the reason in the debug console.

Symbols come from ld65 `--dbgfile` files (labels and source lines), ld65 `-Ln`
label files, and plain files with `name = &1900` lines. A label in a sideways
ROM bank carries `bank=N` in the plain format. BeebAsm's `-labels` file (or
the `-d` listing saved to a file) gives labels only: BeebAsm writes no source
file or line data. List the source files in `sources` (globs) and a breakpoint
on a line that starts with `.label` stops at that label; any other line is
reported as unverified. `docs/labels.md` in the repository describes the
plain label format.

### Launch

`launch` puts a program on the Pi and starts it, so the Pi needs no touching:

    {
      "type": "acorn-pi",
      "request": "launch",
      "name": "Acorn Pi: launch",
      "host": "acorn.local",
      "disc": "build/game.ssd",
      "files": [{ "local": "build/extra.bin", "card": "data/extra.bin" }],
      "drive": 0,
      "symbols": ["build/game.dbg"],
      "stopOnEntry": false
    }

It stops the machine, sends `disc` to `discs/` and each of `files` (a file
whose size and CRC match the card's copy is skipped), ejects and mounts the
disc in `drive`, and resets with SHIFT held so the disc boots. Breakpoints are
set before the machine runs, so one on the boot code is not missed. With
`"boot": false` the machine gets the reset named by `reset` (`power`, the
default, or `break`) and nothing boots by itself. SHIFT+BREAK keeps RAM, so
power-on state is only guaranteed with `boot` off. `stopOnEntry` leaves it
stopped at the reset. Restart in the debug toolbar repeats the whole sequence
on the same connection. Every mutating step is refused while the menu is open
on the Pi, so close it first. `attach` is unchanged.

Supported: line, function, instruction and data breakpoints, with conditions
(`A == 5 && @count != 0`, labels allowed) and hit counts; continue, pause and
steps by line or instruction (step in, over and out); a stack built from the
`JSR` return addresses on the stack; registers, flags, zero page and symbols as
variables, all editable; evaluate in watches, hovers and the debug console
(`peek`, `poke`, `find`, `trace on|off|get N`, `regs`, `dis`, `type`, `basic`, `run LABEL`); disassembly with backward
stepping; the hex editor over memory. The exception filter `CPU jam` reports a
jammed CPU.

A logpoint prints its message with each `{expression}` replaced by its value in
hex, and the machine runs on. Each hit costs a stop and a resume over the link,
so it suits code that runs a few times a second, not a loop. Jump to Cursor
moves the program counter without running. The debug console completes labels
and register names.

The Stack scope lists page one from the stack pointer up, top first; a pair of
bytes that is the return address of a `JSR` shows as one row with its label.
At each stop the editor is told memory changed, so an open hex editor on the
machine's memory refreshes and follows writes.

The Acorn Trace view in the Run and Debug sidebar lists the last 128
instructions executed, with their text, registers and flags, refreshed at each
stop. Start tracing arms the slower debug loop on the target, so it is off until
you ask and ends with the session.

Send BASIC checks the listing first with `tools/basic_check.py` (in the
workspace's `tools/`, or beside the script named by `acornPi.discBuilder`):
problems appear in the Problems panel, and errors ask before sending. Without
the script nothing is checked.

The extension contributes the problem matchers `$beebasm` and `$ca65`, so a
build task with `"problemMatcher": "$beebasm"` (or `"$ca65"`) lists assembler
errors and warnings in the Problems panel.

The Acorn Profile view lists the 32 most executed addresses with their share of
all instructions counted, the nearest label and, when the symbols carry a line
table, the source line, which a click opens. Start profiling counts every
instruction until Stop profiling or the end of the session; Clear starts again.
It needs a target that reports the `profile` capability.

The Acorn Hardware view shows both VIAs, the CRTC, the video ULA and the paging
state (ROM select, ACCCON, what each sideways slot holds), with the bit fields
decoded. It refreshes at each stop and once a second while the machine runs,
and not at all while the view is hidden. It needs a target that reports the
`hw` capability.

Data breakpoints watch a read, a write or both over a range of bytes (set the
length in the Breakpoints view, or watch a variable). A target with the
`wcond` capability judges the condition itself, so the machine never stops
for an access that fails it; the condition may use `V` (the byte read or
written) and `ADDR` (the address touched), and the registers are those at the
start of the accessing instruction. Any other target stops at each hit and the
adapter checks the condition, with the registers as the instruction left them.
Hit counts are not supported on data breakpoints.

Watches also know the BASIC and MOS workspace: `LOMEM`, `VARTOP`, `STACK`,
`HIMEM`, `ERL`, `TOP`, `PAGE` (high byte) and `ESC`. A word shows alone; in an
expression use `HIMEM_LO` and `HIMEM_HI`.

A bare number in an expression is hex, `&`, `$` and `0x` are hex, and `#` is
decimal.

Disconnecting removes the session's breakpoints and lets the machine run.

## Screen

Acorn: Show screen opens a panel beside the editor with the emulated
picture, taken with `screen shot` over a connection of its own so a capture
never queues behind a debugger command. It refreshes `acornPi.screenFps`
times a second (default 4, 1 to 10); the next picture is requested only after
the last one has arrived, so a slow link lowers the rate instead of piling up
work on the Pi. A paused machine whose picture has not changed is not
captured again, and a hidden panel stops. Tick "Send keys to the machine" in
the panel header and the keyboard goes to the machine while the panel has
focus; it is off by default so typing in an editor never reaches the emulator.
Held keys are released when the panel loses focus or closes. The two Shift
keys count as one machine key, and keys are positional, so Shift+2 gives `@`
as on a PC layout, not `"` as on a BBC keyboard. Acorn: Copy screen text puts the
`screen text` characters on the clipboard, and Acorn: Save screenshot writes a
PNG. These need a target that reports the `screen` capability.

## BBC BASIC

Files ending `.bas` or `.bbc` open as BBC BASIC, with highlighting for
keywords (matched anywhere, as the BASIC tokeniser does), line numbers,
strings, `REM`, `DATA`, star commands, `&` hex, `PROC` and `FN` names and
assembler blocks between `[` and `]` (mnemonics for the 6502 and 65C02,
labels, `OPT`, `EQU`, `\` comments), plus snippets for loops, `DEF` and a
two-pass assembler skeleton.

When the machine is stopped, the "BASIC variables" scope lists `@%` and
`A%` to `Z%` from `&0400`, then the program's other variables by walking
BASIC's variable lists in the heap: integers, reals, strings, arrays (name,
dimensions and element count) and the code address of each `PROC` and `FN`.
The layout is the same in BASIC II and BASIC IV, and both are checked against
the real ROMs. Hovering over a name or typing it in the debug console shows
its value. Arrays are not expanded, and `FN` calls are not evaluated.

### BASIC line breakpoints

Click in the gutter of a numbered line of a `.bas` or `.bbc` file. The control
port has no per-line hook in the interpreter, so a line breakpoint is an
ordinary breakpoint in the BASIC ROM's statement loop, found at attach by its
bytes in the sideways ROMs, with a condition that the program pointer is at
the start of the line. The program must already be in the machine (send it
first), and the line must start with its line number; a breakpoint on any
other line, or on a line missing from the machine, is shown unverified with the
reason. The stop shows a "BASIC line N" frame on top, mapped to the editor line.

Limits: a breakpoint stops at the first statement of a line, not at the
statements after a `:`; a `FOR` line stops once, not on each pass round the
loop; the breakpoint cannot have a condition (the condition language knows
the machine's registers and memory, not BASIC variables), but hit counts work.
BASIC I to IV are supported, including the Master's BASIC. The tests run
against the real BASIC II, BASIC IV and BASIC48 ROMs on a Model B; the Master
128 system image is checked only for the statement loop signature, as the host
server cannot run it. Electron BASIC (BASIC II) has the same statement loop as
the Model B's but is not tested on an Electron. BASIC IV's
statement loop is entered at two points; the breakpoint sits on the one every
route passes, so GOTO, GOSUB, RETURN, ON, IF THEN line, PROC, FN and falling
through to the next line all stop. While a line breakpoint is set the machine
checks it at every BASIC statement, which costs about 6% more emulation work
than the same program without it (`basic4-bp`, and `basic4-dense-bp` on a loop
of arithmetic with no PRINT, in `make qemu-perf`: 6.1% and 6.2%). A step in
progress costs the same, 6.0% and 6.6% (`basic4-step`, `basic4-dense-step`),
because the cost is the checked run loop and not the condition.

### Stepping BASIC

From a stop at a BASIC line, Step Over, Step Into and Step Out move by line.
They work on BASIC I to IV, and need no breakpoint of their own: each step
arms a temporary breakpoint in the statement loop and lets the machine run to
it.

- Step Into stops at the first statement outside the current line: the next
  line, a GOTO target, the first line of a PROC or FN, or the line after a
  RETURN, ENDPROC or `=`.
- Step Over does the same but runs a PROC, FN or GOSUB called from the line
  to its end. `LOCAL` does not count as a call.
- Step Out runs to the first statement after the current PROC, FN or GOSUB
  returns, and says so when there is nothing to step out of.

The call stack lists the GOSUBs in progress, then the PROC or FN call in
progress, each with the line it was made from. BASIC keeps outer PROC and FN
calls on its own stack, mixed with their parameters and `LOCAL` variables, so
only the innermost one is shown, and the order of a GOSUB against a PROC is not
recovered. A step from a stop that is not at a BASIC line, or with instruction
granularity, steps the 6502. Stepping over a line that calls its own PROC from
the same place stops inside the call. A step that never finishes, such as the
end of the program, leaves the machine running until Pause.

## Commands

All commands connect to the host in the `acornPi.host` and `acornPi.port`
settings, or to the active debug session's target.

- Acorn: Send BASIC program, and Acorn: Send this BASIC file and run (also a
  button on BBC BASIC editors). The Pi tokenises the listing and loads it into
  BASIC. A running machine is stopped only when BASIC is at its input prompt;
  a program that is still running gets one ESC. If the prompt is not reached
  within 3 s the command fails and the machine keeps running.
- Acorn: Run BASIC program, Acorn: New BASIC program and Acorn: Stop BASIC
  program (Escape) type `RUN`, `NEW` or press ESCAPE at the machine.
- Acorn: Type selected lines into BASIC. Types the selection in at the
  keyboard's pace, for a few lines you are trying out.
- Acorn: Fetch BASIC program. Opens the program in memory as BBC BASIC.
- Acorn: Upload file to card, and Acorn: Upload disc image to card (defaults
  to the `discs/` folder; mount it from the machine's menu).
- Acorn: Machine actions, also from the status bar item that shows the model,
  run state and field rate while a debug session runs (the item turns amber
  below 49 fields a second or when the firmware throttles the board). The
  menu offers reset (break, power on, CTRL+BREAK, SHIFT+BREAK), pause and
  resume, close the menu, switch model (rebuilds the machine and drops
  breakpoints; needs the `config` capability), mount a disc image or tape
  from the workspace (sent to `discs/` or `tapes/` unless the card already
  holds the same bytes), eject, write protect and rewind, and build an SSD
  from a folder with `tools/make_ssd.py` (`acornPi.discBuilder` names it;
  a `NAME.inf` beside a file gives its name, load and execute addresses;
  a folder with a `!BOOT` file gets boot option *EXEC, and a host name
  over 7 characters is refused unless it has an `.inf`).
  Fast forward is listed but reports that the target has no `speed`
  capability, as none has.
- Acorn: Set control password.
- Acorn: Forget stored password.

Settings: `acornPi.host`, `acornPi.port`, `acornPi.timeoutMs`, `acornPi.reconnect`, `acornPi.screenFps` and
`acornPi.discBuilder`. A debug
configuration can override each of them.

## Build and run

`examples/cc65` and `examples/beebasm` assemble a small program, build a disc
image and launch it; each README shows the tasks and the launch configuration.
`examples/basic` is a BBC BASIC program with an assembler block, sent to the
machine from the editor and debugged by attaching. The folders are templates:
copy one and change the source.

## Tests

    make test-vscode

from the repository root builds the host control server, compiles the
extension and runs the tests against it. No VS Code or display is needed.
