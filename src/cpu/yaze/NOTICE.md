# yaze Z80 simulator

- Upstream: yaze-ag by Frank D. Cringle and Andreas Gerlich, through
  PiTubeDirect (hoglet67)
- Licence: GPL-2.0-or-later (see the file headers)

Local changes to `simz80.c`:

- The register file is readable and writable through `simz80_get_state` and
  `simz80_set_state`, which the single-step runner and the debugger use.
- R counts every M1 fetch, IM is kept, and MEMPTR (WZ) is maintained by every
  instruction that sets it, so BIT n,(HL) and the block instructions show the
  right X and Y flags.
- Q and P are tracked, so SCF and CCF take their X and Y flags from the
  previous instruction as the NMOS part does.
- DD and FD followed by an opcode they do not change run as a prefix and the
  instruction in one step; an ED opcode that is not defined is a two-byte
  no-operation.
- The undocumented DD CB and FD CB forms write memory and the register.
- The block instructions run one iteration per step, so an interrupt can
  arrive between iterations, and set the flags the single-step tests expect.
- HALT stops the processor until an interrupt or NMI; accepting an interrupt
  clears both flip-flops and NMI clears IFF1. RETN restores IFF1 from IFF2.
- `simz80_is_IRQ_enabled` is false for the instruction after EI.

`make cpu-tests` and `make cpu-full` check the result against the
SingleStepTests Z80 vectors; see docs/cpu-accuracy.md.
