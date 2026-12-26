# CPU accuracy

The machines run the qe6502 core one bus cycle per tick. `make cpu-tests`
runs third-party conformance suites against it through the same tick loop and
interrupt hooks the machines use. It needs network access and `cc65` the
first time; the data lands in `build/cpu-tests/` and the target prints a skip
when it is missing. See `docs/third-party.md` for the sources and licences.

| Model | Control store | Used by |
|-------|---------------|---------|
| NMOS 6502 | `nmos` | Model B, B+, Electron |
| 65SC12 | `65c12` | Master 128 |
| 65C02, 65C102 | `wdc` | Tube coprocessors |

## What runs

| Suite | NMOS | 65SC12 | 65C02 |
|-------|------|--------|-------|
| Dormann functional | pass | pass | pass |
| Dormann decimal, every flag checked | pass | pass | pass |
| Dormann interrupt (IRQ, NMI, BRK, overlap) | pass | pass | pass |
| Dormann 65C02 extended | not run | pass, built without bit instructions | pass |
| Harte single step: registers, RAM and every bus cycle | sample | sample | sample |
| Bus trace of BRK, IRQ and NMI, D and B flags | pass | pass | pass |
| JMP (ind) at a page end: NMOS wraps in the page, CMOS does not | pass | pass | pass |

`make cpu-tests` takes about half a minute and runs a fixed sample of the
Harte opcodes (every seventh). `make cpu-tests-full` fetches and runs all of
them and lists every differing opcode.

Neither target is part of `make unit`: the first run needs the network, and a
run takes 20 to 40 seconds.

## Bus timing

The BBC family runs the CPU at 2 MHz. An access to a 1 MHz device holds the
bus until the next 1 MHz edge and then lasts one 1 MHz cycle, so it takes two
CPU cycles, or three when it starts on the odd half. The held ranges are
&FC00-&FDFF, &FE00-&FE1F, &FE40-&FE7F and &FEC0-&FEDF, the same on the B, B+
and Master (`bbc_timing.h`). ROM select, the video ULA, the disc controller
and the Tube run at 2 MHz. `make bbcstretch` times a counted loop of reads on
each model: a VIA read settles at one extra cycle per pass, a 1 MHz bus read
likewise, and a disc controller read costs nothing extra. Every cycle
that addresses a held range is held, so an LDA of a VIA register holds only
its data cycle.

The Electron's stretching (`elk_timing.c`) holds RAM reads to the next 1 MHz
edge and, in modes 0 to 3, to the end of the ULA's line fetch. ROM runs at
2 MHz; the keyboard and the &FC00-&FDFF bus run at 1 MHz. The ULA's own
registers stay at 2 MHz. Elkulator holds RAM only and treats I/O and the
keyboard as 2 MHz; no measurement settles it, so the model follows the ULA
notes in the header.

## Interrupt timing

`make irqtiming` checks, on every CPU model, that the inputs are polled at the
end of the penultimate cycle (a line raised in the last cycle is taken one
instruction late), that CLI and PLP delay a pending IRQ by one instruction,
that SEI and a PLP that sets I still take it, that a taken branch within its
page skips the poll and one over a page does not, and that NMI is edge
triggered.

VIA timers follow the 6522: a one-shot T1 or T2 loaded with N flags N + 1 VIA
cycles after the write, T1 reads 0xFFFF for the cycle of the underflow, and
free-run T1 has a period of N + 2. `make via6522` and `make via` check the
register and the machine paths. The Electron has no VIAs; its ULA interrupts
are tied to the video fields.

## Known differences

- The NMOS interrupt test builds without two traps that Dormann's source says
  a real 6502 fails: an NMI that lands in a BRK's vector fetch takes the NMI
  vector with B set on the stack, and an NMI that arrives with a BRK masks the
  BRK. The runner checks that exactly the BRK was lost.
- Harte's NMOS set runs on after a JAM (02, 12, 22, 32, 42, 52, 62, 72, 92,
  B2, D2, F2); the core halts. Every other NMOS opcode matches, the unstable
  ones included.
- Harte's Synertek set takes the undefined opcodes (the Rockwell bit slots
  x7 and xF, 5C, CB, DB) as NOPs of two to four bytes. The 65SC12 table in the
  core makes them one-byte NOPs. The Master's part is not a Synertek one and
  neither table has been measured on it.
- Harte's Synertek ADC immediate in decimal mode spends its extra cycle
  reading a fixed address; the core reads another. The length matches.
- The WDC set, 2.5 million tests, matches in full.
- WAI and STP are not single-stepped by the Harte set; the extended test
  covers them on the 65C02.
