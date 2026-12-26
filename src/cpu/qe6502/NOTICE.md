# qe6502 vendored core

- Upstream: https://github.com/nnqe/qe6502
- Commit: `7af43cec306de72459e0b71d6587066876afaa3a`
- Licence: MIT (see `LICENSE`)

Only the native C core and its public C headers are vendored here. The proof
runner uses the 65C12 control-store profile. Its unused-opcode classes follow
the 65C12/R65SC12 holes: columns `$x3`, `$x7`, `$xB`, `$xF`, and `$CB`/`$DB`
are 1-byte/1-cycle NOPs; `$5C` is the 3-byte/8-cycle NOP with reads of
`$FFlo` and four reads of `$FFFF`. The 65C12 timing and profile differences
are checked by the `phase0.cpu.*` tests before the core is accepted.

Local change: on the CMOS models the IRQ sequence no longer clears a pending
NMI edge when it fetches the IRQ vector. Upstream drops an NMI that arrives
during IRQ entry; with a level-held source such as the 8271 INT line no new
edge follows, and the NMI is lost for good. The edge now stays pending and the
NMI is taken once the IRQ sequence has finished.


Local change: the 65C12 NOP `$5C` filled all eight microcode slots of its
opcode, so the cycle after it ran the next opcode from the wrong slot. Its
final fetch now points at the dispatch cell of `$DC`.
