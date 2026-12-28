# Project governance

## Scope and roles

AcornBareMetal is a bare-metal emulator of the Acorn BBC Model B, B+ 64K, Master
128 and Electron for the Raspberry Pi. Peter Clarke (`@peteclarke-del`)
is the maintainer and release owner. Contributors may propose, implement, test
and review changes. Repository administration and release authority remain
with the maintainer unless this file is updated.

## Decision priorities

Decisions are made in this order:

1. Behave as the real machine does, as shown by Acorn documentation, data
   sheets or measurements on real hardware.
2. Hold a real 50 Hz field on the supported Raspberry Pi boards.
3. Keep copyrighted ROMs and software out of the repository and the builds.
4. Keep the portable core free of platform code, so the same core runs in the
   host test harness and on the Pi.
5. Prefer a deterministic test to a manual check.

Significant changes to the core loop, the scheduler, the multicore layout,
licensing or supported hardware require an issue before implementation.
Normal changes are decided through pull-request review.

Only the maintainer creates releases. Security reports follow
[SECURITY.md](SECURITY.md). Conduct concerns follow
[CODE_OF_CONDUCT.md](CODE_OF_CONDUCT.md).
