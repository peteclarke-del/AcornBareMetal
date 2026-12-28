# Dormann test images

Built from Klaus Dormann's 6502/65C02 functional tests,
https://github.com/Klaus2m5/6502_65C02_functional_tests, at the commit pinned
in `tools/cpu/fetch.py`. Licence: GNU GPL v3 (`license.txt`).

- `6502_functional_test.bin`, `65C02_extended_opcodes_test.bin`: the
  upstream binaries.
- `decimal0.bin`, `decimal1.bin`: the decimal test for NMOS (0) and CMOS (1),
  every flag checked.
- `interrupt0.bin`, `interrupt1.bin`: the interrupt test with its feedback
  port at $BFFC. The NMOS image does not trap on the two documented NMOS
  quirks of an NMI hitting a BRK.
- `extended1.bin`: the 65C02 extended test built without the Rockwell bit
  instructions, WAI and STP, for the 65SC12.
- `*.pass`: the address of the pass trap of the interrupt and extended tests.

The decimal, interrupt and extended images are `fetch.py decimal`,
`interrupt` and `extended` output (ca65 and ld65); they start at $000A.
`make cpu-full` rebuilds them from source and runs the rebuilt copies.
