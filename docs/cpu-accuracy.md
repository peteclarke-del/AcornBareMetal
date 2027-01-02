# CPU accuracy

The machines run the qe6502 core one bus cycle per tick. Two targets run
third-party conformance suites against it through the same tick loop and
interrupt hooks the machines use. See `docs/third-party.md` for the sources
and licences.

| Target | Network | What it proves |
|--------|---------|----------------|
| `make cpu-tests`, part of `make unit` | none | the vendored Dormann images (functional, decimal, interrupt, 65C02 extended) and the vendored Harte vectors, which cover every undocumented opcode of the NMOS part; the bus traces below |
| `make cpu-full` | fetches Dormann's sources and the Harte sets | the Dormann images rebuilt from source, and every test of the complete NMOS, Synertek, WDC and Rockwell sets, with the test count of each set checked; it passes apart from the relaxed opcodes below, and deletes the fetched data when it passes |

The same two targets run the Z80 core of the Z80 second processor against
the SingleStepTests Z80 vectors, with `make unit` using a vendored subset
(two tests of each of the 1604 opcode sequences) and `make cpu-full` the 1.6
million tests of the whole set. The 80186 and 6809 cores have their own
sections below.

The 6502 suite ends with a `ran N checks, M single-step tests` line, the Z80
suite with `z80: ran N tests in F files` and the 80186 suite with `i86: ran N
tests`. Each exits non-zero on a failure, a missing input, a test count that
differs from the set's, or a run that checked nothing. `cpu-full` needs `cc65` and about 2 GB of disk. It removes
`build/cpu-tests/` when every run passes; set `KEEP_CPU_DATA=1` to keep it.

| Model | Control store | Used by |
|-------|---------------|---------|
| NMOS 6502 | `nmos` | Model B, B+, Electron |
| 65SC12 | `65c12` | Master 128, the 6502 second processor at its own 3 MHz, the Master Turbo's 65C102 |
| 65C02 (WDC) | `wdc` | the 6502 second processor when `tube_clock` is raised |
| 65C02 (Rockwell) | `rw` | no machine; tested as the reference for the bit instructions |

## Which part each machine has

- Model B, B+ and Electron: NMOS 6502 or 6502A.
- 6502 second processor: a CMOS 65SC02 at 3 MHz (a GTE 65SC02P-1 on a surviving
  board; the service manual says only "6502C"). It has the 65C02 additions
  without the Rockwell bit instructions, so it takes the 65SC12 opcode set.
  The Master's BASIC IV, which uses 65C02 opcodes, runs on it across the
  Tube.
- Master 128: a 65SC12, which Acorn's manuals call the 65C12. It has the
  65C02 additions except the Rockwell bit instructions (RMB, SMB, BBR, BBS),
  and WAI and STP. Those opcodes and the other undefined ones are NOPs; 78
  slots are undefined, and there is no BRK trap.
- Master Turbo: a 4 MHz 65SC102 (called the 65C102 co-processor), taken to
  have the 65SC12 opcode set.
- A raised `tube_clock` on the 6502 second processor stands for an
  accelerated board with a 65C02, as the Pi-based second processors have.

Sources: the 6502 second processor service manual
(`Acorn_65022ndprocSM.pdf`), the Master Advanced Reference Manual, and the
BBC Micro Tube and Master pages on Wikipedia. The 65SC102 opcode set is
inferred from its being sold as opcode compatible with the Master's part; no
datasheet is cited.

Length and cycles of the undefined opcodes on the 65SC12 (the control store
`65c12`; the NMOS part is covered by the Harte set in full). The x7, xF, 5C,
CB and DB rows are not verified: they follow the usual 65C02 convention, and
no 65SC12 test data exists. The other rows are checked against the Synertek
set cycle by cycle:

| Opcodes | Bytes | Cycles |
|---------|-------|--------|
| x3, xB, x7, xF (including CB, DB) | 1 | 1 |
| 02, 22, 42, 62, 82, C2, E2 | 2 | 2 |
| 44 | 2 | 3 |
| 54, D4, F4 | 2 | 4 |
| 5C | 3 | 8 |
| DC, FC | 3 | 4 |

Harte's Synertek set has the x7 and xF slots as multi-byte NOPs, which the
65SC12 is not known to share, so those and CB, DB and 5C run in the Synertek
check as "registers unchanged" only; their length and cycles are unverified.
The Rockwell set has the bit instructions and takes CB and DB as NOPs; the
WDC set has WAI and STP, which cannot be single-stepped.

## What runs

| Suite | NMOS | 65SC12 | 65C02 |
|-------|------|--------|-------|
| Dormann functional | pass | pass | pass |
| Dormann decimal, every flag checked | pass | pass | pass |
| Dormann interrupt (IRQ, NMI, BRK, overlap) | pass | pass | pass |
| Dormann 65C02 extended | not run | pass, built without bit instructions | pass |
| Harte single step, complete set (`cpu-full`): registers, RAM and every bus cycle | pass | pass | pass |
| Vendored vectors: every undocumented opcode, bus-cycle exact | pass | pass | pass |
| Bus trace of BRK, IRQ and NMI, D and B flags | pass | pass | pass |
| JMP (ind) at a page end: NMOS wraps in the page, CMOS does not | pass | pass | pass |

Opcodes with a known difference are relaxed only as far as the difference
goes: a registers-unchanged check for the undefined NOPs, the cycles up to
the halt for a JAM (the reference runs on past it, the core halts as the
silicon does), and every cycle but the decimal extra read's address for
ADC #.

The vendored vectors (`test/cpu/vectors/*.vec`) are chosen from the Harte
sets by `tools/cpu/mkvectors.py`, which keeps the tests that between them
cover the most carry, decimal, page-crossing and result-flag cases. They run
offline in `make unit`; the runner fails if a file is missing or its test
count is wrong.

## Z80

The Z80 second processor runs the yaze simulator (`src/cpu/yaze`). The
runner `test/cpu/z80_suite.c` sets the registers and memory from a vector,
steps one instruction and compares every register, the shadow set, I, R, IM,
both flip-flops, MEMPTR, Q, P and the EI delay, all flag bits including X and
Y, memory, and the port reads and writes. The vectors are for the NMOS part
(`OUT (C),0`). Bus cycles are not compared: the simulator counts
instructions, not clocks.

All 1604 sequences pass: the unprefixed set, CB, ED, DD, FD, and the
undocumented DD CB and FD CB forms that also write a register. Before the
run, the harness checks that a block instruction stops after one iteration
and can be interrupted between them, that HALT holds until an interrupt, and
that NMI and RETN treat the flip-flops as the part does.

Not checked: bus cycles and wait states, the interrupt acknowledge cycle (the
simulator takes an interrupt through the vector at &FFFE whatever the mode, as
the Tube's boot code expects), and the effect of an interrupt arriving right
after `LD A,I`.

## 80186

The 80186 second processor runs the soft CPU in `src/cpu/cpu80186`, which
descends from Fake86 and has the NEC V20 extensions enabled. There is no public
hardware test set for the 80186, so `test/cpu/i86_suite.c` runs the
SingleStepTests 8088 vectors, the instructions the two parts share. It sets
the registers and memory, steps one instruction (a whole REP string
instruction) and compares the registers, the flags the 8088 defines for that
opcode, and every byte written. Bus cycles and the prefetch queue are not
compared. A divide fault leaves the arithmetic flags undefined, so they are
not compared in the register or in the flags word the fault pushes.
`make unit` runs a vendored subset (`test/cpu/vectors/i8088.vec`, the most
varied tests of each opcode file); `make cpu-full` runs the whole set
(323 files).

`tools/cpu/mk8088.py` leaves out what the two parts do differently:

- opcodes the 80186 defines and the 8086 aliases or leaves undefined: 60 to 6F,
  C0, C1, C8, C9, 0F, and the undocumented forms and aliases the set marks
  (SALC, the second TEST and NOT of F6 and F7, and so on);
- the FPU escapes D8 to DF;
- PUSH SP (54), which pushes the old SP on the 80186 and the new one on the
  8086;
- shift and rotate by CL with a count of 32 or more, which the 80186 masks to
  five bits;
- PUSH SP through FF /6, for the same reason as 54;
- REP-prefixed IDIV, whose quotient the 8086 and 8088 negate.

The pushed flags word keeps bits 12 to 15 set, as the 8086 and the core's
PUSHF do. The divide fault pushes the address after the instruction, as the
8086 does. DAA and DAS, IDIV by a byte (a quotient of -128 faults) and word
offsets that wrap inside their segment follow the 8088 data; whether the
80186 differs in those is not known.

Not verified: the 80186 additions (PUSHA, POPA, BOUND, ENTER, LEAVE, INS and
OUTS, IMUL with an immediate, shifts by an immediate, PUSH with an
immediate), the undefined opcode trap, the divide fault's return address, the
on-chip timers, DMA and interrupt controller beyond the Tube tests, and
timing.

## 6809

The 6809 second processor runs the GCC6809 simulator in `src/cpu/mc6809nc`.
No public single-step data exists for the 6809, so `test/cpu/m6809_test.c`
(`make cpu6809`, part of `make unit`) checks it against the Motorola
programming manual: the flags of the 8-bit and 16-bit arithmetic and logic
groups, DAA, MUL, SEX, ABX, the shifts and rotates, the 16-bit loads and
compares, TFR and EXG, LEA, every indexed postbyte form including the
indirect ones, PSHS, PULS and PSHU with their stack layout, all sixteen branch
conditions in short and long form for every N, Z, V and C combination, BSR,
JSR, LBSR and RTS, SWI, SWI2, SWI3, RTI, and IRQ and FIRQ entry and masking.
The Tube maps the vector page FFxx to FExx, which the simulator reads.

Not verified: cycle counts, the undefined opcodes, the flags the manual calls
undefined, NMI, and the interrupt-latch behaviour. CWAI is not implemented,
and an IRQ or FIRQ raised while masked is dropped, not held until the mask
clears; the Tube's host drives the lines level-sensitive and re-asserts them.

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

`make cpubus` checks the bus cycles that hardware can see: the dummy read
before an indexed access across a page and in an indexed zero-page access,
the double write of an NMOS read-modify-write against the repeated read on
the CMOS parts, JSR's stack read and PHA's read of the next byte. It checks
that an NMI before the vector fetch takes over a BRK or an IRQ on the NMOS
part only, with B set on the stack for the BRK and clear for the IRQ, that an
NMI after the fetch does not, and that an IRQ already waiting is taken
straight after an RTI that clears I.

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
| ANE (8B) | `A = (A \| EE) & X & imm` |
| LXA (AB) | `A = X = (A \| EE) & imm` |
| SHA, SHX, SHY, TAS | the register AND (high byte of the address + 1); a page cross replaces the high byte of the address with the stored value |
| LAS (BB) | `A = X = S = mem & S` |

## Cost

The 1 MHz bus hold costs one compare per CPU step. `make qemu-perf` fails when
a scenario grows more than 2% over `test/perf/baseline.json`; see
`docs/test-harness.md`.

## Overclock

`overclock = 2x`, `4x`, `8x`, `16x`, `32x`, `64x` or `max` in a machine's section makes the 6502
run N CPU ticks per hardware cycle, as a turbo board does. `max` starts at 2x
and the governor raises it as far as the board holds 50 Hz; a board that
cannot hold a fixed rate runs a lower one. It is off by default and the 1x
loops are separate code, so off costs nothing per cycle:
`bbc_machine_run_cycles` picks the loop once per call.

Video, the VIAs, the 6845, sound, the FDC, tape and the 50 Hz field stay at
real time. `cycles` counts hardware cycles; `cpu_ticks` counts CPU ticks
made while overclocked.

- The extra ticks run in a lean loop. It does not resync the interrupt line
  (only a device access or a hardware tick can move it, and a device access
  ends the burst), skips the hooks that apply to device addresses, and keeps
  the registers and ticks in locals. The Electron syncs once before the first
  extra tick. `make ocdiff` compares the loop with the reference path state
  for state at 2x, 8x, 16x and 64x.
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
