# Contributing

The aim is an accurate BBC Micro, Master or Electron that holds a real 50 Hz
field on the Raspberry Pi boards it supports. Accuracy comes first; speed is
earned by measurement.

## Before starting

Open an issue for a new device model, a new coprocessor, a change to the core
loop or scheduler, or a new dependency. Report security defects according to
[SECURITY.md](SECURITY.md).

Never commit ROM images, disc images, tape images or MMC containers. The
`.gitignore` blocks the common extensions; check `git status` anyway.

## Rules for changes

1. The emulation core is C17 with no operating-system dependencies, no heap
   allocation in the hot path and fixed-size buffers. C++ stays in
   `src/platform_circle/`.
2. Model hardware, not software. Do not trap MOS entry points or special-case
   a ROM to make a test pass.
3. Cite the source for hardware behaviour: an Acorn manual, a data sheet, a
   schematic, or a measurement on a named real machine. Put the citation in
   the commit message or in `docs/architecture.md`.
4. Every device change comes with a scenario or unit test. Tests that need
   copyrighted ROMs declare them as logical assets so they report `NOT RUN`
   without the private asset pack.
5. Code taken from other projects must be GPLv3-compatible. Record its origin
   and licence beside it, as `src/cpu/qe6502/NOTICE.md` does.
6. Write comments that say why. The code already says what.

## Tests

Run before submitting:

```sh
make unit phase0 smoke test-qa scenarios
```

Without the private asset pack, scenarios that need ROMs report `NOT RUN`.
State in the pull request which ones you ran with real ROMs, and on which Pi
model if the change affects timing.
