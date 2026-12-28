# Universal Input Bridge: USB protocol

Status: design, not built. Nothing in the emulator or the tools implements the input bridge protocol yet.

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
`bbc_keymap.c` maps a UK keyboard by key position; F12 and Pause are BREAK, End is COPY,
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

The profile uses the internal key number (IKN, `row * 16 + column`, V:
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
| 2 BBC B, B+ | 16 | Byte `2 x row + column / 8`, bit `column mod 8`, with `row * 16 + column` the IKN |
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

## 7. What the Pi does with the reports

### Binding

When the Circle driver sees interface 1 it starts the bridge service: it sends
`HELLO`, reads the device's capabilities, and starts a receive loop that
re-queues the interrupt IN request from its completion handler. Frames to the
device are queued from a ring and sent from the USB context. The emulation
loop never calls a blocking USB function.

### Keyboard

- A key is down while any keyboard source holds it (AHAL section 3). Each
  source, the bridge matrix and each USB or Bluetooth keyboard, keeps its own
  held set and the emulator's key function sees the union, so releasing a key
  on one source does not lift the same key held on another.
- The profile in a `MATRIX_STATE` must belong to the emulated machine's family
  (Electron 1; Model B and B+ 2; Master 3; Compact 4; Atom 5). If it does not,
  the report is ignored, the log says why, and the boot keyboard path stays in
  use.
- When it matches, the host sends `SET_CONFIG` to turn the boot keyboard
  reports off, so a key is not delivered twice. If the host stops talking, the
  device turns boot reports back on after three seconds.
- Each snapshot is compared with the last. For every changed cell the host
  calls the emulator's key function with the IKN and the new state; the
  existing key queue keeps a release at least two keyboard scans after the
  press, as MOS needs (V). An older snapshot (by `seq`, signed 16-bit
  comparison) is dropped.
- The BREAK bit is a BREAK source like USB F12 and Pause. While it is set
  the machine stands still; clearing it within 2 s does the BREAK reset, and
  holding it for 2 s opens the menu (or closes it) with no reset. This is how
  a real keyboard, which has no F11, reaches the menu. Alt+M does the same
  on a USB keyboard and needs no bridge support.
- `links` are written into IKN &02 to &09 of row 0 and held, without raising
  the keyboard interrupt, as for SHIFT and CTRL on that row (U).
- On a profile 1 snapshot the emulator maps cells into the Electron matrix. A
  profile 5 snapshot is ignored until an Atom model exists, and the bridge's
  boot keyboard path is the only route.
- Emulator LED lines are written to `LED_STATE`.
- With two bridges attached each is a separate source, told apart by the
  unique ID in the USB serial number. Both feed the union above, both receive
  `LED_STATE`, and only the one the user selected is used for Bluetooth
  pairing and audio. `BREAK` from either bridge is a BREAK. Two bridges with
  the same profile are allowed; the menu lists both.

### Mouse and analogue

Mouse sources (section 8) feed the virtual AMX on the user port that the
configuration assigns to `mouse` (AHAL section 3). A mouse report adds to the
accumulated X and Y and sets the button state. The AMX backend turns the
accumulated motion into quadrature on CB1/PB0 (X) and CB2/PB2 (Y), with the
buttons on PB5 to PB7 active low, on the BBC AMX wiring (S); the Compact and
Master 512 wiring moves the directions to PB3 and PB4 and the buttons to PB0
to PB2. Gamepad sources feed the analogue port: stick axes as ADC channels,
buttons as the fire buttons.

### Loss and recovery

See section 12.

## 8. Bluetooth sources

Requires a Pico 2 W. The Pico is the Bluetooth host (BTstack, classic HID and
BLE HID over GATT, V: `hid_host_demo` and `hog_host_demo`). It pairs wireless
keyboards, mice and gamepads and forwards them as separate sources. It does
not present itself as a Bluetooth device to anything. The wired keyboard is
proved first; this section is an optional, later part of the same protocol.

### Source identity

Each bonded device is a source with a `source_id` (1 to 8) assigned by the
Pico and kept with the bond, and a kind: 1 keyboard, 2 mouse, 3 gamepad.
Every source report carries both, so the host can tell a Bluetooth keyboard
from the wired matrix and from a second Bluetooth keyboard.

### Source reports

All three are device to host on endpoint 0x82. Common header after the frame
header:

| Offset | Size | Field | Meaning |
| --- | --- | --- | --- |
| 0 | 1 | source_id | 1 to 8 |
| 1 | 1 | kind | 1, 2 or 3 |
| 2 | 1 | flags | Bit 0 `heartbeat` |
| 3 | 1 | reserved | 0 |
| 4 | 4 | timestamp | Pico microsecond timer, low 32 bits |

`SOURCE_KEYBOARD` (0x03) adds the 8-byte boot report as received: modifiers,
reserved, six key usages. It is a full state, sent on change and every 100 ms
while any key is down. The host feeds it to the same function as a USB boot
report (V: `bbc_keymap_usb_report` diffs successive reports), with the source
as the key owner.

`SOURCE_MOUSE` (0x04) adds:

| Offset | Size | Field |
| --- | --- | --- |
| 8 | 1 | buttons, bit 0 left, bit 1 right, bit 2 middle |
| 9 | 1 | wheel, signed |
| 10 | 2 | dx, signed, counts since the last report |
| 12 | 2 | dy, signed, counts since the last report |

Motion is accumulated on the Pico, clamped to the 16-bit range, and sent at
most once per millisecond. A heartbeat is sent only while a button is held.

`SOURCE_GAMEPAD` (0x05) adds:

| Offset | Size | Field |
| --- | --- | --- |
| 8 | 2 | buttons, bit n is button n |
| 10 | 1 | hat: 0 centred, 1 up, then clockwise to 8 up-left |
| 11 | 1 | reserved |
| 12 | 4 | axes, signed 8-bit: left X, left Y, right X, right Y |
| 16 | 2 | triggers, unsigned 8-bit: left, right |

The Pico normalises each device's HID report with BTstack's descriptor
parser. A device whose descriptor it cannot normalise is refused at pairing
with `NOT_SUPPORTED`. How many real gamepads that excludes is U.

### Pairing and bonds

Pairing is started from the F11 menu over the management channel, or by a
button on the bridge. Bonds (classic link keys and LE bonds) are kept in the
Pico's flash and survive power cycles (V: BTstack's default storage). The Pico
reconnects bonded devices on its own.

| Type | Name | Direction | Payload TLVs |
| --- | --- | --- | --- |
| 0x50 | `BT_SCAN` | Request | `bt_duration` (seconds, default 30, 0 stops), `bt_kind` filter |
| 0x51 | `BT_FOUND` | Event | `bt_addr`, `bt_name`, `bt_kind`, `bt_rssi` |
| 0x52 | `BT_PAIR` | Request | `bt_addr` |
| 0x53 | `BT_STATE` | Event | `bt_addr`, `source_id`, `bt_state`, `bt_reason` |
| 0x54 | `BT_FORGET` | Request | `source_id` |
| 0x55 | `BT_LIST` | Request | optional `cursor`; the response carries one bonded source per frame (`source_id`, `bt_addr`, `bt_name`, `bt_kind`) and `more` |
| 0x56 | `BT_PASSKEY` | Event | `bt_addr`, `bt_passkey` |

`BT_STATE` carries `bt_state` 1 pairing, 2 bonded, 3 connected, 4
disconnected, 5 failed. Keyboards that need a passkey get a `BT_PASSKEY` event;
the menu shows the number and the user types it on the keyboard. Devices that
pair without a passkey (most mice and gamepads) need no display. The button
opens a 30 second window and pairs the first HID device found in pairing mode;
without a Pi attached it can pair only passkey-free devices.

TLV types for this section and the next (extending the AHAL table):

| Type | Name | Value |
| --- | --- | --- |
| 0x70 | `bt_addr` | 6 address bytes, 1 address type |
| 0x71 | `bt_name` | UTF-8, at most 32 bytes |
| 0x72 | `bt_kind` | u8: 1 keyboard, 2 mouse, 3 gamepad, 4 audio sink |
| 0x73 | `source_id` | u8 |
| 0x74 | `bt_state` | u8 |
| 0x75 | `bt_reason` | u16, a Bluetooth status code |
| 0x76 | `bt_rssi` | i8 |
| 0x77 | `bt_passkey` | u32, six digits |
| 0x78 | `bt_duration` | u8 seconds |

### Resources

BTstack's stock configuration allows two HCI connections and one HID host
connection (V). A keyboard, a mouse, a gamepad and a speaker need more, so the
firmware raises `MAX_NR_HCI_CONNECTIONS`, `MAX_NR_HID_HOST_CONNECTIONS` and
the link key and LE bond counts. The RAM cost at the raised limits is U; the
Pico 2 W has 520 KB. The radio uses RP2350 GPIO 23, 24, 25 and 29 and one PIO
state machine (V: `pico2_w.h`, `cyw43_bus_pio_spi.c`). None of the four is on
the module's header, so the carrier PCB has nothing to reserve and the firmware
profiles in section 14 never name them; GPIO 29 also carries the VSYS monitor,
which the firmware reads only through the radio driver's call.

### Licence

The bridge firmware is MIT licensed. It links BTstack as shipped in the Pico
SDK, which Raspberry Pi licenses to purchasers of the Pico W, Pico WH, Pico 2 W,
Pico 2 WH and RM2, for use in those products and in products built on them,
under `LICENSE.RP` (V: pico-sdk). That licence is
non-sublicensable, so the MIT licence covers the bridge's own code and BTstack
stays under `LICENSE.RP`. A build for another board needs BlueKitchen's terms,
so the Pico and Pico 2 builds have no Bluetooth. The GPLv3 emulator never
contains BTstack: it sees only this USB protocol. The three conditions are in
the hardware design notes, section 9.

## 9. Bluetooth audio out

Optional, Pico 2 W only. The Pico is an A2DP source (V: `a2dp_source_demo`,
SBC through BTstack's bundled encoder) and plays the emulator's sound on
Bluetooth speakers or headphones. HDMI sound stays the default. A2DP adds
about 100 to 250 ms (S: quoted end-to-end figures for SBC),
so sound lags the picture in games. The menu says so.

The Pi sends PCM to the Pico over the vendor interface. This works on every
supported board; Circle's USB audio class driver is built for the Pi 4 only
(V: factory guard `RASPPI >= 4`; Pi 5 untested).

### PCM stream

| Property | Value |
| --- | --- |
| Endpoint | 0x03, bulk OUT |
| Sample rate | 48000 Hz |
| Format | Signed 16-bit little-endian, stereo, interleaved L then R |
| Framing | None. A stream of 4-byte sample frames; packets of 64 bytes carry 16 |
| Rate | 192 000 bytes/s, 192 bytes per 1 ms USB frame, 3840 bytes per 20 ms field |

An interrupt endpoint tops out at 64 bytes per millisecond, so a bulk
endpoint carries the stream. 192 B/ms is about 13 % of full-speed bandwidth.

48 kHz is one of the two rates every A2DP sink must support (V: the demo
advertises 44.1 and 48 kHz), so no resampling is needed on the Pico.

### Control

| Type | Name | Direction | Payload TLVs |
| --- | --- | --- | --- |
| 0x60 | `AUDIO_SCAN` | Request | `bt_duration` |
| 0x61 | `AUDIO_FOUND` | Event | `bt_addr`, `bt_name` |
| 0x62 | `AUDIO_CONNECT` | Request | `bt_addr`; pairs first if needed |
| 0x63 | `AUDIO_DISCONNECT` | Request | none |
| 0x64 | `AUDIO_START` | Request | `audio_format`, `audio_target` |
| 0x65 | `AUDIO_STOP` | Request | none |
| 0x66 | `AUDIO_STATUS` | Event | `audio_state`, `audio_fill`, `audio_underruns`, `audio_overruns`, `audio_codec` |

| Type | Name | Value |
| --- | --- | --- |
| 0x52 | `audio_format` | u32 rate, u8 channels, u8 bits; only 48000, 2, 16 in version 1 |
| 0x53 | `audio_target` | u16 buffer target in milliseconds, default 40 |
| 0x54 | `audio_state` | u8: 0 idle, 1 connecting, 2 connected, 3 streaming, 4 failed |
| 0x55 | `audio_fill` | u32 bytes in the ring buffer |
| 0x56 | `audio_underruns` | u16 |
| 0x57 | `audio_overruns` | u16 |
| 0x58 | `audio_codec` | u8: 1 SBC |

`AUDIO_STATUS` is sent every 100 ms while streaming and on any state change.

### Buffering, flow control and underruns

- The Pico keeps a 16 KiB ring buffer, about 85 ms. It starts the A2DP
  stream when the fill reaches the target (40 ms, 7680 bytes) and holds the
  fill near it.
- The A2DP clock is the sink's pace and the Pi's clock is the vertical
  sync, so they drift. The Pico removes or repeats one sample frame to pull
  the fill back toward the target, at most once per 20 ms.
- Underrun: the Pico plays silence for the missing samples, never stale ones,
  then refills to the target before resuming. It counts the event in
  `audio_underruns`.
- Overrun: the Pico stops accepting packets (bulk NAK) when fewer than 64
  bytes are free and counts the event in `audio_overruns`.
- The Pi never waits on this endpoint. It submits each field's 3840 bytes as
  asynchronous transfers from the audio task. If the previous field's
  transfers have not completed when the next is ready, the new field is
  dropped and counted, so the emulation loop keeps its 50 Hz.
- After a stop, the Pico discards packets until the next `AUDIO_START`.

### Selecting the output

`audio_out = hdmi | bluetooth` would be read from `acorn.ini`, with an "Audio
output" row in the F11 menu, with the sink chosen from the list that `AUDIO_SCAN` builds. The row
marks Bluetooth as high latency. The change is in the immediate class (AHAL
section 6). HDMI audio remains the pacing source for the emulator; when
Bluetooth is selected the same samples are copied to the bridge and HDMI is
muted. If the sink disconnects the Pi returns to HDMI and logs it.

### Cost of sharing the radio

The CYW43439 has one radio. A2DP streams roughly 330 to 350 kbit/s of SBC
(bitpool 53) while the HID host holds links at 7.5 to 15 ms intervals. The
controller schedules both, so a HID report can wait behind an A2DP packet and
HID latency may rise and become less regular. No source documents the
combination on this chip (U), and BTstack's cyw43 transport shares one SPI bus
for all traffic. Mitigations in the design: audio is off unless chosen;
the firmware prefers 7.5 ms intervals with no peripheral latency for LE HID;
SBC encoding runs on the second core, away from USB and BTstack; the bridge
reports HID report jitter in its diagnostics. The Pico 2 W is the only
supported module for audio; the SBC cost on the RP2040 is unmeasured (U).

## 10. Diagnostics and configuration

| Type | Name | Request | Response |
| --- | --- | --- | --- |
| 0x70 | `GET_DIAG` | optional `cursor` | up to seven `diag` entries per frame, and `more` |
| 0x71 | `CLEAR_DIAG` | none | none |
| 0x72 | `GET_CONFIG` | optional key list | `cfg` entries |
| 0x73 | `SET_CONFIG` | `cfg` entries | `cfg` entries as applied |
| 0x74 | `SAVE_CONFIG` | none | none |
| 0x75 | `REBOOT` | `reboot_mode`, `user_action` | none, then the device resets |

| Type | Name | Value |
| --- | --- | --- |
| 0x63 | `cfg` | u8 key, value bytes |
| 0x64 | `diag` | u8 counter, u32 value |
| 0x65 | `reboot_mode` | u8: 0 restart, 1 USB boot loader |

Configuration keys:

| Key | Name | Type | Default |
| --- | --- | --- | --- |
| 1 | `profile` | u8, the keyboard profile | From the adapter ID, else 1 |
| 2 | `scan_hz` | u16 | 1000 |
| 3 | `lockout_ms` | u8 | 5 |
| 4 | `heartbeat_ms` | u16 | 100 |
| 5 | `boot_keyboard` | u8: 0 off, 1 on | 1 |
| 6 | `bt_enable` | u8 | 0 |
| 7 | `bt_button` | u8: 0 off, 1 pair | 1 |

List responses page as in AHAL section 11: `more` and `cursor`, with the
cursor counting entries already received.

Counters: 1 scans, 2 reports sent, 3 reports dropped at the USB layer, 4
longest scan in microseconds, 5 `HELLO` count, 6 frame errors, 7 Bluetooth
reports per source group, 8 Bluetooth disconnects, 9 HID report jitter
maximum in microseconds, 10 audio underruns, 11 audio overruns. `SET_CONFIG`
changes apply at once and persist only after `SAVE_CONFIG`.

## 11. Timing and latency

| Path | Contribution | Typical total |
| --- | --- | --- |
| Wired matrix | Scan 1 ms, eager debounce 0, USB interval 1 ms, Circle completion | 2 to 3 ms |
| Bluetooth HID | Connection interval 7.5 to 15 ms (S), BTstack timer variance (S), USB 1 ms | 10 to 20 ms |
| Boot keyboard | Scan 1 ms, USB interval 2 ms | 3 to 4 ms |
| Bluetooth audio | Buffer 40 ms, SBC frame 2.7 ms, A2DP and sink 100 to 250 ms | 150 to 300 ms |

The emulator runs a field every 20 ms and the machine's own keyboard scan is
100 Hz, so input latency of a few milliseconds is invisible to the emulated
software. Bluetooth latency of 10 to 20 ms is within one field. The wired
interface is the reference: about 1 ms against Bluetooth's 7.5 to 15 ms.
Figures marked S come from specifications and reference designs, not from
measurements on this device.

## 12. Error handling

- Lost reports. `seq` gaps are counted for diagnostics only. The next
  snapshot is complete, so nothing is repaired.
- Out of order. A snapshot older than the last by signed 16-bit `seq`
  comparison is dropped.
- Silence. No `MATRIX_STATE` for 300 ms (three heartbeats) releases every
  key from that source, shows "bridge silent" in the menu and logs it. The
  next snapshot restores normal operation.
- Device reset. After a reset the device sends a snapshot at the next
  `HELLO`; `seq` restarts and the host accepts the drop because a `HELLO`
  intervened. The host re-sends the LED state and the configuration it holds.
- USB disconnect. All keys from the bridge are released, Bluetooth sources
  are dropped, and `keyboard.0` falls back to the next
  provider at the next field boundary (AHAL section 6). A transfer in flight
  completes with an error and is not retried: the host drops queued frames,
  discards a partial `READ_ROM`, counts the PCM of the field in progress as
  dropped, and cancels the audio route. On re-attach the host starts again
  from `HELLO`; a Bluetooth sink must be connected again with `AUDIO_CONNECT`
  and `AUDIO_START`.
- Bluetooth source loss. A `BT_STATE` disconnect releases that source's
  keys, buttons and motion. Reconnection is automatic.
- Bad frames. Version, length and unknown-field handling follow AHAL
  section 11. A malformed fixed-layout report is discarded and counted.
- No driver. If the host never binds interface 1, the device behaves as a
  plain boot keyboard.
- Watchdog. The device re-enables boot reports and isolates any physical
  providers after three seconds without any frame from the host.

## 13. The Circle patch

Circle 51.1.1 never offers a vendor-class interface to its device factory:
`CUSBFunction::GetInterfaceName` returns "unknown" for class 0xFF and the
factory is then not called (V: `lib/usb/usbfunction.cpp`). The vendor name
path (`ven<vid>-<pid>`) is tried for function 0 only, so it cannot bind
interface 1. The patch, to be added to `tools/circle-patches/`, has three parts:

1. In `GetInterfaceName`, drop the `!= 0xFF` condition so class 0xFF gives
   `int<class>-<sub>-<proto>`. For this device the name is `intff-1-1`. Existing
   vendor devices (CH341, CP210x, PL2303, FT231X, SMSC951x, LAN7800) match on
   their `ven` name first and are unaffected; other 0xFF interfaces now reach
   the factory, find no entry and log the same "not supported".
2. In `CUSBDeviceFactory::GetDevice`, add `intff-1-1` returning a new
   `CUSBAcornBridgeDevice`, at the "new devices follow" comment.
3. Add `CUSBAcornBridgeDevice`, a `CUSBFunction` subclass. `Initialize` walks
   the endpoint descriptors, creates `CUSBEndpoint` objects for 0x82, 0x02 and
   0x03 as `usbhiddevice.cpp` and `usbprinter.cpp` do, and calls `Configure`.
   The receive path is a `CUSBRequest` on 0x82 with a completion handler that
   re-queues itself (as `CUSBHIDDevice::StartRequest`). Sending also uses
   `CUSBRequest` objects with `SubmitAsyncRequest` on 0x02 and 0x03; the
   blocking `Transfer` call is not used, because it waits on the scheduler and
   cannot run from the emulation core or a completion handler. Buffers are
   `DMA_BUFFER`. The class exposes a frame callback and a post function. The
   post function copies a frame into a ring and returns; the completion handler
   of the previous request submits the next one, so the emulation core never
   blocks.

The alternative of making the vendor interface interface 0 and using the `ven`
name is rejected: a boot keyboard that is not interface 0 may not be found by
firmware. The keyboard interface binds to the existing `CUSBKeyboardDevice`
without change.

The build must not define `NO_USB_SOF_INTR`. Whether Circle accepts an
interrupt OUT or isochronous endpoint is not needed: the design uses interrupt
IN and bulk OUT only.

## 14. Hardware interface

The GPIO each profile uses. The allocation is the one in the hardware design
notes (section 4, pin allocation) and the electrical detail of every line is
there. All pins on the module's header are 3.3 V logic.

| Function | GPIO | Electron | BBC B, B+ | Master, Compact | Atom |
| --- | --- | --- | --- | --- | --- |
| Scan data, shift and latch clocks, enable | 2 to 5 | S0 to S13 (A0 to A13) | S0 to S6 (PA0 to PA6), S7 enable | S0 to S14 (C0 to C14) | S0 to S9 (rows) |
| Sense data, clock, load | 6 to 8 | R0 to R3 (D0 to D3) | R0 (PA7), R1 (key pressed, CA2) | R0 to R7 | R0 to R5 columns, R6 CTRL, R7 SHIFT |
| LED0 | 9 | Caps lock | Caps lock | Caps lock | |
| LED1 | 10 | | Shift lock | Shift lock | |
| LED2 | 11 | | Cassette motor | Power | |
| LED3 | 12 | | | | |
| BREAK | 13 | BREAK | BREAK | BREAK (Master) | BREAK |
| Adapter ID I2C | 14, 15 | Yes | Yes | Yes | Yes |
| AUX0 | 16 | | 1 MHz clock | | |
| AUX1 | 17 | | | | REPT |
| Pair button | 18 | Pico 2 W | Pico 2 W | Pico 2 W | Pico 2 W |
| Status LED | 19 | Yes | Yes | Yes | Yes |
| UART debug | 0, 1 | Yes | Yes | Yes | Yes |
| Joystick ADC | 26 to 28 | Later | Later | Later | Later |

Notes:

- GPIO 23, 24, 25 and 29 are not on the header and are not used by any profile.
  On a Pico 2 W they are the radio (V: `pico2_w.h`): GPIO 23 power on, 24 data
  and interrupt, 25 chip select, 29 clock.
- The scan and sense lines go through the shift registers, so the firmware
  clocks them with a PIO program. The Pico 2 W radio driver uses one other PIO
  state machine.
- On the Master profile LED2 is the POWER LED. There is no report bit for it:
  the firmware lights it while the host keeps the link alive.
- The BBC start-up links come from the `links` byte of the matrix report. They
  are set from configuration, or from a DIP switch on the adapter that the
  firmware reads at start-up (U: which, to be decided with the BBC adapter).
- The adapter identification EEPROM names the profile. The `profile` key in
  section 10 overrides it for testing; a profile that does not match the
  EEPROM is refused with a diagnostic counter.
- The firmware chooses `bMaxPower` as in section 2. It never drives a GPIO to
  5 V; every 5 V line is on a buffer or FET on the carrier or adapter.

## 15. To verify on real hardware before the firmware is frozen

- The Electron connector pinout, pin order A0 to A4 on pins 18 to 22, diode
  orientation, pull-ups and caps LED drive, on the physical cable.
- The printed legends of the Electron's shared keys, the `-` `=` and `;` `:`
  positions, and the 54 against 56 key count.
- The Electron matrix polarity as MOS reads it, if the emulator is to match
  MOS table by table.
- BBC link bit meanings, fitted polarity and whether the B+ has the links.
- BBC LED polarity and the Master matrix table.
- That Circle binds `intff-1-1` on a Pi 3B+, 4, 5 and 500, and holds a 1 ms
  interval on each.
- The `bMaxPower` figure with the radio and an adapter attached, and the BBC
  keyboard board's supply current.
- The firmware's PIO use for the scan and the sense shift registers alongside
  the radio driver's state machine.
- The Electron sense-line margin through the keyboard diode at the 3.3 V input
  threshold (hardware design notes, section 11).
- Eager debounce lockout on real switches.
- Bluetooth: BTstack RAM at the raised connection limits; how many gamepads'
  descriptors the normaliser accepts; HID latency with and without A2DP
  streaming; SBC encode load at 48 kHz on the RP2350 second core.
- Whether a Bluetooth keyboard passkey flow works with the menu display.
- The audio ring buffer target against real sinks, and the drift correction.
