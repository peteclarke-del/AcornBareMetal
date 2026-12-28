# qe6502 vendored core

- Upstream: https://github.com/nnqe/qe6502
- Commit: `7af43cec306de72459e0b71d6587066876afaa3a`
- Licence: MIT (see `LICENSE`)

Only the native C core and its public C headers are vendored here.

The 65C12 control store is the machine default for the Master. Its unused
opcodes follow the 65C12 and R65SC12 holes: columns `$x3`, `$x7`, `$xB` and
`$xF`, and `$CB` and `$DB`, are 1-byte, 1-cycle NOPs; `$5C` is a 3-byte,
8-cycle NOP with a read of `$FFlo` and four reads of `$FFFF`. `make cpu-tests`
checks the timing and the differences from the other control stores.

Local changes:

- On the CMOS models the IRQ sequence keeps a pending NMI edge when it fetches
  the IRQ vector, so the NMI is taken once the IRQ sequence has finished.
  Upstream drops an NMI that arrives during IRQ entry; with a level-held
  source such as the 8271 INT line no new edge follows, and the NMI is lost
  for good.
- The 65C12 NOP `$5C` uses all eight microcode slots of its opcode, and its
  final fetch points at the dispatch cell of `$DC`, so the next opcode runs
  from the right slot.
