# CPU accuracy

The machines run the qe6502 core one bus cycle per tick. Two targets run
third-party conformance suites against it through the same tick loop and
interrupt hooks the machines use. See `docs/third-party.md` for the sources
and licences.

| Target | Network | What it proves |
|--------|---------|----------------|
| `make cpu-tests`, part of `make unit` | none | the vendored Dormann images (functional, decimal, interrupt, 65C02 extended) and the vendored Harte vectors, which cover every undocumented opcode of the NMOS part; the bus traces below |
| `make cpu-full` | fetches Dormann's sources and the Harte sets | the Dormann images rebuilt from source, and every test of the complete NMOS, Synertek, WDC and Rockwell sets |

Both end with a `ran N checks, M single-step tests` line and exit non-zero on
a failure, a missing input, a test count that differs from the set's, or a run
that checked nothing. `cpu-full` needs `cc65` and about 2 GB of disk; delete
`build/cpu-tests/` afterwards.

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
| Harte single step, complete set (`cpu-full`): registers, RAM and every bus cycle | pass | pass | pass |
| Vendored vectors: every undocumented opcode, up to 8 tests each, bus-cycle exact | pass | not yet | not yet |
| Bus trace of BRK, IRQ and NMI, D and B flags | pass | pass | pass |
| JMP (ind) at a page end: NMOS wraps in the page, CMOS does not | pass | pass | pass |

Opcodes with a known difference are relaxed only as far as the difference
goes: a registers-unchanged check for the undefined NOPs, the cycles up to
the halt for a JAM, and every cycle but the decimal extra read's address for
ADC #.

The vendored vectors (`test/cpu/vectors/*.vec`) are chosen from the Harte
sets by `tools/cpu/mkvectors.py`, which keeps the tests that between them
cover the most carry, decimal, page-crossing and result-flag cases. They run
offline in `make unit`; the runner fails if a file is missing or its test
count is wrong.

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
2 MHz; the keyboard and the &FC00-&FDFF bus run at 1 MHz. Whether the ULA's
own registers at &FE00 run at 1 MHz is not settled: the model keeps them at
2 MHz (`ELK_ULA_REGISTERS_1MHZ` is 0). Elkulator holds RAM only and treats
I/O and the keyboard as 2 MHz. `make elktiming` checks the model's cycle
counts, not a counted loop against documented figures, which none of the
references give; that check is not done.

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

## Undocumented opcodes

The stable ones (LAX, SAX, DCP, ISC, SLO, RLA, SRE, RRA, ANC, ALR, ARR, SBX
and the NOP forms) match Harte's NMOS set cycle for cycle. The unstable ones
use these values, which are the ones Harte's reference encodes; none has been
measured on a BBC's 6502A, whose analogue behaviour varies between parts:

| Opcode | Result |
|--------|--------|
| ANE (8B) | `A = (A | EE) & X & imm` |
| LXA (AB) | `A = X = (A | EE) & imm` |
| SHA, SHX, SHY, TAS | the register AND (high byte of the address + 1); a page cross replaces the high byte of the address with the stored value |
| LAS (BB) | `A = X = S = mem & S` |

## Cost

`make qemu-perf` against `test/perf/baseline.json`, instructions per field
under QEMU, with the 1 MHz hold and the VIA timer changes in place:

| Scenario | Baseline | Now | Change |
|----------|----------|-----|--------|
| mode7-idle | 15,619,886 | 15,880,304 | +1.7% |
| master-idle | 16,002,929 | 16,223,382 | +1.4% |
| electron-idle | 10,161,479 | 10,343,332 | +1.8% |

The limit is 2%. The hold costs one compare per CPU step, and the Electron
figure comes from its own stretch model. The other scenarios have not been
re-measured since the hold went in.

## Overclock

`overclock` makes the 6502 run N CPU ticks per hardware cycle (2, 4 or 8),
as a turbo board does. It is off by default and the 1x loops are separate
code, so off costs nothing per cycle: `bbc_machine_run_cycles` picks the
loop once per call.

Video, the VIAs, the 6845, sound, the FDC, tape and the 50 Hz field stay at
real time. `cycles` counts hardware cycles; `cpu_ticks` counts CPU ticks
made while overclocked.

- An access at &FC00 or above (FRED, JIM, page &FE, the vectors) ends the
  burst and is made on a hardware cycle. Device registers are read and
  written at real-time edges and 1 MHz bus stretching is unchanged.
- RAM, ROM and screen accesses run at the faster rate. The beam reads
  screen memory on hardware cycles only.
- The interrupt level changes on hardware cycles, so an interrupt is taken
  within one hardware cycle, never later than at 1x.
- Software timing loops run N times faster. A loop that counts a VIA timer
  sees N times more instructions per interval.
- On the Electron the extra ticks are not held by the ULA: contention is paid
  once per hardware cycle, as if the faster CPU had its own RAM. A RAM loop
  in MODE 6 runs about 1.7x at 2x, 3.4x at 4x and 7.9x at 8x. An access
  from &FC00 up ends the burst, so the expansion windows, the ULA and
  paging are made at real-time edges. The turbo boards are separate and
  change the memory the CPU sees, not its rate.
- The debugger runs the 1x loop. The Tube parasite keeps its own clock
  setting.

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
- The WDC set, 2.5 million tests, matches in full in `make cpu-full`.
- WAI and STP are not single-stepped by the Harte set; the extended test
  covers them on the 65C02.
