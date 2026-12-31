# Third-party notices

## MAME Electron driver

The Electron's ULA register map, palette decode, screen address counter, mode
tables, interrupt timing and keyboard matrix (`src/emulator/electron/elk_ula.c`,
`elk_ula.h`, `elk_keys.h`) follow the MAME Electron driver
(`electron.cpp`, `electron_ula.cpp`) and its Plus 1 and Plus 3 slot devices.
The behaviour and tables follow MAME; the code is written here. MAME's files
are licensed BSD-3-Clause:

> Copyright (c) Wilbert Pol, Nigel Barnes
>
> Redistribution and use in source and binary forms, with or without
> modification, are permitted provided that the following conditions are met:
>
> 1. Redistributions of source code must retain the above copyright notice,
>    this list of conditions and the following disclaimer.
> 2. Redistributions in binary form must reproduce the above copyright
>    notice, this list of conditions and the following disclaimer in the
>    documentation and/or other materials provided with the distribution.
> 3. Neither the name of the copyright holder nor the names of its
>    contributors may be used to endorse or promote products derived from
>    this software without specific prior written permission.
>
> THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "AS
> IS" AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO,
> THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR
> PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT HOLDER OR
> CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL,
> EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO,
> PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR PROFITS;
> OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY,
> WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR
> OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF THIS SOFTWARE, EVEN IF
> ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.

## ROM carrier boards

The bank-switching zones of the PAL carriers (`src/emulator/bbc/bbc_carrier.c`)
were read from MAME's `src/devices/bus/bbc/rom/pal.cpp` (BSD-3-Clause,
https://github.com/mamedev/mame) and checked against each ROM's own dispatcher.
The code is this project's own. The table of known images
(`src/emulator/bbc/bbc_carriers.inc`) holds names, sizes and CRC-32 values from
the MAME `bbc_rom` software list, and no ROM data.

## Inflate

`src/emulator/shared/inflate.c` decodes DEFLATE and gzip for compressed UEF
and CSW tapes, because the bare-metal kernel has no zlib. It is written for
this project, GPLv3 like the rest, and follows the structure of `puff.c` from
zlib by Mark Adler (zlib licence): canonical Huffman tables built from code
lengths, and decoding by counts. No code is copied. Input is untrusted, so
every read is bounds checked and the output is capped.

## qe6502 core

`src/cpu/qe6502/` holds the qe6502 6502 core (github.com/nnqe/qe6502, commit
`7af43cec306de72459e0b71d6587066876afaa3a`), MIT licence, copyright 2025
Nikolay Nedelchev. The licence is in `src/cpu/qe6502/LICENSE` and the local
changes are in its `NOTICE.md`.

## Electron timing notes

The 2 MHz and 1 MHz access rules, the display-end and RTC interrupt positions
and the 250 held lines in mode 3 follow the ElectrEm timing notes as quoted in
the MAME driver. Only the described behaviour is used.

## Open Source Turbo Card

The OSTC's address decode (`&0000` to `&2FFF` served from the board's static
RAM, switch-selected clock stretching) is taken from the card's published
Verilog by G. Colville (ramtop-retro.uk). No code from it is used.

## Slogger Master RAM Board

The three modes and the `&FC7F` mapping bit follow the MAME driver. No Slogger
code or ROM is used.

## Wi-Fi firmware

The Wi-Fi chip's firmware is fetched at card-build time from
RPi-Distro/firmware-nonfree (`tools/wifi_firmware.py`, pinned commit and
SHA-256 sums) and is not part of this repository. It is not free software.
The Cypress files (43430, 43455) and the Synaptics files (43456) are licensed
for binary redistribution only, for use with those vendors' chips, without
modification and with the licence notice kept. The card carries the two
licence texts (`firmware/LICENCE.cypress`, `firmware/LICENCE.synaptics`), cut
from the repository's `debian/copyright`, beside the firmware. The NVRAM
`.txt` files are in part GPL-2 (Linaro and Raspberry Pi).

## Circle Wi-Fi addon and wpa_supplicant

The Wi-Fi link uses Circle's `addon/wlan` and its `hostap` submodule
(rsta2/hostap, a port of wpa_supplicant and hostapd, BSD licensed, copyright
Jouni Malinen and contributors). Every Pi kernel includes them.

The chip driver in `addon/wlan` (`ether4330.c`, `emmc.c` and their headers)
is Plan 9 code. It is in the 9legacy version of Plan 9, mirrored at
`https://github.com/0intro/9legacy` (`sys/src/9/bcm/ether4330.c` and
`emmc.c`, commit `2d5f3e142ab5d86ef7a353050af6bd9a7e9f0a88`), which is under
the MIT licence below. The driver's author confirmed on 2026-12-25 that it is
available on those terms. MIT combines with this project's GPL version 3.
Circle's copies carry its author's porting changes and are part of Circle,
which is GPL version 3 or later. Circle also ships the generic Plan 9 licence
(`addon/wlan/Plan9License`, GPL version 2 or the Lucent Public License)
beside them; the MIT grant above covers the driver files and is the
licence this project relies on for them.

> Copyright 2021 Plan 9 Foundation
>
> Permission is hereby granted, free of charge, to any person obtaining
> a copy of this software and associated documentation files (the
> "Software"), to deal in the Software without restriction, including
> without limitation the rights to use, copy, modify, merge, publish,
> distribute, sublicense, and/or sell copies of the Software, and to
> permit persons to whom the Software is furnished to do so, subject to
> the following conditions:
>
> The above copyright notice and this permission notice shall be
> included in all copies or substantial portions of the Software.
>
> THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND,
> EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF
> MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT.
> IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY
> CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT,
> TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE
> SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.

The card carries this text as `firmware/LICENCE.plan9`
(`tools/licence_plan9.txt`).

## MMFS for the MasterSD

The MasterSD cartridge's SD driver (`MMC_MasterSD.asm`, `top_MSD.asm`) is in
the `dmcoles/MMFS` fork of MMFS. The fork shows no licence file, so none of
its source or any ROM built from it is kept in this repository. With `--with
mastersd-rom` (or the installer's Optional parts page) `tools/make_card.py`
(through `tools/parts.py`) downloads the source archive at commit
`97927fa932bbc93d2c5ec479fda3fbfa87c73b46` from codeload.github.com, checks
SHA-256 `018fc316e4e55ef3d3e3e38e7f87aa06b95e5f5de0f30be9242c555d83a084e7`,
caches it under the user's cache folder, builds the ROM there with BeebAsm and
puts only the ROM on that user's card. `--with-file mastersd-rom=PATH` takes a
ROM built by hand instead. The emulator models the register
interface the driver uses and contains none of its code.

## Z80 simulator (yaze)

`src/cpu/yaze/` holds the Z80 instruction simulator of yaze and yaze-ag
(copyright Frank D. Cringle, and Andreas Gerlich for the memory and MMU
changes), through the copy in hoglet67's PiTubeDirect with J.G. Harston's
fixes (`simz80.c`, `simz80.h`, `mem_mmu.h`). It is licensed GPL version 2 or
later, so it combines with this project's GPL version 3; each file keeps its
own notice. The local changes are listed in `src/cpu/yaze/NOTICE.md`; the
debugger hooks are removed, and the run loop is bounded by `yaze_host.h`. `src/emulator/shared/tube_z80.c` is the Tube
parasite built on it. The simulator keeps its registers in static variables,
so one Z80 second processor exists at a time.

## 6809 simulator (GCC6809)

`src/cpu/mc6809nc/` holds the 6809 simulator of GCC6809 (copyright Arto Salmi,
Joze Fabcic and Brian Dominy), with Neal Crook's changes, through the copy in
hoglet67's PiTubeDirect (`mc6809.c`, `mc6809.h`). It is licensed GPL version 2
or later, so it combines with this project's GPL version 3; each file keeps its
own notice. Changes: the debugger hooks and the diagnostic printing are
removed, and the run loop is bounded by `mc6809_host.h`.
`src/emulator/shared/tube_6809.c` is the Tube parasite built on it. The
simulator keeps its registers in static variables, so one 6809 second
processor exists at a time.

## 80186 simulator

`src/cpu/cpu80186/` holds the soft 80186 of hoglet67's PiTubeDirect
(`cpu80186.c`, `iop80186.c`, `mem80186.c` and their headers): Mike Chambers'
Fake86 (GPL version 2 or later) with Simon R. Ellwood's second-processor
changes. Each file keeps its own notice. Changes: the debugger and the trace
code are removed, addresses wrap at 1 MB, the
RAM and ROM are supplied by the caller, and the run loop is bounded by
`cpu80186_host.h`. `src/emulator/shared/tube_80186.c` is the Tube parasite
built on it. The simulator keeps its registers in static variables, so one
80186 second processor exists at a time. The Master 512 client ROM is not
part of this repository.

## ARM2 simulator

`src/cpu/mame_arm/` holds the ARM2 core of hoglet67's PiTubeDirect (`arm.c`,
`arm.h`), taken from MAME's ARM CPU (Bryan McPhail), licensed BSD-3-Clause with
the notice kept in each file. Changes: the instruction trace and debugger hooks
are removed, `logerror` prints nothing, and the run loop is bounded by
`arm_host.h`. `src/emulator/shared/tube_arm2.c` is the Tube parasite built on
it. The simulator keeps its registers in static variables, so one ARM2 second
processor exists at a time. The ARM client ROM is not part of this repository.

## SCSI host adapter

`src/emulator/shared/bus_scsi.c` models the Acorn SCSI host adapter at `&FC40`
with a BeebSCSI-style target. The register and phase behaviour follows the
adapter models in BeebEm (Jon Welch, Y. Tanaka) and b-em, both GPL version 2
or later; the code is written afresh and shares none of theirs.

## Case pins

The case presets (`src/frontend/bbc_case.c`) use pin numbers and timings read
from the manufacturers' published scripts, fetched 2026-12-29. No code was
copied.

- RetroFlag NESPi+, SUPERPi, MEGAPi, NESPi 4 and GPi Case:
  https://github.com/RetroFlag/retroflag-picase (`README.md`,
  `SafeShutdown.py`, `SafeShutdown_gpi.py`, `install.sh`).
- Geekworm X-C1 and NASPi V2.0: https://github.com/geekworm-com/x-c1
  (`install.sh`, `fan.py`; the 4 s shutdown line and the 200 and 600 ms press
  lengths).
- Argon ONE: https://download.argon40.com/scripts/argononed.py (the button
  pulse widths, 20 to 50 ms, which the preset does not read; the shutdown line
  and the I2C fan are not used).
- Raspberry Pi 5 fan header: the Raspberry Pi 5 datasheet.

## Music 5000

`src/emulator/shared/bus_music5000.c` takes the channel update, the antilog
table and the pan table from the Music 5000 model in Pi1MHz (Darren Izzard,
from his B-Em and Beech models), GPL version 2 or later; the notice stays in
the file. The register store, the replay of register writes against the
output clock and the output stage are written here. It runs at 48 kHz with
every phase increment scaled by 125/128, and has no recording, filter or
second (Music 3000) synth.

## FastSID

`src/audio/fastsid/` holds the FastSID SID model from VICE 3.1 (Teemu Rantanen,
Michael Schwendt, Ettore Perazzoli), GPL version 2 or later, with the
`COPYING` file and each file's notice kept. It comes by way of the Pi1MHz
project, which supplies the small shim headers (`vice.h`, `types.h`, `sound.h`
and the like) in place of the rest of VICE. Changes: the unused-parameter and
fall-through warnings are silenced in `fastsid.c`. `bus_beebsid.c` puts it on
the 1 MHz bus at `&FC20` to `&FC3F` as a 6581 with the filter on, and replays
register writes against the output clock. FastSID keeps its clock in a global,
so one BeebSID exists at a time.

## CPU conformance tests

`make cpu-tests` (part of `make unit`) runs four third-party test sets from
vendored copies and needs no network: Dormann's and Harte's 6502 sets against
the qe6502 core, the Z80 set against yaze and the 8088 set against the 80186
core. `make cpu-full`
fetches the sources and the complete sets with `tools/cpu/fetch.py`, each from
git at a pinned commit into `build/cpu-tests/`, where git's object hashes are
the checksum.

- Klaus Dormann's 6502 and 65C02 functional tests
  (`Klaus2m5/6502_65C02_functional_tests`, commit `7954e2db`), GPL version 3.
  The built images under `test/cpu/dormann/` are vendored (see its
  `NOTICE.md`). `cpu-full` rebuilds the decimal, interrupt and extended
  images from his source with ca65 and runs those. The prebuilt images under
  `test/cpu/klaus2m5/` are a separate copy that the Pi kernel embeds.
- Thomas Harte's single-step tests (`SingleStepTests/65x02`, commit
  `2f6980a2`), MIT, copyright 2022 Tom Harte. Each test gives the registers,
  RAM and bus cycle list of one instruction. `test/cpu/vectors/` holds a few
  tests per undocumented opcode, chosen by `tools/cpu/mkvectors.py`; the
  complete sets are hundreds of megabytes each and are fetched by `cpu-full`.

- The Z80 single-step tests (`SingleStepTests/z80`, commit `ebe1875d`), MIT,
  copyright 2024 SingleStepTests, run against the yaze simulator
  (`src/cpu/yaze`, GPL version 2 or later, see its `NOTICE.md`).
  `test/cpu/vectors/z80.vec` holds two tests of each of the 1604 sequences,
  chosen and converted by `tools/cpu/mkz80.py`; `cpu-full` fetches and
  converts the whole set (about 1.5 GB).

- The 8088 single-step tests (`SingleStepTests/8088`, version 2 JSON, commit
  `d9d99b76`), MIT, copyright 2024 SingleStepTests, run against the 80186
  simulator for the instructions the two parts share.
  `test/cpu/vectors/i8088.vec` holds the most varied tests of each opcode
  file, chosen and converted by `tools/cpu/mk8088.py`; `cpu-full` fetches and
  converts the whole set (about 730 MB compressed).

## Pi clock settings

The Pi clock steps in `tools/make_card.py` follow the firmware options
documented by Raspberry Pi in the `config.txt` page,
https://www.raspberrypi.com/documentation/computers/config_txt.html
(read 2026-12-29): `arm_freq`, `arm_boost`, `over_voltage`,
`over_voltage_delta`, `force_turbo`, `temp_limit` and `temp_soft_limit`. The
stock clocks, the 85 C limit at which the firmware resets clocks and voltage,
the end of an overclock under a weak supply, and the warranty-bit conditions
come from that page. No step uses `force_turbo`. The values chosen are this
project's own and have not been tried on every board.

## VS Code extension build tools

`tools/vscode-debug` depends at run time on `@vscode/debugadapter` and
`@vscode/debugprotocol` (MIT, Microsoft). Its development tools are
`typescript` (Apache-2.0), `@types/node` and `@types/vscode` (MIT) and
`@vscode/vsce` (MIT) with its dependencies, which package the `.vsix`. None of
them is part of the emulator, the kernel or the card; `package-lock.json` pins
the versions and `make vscode-deps` installs them.
