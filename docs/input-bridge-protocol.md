# Universal Input Bridge: USB protocol

The Universal Input Bridge (Board A) is a Pico, Pico 2 or Pico 2 W on a
carrier PCB with a machine-specific keyboard adapter. It is a USB device. The
Raspberry Pi running the emulator is the host. This document specifies the
device, its reports and what the emulator does with each one.

See the [hardware design notes](hardware-design-notes.md) for the boards and
[AHAL](ahal.md) for the management messages that share this link. The frame
format is defined in AHAL section 11 and used unchanged here. Marks: **V**
verified in a primary source or source code, **S** secondary, **U**
unverified. Unmarked statements are design.

## 1. Overview

- A composite USB device: a standard boot-protocol HID keyboard, and a
  vendor-specific interface (class 0xFF).
- The boot keyboard works on any host with no driver. The vendor interface
  carries the Acorn matrix, LED state, Bluetooth sources, Bluetooth audio and
  AHAL management.
- Key state is sent as a full snapshot of the keyboard matrix in the machine's
  own coordinates. A lost report costs nothing, because the next one is
  complete.
- Bluetooth needs a Pico 2 W. Circle has no Bluetooth stack, so the Pico acts
  as the Bluetooth host and forwards wireless keyboards, mice and gamepads over
  USB as tagged sources.
- USB carries input, audio and management only. It never carries bus cycles.

## 2. USB device

### Identity

| Field | Value |
| --- | --- |
| bcdUSB | 0x0200, full speed |
| bDeviceClass, subclass, protocol | 0, 0, 0 (class given per interface) |
| bMaxPacketSize0 | 64 |
| idVendor, idProduct | 0x1209, 0x0001: the pid.codes test pair |
| bcdDevice | Hardware revision |
| iManufacturer, iProduct | Strings; product "Acorn Input Bridge" |
| iSerialNumber | The Pico's 64-bit unique ID as 16 hex digits |

The vendor and product IDs are placeholders for development. A released board
needs its own product ID, for example from pid.codes for open hardware. The
Raspberry Pi vendor ID must not be reused. The unique ID in the serial number
is what AHAL uses for the device `instance` (CRC-16 of it) and to tell two
bridges apart.

### Configuration

One configuration, bus powered, with no remote wakeup: `bmAttributes` 0x80 and
`bMaxPower` 125, which is 250 mA in 2 mA units. Two interfaces and no interface
association.

The figure is the budget in the [hardware design notes](hardware-design-notes.md)
(section 4, power): about 150 mA for a Pico 2 W module with the radio active, up
to about 90 mA for the keyboard and its adapter in the worst case (a BBC keyboard
board) and a few milliamps of logic. It is under the 500 mA that a USB 2.0
port nominally supplies, and under the per-port limits of the supported Pi
boards. The module and radio figures are U until measured, and `bMaxPower` is
set from the measurement. A Pico or Pico 2 build, which has no radio, may declare
less. The firmware reads the adapter identification before it enumerates, so
the value could in future follow the adapter; for now it is fixed.

When the host suspends the bus, the firmware stops scanning, releases the scan
lines, turns the LED lines off and stops the Bluetooth radio, and resumes on
the bus resume. The 5 V keyboard supply is the bus power and is not switched.

| Interface | Class, subclass, protocol | Purpose |
| --- | --- | --- |
| 0 | 3, 1, 1 | HID boot keyboard |
| 1 | 0xFF, 1, 1 | Acorn bridge: matrix, management, Bluetooth, audio |

Interface 0 stays first so that firmware or a BIOS that only looks at the
first interface still finds the boot keyboard.

### Endpoints

| Address | Interface | Type | Max packet | Interval | Use |
| --- | --- | --- | --- | --- | --- |
| 0x81 | 0 | Interrupt IN | 8 | 2 ms | Boot keyboard input report |
| 0x82 | 1 | Interrupt IN | 64 | 1 ms | All device-to-host frames |
| 0x02 | 1 | Bulk OUT | 64 | n/a | Host-to-device frames |
| 0x03 | 1 | Bulk OUT | 64 | n/a | PCM audio stream |

Endpoint 0 carries the standard requests and the boot keyboard's `SET_PROTOCOL`,
`SET_IDLE` and the LED output report (`SET_REPORT`).

Interrupt intervals of 1 ms are honoured by Circle on every board as long as
the build does not define `NO_USB_SOF_INTR` (V: Circle 51.1.1; on the Pi 1 to 3
the interval is otherwise clamped to 20 ms). The build must keep it
undefined.

TinyUSB's vendor descriptor macro and its stock vendor class driver handle a
bulk IN and bulk OUT pair only, and the driver opens that pair with a bulk
type check (V: `usbd_open_edpt_pair`). Interface 1 has an interrupt IN and two
bulk OUT endpoints, so its descriptor is written by hand and an application
class driver (`usbd_app_driver_get_cb`) opens the three endpoints with
`usbd_edpt_open`.

### Boot keyboard descriptor

Interface 0 uses the standard boot keyboard report descriptor (HID 1.11,
appendix B.1): an 8-byte input report (modifier bits, a reserved byte, six key
usages) and a 1-byte output report (LED bits). It starts in report protocol;
Circle sends `SET_PROTOCOL` to boot protocol for class 3, subclass 1,
protocol 1 (V: usbhiddevice.cpp), so the bridge must accept either.

## 3. Transport on the vendor interface

Every frame is exactly one USB packet of at most 64 bytes, so no zero-length
packets are needed and a frame is never split across packets. The header is
the AHAL header (AHAL section 11): version, type, flags, reserved, tag,
length.

- Device to host, endpoint 0x82: input reports, events, responses.
  The device queues frames and sends one per interval. Input reports go before
  responses, and responses before `ROM_DATA`.
- Host to device, endpoint 0x02: commands, requests, LED state.
- PCM, endpoint 0x03: raw samples with no header (section 9).

Message types in use on this device:

| Range | Content |
| --- | --- |
| 0x01 to 0x1F | Fixed-layout reports (this document, sections 5 to 8) |
| 0x20 to 0x44 | AHAL management (AHAL section 11) |
| 0x50 to 0x6F | Bluetooth sources and audio (sections 8 and 9) |
| 0x70 to 0x7F | Diagnostics and configuration (section 10) |

Fixed-layout report types:

| Type | Name | Direction |
| --- | --- | --- |
| 0x01 | `MATRIX_STATE` | Device to host |
| 0x02 | `LED_STATE` | Host to device |
| 0x03 | `SOURCE_KEYBOARD` | Device to host |
| 0x04 | `SOURCE_MOUSE` | Device to host |
| 0x05 | `SOURCE_GAMEPAD` | Device to host |

## 4. The boot keyboard and its mapping

The boot keyboard is a convenience path. The bridge turns each scanned key
into a HID usage and sends 8-byte boot reports. It works on a PC, in firmware,
and on the Pi without the vendor driver.

The mapping is positional, as the emulator's own keyboard map is (V:
`bbc_keymap.c` maps a UK keyboard by key position; F12 is BREAK, End is COPY,
F10 is f0). It is set per keyboard profile in the bridge firmware.

### Electron

The Electron has one SHIFT and one CTRL, which map to the left modifiers.
BREAK is F12. Caps lock and the FCT function key share one key; it maps to
Caps Lock.

Positions are named by the column (address line) and the row (data line) of
the service manual matrix (V). The `Byte` and `Bit` columns give the position
in the matrix report (section 5): bit number `4 x A + D` of a 56-bit field.

| A | Byte, low bit | D0 | D1 | D2 | D3 |
| --- | --- | --- | --- | --- | --- |
| A0 | 0, 0 | Right (0x4F), legend `\` | COPY (0x4D), legend `[` | none | Space (0x2C) |
| A1 | 0, 4 | Left (0x50), legend `^` | Down (0x51), legend `_` | Return (0x28) | Delete (0x2A) |
| A2 | 1, 0 | `-` (0x2D) | Up (0x52), legend `£` | `:` (0x34) | none |
| A3 | 1, 4 | `0` (0x27) | `P` (0x13) | `;` (0x33) | `/` (0x38) |
| A4 | 2, 0 | `9` (0x26) | `O` (0x12) | `L` (0x0F) | `.` (0x37) |
| A5 | 2, 4 | `8` (0x25) | `I` (0x0C) | `K` (0x0E) | `,` (0x36) |
| A6 | 3, 0 | `7` (0x24) | `U` (0x18) | `J` (0x0D) | `M` (0x10) |
| A7 | 3, 4 | `6` (0x23) | `Y` (0x1C) | `H` (0x0B) | `N` (0x11) |
| A8 | 4, 0 | `5` (0x22) | `T` (0x17) | `G` (0x0A) | `B` (0x05) |
| A9 | 4, 4 | `4` (0x21) | `R` (0x15) | `F` (0x09) | `V` (0x19) |
| A10 | 5, 0 | `3` (0x20) | `E` (0x08) | `D` (0x07) | `C` (0x06) |
| A11 | 5, 4 | `2` (0x1F) | `W` (0x1A) | `S` (0x16) | `X` (0x1B) |
| A12 | 6, 0 | `1` (0x1E) | `Q` (0x14) | `A` (0x04) | `Z` (0x1D) |
| A13 | 6, 4 | Escape (0x29) | Caps Lock (0x39) | Left Ctrl (0xE0) | Left Shift (0xE1) |

The matrix is read from the service manual schematic (V). The cursor keys
follow MAME's Electron driver (S: `electron.cpp`, `LINE.0` to `LINE.2`: right
on the `\` key, left on `^`, up on `£`, down on `_`). The schematic's legend
positions for these keys are approximate, so the cursor cells are U until
checked on a keyboard. Other open points, all U: the
printed legends of the shared keys. Where a key shows a cursor or
COPY legend as well as a character, the table gives the usage the boot path
sends (the cursor or COPY one) and the character legend; the character is
then reachable only through the matrix path. Check against the
physical keyboard before firmware is frozen. The position of the `-` and `=`
legends and the `;` and `:` keys are likewise to be checked. The manual counts
56 keys against 54 populated positions in this reading.

### BBC Model B, B+, Master and Master Compact

The profile uses the internal key number (IKN, `row << 4 | column`, V:
beebwiki and the emulator). The bridge inverts the table in `bbc_keymap.c`, so
a key that produces an IKN in the emulator's USB path produces the same IKN
through the bridge. BREAK is F12, COPY is End, f0 is F10.

### Atom

The Atom profile uses the same positional approach; the matrix is from MAME
only (S) and the mapping table is written when an Atom adapter exists.

## 5. Matrix report

`MATRIX_STATE`, type 0x01, device to host. Frame length is 18 bytes plus the
matrix.

| Offset | Size | Field | Meaning |
| --- | --- | --- | --- |
| 0 | 1 | profile | 1 Electron, 2 BBC B or B+, 3 Master, 4 Master Compact, 5 Atom |
| 1 | 1 | flags | Bit 0 BREAK; bit 1 `links_valid`; bit 2 `heartbeat` |
| 2 | 1 | links | The eight start-up links; see below |
| 3 | 1 | reserved | 0 |
| 4 | 2 | seq | Increments per report, wraps at 65536 |
| 6 | 4 | timestamp | Pico microsecond timer, low 32 bits; wraps about every 71 minutes |
| 10 | n | matrix | Profile-specific; a pressed key is a 1 bit |

The payload length must equal 10 plus the profile's matrix length, or the
host rejects the report. `seq` is for ordering and loss counting. `timestamp`
is for jitter diagnostics only: the host differences consecutive values with
32-bit wraparound and never uses it as a clock. Bits not defined in `flags`
are 0 and ignored on receipt.

### Matrix layouts

| Profile | Matrix bytes | Bit position of a key |
| --- | --- | --- |
| 1 Electron | 7 | `4 x A + D`: A is the column (address line 0 to 13) and D the row (data line 0 to 3). Byte `(4A+D) / 8`, bit `(4A+D) mod 8` |
| 2 BBC B, B+ | 16 | Byte `2 x row + column / 8`, bit `column mod 8`, with `row << 4 | column` the IKN |
| 3 Master | 16 | As profile 2; columns 0 to 12 |
| 4 Master Compact | 16 | As profile 3 |
| 5 Atom | 11 | Bytes 0 to 9: row 0 to 9, bits 0 to 5 the columns. Byte 10: bit 0 CTRL, bit 1 SHIFT, bit 2 REPT |

Notes:

- A pressed key is 1 whatever the electrical polarity. The firmware inverts
  the active-low scan.
- The BBC layouts hold the emulator's own `key_matrix[8][16]` as bits. Row is
  0 to 7 (IKN high nibble, the 74LS251 input); column is 0 to 9 on the Model B
  (74LS163 count) and up to 12 on the Master, where columns 10 to 12 hold the
  keypad (S). SHIFT is IKN &00 (byte 0, bit 0), CTRL &01 (byte 0, bit 1), Q &10
  (byte 2, bit 0), ESCAPE &70 (byte 14, bit 0). The two SHIFT keys share one
  cell. The Master matrix table is U.
- BREAK is not in any matrix on the BBC and Electron: it is a separate switch
  and a separate bit.
- The Electron bit positions come from the schematic as drawn (V); the polarity
  the CPU sees through the ULA is U and does not matter here, because the
  bridge reports key identity, not electrical state.

### Start-up links

The BBC Model B keyboard board has eight links, normally open, that MOS reads
at reset as if keys were held down. They are IKN &02 to &09 on row 0. In
`links`, bit 7 is IKN &02 down to bit 0 for IKN &09 (V: beebwiki labelling).
A set bit means the link is fitted (reads as a pressed key). The bridge removes
the cells for &02 to &09 from the matrix and reports them only in `links`.

`links_valid` is set on profile 2 only. The Master and Compact have no
start-up links: configuration is in CMOS RAM, or EEPROM on the Compact (U: no links found in the service manuals read). On every other profile
`links` is 0 and `links_valid` is 0. The meaning of each link, and whether the
B+ has them, are U.

### Snapshot rules

- The bridge scans at about 1 kHz (design target, measured later).
- A key change is accepted at the first scan that sees it and the cell is then
  held for 5 ms before another change is accepted (eager debounce, U: tune on
  the real switches). This gives the lowest press latency and rejects bounce.
- A snapshot goes out when the debounced state changes, but no more often than
  once per millisecond; changes inside that millisecond are folded into one
  report.
- A heartbeat snapshot goes out every 100 ms with `heartbeat` set, whether or
  not anything changed.
- A snapshot goes out as soon as the host sends `HELLO` or the interface
  becomes configured, so the host starts from the true state.
- BREAK follows the same rules. The bit is set while the switch is held.
- The matrix is the raw scanned state. Where a keyboard has no diodes the
  ghosting the real machine would show is not removed.

## 6. LED report

`LED_STATE`, type 0x02, host to device, 4 bytes.

| Offset | Size | Field | Meaning |
| --- | --- | --- | --- |
| 0 | 1 | profile | Profile of the emulated machine |
| 1 | 1 | leds | Bit 0 caps lock; bit 1 shift lock; bit 2 cassette motor |
| 2 | 2 | reserved | 0 |

The host sends it on every change of an LED line and with every keepalive, so
a re-plugged bridge shows the right state. A set bit means lit. The adapter
and firmware decide the electrical drive; the emulator sends the logical
state only, which keeps the unverified LED polarity out of the protocol.

On the BBC the caps lock and shift lock LEDs come from the System VIA's
addressable latch and the cassette indicator from the motor relay state (V for
the signals, U for polarity). The Electron has only the caps lock LED (V:
service manual pin 2). Bits that the profile has no LED for are ignored.

The boot keyboard's own LED output report is honoured only when no
`LED_STATE` has arrived for three seconds, so a PC or firmware host drives the
caps LED without conflict.
