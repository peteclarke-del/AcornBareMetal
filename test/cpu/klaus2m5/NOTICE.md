# Klaus2m5 functional test ROMs

- Upstream: https://github.com/Klaus2m5/6502_65C02_functional_tests
- Licence: GNU GPL v3 (see `license.txt`)
- Files: `6502_functional_test.hex`, `65C02_extended_opcodes_test.hex`

Each file is a C array of the upstream binary, byte for byte the same as the
matching file in `test/cpu/dormann/`. `src/harness/phase0.c` includes them to
embed the tests in the Pi kernel. They are open test code, not Acorn ROMs.
