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
