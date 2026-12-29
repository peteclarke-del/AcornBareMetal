# Synthetic fixtures

`make fixtures` builds the open test ROMs, discs and tape captures used by the
scenarios in `test/scenarios/` with `tools/build_synthetic_fixtures.py` into
`build/fixtures`, and adds them to `build/asset-index.json`. None is
committed. This file describes what each one does. Paths are relative to
`build/fixtures`:

| Logical asset name | File | Size | Kind |
| --- | --- | --- | --- |
| `synthetic_memory_paging_rom` | `roms/synthetic_memory_paging_rom.rom` | 16384 | ROM |
| `synthetic_rs423_rom` | `roms/synthetic_rs423_rom.rom` | 16384 | ROM |
| `synthetic_overclock_rom` | `roms/synthetic_overclock_rom.rom` | 16384 | ROM |
| `synthetic_elk_overclock_os_rom` | `roms/synthetic_elk_overclock_os_rom.rom` | 16384 | ROM |
| `synthetic_elk_contention_os_rom` | `roms/synthetic_elk_contention_os_rom.rom` | 16384 | ROM |
| `synthetic_bbc_palette_video_os_rom`, `synthetic_bbc_mode_video_os_rom`, `synthetic_bbc_rupture_video_os_rom`, `synthetic_bbc_start_video_os_rom` | `roms/<name>.rom` | 16384 | ROM |
| `synthetic_elk_palette_video_os_rom`, `synthetic_elk_mode_video_os_rom` | `roms/<name>.rom` | 16384 | ROM |
| `synthetic_tape_rom` | `roms/synthetic_tape_rom.rom` | 16384 | ROM |
| `synthetic_printer_rom` | `roms/synthetic_printer_rom.rom` | 16384 | ROM |
| `synthetic_user_via_rom` | `roms/synthetic_user_via_rom.rom` | 16384 | ROM |
| `synthetic_amx_rom` | `roms/synthetic_amx_rom.rom` | 16384 | ROM |
| `synthetic_cart_ram_rom` | `roms/synthetic_cart_ram_rom.rom` | 16384 | ROM |
| `synthetic_cart_ifj_rom` | `roms/synthetic_cart_ifj_rom.rom` | 16384 | ROM |
| `synthetic_elk_ram_rom` | `roms/synthetic_elk_ram_rom.rom` | 16384 | ROM |
| `synthetic_bank_probe_rom` | `roms/synthetic_bank_probe_rom.rom` | 16384 | ROM |
| `synthetic_elk_bank_probe_rom` | `roms/synthetic_elk_bank_probe_rom.rom` | 16384 | ROM |
| `synthetic_aqr_rom` | `roms/synthetic_aqr_rom.rom` | 16384 | ROM |
| `synthetic_elk_aqr_rom` | `roms/synthetic_elk_aqr_rom.rom` | 16384 | ROM |
| `synthetic_mastersd_rom` | `roms/synthetic_mastersd_rom.rom` | 16384 | ROM |
| `cartridge_help_rom_a` | `roms/cartridge_help_rom_a.rom` | 16384 | ROM |
| `cartridge_help_rom_b` | `roms/cartridge_help_rom_b.rom` | 16384 | ROM |
| `cartridge_help_rom_c` | `roms/cartridge_help_rom_c.rom` | 16384 | ROM |
| `cartridge_help_rom_d` | `roms/cartridge_help_rom_d.rom` | 16384 | ROM |
| `cartridge_pair_32k_rom` | `roms/cartridge_pair_32k_rom.rom` | 32768 | ROM |
| `cartridge_romfs_rom` | `roms/cartridge_romfs_rom.rom` | 16384 | ROM |
| `cassette_1200hz_capture` | `media/tape/cassette_1200hz_capture.cass` | text | tape |
| `cassette_bad_crc_capture` | `media/tape/cassette_bad_crc_capture.cass` | text | tape |
| `dfs_blank_80t_disc` | `media/floppy/dfs_blank_80t.ssd` | 204800 | floppy |
| `adfs_blank_l_disc` | `media/floppy/adfs_blank_l.adl` | 655360 | floppy |
| `dfs_blank_80t_hfe` | `media/floppy/dfs_blank_80t.hfe` | 1025024 | floppy |
| `protected_style_hfe` | `media/floppy/protected_style.hfe` | 1025024 | floppy |
| `protected_style_fsd` | `media/floppy/protected_style.fsd` | 209067 | floppy |
| `synthetic_mmb` | `media/mmc/synthetic.mmb` | 827392 | mmc |
| `synthetic_boot_mmb` | `media/mmc/synthetic_boot.mmb` | 827392 | mmc |
| `dfs_boot_opt0_80t_disc` | `media/floppy/dfs_boot_opt0_80t.ssd` | 204800 | floppy |
| `dfs_boot_opt2_80t_disc` | `media/floppy/dfs_boot_opt2_80t.ssd` | 204800 | floppy |
| `dfs_boot_opt3_80t_disc` | `media/floppy/dfs_boot_opt3_80t.ssd` | 204800 | floppy |
| `adfs_boot_opt0_l_disc` | `media/floppy/adfs_boot_opt0_l.adl` | 655360 | floppy |
| `adfs_boot_opt3_l_disc` | `media/floppy/adfs_boot_opt3_l.adl` | 655360 | floppy |

The video and contention OS ROMs (sections 21 and 22) and the tape files
(section 23) are built the same way. `test/manifests/synthetic-assets.txt`
lists every fixture the builder must produce; `make fixtures` fails if one is
missing.

## 1. Common ROM contract

All synthetic ROMs are 6502 code with a standard sideways ROM header. Unless
the table below says otherwise, the image is 16 KB (offset `0x0000`-`0x3FFF`)
and maps to `&8000`-`&BFFF` in its slot. Unused image bytes are `0x00`.

### 1.1 Header

| Offset | Size | Value |
| --- | --- | --- |
| `0x0000` | 3 | `4C lo hi` (`JMP language_entry`) for a language ROM; `00 00 00` for a service-only ROM |
| `0x0003` | 3 | `4C lo hi` (`JMP service_entry`) for a service ROM; `00 00 00` if no service entry |
| `0x0006` | 1 | ROM type: `&C2` for a 6502 language ROM with service entry; `&82` for a 6502 service-only ROM |
| `0x0007` | 1 | Offset in the image of the `0x00` byte immediately before the `(C)` copyright string |
| `0x0008` | 1 | Binary version number: `0x01` |
| `0x0009` | n+1 | Title string, then `0x00` |
| next | v+1 | Version string `"1.00"`, then `0x00` |
| next | c+1 | Copyright string `"(C)2026 Synthetic"`, then `0x00` |

The ROM title is the exact string that `*ROMS` must show for that slot. All
synthetic ROMs use language entry `&8100` and service entry `&8100` when both
exist. Service-only ROMs use service entry `&8100`.

### 1.2 Mode selector block

Every synthetic ROM reserves a 32-byte block at image offset `0x3F00` (CPU
address `&BF00` in the ROM's own slot). For the 32 KB pair ROM this block is in
the lower 16 KB half.

The test harness copies the scenario `profile` value after `mode=` into this
block as ASCII bytes, then pads with `0x00`. The ROM reads the block at startup
before it changes ROMSEL. A blank block means the ROM's default mode, which is
the first mode in its table below. Unknown modes print the ROM's failure string
with code `1` (or the ROM-specific bad-mode string defined below).

### 1.3 Standalone synthetic profile

Scenarios that do not require `master128_system_rom` run in the synthetic
profile. The synthetic profile provides this small environment:

- CPU starts at the selected ROM's language entry (`&8100`) with `S=&FF`,
  interrupts disabled, decimal mode clear, and the selected slot mapped.
- Mode 7 screen text is 40 columns by 25 rows at `&7C00`. A cold reset clears
  main screen RAM and LYNNE screen RAM to `0x20` (space). A soft BREAK keeps
  base RAM, LYNNE, sideways RAM and cartridge RAM; it restarts the language
  entry without clearing the screen.
- `OSWRCH` at `&FFEE`: writes the byte in `A` to the Mode 7 text snapshot.
  Byte `0x0D` moves to column 0 of the next row. Other bytes are stored as
  ASCII with bit 7 clear. The screen scrolls up when the cursor passes row 24.
- `OSBYTE` at `&FFF4`: the synthetic profile handles only these calls, and
  preserves `X` and `Y`:
  - `A=107`: `X=0` clears ACCCON IFJ (bit 5); `X=1` sets ACCCON IFJ.
  - `A=140`: accepts `X=0` (default 1200 baud cassette), `X=3` (300 baud) and
    `X=12` (1200 baud). It records the selected cassette baud for later tests
    and updates the serial ULA rate fields when cassette is selected.
  - `A=141`: no operation (`*ROM` selection).
  - Sideways RAM fixtures may use `A=68` (`&44`, presence) and `A=69`
    (`&45`, pseudo/absolute use) for banks 4-7; `*SRDATA` and `*SRROM` set the
    reported use.
  - All other calls return with `A`, `X` and `Y` unchanged and no error.
- Hardware IRQ vector at `&FFFE` enters a stub that jumps through the 16-bit
  pointer at `&00FE`/`&00FF` (low byte at `&00FE`). The target handler must end
  with `RTI`. NMI is not used by these fixtures.
- Unmapped `&C000-&DFFF` reads `0x00` when ACCCON Y is clear and no system ROM
  is present. Unmapped 1 MHz bus reads (`&FC00-&FDFF` with IFJ clear) return
  `0xFF`.
- FRED/JIM reads return `0xFF` whether or not IFJ is set; with IFJ set the
  cartridge that ROMSEL bit 0 picks sees the writes (an ABR's lock registers).

### 1.4 Output strings

All output strings below are written through `OSWRCH` (`JSR &FFEE`) with a
trailing carriage return `0x0D`. Matching is substring based. A failure string
uses decimal `n` from the check table for that ROM.

## 2. `synthetic_memory_paging_rom`

- Title: `SYNTH PAGING`
- Type: `&C2`
- Language entry `&8100`, service entry `&8100` (service routine does `RTS`
  and leaves `A` unchanged).
- Default mode: `memory_paging`.
- Outputs:
  - `PAGING READY` before the checks.
  - `MEMORY PAGING PASS` on success.
  - `PAGING FAIL n` on the first failed check.

Checks in order:

| n | Check |
| --- | --- |
| 1 | ROM write protection: save the current byte at `&BF00` (the mode selector block in the ROM's own slot), write `0x5A`, read back; it must equal the saved byte. |
| 2 | ROMSEL readback: write `0x08` to `&FE30`, read `0x08`; write `0x88`, read `0x88`; write `0x08` again. |
| 3 | Slot 0 RAM: select slot 0, write pattern `0xA5, 0x5A` and an incrementing 256-byte pattern at `&9000`-`&90FF`, read back. |
| 4 | Slot 1 RAM: select slot 1, confirm the slot 0 signature is not visible, write a different signature and pattern at `&9000`-`&90FF`; reselect slot 0 and confirm its pattern survives. |
| 5 | ANDY: copy the banking helper to base RAM `&0900` and run it there. Select slot 8 with ROMSEL bit 7 set (`0x88`); write `0x5A` to `&8800`, read it back. Clear bit 7; `&8800` must read the ROM's padding byte `0x00`. |
| 6 | HAZEL: set ACCCON Y (bit 3); write and read back `0x3C` at `&C100`; clear Y and confirm `&C100` reads `0x00`. |
| 7 | Shadow X: clear E and D. Write `0x01` to `&3000` with X clear. Set X (bit 2), write `0x02` to `&3000`. Clear X and read `0x01`; set X and read `0x02`. |
| 8 | Shadow E: set Y and X clear; copy helper bytes `A9 03 8D 00 30 60` (`LDA #$03`, `STA $3000`, `RTS`) to HAZEL `&C000`. Set E (bit 1), call `&C000`. Main `&3000` must still read `0x01`; with X set, `&3000` must read `0x03`. Clear E and Y. |
| 9 | Display D: clear X, set X and D (bits 2 and 0) so CPU writes and CRTC reads LYNNE. Clear LYNNE screen `&7C00`-`&7FFF` to spaces and print `MEMORY PAGING PASS` to it. The scenario snapshot must show this text from LYNNE. |

The ROM runs checks 2-8 from a small helper copied to base RAM when ROMSEL is
changed, so code fetches never come from the bank being switched out.

## 3. `synthetic_rs423_rom`

- Title: `SYNTH RS423`
- Type: `&C2`
- Language entry `&8100`, service entry `&8100` (`RTS`, `A` unchanged).
- Registers: 6850 ACIA at `&FE08` (status read, control write), `&FE09` (data
  read/write); mirrors `&FE0A-&FE0F` alias the same pair. Serial ULA write-only
  register at `&FE10`.
- Modes and outputs:

| Mode | Outputs |
| --- | --- |
| `acia_registers` (default) | `RS423 ACIA PASS`, or `RS423 ACIA FAIL n` |
| `baud_format` | `RS423 BAUD PASS`, or `RS423 BAUD FAIL n` |
| `flow_control` | `RS423 TX BLOCKED`, then `RS423 FLOW PASS`, or `RS423 FLOW FAIL n` |
| `overrun_irq` | `RS423 READY`, then `RS423 OVERRUN PASS`, or `RS423 OVERRUN FAIL n` |

### 3.1 `acia_registers`

| n | Check |
| --- | --- |
| 1 | Write control `0x03` (master reset); read status must have TDRE (bit 1) set and RDRF (bit 0) clear. |
| 2 | Write control `0x56` (`/64`, 8N1, RTS high, receive IRQ off); status bit 1 must be set and bit 0 clear. |
| 3 | Write `0x55` to TDR (`&FE09`); status bit 1 must set again within 2 fields. |
| 4 | Status reads through `&FE0A` and `&FE0C` match `&FE08`. |
| 5 | Write control `0x03` again; status bit 0 and bits 4-6 (framing, overrun, parity) must be clear. |

### 3.2 `baud_format`

Cycle every serial ULA transmit and receive rate code `0..7` (write
`&FE10 = 0x40 | (code << 3) | code`), and every ACIA format word bits 4-2
`0..7` with `/64` divider (`control = 0x16 | (format << 2)`). For each of the
64 pairs, write `0x55` to TDR and wait for TDRE within 2 fields. Fail with
`n=1` if the ULA write is accepted but TDRE times out, `n=2` if status shows
framing, overrun or parity error. The test requires no external RX bytes.

### 3.3 `flow_control`

The scenario sets CTS clear before reset.

| n | Check |
| --- | --- |
| 1 | Configure RS423 (`&FE10 = 0x40`, 19200 rate code 0), ACIA control `0x16` (`/64`, 8N1, RTS low, TX IRQ off). Write `0x55` to TDR with CTS clear. Wait 10 fields: TDRE must stay clear and the captured serial TX stream must contain no byte. Print `RS423 TX BLOCKED`. |
| 2 | Poll ACIA status until CTS asserted (status bit 3 set). When it sets, TDRE must set within 2 fields and exactly one byte `0x55` must appear on TX. |
| 3 | Set break control (`control = 0x76`, bits 6-5=`11`), wait 1 field, clear to `0x16`; status bits 4-6 must stay clear. |

After all checks pass, print `RS423 FLOW PASS`.

### 3.4 `overrun_irq`

- Configure `&FE10 = 0x40`, ACIA control `0x96` (`/64`, 8N1, RTS high with
  receive interrupt enabled, bit 7 set). Clear pending status by reading status
  then RDR.
- Print `RS423 READY`.
- Do not read RDR while the scenario sends `ABCDEFGH` (8 bytes). After at least
  one byte is lost, status must show RDRF (bit 0) and overrun (bit 5). The ACIA
  IRQ output must be active (CPU IRQ line asserted or `IRQ` count seen through
  the synthetic vector if enabled).
- Read status, then RDR once to clear overrun; write control `0x03` to reset.
  Status bits 0 and 5 and the IRQ output must clear.
- Fail codes: `1` no RDRF, `2` no overrun, `3` IRQ not asserted, `4` flags
  did not clear.

Print `RS423 OVERRUN PASS` on success.

## 4. `synthetic_tape_rom`

- Title: `SYNTH TAPE`
- Type: `&C2`
- Language entry `&8100`, service entry `&8100` (`RTS`).
- Uses 6850 ACIA, serial ULA at `&FE10`, and the System VIA at base `&FE40`
  as the 1 MHz time base. Timer 1 uses `T1CL` at `&FE44` and `T1CH` at
  `&FE45`; free-run mode uses `ACR` at `&FE4B`.

| Mode | Outputs |
| --- | --- |
| `tone_timing` (default) | `CASSETTE TONE PASS`, or `CASSETTE TONE FAIL n` |
| `baud_rates` | `CASSETTE BAUD PASS`, or `CASSETTE BAUD FAIL n` |

### 4.1 `tone_timing`

- The scenario inserts `cassette_1200hz_capture` before reset.
- Write `&FE10 = 0x89` (cassette selected, motor on, TX/RX rate code `001` =
  1200 baud). Start System VIA T1 free-running and clear its interrupt flag.
- Write ACIA control `0x15` (`/16`, 8N1, RTS low, RX IRQ off).
- Wait for RDRF (status bit 0) with a timeout of 2 fields. Fail `n=1` on
  timeout.
- Read RDR; it must be `0x55`. Fail `n=2` on a different byte.
- Status bits 4, 5 and 6 (framing, overrun, parity) must be clear. Fail `n=3`.
- Read the elapsed T1 count from motor-on to RDRF. It must be in the range
  28,333 ± 350 timer ticks (1 MHz ticks; the capture has 48 cycles of 2400 Hz
  leader = 320,000 ticks of the 16 MHz capture clock, then one 8N1 byte =
  133,333, total 453,333 = 28,333 timer ticks). Fail `n=4`.
- Write `&FE10 = 0x09` (motor off, cassette still selected), write ACIA control
  `0x03` reset, then print `CASSETTE TONE PASS`.

### 4.2 `baud_rates`

| n | Check |
| --- | --- |
| 1 | Call OSBYTE 140 through `&FFF4` with `A=140`, `X=3`, `Y=0x55`; on return `X=3` and `Y=0x55`. |
| 2 | Call OSBYTE 140 with `X=12`; on return `X=12`. |
| 3 | Call OSBYTE 140 with `X=0`; on return `X=0`. |
| 4 | Write `&FE10 = 0xAD` (cassette, motor on, rate code `101` = 300 baud) and ACIA control `0x16` (`/64`, 8N1). Write `0x55` to TDR; TDRE must set within 2 fields. |
| 5 | Write `&FE10 = 0x89` (cassette, motor on, rate code `001` = 1200 baud) and ACIA control `0x15` (`/16`, 8N1). Write `0x55` to TDR; TDRE must set within 2 fields. |

Write `&FE10 = 0x09` (motor off) when done. Print `CASSETTE BAUD PASS`.

## 5. `synthetic_printer_rom`

- Title: `SYNTH PRINT`
- Type: `&C2`
- Language entry `&8100`, service entry `&8100` (`RTS`).
- Mode: `ack_busy` (default).
- Outputs: `PRINTER WAIT` before the first strobe; `PRINTER ACK PASS` on
  success; `PRINTER ACK FAIL n` on failure.
- User VIA registers: ORA `&FE61`, DDRA `&FE63`, PCR `&FE6C`, IFR `&FE6D`,
  IER `&FE6E`.

Behaviour:

1. Set DDRA `&FF`; set PCR so CA2 is a manual output, CA1 positive edge sets
   IFR bit 1.
2. Print `PRINTER WAIT` through OSWRCH.
3. Send 8 bytes `ACK-TEST` in order: write the byte to ORA, pulse CA2 low then
   high to make one strobe, read ORA to clear the handshake flags, then wait
   for IFR bit 1 set (acknowledge from CA1). While `printer_ack` is off, the ROM waits at the
   first byte and must make no further strobe.
4. After the scenario switches `printer_ack on`, all 8 bytes complete. The
   harness must capture exactly 8 bytes `ACK-TEST` and exactly 8 strobes.
5. Print `PRINTER ACK PASS`.

Fail codes: `n=1` timeout waiting for acknowledge on a byte after
acknowledges are enabled; `n=2` byte count or strobe count mismatch (the ROM
does not count harness strobes; this code is reserved for a self-check of its
own loop count).

## 6. `synthetic_user_via_rom`

- Title: `SYNTH UVER`
- Type: `&C2`
- Language entry `&8100`, service entry `&8100` (`RTS`).
- User VIA at `&FE60-&FE6F`: ORA `&FE61`, ORB `&FE60`, DDRA `&FE63`, DDRB
  `&FE62`, T1CL `&FE64`, T1CH `&FE65`, T2CL `&FE68`, T2CH `&FE69`, ACR `&FE6B`,
  PCR `&FE6C`, IFR `&FE6D`, IER `&FE6E`.

| Mode | Outputs |
| --- | --- |
| `registers_timers` (default) | `USER VIA REGS PASS`, or `USER VIA REGS FAIL n` |
| `user_port_irq` | `USER VIA READY`, then `USER VIA PORT PASS`, or `USER VIA PORT FAIL n` |

### 6.1 `registers_timers`

| n | Check |
| --- | --- |
| 1 | DDRA and DDRB read/write: write `0xFF`, read `0xFF`; write `0x0F`, read `0x0F`. |
| 2 | ORA/ORB output latch: with DDR `0xFF`, write `0x5A`/`0xA5`, read back both. |
| 3 | T1 one-shot: ACR bit 6 clear; load T1 = 0x0100; clear IFR bit 6. IFR bit 6 must set after the count and stay clear after clearing it (no second timeout). |
| 4 | T1 free-run: ACR bit 6 set; load T1 = 0x0100; clear IFR bit 6. IFR bit 6 must set twice, with the second timeout occurring without reloading T1. Clear IFR each time. |
| 5 | T2 one-shot: ACR bit 5 clear; load T2 = 0x0100; clear IFR bit 5. IFR bit 5 must set once and stay clear after clearing. |
| 6 | IER/IFR: write IER `0x7F` (enable all, bit 7 set), confirm IFR bits match timed flags; write IER `0x7F` again to disable all; IFR must clear. |
| 7 | PCR: write PCR `0xEE` (CA2 and CB2 manual output high), then `0xCC` (both low), then read the ORA/ORB output latches and confirm no corruption; set PCR back to `0x00`. |

`T1CH`/`T2CH` writes start the timers. Timer waits must use bounded loops
(2 fields maximum). Print `USER VIA REGS PASS`.

### 6.2 `user_port_irq`

1. Set DDRB `0xFF`; write ORB `0x5A`, read `0x5A`; write `0xA5`, read `0xA5`.
2. Set DDRB `0x00` for input tests; write ORA `0x00`; set PCR so CB1 latches
   on positive edges and CB2 latches on negative edges.
3. Clear IFR, write IER `0x98` (enable CB1 bit 4, CB2 bit 3, bit 7 set).
4. Install an IRQ handler at `&0200`; write `&00`/`&02` to `&00FE`/`&00FF`;
   execute `CLI`. Handler reads ORB to clear CB1/CB2 flags, increments a
   counter in `&0010`, and ends with `RTI`.
5. Print `USER VIA READY`.
6. The scenario toggles `via_pin user cb1 high`, `cb1 low`, `cb2 high`, `cb2 low`
   with 1 field between each. A positive CB1 edge and a negative CB2 edge must
   each set the matching IFR bit and cause one IRQ. The low CB1 and high CB2
   edges must not cause an IRQ. Expect 2 IRQs total.
7. Disable interrupts, write IER `0x7F` to clear all enables, print
   `USER VIA PORT PASS`.

Fail codes: `1` PB latch mismatch, `2` wrong IFR bits after a pin change,
`3` IRQ count not 2, `4` pending IFR bits not cleared by reading ORB.

## 7. `synthetic_cart_ram_rom`

- Title: `SYNTH CRAM`
- Type: `&C2`
- Language entry `&8100`, service entry `&8100` (`RTS`).
- Mode: `break_persist` (default).
- Profile: slots 0 and 1 are RAM; ROM is in slot 8.
- Outputs: `CART RAM BREAK` on the first boot, `CART RAM PASS` after the soft
  BREAK, or `CART RAM FAIL n`.

Behaviour:

1. On entry, read signature bytes at slot 0 address `&9000` (`"CRAM0"`, 5
   bytes) and slot 1 address `&9000` (`"CRAM1"`). Read from a helper copied to
   base RAM `&0900` because code cannot run from slot 8 while slot 0 or 1 is
   mapped.
2. First boot (no signature): select slot 0 with ROMSEL `0x00`, write `"CRAM0"`
   at `&9000` and a 256-byte pattern `i` for `i=0..255` at `&9100+i`. Select
   slot 1 with ROMSEL `0x01`, confirm `&9000` is not `"CRAM0"`, write `"CRAM1"`
   and the inverted pattern at `&9100+i`. Restore slot 8 with ROMSEL `0x08`.
   Print `CART RAM BREAK`, then loop forever (`JMP self`). The scenario issues
   `reset break`.
3. After soft BREAK: signatures and both patterns must still be present, and
   slot 0 and slot 1 must not alias. If yes, print `CART RAM PASS`; if not,
   print `CART RAM FAIL n` with `n=1` slot 0 signature, `2` slot 1 signature,
   `3` slot 0 pattern, `4` slot 1 pattern.

## 8. `synthetic_cart_ifj_rom`

- Title: `SYNTH IFJ`, type `&82` (service only), for the Master with an ABR in
  cartridge slot 1 (banks 0 and 1) and the ROM in a free socket.
- The command `*IFJ` copies a stub to `&0A00` that pages bank 0 and writes the
  ABR lock registers with IFJ clear and set, and with ROMSEL odd, reading
  back a write to `&8000` each time. `&70` to `&74` hold what was read
  (`55 55 55 66 77`: ignored, locked, ignored, unlocked, not delivered) and
  `&75` is `&5A` when the stub has finished.

## 9. `cartridge_help_rom_a` to `_d`

These are four 16 KB service-only ROMs with the same code and different titles:

| Asset | Title shown by `*ROMS` |
| --- | --- |
| `cartridge_help_rom_a` | `CART-S0-OK` |
| `cartridge_help_rom_b` | `CART-S1-OK` |
| `cartridge_help_rom_c` | `CART-S2-OK` |
| `cartridge_help_rom_d` | `CART-S3-OK` |

- Type: `&82`; language entry bytes `00 00 00`; service entry `JMP &8100`.
- Service handler at `&8100`:
  - `CMP #&09`; if not equal, `RTS` with `A` unchanged and `X`/`Y` unchanged.
  - On `A=&09` (`*HELP` query) and `Y` pointing to the end of the command line
    (space or CR), print `CART HELP OK` through `OSWRCH` followed by CR 13,
    restore `X`/`Y`, set `A=0` and `RTS`.
  - For other `Y` values (a help topic after `*HELP`), pass on with `A`
    unchanged.
- The system ROM provides `OSWRCH` at `&FFEE`; these ROMs run with
  `master128_system_rom`.

## 10. `cartridge_pair_32k_rom`

- Size 32768 bytes. Lower 16 KB half is slot 0, upper 16 KB half is slot 1.
- Lower header: type `&82`, title `PAIR LOWER`, service entry `JMP &8100`.
  Upper header: type `&82`, title `PAIR UPPER`, service entry `RTS`.
- On service call `&09`, the upper handler passes on. The lower handler:
  1. Copies a bank-check helper to base RAM `&0900`.
  2. Selects slot 0 (`&FE30 = 0x00`) and checks the title at `&8009` is
     `PAIR LOWER`.
  3. Selects slot 1 (`&FE30 = 0x01`) from the base RAM helper and checks the
     title at `&8009` is `PAIR UPPER`.
  4. Selects slot 0 again and checks `PAIR LOWER`.
  5. Prints `PAIR BANK SWITCH OK` through `OSWRCH` if all three checks pass,
     else prints `PAIR BANK SWITCH FAIL`. Claims the call (`A=0`) and restores
     `X`/`Y`.

`*ROMS` shows both titles. The handler's own code must not execute from the
switched slot while the bank is changed; only the base RAM helper reads the
other bank.

## 11. `cartridge_romfs_rom`

- 16 KB service-only ROM. Title `CART ROMFS`, type `&82`, language entry bytes
  `00 00 00`, service entry `JMP &8100`. Runs with `master128_system_rom` and
  is placed in slot 8.
- Service handler:
  - `A=&0D` (RFS initialise): if this ROM's slot (`&F4`) is greater than
    `15 - Y`, MOS has scanned it already: pass on. Otherwise set
    `&F5 = &F4 EOR 15`, set `&F6/&F7 = &8200` (little-endian), set `A=0`,
    `RTS`.
  - `A=&0E` (RFS get byte): if `&F5 != (&F4 EOR 15)`, pass on. Otherwise read
    the byte at the pointer in `&F6/&F7`, increment the pointer, return the
    byte in `Y`, set `A=0`, `RTS`.
  - All other service calls pass on unchanged. `X` is preserved and no zero
    page is touched apart from `&F5-&F7`; `&F2/&F3` hold the MOS command line
    pointer during these calls.
- RFS data region starts at `&8200` (image offset `0x0200`). Each file is one
  standard uncompressed RFS block:

| Field | Size | Notes |
| --- | --- | --- |
| Sync | 1 | `0x2A` |
| Name | 1-10 | ASCII, then `0x00` |
| Load address | 4 | little-endian |
| Exec address | 4 | little-endian |
| Block number | 2 | `0x0000` |
| Data length | 2 | little-endian |
| Flag | 1 | `0x80` (last block of file, not empty, unlocked) |
| Next file address | 4 | little-endian absolute CPU address of next block, or the end-of-ROM marker |
| Header CRC | 2 | big-endian XMODEM CRC-16 over name through next file address (sync excluded) |
| Data | length | file bytes |
| Data CRC | 2 | big-endian XMODEM CRC-16 over data only |

CRC-16 parameters: poly `0x1021`, init `0x0000`, no reflection, xorout
`0x0000` (check value for `"123456789"` is `0x31C3`).

Exact files:

| File | Block address | Load | Exec | Data | Next file |
| --- | --- | --- | --- | --- | --- |
| `README` | `&8200` | `&2100` | `&2100` | ASCII `ROMFS-README-OK` (15 bytes) | `&8300` |
| `HELLO` | `&8300` | `&2000` | `&2000` | ASCII `ROMFS-HELLO-OK` (14 bytes) | `&8400` |
| `RUNME` | `&8400` | `&2000` | `&2000` | machine code + message below | `&8500` |

At `&8500` place one byte `0x2B` (end-of-ROM marker). All other bytes in the
image are `0x00`.

`RUNME` data is this 6502 code, assembled at `&2000`:

```asm
        * = &2000
start:  LDX #0
loop:   LDA msg,X
        BEQ hang
        JSR &FFEE       ; OSWRCH
        INX
        BNE loop
hang:   JMP hang
msg:    .byte "ROMFS-RUN-OK", 13, 0
```

`*CAT` lists `README`, `HELLO` and `RUNME`. `*LOAD "README"` leaves exactly
`ROMFS-README-OK` at `&2100`; `*LOAD "HELLO"` leaves exactly `ROMFS-HELLO-OK`
at `&2000`; `*RUN "RUNME"` loads to `&2000` and prints `ROMFS-RUN-OK`
(through `OSWRCH`, followed by CR) on the Mode 7 screen.

## 12. `synthetic_elk_ram_rom`

- Title: `ELK RAM CHECK`
- Type: `&82` (service only), for the Electron.
- On the auto-boot service call it copies a 40-byte stub to `&0A00` and runs
  it: ROMSEL `&02`, write `&55` to `&8000` and `&AA` to `&BFFF`, store what
  it reads back at `&A8` and `&A9`, then restore the page from `&F4`.
- With RAM in bank 2 the bytes are `55 AA`. Elkulator runs the same image
  with `-ram 2` (`make elkulator-check`).

## 13. `synthetic_aqr_rom` and `synthetic_elk_aqr_rom`

- Title: `AQR PROBE`, type `&82`. The first is for a Master with an AQR in
  slot 1 (banks 0 and 1, FRED reached through IFJ); the second for an
  Electron with one in the front socket (banks 2 and 3).
- A stub at `&0A00` writes `page EOR &A0` to `&8000` and `&BFFF` of each of
  the 16 pages and reads them back (`&70`, `&71` count the misses), reads
  `&8000` of the second bank for every page (`&72`), then flips `&8001` on
  page 3 with the lock set (`&73` is the byte read back) and again after
  unlock (`&74`), and reads `&8001` on page 4 (`&75`). `&76` is page 5's
  `&8000` before the run, `&77` is `&5A` when finished and `&78` is page 3's
  `&8001` before the run.
- The Electron image runs on the auto-boot call and on `*AQR`; the Master
  image runs on `*AQR` only.

## 14. `synthetic_mastersd_rom`

- Title `MASTERSD`, type `&82`, for a Master with a MasterSD in slot 1. A stub
  at `&0A00`, run on the auto-boot call and by `*MSD`, sets IFJ, starts the
  SD card through `&FC80` and `&FC81` (CMD0, CMD8, ACMD41) and reads block 0.
  `&70` to `&73` hold the answers to CMD0, CMD8, ACMD41 and CMD17, `&74` and
  `&75` the last two bytes of the block (`&55`, `&AA`), `&76` is `&5A` when
  finished.

## 15. `synthetic_bank_probe_rom` and `synthetic_elk_bank_probe_rom`

- Title: `BANK PROBE`, type `&82` (service only). The first image selects
  banks through ROMSEL `&FE30` (BBC models), the second through `&FE05`
  (Electron).
- On the auto-boot call it copies a 256-byte stub to `&0A00`. The stub first
  reads every bank for the second pattern, then writes
  `bank EOR &A5` to `&8000` and `&BFFF` of every bank except the one it runs
  from, reads all banks back, writes `bank EOR &5A`, reads back, and reads
  back the first pattern once more. Interrupts are off while it runs.
- Results are 16-bit masks, bank 0-7 in the low byte: `&70/&71` banks that
  held the first pattern, `&72/&73` banks that held the second, `&74/&75`
  banks still holding the first after the second write (write protected).
  `&76` is `&5A` when the stub has finished. `&77/&78` are the banks that
  already held the second pattern before the first write, which is what a
  battery-backed bank keeps over a restart. ROM banks, empty banks and
  banks that alias another appear in no mask.
- The command `*PROBE` (service call 4) runs the same stub again, so a
  scenario can change a lock register and probe once more.

## 16. Cassette capture format

Cassette fixtures and captures use a single line-oriented ASCII format,
version 1, with LF line endings. File extension `.cass`.

```text
BBC-CASSETTE-CAPTURE 1
clock_hz 16000000
initial_level 0
duration_ticks 460000
transitions 78
6667 1
13333 0
...
```

Rules:

- Line 1 must be exactly `BBC-CASSETTE-CAPTURE 1`.
- `clock_hz` must be `16000000` (ticks are counted at 16 MHz on every model).
- `initial_level` is `0` or `1` at tick 0.
- `duration_ticks` is the capture length in ticks from tick 0.
- `transitions` is the exact number of following event lines.
- Each event line is `<tick> <level>`: absolute tick, then new line
  level `0` or `1`. Ticks are strictly increasing; levels must alternate.
  Ticks and counts are unsigned decimal.
- Blank lines and lines starting with `#` after the header are ignored.
- Playback starts at tick 0 when the cassette motor is on and cassette is
  selected (serial ULA bit 6 = 0). While the motor is off, the playback tick
  holds. At `duration_ticks` the level stays at the last event level and no
  more edges occur.
- Recording (`capture_tape NAME`) writes the same format. It records the
  cassette output comparator level transitions from the most recent motor-on
  edge to the capture point, with ticks relative to that motor-on edge. The
  output capture has `initial_level` equal to the level at motor-on and
  `duration_ticks` equal to the elapsed ticks. If the motor was never
  on, the capture has `initial_level 0`, `duration_ticks 0` and
  `transitions 0`.
- `replay_tape NAME` inserts a capture made earlier in the same scenario.

### 16.1 Waveform generation algorithm

Cassette fixture waveforms are square waves represented by level transitions.
Use this exact integer schedule so builders and tests agree:

- Maintain a rational time accumulator `U` in units of one third of a
  tick, starting at 0, with current level `L = initial_level`.
- For a 1200 Hz half-cycle: `U += 20000`; for a 2400 Hz half-cycle:
  `U += 10000`. Each half-cycle emits one edge at tick `t = (U + 1) / 3`
  (integer division) and toggles `L`.
- A 1200 Hz cycle is two 1200 Hz half-cycles (one edge high, one low).
- A 2400 Hz cycle is two 2400 Hz half-cycles.
- Byte framing is 8N1, LSB first: start bit `0`, eight data bits, stop bit `1`.
- At 1200 baud: bit `0` is one 1200 Hz cycle (2 edges, 20000 each); bit `1`
  is two 2400 Hz cycles (4 edges, 10000 each). This agrees with the Acorn
  cassette signal: 1200 Hz for zero, 2400 Hz for one.

### 16.2 `cassette_1200hz_capture`

- `initial_level 0`.
- 48 cycles of 2400 Hz leader tone (96 edges). Leader is high tone, as on
  a real tape, so a receiver sees only stop-level bits until the byte.
- One 8N1 byte `0x55` at 1200 baud: start `0`, data bits LSB first
  `1,0,1,0,1,0,1,0`, stop `1`. That is 30 more edges.
- Total `transitions 126`, `duration_ticks 460000` (last edge is tick 453333).
- No trailer needed.

### 16.3 `cassette_bad_crc_capture`

Build the waveform from this byte stream with the algorithm above:

1. 1.0 s of 2400 Hz leader tone = 2400 cycles = 4800 edges (no bytes before
   the sync).
2. One block for file name `BAD`:
   - Sync `0x2A`.
   - Header bytes, in order: `42 41 44 00` (`"BAD"` + NUL), load address
     `00 20 00 00` (`&2000`), exec address `00 20 00 00` (`&2000`), block
     number `00 00`, data length `04 00`, flag `80`, next file address
     `00 00 00 00`, then the 2-byte header CRC (big-endian, valid).
   - Data bytes `DE AD BE EF`.
   - Data CRC: compute the valid XMODEM CRC-16 over `DE AD BE EF` and XOR the
     high byte with `0x01` (low byte stays correct). Write the two bytes
     high byte first. This makes the block CRC invalid so MOS reports
     `Data?`.
3. 0.2 s of 2400 Hz trailer tone = 480 cycles = 960 edges.
4. Set `duration_ticks` to the last edge tick plus 10000 ticks (rounded up to
   a whole tick). Set `transitions` to the exact edge count.

MOS reads the block, sees the bad CRC, prints `Data?` and returns to BASIC
without hanging. The capture total length is about 1.45 s, which fits the
scenario timeout of 500 fields (10 s emulated).

### 16.4 `saved` capture in `storage.cassette.save_load_roundtrip`

This capture is produced at run time by `capture_tape saved` after MOS
`SAVE "TAPEDEMO"` records the BASIC program `10 PRINT "TAPE ROUNDTRIP"` and
stops the motor. MOS writes leader before the block and keeps the motor
running after it. It uses the same format and the recording rule above. `replay_tape saved` feeds
it back after a cold reset for `LOAD "TAPEDEMO"` and `LIST`. The original
`master128_system_rom` asset must stay read-only; the runner keeps the capture
in memory until the scenario ends.

## 17. `dfs_blank_80t_disc`

An empty single-sided 80-track Acorn DFS disc: 800 sectors of 256 bytes, all
zero except the catalogue. Sector 0 holds the first eight characters of the
title `BLANK`; sector 1 holds the last four, a file count of 0, boot option 0
and the sector count `&320` in bytes 6 (low two bits) and 7. Scenarios write
to a copy in memory, so the file itself never changes.

## 18. `adfs_blank_l_disc`

An empty ADFS L disc: 2560 sectors of 256 bytes, two sides of 80 tracks of
16 sectors, interleaved track by track. It uses the old map. Sector 0 holds
the free space start list and sector 1 the lengths: one entry, starting at
sector 7 and `&9F9` sectors long. Sector 0 bytes `&FC-&FE` hold the disc size
`&A00`, sector 1 bytes `&FB-&FC` the disc ID `&0100`, byte `&FD` boot option 0
and byte `&FE` the list end pointer 3. Byte `&FF` of each map sector is its
check byte: bytes 254 down to 0 added with end-around carry, starting from
255. The root directory fills sectors 2 to 6. It has sequence number 0, the
`Hugo` marks at the start and end, no entries, the name `$`, parent sector
2 and the title `BLANK`. Names and titles are padded with carriage returns.
Scenarios write to a copy in memory.

## 19. `synthetic_mmb`

A four-disc MMB container, built by `tools/make_mmb.py`: the 512-entry
catalogue (8192 bytes) followed by four 200 KB discs, 827392 bytes in all.
Entry 0 puts discs 0 to 3 in drives 0 to 3. Discs 0 to 3 are titled
`MMBDISC0` to `MMBDISC3`, unlocked, and are single-sided 80-track DFS discs.
Disc 0 holds one file, `$.HELLO`, loaded and executed at `&1900`, 21 bytes
of text. The other discs are empty. The remaining catalogue entries are
unformatted. Scenarios mount a copy in memory.

## 20. Boot discs

Discs for the SHIFT+BREAK boot scenarios. Each holds one file, `!BOOT`, and
a boot option in the catalogue. The disc title is `BOOTDISC`.

`dfs_boot_opt3_80t_disc` and `dfs_boot_opt0_80t_disc` are 80-track DFS discs
whose `$.!BOOT` is the text `PRINT "AUTOBOOT-OK"`; option 3 is `*EXEC !BOOT`
and option 0 does nothing. `dfs_boot_opt2_80t_disc` has option 2 (`*RUN
!BOOT`) and a `!BOOT` that is a routine at `&1900` printing `AUTOBOOT-OK`
through OSASCI.

`adfs_boot_opt3_l_disc` and `adfs_boot_opt0_l_disc` are ADFS L discs as in
section 18 with the same text file in the root directory, from sector 7, and
the boot option in byte `&FD` of the second map sector.

`synthetic_boot_mmb` is laid out as section 19 with the option 3 DFS boot disc
as disc 0.

### 20.1 Track images

`dfs_blank_80t_hfe` is the content of `dfs_blank_80t_disc` as an HFE version 1
file: 80 tracks, one side, FM at 250 kbit/s.

`protected_style_hfe` and `protected_style_fsd` hold the same disc with
`PROTECTED` as the title and a different track 3, as a protection check
reads it. Track 3 has six sectors: numbers 0, 1, 1 (a duplicate), 2 with a
deleted data mark, 3 with a bad data CRC, and 4 with a 512-byte data field
under its ID. Every other track is an ordinary ten-sector track. The FSD file
describes the same sectors with its own error bytes.

## 21. Overclock and contention images

- `synthetic_overclock_rom` (title `SYNTH OVERCLOCK`) counts a RAM loop over
  five vsyncs with a System VIA T1 free run beside it, and prints the loop
  count, the T1 timeouts and the vsyncs.
- `synthetic_elk_overclock_os_rom` is an Electron OS image that counts a RAM
  loop in MODE 6 over five 50 Hz clock interrupts beside the display-end
  interrupts, and prints the loop count, the display-end count and the clock
  count.
- `synthetic_elk_contention_os_rom` is an Electron OS image that counts a
  tight RAM loop over one field in each display mode and prints the counts, so
  the ULA's RAM contention shows up as different numbers.

The Electron images need no BASIC and no keyboard; OSWRCH is vectored to a
routine where the text capture reads the characters.

## 22. Video OS images

These are operating system images that need no keyboard and no other ROM. Each
draws a picture and changes video registers at a chosen line and character, so
a frame hash of a region on either side of the change is known without the
emulator. The scenarios are `video/bbc_*.scn`, `electron/video_*.scn`.

| Image | Picture and change |
| --- | --- |
| `synthetic_bbc_palette_video_os_rom` | MODE 0 style screen of one colour; palette entry 15 changes at line 100 |
| `synthetic_bbc_mode_video_os_rom` | Fill byte `&F0`; the video ULA control register changes at line 128 |
| `synthetic_bbc_rupture_video_os_rom` | Alternate row stripes; the CRTC start address and vertical total change at line 35 and the total again at line 45 |
| `synthetic_bbc_start_video_os_rom` | Alternate row stripes; the CRTC start address changes at line 100 and stays |
| `synthetic_elk_palette_video_os_rom` | One-bit screen; the palette registers change to red at line 150 and back at line 280 |
| `synthetic_elk_mode_video_os_rom` | Fill byte `&F0`; the mode changes to 4 at line 150 and back to 0 at line 280 |

The BBC images time their events from the vertical sync interrupt by a line
timer; the Electron images from the real time clock interrupt at line 100.

## 23. Tape files

`tools/make_tapes.py` builds one tokenised BASIC program, `HELLO`, in the Acorn
cassette filing system block format, so the machine's own OS loads it. Each
file is a logical name `tape_<name>_<ext>`, kind `tape`, under `media/tape/`:

| Files | Format |
| --- | --- |
| `tone_byte.uef`, `tone_byte_gz.uef`, `tone_byte.csw` | One `&55` byte after a leader tone |
| `hello.uef`, `hello_gz.uef`, `hello_300.uef` | UEF, gzipped UEF and 300 baud UEF |
| `hello_v1.csw`, `hello_v2z.csw`, `hello_300.csw` | CSW version 1, version 2 compressed and 300 baud |
| `hello_22k.wav`, `hello_44k.wav`, `hello_8bit.wav`, `hello_inverted.wav`, `hello_quiet.wav`, `hello_dc.wav`, `hello_stereo.wav`, `hello_300.wav` | WAV at 22 and 44 kHz, 8-bit, inverted, quiet, with a DC offset, stereo and 300 baud |

## AMX mouse ROM

`synthetic_amx_rom` (title `SYNTH AMX`, type `&C2`) is a language ROM that
reads an AMX mouse on the user port. It prints `AMX READY`, sets DDRB to input
and PCR so CB1 and CB2 latch on falling edges, then polls IFR. Each CB1 flag
reads PB0 and prints `R` (high) or `L`; each CB2 flag reads PB2 and prints `D`
(high) or `U`. When PB5 to PB7 change it prints `B` and a digit, 1 for the left
button, 2 for the middle and 4 for the right, summed while held.
