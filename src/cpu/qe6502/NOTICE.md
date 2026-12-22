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
