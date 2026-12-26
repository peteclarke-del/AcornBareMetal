# Hardware design notes

Status: design, not built. Nothing in the emulator or the tools implements these notes yet.

Design notes for the hardware around the emulator: an input bridge for
original Acorn keyboards that also hosts Bluetooth, a video adapter for 15 kHz
RGB monitors, and, later, an expansion bridge for real Acorn peripherals. This
is a design document. It is not a schematic, a production pinout or a firmware
release. Protocol detail is in two specifications:

- [AHAL](ahal.md): the resource and provider model, the resolver, and the
  management protocol.
- [Input bridge protocol](input-bridge-protocol.md): the USB device, its
  reports, and what the emulator does with them.

Marks used here and in the two specifications: **V** read in a primary source
(datasheet, service manual, application note, official Raspberry Pi
documentation or SDK source), **D** derived from V facts by arithmetic or
reasoning shown in the text, **U** unverified. Unmarked statements are design
intent. Every U item is collected in section 12, the list to measure or read
before any PCB is made. Pin tables for the Acorn machines come from scanned
manuals and are not manufacturing data.

## 1. Vision and scope

The emulator runs a family of Acorn 8-bit machines on a Raspberry Pi. Today it
emulates the BBC Model B, B+ and Master 128. The Electron is being added now,
with its expansions: Plus 1, Plus 3, Advanced Plus 5 (AP5), the Slogger Master
RAM Board and the Open Source Turbo Card (OSTC). The Master Compact and Atom
follow. A "super Electron" beyond the original hardware is pinned for later and
is not designed here.

The Pi can sit inside an original case and use the original keyboard and
expansion hardware. The principle:

> The emulator provides a complete virtual Acorn machine. Physical hardware is
> discovered and, where technically possible, takes ownership of individual
> devices, ROM slots, memory regions and peripheral interfaces.

Target uses:

- A fully emulated machine with a USB or Bluetooth keyboard and mouse.
- A Pi in an original Electron, BBC Model B or other case, using the original
  keyboard.
- Video on a 15 kHz RGB monitor or television as on the original machines.
- An emulated base machine with real expansion hardware attached.
- Physical ROM cartridges and expansion ROMs taking precedence over virtual
  equivalents, with virtual peripherals filling the gaps.
- Any mixture of physical and virtual, chosen per device or per resource.

Supported Pi boards are the 3B+, 4, 5 and 500, and the 500+ (Pi 5 and Pi 500
class boards are all required). The test boards are a Pi 4 and a Pi 500. There
is no serial lead, so diagnostics go to a file on the SD card and to the
screen. HDMI to an MSI PRO MP2412 is the standard output; 15 kHz RGB is an
addition (section 8).

## 2. Architecture and terms

```text
+--------------------------------------------------------------+
| Raspberry Pi: bare-metal emulator                            |
|                                                              |
|  CPU, video, sound, MOS, memory, timing                      |
|  AHAL: inventory, resolver, ownership, configuration         |
|  USB host (Circle)                                           |
+----+----------------+---------------------+-----------------+
     | USB            | GPIO header         | GPIO header
     |                | (DPI video)         | (live bus, later)
+----v-----------+ +--v-----------+ +-------v------------------+
| Board A        | | Board C      | | Board B                  |
| Input bridge   | | Video output | | Expansion bridge         |
| Pico / 2 / 2 W | | adapter      | | level shifters, CPLD,    |
| keyboard       | | DIN-6 TTL    | | management Pico          |
| adapter,       | | or SCART     | | machine adapters         |
| Bluetooth      | |              | |                          |
+----------------+ +--------------+ +--------------------------+
```

AHAL is software inside the emulator. It is not a layer on the USB link. It
models the machine's resources (ROM slots, sideways RAM banks, address ranges,
user ports, the 1 MHz bus pages, the Tube, the analogue and printer ports,
serial, disc drives, keyboard, mouse, the Pi's GPIO header) and the providers
that can supply each one: a virtual implementation inside the emulator, or a
physical device behind a controller. The USB link carries HID and management
traffic only. It never carries bus cycles.

Terms used in all three documents:

| Term | Meaning |
| --- | --- |
| Board A | The universal input bridge: a Pico module, a carrier PCB and the standard adapter connector. A USB device |
| Machine adapter | A small PCB or cable for one machine's keyboard connector, plugged into Board A's standard adapter connector |
| Board B | The universal expansion bridge: level shifters and a CPLD or FPGA on the Pi's GPIO, with a management Pico on USB. Later |
| Board C | The video output adapter: a 15 kHz RGB board on the Pi's GPIO header |
| Profile | A keyboard layout and scan method: Electron, BBC B, Master, Master Compact, Atom |
| Controller | A device on the management link: Board A or Board B |

Responsibilities:

- Emulator on the Pi. Runs the machine and AHAL, acts as USB host, applies the
  resolver's decisions, drives the video output, owns the audio output choice.
- Board A. Scans an original keyboard through a machine adapter, appears as a
  USB device, hosts Bluetooth keyboards, mice and gamepads, and optionally
  plays the emulator's sound on Bluetooth speakers.
- Board B. Discovers and, where safe, takes part in physical expansion
  hardware. Management over USB; live bus work over the Pi's own GPIO
  (sections 6 and 7).
- Board C. Turns the Pi's DPI output into the signals a 15 kHz monitor or
  television expects (section 8).
- Machine adapters. Carry the signal conditioning, level translation and
  connectors for one machine. Original cables and connectors are kept where
  practical, and nothing is soldered to an original board.

## 3. The Pico modules

Board A takes a Pico, a Pico 2 or a Pico 2 W in one 2 by 20 socket or one set
of castellated pads. Sources: the three Raspberry Pi datasheets and the
pico-sdk board headers `pico.h`, `pico2.h` and `pico2_w.h`.

### Compatibility

All three are 21 mm by 51 mm, 1 mm thick, with 40 pins at 2.54 mm pitch, a
micro-USB B connector overhanging one end and a 3-pin SWD header on the other
(V). All three bring out the same 26 GPIOs: GP0 to GP22 and GP26 to GP28. GPIO
23, 24, 25 and 29 are internal on every board (V). The pin order is the same
on all three, with pin 40 VBUS, pin 39 VSYS, pin 37 3V3_EN, pin 36 3V3, pin 35
ADC_VREF, pin 33 AGND and pin 30 RUN (V). The remaining pin-to-GPIO map is in
the datasheet pinout figure; the carrier footprint is taken from that figure,
not from this document. The three boards are therefore drop-in for one
footprint (D). The differences:

| | Pico | Pico 2 | Pico 2 W |
| --- | --- | --- | --- |
| Chip | RP2040 | RP2350 | RP2350 plus CYW43439 radio |
| GPIO 5 V tolerance | none (V) | GP0 to GP22 (V) | GP0 to GP22 (V) |
| Radio | none | none | Bluetooth and Wi-Fi |
| Antenna keep-out | none | none | 14 mm by 9 mm, board edge (V) |

### Internal GPIOs

| GPIO | Pico and Pico 2 | Pico 2 W |
| --- | --- | --- |
| 23 | SMPS power-save output | Radio power on (WL_REG_ON) |
| 24 | VBUS sense input | Radio SPI data in and out, and its interrupt |
| 25 | User LED | Radio SPI chip select |
| 29 | VSYS divided by 3, ADC3 | Radio SPI clock; also the VSYS monitor when GPIO 25 is high |

V: the datasheets and `pico2_w.h`. On the Pico 2 W the on-board LED, the SMPS
control and the VBUS sense are on radio GPIOs 0, 1 and 2, not on RP2350 pins.
None of the four is on the header, so the adapter connector is identical for
all three modules and the radio needs no pin to be kept clear. The radio's SPI
is driven by PIO (V: `cyw43_bus_pio_spi.c`), so one PIO state machine belongs
to the radio driver on a Pico 2 W and the keyboard scanner uses the others.

### 5 V tolerance

On the RP2350, GP0 to GP22 are fault tolerant: they accept up to 5.5 V while
IOVDD is powered at 3.3 V. GP26 to GP28 are the ADC pins and are standard pads
(V: RP2350 datasheet, tables 1673, 1674 and 1680). A 5 V line on a tolerant
pad with the Pico unpowered is outside the specification. The RP2040 is not
5 V tolerant on any pin (V: RP2040 datasheet, absolute maximum ratings).

Board A therefore puts no 5 V signal on any GPIO. Every machine-side line goes
through a buffer or a series network, and the same board then works with all
three modules. This is stricter than the RP2350 needs.

Erratum RP2350-E9, present on A2 stepping (V: RP2350 datasheet, appendix D):
an input pad whose voltage sits between VIL and VIH sources about 120 uA and
the internal pull-down cannot overcome it. Every sensed line therefore has an
external pull-up or a driven buffer, and none relies on an internal pull-down
or is left floating. Which stepping ships on a given Pico 2 W is U.

### Power

VBUS is the micro-USB 5 V. It reaches VSYS through a Schottky diode, VSYS may
range from 1.8 V to 5.5 V, and an on-board buck-boost makes the 3.3 V rail (V).
The 3V3 pin may feed external circuits; Raspberry Pi recommends keeping that
load under 300 mA, shared with the chip and, on the W, the radio (V). Board A
draws its 5 V from VBUS (pin 40) and uses the 3V3 pin only for a few 3.3 V
logic chips and pull-ups.

Measured typical VBUS current for the Pico 2: 5.5 mA in USB boot idle and
12.7 mA running a USB example, with no radio (V: Pico 2 datasheet). Current
with Bluetooth active and with an A2DP stream is not published and is U. The
budget in section 4 allows 150 mA for the module until it is measured.

### Debug and USB

The module has a 3-pin SWD header and test pads for USB D+ and D- (V). The
board has 27 ohm series resistors on the USB lines; the RP2350 requires them
(V). The default stdio UART is GP0 and GP1 on all three (V). There is no
serial lead on the test bench, so the firmware writes diagnostics to the
USB vendor interface (the emulator stores them on the SD card), and the GP0 and
GP1 header remains for a lead if one is ever fitted.

## 4. Board A: the universal input bridge

### Requirements

| Item | Decision |
| --- | --- |
| Controller module | Socket for Pico, Pico 2 or Pico 2 W |
| First target | Pico 2 W |
| Keyboard | Original, unmodified machine keyboard on its original cable |
| Machines | Electron first; BBC B, Master 128, Master Compact and Atom later |
| Pi connection | USB device to the Pi's USB host, on the module's micro-USB |
| USB shape | Composite: boot-protocol HID keyboard plus a vendor interface |
| Bluetooth | Pico 2 W only: HID host for keyboards, mice and gamepads |
| Bluetooth audio | Pico 2 W only; optional, high latency |
| Mouse circuit | None on revision 1; a USB or Bluetooth mouse goes through the Pi |
| Joystick | Later adapter, on the spare ADC pins |
| Mounting | Compact PCB inside the Electron case |
| Expansion | A reserved connector for a future controller |

The wired keyboard path is built and proved first. Bluetooth is a later,
optional part of the same protocol.

### USB shape

The Pico is a USB device and the Pi is the host. Circle on the Pi has no
Bluetooth, so everything wireless reaches the Pi through this one link. The
device is composite: a boot-protocol HID keyboard that works on any host with
no driver, and a vendor interface (class 0xFF) that carries the matrix state,
LED state, Bluetooth sources, audio and the AHAL management messages. Circle
needs a small patch to bind a driver to the vendor interface; the shape is in
the [bridge protocol](input-bridge-protocol.md).

### Block diagram

```text
 Pi USB-A                                   original keyboard
    | micro-USB cable                        (22-way ribbon etc.)
    v                                              ^
+---+-----------+                                  |
| Pico module   |  VBUS 5 V    +----------+    +---+--------------+
| RP2040/RP2350 +------------->| polyfuse |--->| machine adapter  |
|               |              +----------+    | (connector,      |
|  GPIO 0..22   |                              |  pull-ups, FETs) |
|  GPIO 26..28  |  3.3 V logic                 +---+--------------+
|               |      |                           ^   ^
|  radio (2 W)  |      v                           |   | 40-way
+---+-----------+  +---------+  +---------+  +-----+-+ | standard
    |              | 74HC    |  | 74LVC   |  | BSS138| | adapter
    | PIO / GPIO   | 595 x2  |  | 245 +   |  | x4    | | connector
    +------------->| scan    |  | 74HC165 |  | LED   | |
    |              | drive   |  | sense   |  | sink  | |
    |              +----+----+  +----+----+  +---+---+ |
    |                   |            ^           |     |
    |                   +------------+-----------+-----+
    |   BREAK, AUX0, AUX1, ID I2C, BOOTSEL button, status LED
    +--> direct to the 40-way connector or board features
```

### Pin allocation

The Pico module's header exposes 26 GPIOs on every variant. The table is the
allocation intent; the firmware profile may use a spare differently, and the
protocol document lists the GPIO each profile drives (section 14 of the
[bridge protocol](input-bridge-protocol.md)).

| GPIO | Function | Direction | Notes |
| --- | --- | --- | --- |
| 0 | UART TX | Out | Debug header, the stdio default (V) |
| 1 | UART RX | In | Debug header |
| 2 | SCAN_SER | Out | Serial data to the scan shift registers |
| 3 | SCAN_SRCLK | Out | Shift clock |
| 4 | SCAN_RCLK | Out | Latch clock |
| 5 | SCAN_OE_N | Out | Output enable; external pull-up so scan lines are off at power-up |
| 6 | SENSE_DATA | In | Serial data from the sense shift register |
| 7 | SENSE_CLK | Out | Shift clock |
| 8 | SENSE_LOAD_N | Out | Parallel load |
| 9 | LED0 | Out | Through a FET to connector pin LED0 (Electron caps lock) |
| 10 | LED1 | Out | Through a FET (BBC and Master shift lock) |
| 11 | LED2 | Out | Through a FET (BBC cassette motor, Master power) |
| 12 | LED3 | Out | Through a FET, spare |
| 13 | BRK | In | BREAK; external 10 kohm pull-up to 3.3 V |
| 14 | ID_SDA | In/out | I2C to the adapter's identification EEPROM |
| 15 | ID_SCL | Out | I2C clock |
| 16 | AUX0 | In/out | Direct 3.3 V; the BBC 1 MHz clock (PIO) |
| 17 | AUX1 | In/out | Direct 3.3 V |
| 18 | PAIR | In | Pairing button to ground, with an external pull-up |
| 19 | STATUS | Out | Status LED |
| 20 to 22 | Spare | | Test points |
| 26 to 28 | ADC0 to ADC2 | In | Reserved for a joystick adapter; not 5 V tolerant (V) |
| 23, 24, 25, 29 | Internal | | Not on the header. The Pico 2 W radio: power, data and interrupt, chip select, clock |

Everything on GP0 to GP22 is a 3.3 V signal. The buffers and FETs
sit between these pins and every 5 V line. Two pins are the debug UART, eighteen
carry the interface, three are spare and three are held for the joystick.

### Standard adapter connector

A 40-way, 2 by 20, 0.1 inch shrouded and keyed header on Board A, with a ribbon
to a machine adapter (or the adapter plugs straight on). It is sized for the
most demanding keyboard, the Master 128 raw matrix (section 5), which needs 15
scan lines, 8 sense lines, 3 LEDs and BREAK (V: Master Series Service Manual).
The pin order is design intent and is fixed when the first PCB is laid out.

| Pins | Signal | Direction (Board A) | Level | Notes |
| --- | --- | --- | --- | --- |
| 1 | +5V | Out | 5 V | From VBUS through a 0.5 A resettable fuse; keyboard supply only |
| 2 | +3V3 | Out | 3.3 V | For adapter logic and the ID EEPROM; under 50 mA |
| 3, 12, 21, 30, 38 | GND | | 0 V | One close to each group |
| 4 to 11 | S0 to S7 | Out | Open drain, 5 V pull-up on the adapter or keyboard | Scan lines, active low |
| 13 to 20 | S8 to S15 | Out | As above | Scan lines |
| 22 to 29 | R0 to R7 | In | 5 V in, buffered to 3.3 V | Sense lines, normally pulled up by the keyboard or adapter |
| 31 to 34 | LED0 to LED3 | Out | Open drain, sinks to ground | LED cathode side; the supply is on the keyboard or adapter |
| 35 | BRK | In | 3.3 V | Adapter pulls it low through the BREAK switch; the pull-up is on Board A |
| 36, 37 | AUX0, AUX1 | In/out | 3.3 V | Direct from GPIO 16 and 17 through 100 ohm series resistors |
| 39, 40 | ID_SDA, ID_SCL | In/out | 3.3 V | Adapter identification EEPROM (a 24-series I2C part); Board A pulls both up |

The adapter identification lets the firmware choose the profile without a
setting and refuse a profile that does not match the adapter. EEPROM contents
and I2C address are specified before the first adapter is built.

### Circuits

Scan drive. Two 74HC595 shift registers at 3.3 V hold the 16 scan bits. Each
output goes to an open-drain buffer (a 74LVC07 class part, U: not read), so a
line is either pulled low or released, and the 5 V pull-up sits with the
keyboard or on the adapter. Open drain is the safe choice for every machine:
the Electron matrix is diode isolated and does not mind, and the Master's raw
matrix has no diodes, where a push-pull high line and a low line through two
pressed keys would fight. The 595's output enable is held off by a pull-up
until the firmware starts.

Sense. Eight sense lines go through a 74LVC245 at 3.3 V, whose inputs accept
5.5 V (V: TI SN74LVC245A), into a 74HC165 parallel-in shift register at 3.3 V.
The firmware clocks the pair with PIO at 5 MHz, 24 bits in about 5 us (D). The
74HC595 and 74HC165 datasheets guarantee 5 MHz at a 2 V supply and 25 MHz at
4.5 V and give no figure at 3.3 V (V: TI SN74HC595, SN74HC165), so 5 MHz is the
safe start and a faster clock is tried on the built board. A full matrix scan
is under a millisecond, and the first target is about 1 kHz for the whole
matrix (to be measured once the circuit exists).

The Electron sense margin is thin (D). A pressed key pulls the row low through
the series diode: the driver's low level plus one diode drop is about 0.1 V
plus 0.6 V at 0.33 mA of pull-up current, against a 0.8 V VIL for both a 3.3 V
74LVC and a 5 V 74AHCT input (V: TI datasheets). Diode orientation and drop are
U. If the margin proves too small on a real keyboard, the option is a
comparator or Schmitt-trigger input on the sense lines. This is item 3 of
section 12.

LED sink. Each LED line is a BSS138 or similar logic-level N-channel FET
(U: part not chosen) with its gate on a GPIO and its drain on the connector
pin. The Electron caps LED is 470 ohm from +5 V, so the sink current is about
6 mA for a red LED (D).

BREAK. The Electron BREAK pin is a switch to 0 V with no pull-up on the keyboard
(V: Electron Service Manual). Board A supplies a 10 kohm pull-up to 3.3 V, so
the line never reaches 5 V.

Fixed-direction buffers only. Auto-direction translators fit these lines
badly: the TXB0108 requires external resistors above 50 kohm and the Electron
keyboard has 15 kohm pull-ups (V: TI TXB0108 datasheet, section 7.3.5), and
the TXS0108E's edge accelerators misbehave on resistive pull-ups (D from the
TI text). An MCP23017 I2C expander is not used: its logic high is 0.8 times VDD,
so at 5 V it would not accept 3.3 V I2C, and at 3.3 V its inputs are not 5 V
tolerant (V: Microchip DS20001952).

### Candidate parts

| Function | Candidate | Reason | Status |
| --- | --- | --- | --- |
| Controller | Pico 2 W (RP2350 plus CYW43439) | One footprint covers Pico, Pico 2 and Pico 2 W; Bluetooth on one module | V |
| Scan register | 74HC595, two | 16 outputs from 3 GPIO, 2 V to 6 V supply (V: TI SN74HC595) | V |
| Scan driver | 74LVC07 or 74AHC07, three | Open-drain outputs for diode-free matrices | U |
| Sense buffer | 74LVC245, one | 5.5 V tolerant inputs at 3.3 V (V: TI SN74LVC245A) | V |
| Sense register | 74HC165, one | Parallel in, serial out, 2 V to 6 V (V: TI SN74HC165) | V |
| LED sink | BSS138 or 2N7002, four | Logic-level FET | U |
| Adapter ID | 24-series I2C EEPROM | Holds profile and revision | U |
| Fuse | 0.5 A hold resettable fuse | Keyboard supply | D |
| Protection | Low-capacitance TVS array, one per connector | ESD from the cable | U |
| Connector | 2 by 20 shrouded keyed header, 0.1 inch | Reversal proof ribbon | D |

A 3.3 V push-pull output has VOH of at least 2.62 V (V: RP2350 datasheet,
table 1683), which a 74AHCT input accepts (VIH 2 V, V: TI SN74AHCT245). An
AHCT part at 5 V is the choice wherever a 3.3 V GPIO must drive a 5 V device
with a push-pull line. HC parts at 5 V are not safe from 3.3 V (VIH is 0.7
times VCC), and HC parts at 3.3 V have inputs that are not 5 V tolerant.

### Power and protection

| Load | Current |
| --- | --- |
| Pico 2 W module, estimate until measured | 150 mA peak (U) |
| Electron keyboard: four 15 kohm pull-ups plus the caps LED | about 8 mA (D) |
| Master 128 keyboard: eight row pull-ups and three LEDs | about 20 mA (U) |
| BBC keyboard board: Schottky TTL, three LEDs | 30 to 90 mA (U) |
| Board A logic | a few mA |

The total from the Pi's USB port stays below 250 mA in every case (D, pending
measurement of the radio and of the BBC keyboard board). That is inside the
500 mA nominal per USB 2.0 port and the Pi's total limits: 1.2 A on the Pi 3B+
and 4, 1.6 A on the Pi 5 and Pi 500 with a 5 A supply and 600 mA with a 3 A
supply (V: Raspberry Pi documentation, power supplies). The bridge's USB
descriptor declares `bMaxPower` 250 mA, which covers this budget; the protocol
document explains the value.

Protection, all design practice and to be reviewed:

- A 0.5 A resettable fuse on the 5 V feed to the keyboard connector.
- A 100 ohm to 330 ohm series resistor on every line that leaves the board.
- A TVS array or clamp diodes at each connector.
- 100 nF at every chip and 10 uF per supply branch.
- A keyed shrouded header so the ribbon cannot be inserted reversed.
- No GPIO sees 5 V, so a wiring fault on the keyboard side cannot reach the
  module through a pad that is only 5 V tolerant with power on.

### Bluetooth host and audio source (Pico 2 W)

The Pico 2 W is a Bluetooth host for wireless keyboards, mice and gamepads and
forwards them over USB as separate tagged sources. It does not act as a
Bluetooth keyboard to anything. Pairing starts from the F11 menu over the
management channel, or from the PAIR button on GPIO 18. Bonds are kept in the
Pico's flash.

A Bluetooth HID link runs at connection intervals of 7.5 to 15 ms against about
1 ms for the wired keyboard (S), so wireless input is usable but is not the
reference path.

The Pico 2 W can also act as an A2DP source and play the emulator's sound on
Bluetooth speakers or headphones. The Pi sends PCM over the vendor interface,
which works on every supported board (Circle's own USB audio driver is built
for the Pi 4 only, V). The Pico encodes SBC and streams it. A2DP typically adds
100 to 250 ms (S), so sound lags the picture; HDMI sound stays the default and
the menu marks the Bluetooth choice as high latency. Running A2DP and the HID
host on one radio may raise HID latency; that is measured, not assumed.

The radio and the metal around it. The module's antenna must sit at a board
edge with the 14 mm by 9 mm keep-out clear of copper, and the datasheet says
not to enclose the board in metal (V: Pico 2 W datasheet, section 2.2.1). The
carrier PCB places the module on an edge, with no ground pour or components
under the keep-out.

### Mechanical notes for the Electron case

- The Electron is about 343 mm wide, 160 mm deep and 60 mm high outside
  (S: museum catalogue entries). The motherboard is about 254 mm by 143 mm.
  The internal cavity is not published, so every internal dimension is U and is
  measured on the machine.
- The case has two mouldings joined by four screws, with the keyboard on the top
  half and the circuit boards in the base, connected by a short ribbon cable
  (V: Electron Service Manual, section 4). Board A takes the place of the
  main board at the keyboard end of that cable.
- The service manual's parts list has no metal radio-frequency screen, so a
  metal shield over the board is unconfirmed (U). If one exists, or the keyboard
  has a metal plate, the antenna end of the Pico 2 W must project outside it.
- The Pi 500 is 286 mm by 122 mm and cannot go inside an Electron case; the
  Pi 4 (about 85 mm by 56 mm, U for the exact outline) might. The Pico module
  footprint is 21 mm by 51 mm.
- Board A keeps the original 22-way pin 1 to 22 order, so the original ribbon plug
  fits and the machine can be restored.

### Bill of materials

| Item | Qty | Notes |
| --- | --- | --- |
| Pico 2 W (or Pico, Pico 2) | 1 | 2 by 20 socket, or castellated pads |
| 74HC595 | 2 | SOIC or TSSOP |
| 74LVC07 class open-drain buffer | 3 | U: part not read |
| 74LVC245 | 1 | |
| 74HC165 | 1 | |
| Logic-level N-FET | 4 | U |
| 2 by 20 shrouded header | 1 | Standard adapter connector |
| 22-way keyboard connector | 1 per Electron adapter | U: maker, pitch and mating plug measured on the cable |
| Resettable fuse 0.5 A | 1 | |
| TVS array | 1 to 2 | U |
| Pull-ups, series resistors, capacitors | 30 or so | Values set at layout |
| Tact switch | 1 | Pairing |
| LED | 1 | Status |
| Pin header, 2 by 3 | 1 | Debug UART and spare |

## 5. Machine adapters

One Board A, one adapter per machine. An adapter carries the machine's
keyboard connector, the pull-ups and diodes that machine needs, an
identification EEPROM, and the glue logic for machines whose keyboard is not a
raw matrix. Each adapter is a small PCB in the family that plugs into the
standard adapter connector.

```text
        +-------------------------------+
        | Board A                       |
        | Pico / Pico 2 / Pico 2 W      |
        +---------------+---------------+
                        | 40-way standard adapter connector
     +------------+-----+------+--------------+--------------+
     | Electron   | BBC B / B+ | Master 128   | Atom         |
     | 22-way     | 17-way     | 2 x 15-way   | (U)          |
     |            | slow bus   | raw matrix   |              |
     +------------+------------+--------------+--------------+
                    Master Compact: keyboard connector U
```

In all adapters the two directions are the same: the adapter's scan lines are
outputs from Board A and its sense lines are inputs. Board A takes the machine's
side of the keyboard connector, not the keyboard's side: the original
keyboard stays on its cable and the Pi's emulator replaces the machine.

### Electron

Connector. 22-way, pin 1 nearest the ESCAPE key (S: a third-party teardown).
Read from the Electron Service Manual (part 0405001, issue 2, keyboard
schematic): pin 1 BREAK, 2 CAPS LOCK LED, 3 0 V, 4 +5 V, 5 to 8 D0 to D3, 9 to
17 A13 down to A5, 18 to 22 A0 to A4. The order of A0 to A4 on pins 18 to 22 is
read from a schematic image and is U until checked on the cable.

Circuit (V: same schematic). A 14 by 4 matrix: columns are A0 to A13 with a 1N4148
in series with each, rows are D0 to D3, each pulled to +5 V by 15 kohm on the
keyboard board. The scan is active low: drive one column low and a pressed key
on it pulls its row low. BREAK is a switch from pin 1 to 0 V with no pull-up.
The caps lock LED and a 470 ohm resistor run from +5 V to pin 2, so the LED
lights when pin 2 is pulled low. There are 54 populated positions plus BREAK;
the manual says 56 keys and the difference is U.

| Adapter signal | Connector pin | Standard connector | Drive or read |
| --- | --- | --- | --- |
| A0 to A13 | 18 to 22, 17 to 9 | S0 to S13 | Open drain low, released between scans |
| D0 to D3 | 5 to 8 | R0 to R3 | 5 V in through the buffer |
| CAPS LED | 2 | LED0 | FET to ground |
| BREAK | 1 | BRK | Board A pull-up; switch to ground |
| +5 V, 0 V | 4, 3 | pin 1, ground | Fused keyboard supply |

Drive (D). The diodes isolate the columns, so a released line is harmless: with
the line open the diode is reverse biased. A line pulled low sinks only the
pull-up current of a pressed row, 0.33 mA per row, so no power driver is
needed. Read: the sense margin through the diode is thin (section 4); measure
it first. All 20 signal pins fit Board A through the standard connector with
S14, S15 and R4 to R7 unused; the Electron adapter could be wired straight to
GPIO but uses the same shift registers so one Board A layout serves every
machine.

The service manual says the Electron will not run without its keyboard
connected (V, section 4). This matters only if a real machine is wired to the
original keyboard at the same time; Board A replaces the machine.

### BBC Model B and B+

The BBC keyboard is a free-running scanner on its own board, not a raw matrix
(V: A. D. Derrick, A Hardware Guide for the BBC Microcomputer, section 3.10).
The keyboard board has a 74LS163 counter clocked from the 1 MHz clock, a 7445
decoder driving ten column lines, a 74LS251 eight-input selector, a 74LS30 that
raises the key-pressed line, three LEDs and the loudspeaker, behind a 17-way
connector PL13 (V: B+ Service Manual parts list). The machine loads the counter
through PA0 to PA3, picks the row through PA4 to PA6, reads the result on PA7
and receives the key-pressed signal on CA2 of the System VIA.

An adapter that replaces the machine end of this keyboard must therefore
behave as a bus master: drive the seven data lines, the counter load or enable
strobe and a 1 MHz clock, and read the result and the key-pressed line.

| Function | Count | Standard connector |
| --- | --- | --- |
| Counter value and row select (PA0 to PA6) | 7 outputs | S0 to S6 |
| Keyboard enable | 1 output | S7 |
| 1 MHz clock | 1 output | AUX0, from a PIO state machine |
| Key state (PA7) and key pressed (CA2) | 2 inputs | R0, R1 |
| Caps lock, shift lock and cassette LEDs | 3 outputs | LED0 to LED2 |
| BREAK | 1 | BRK |
| 0 V and +5 V | 2 | |

These add up to the 17 wires of PL13 (D), but the pin-by-pin assignment is a
schematic image that has not been transcribed: U, from the Service Manual's keyboard
circuit. The keyboard board is Schottky TTL, so it needs pull-ups on the
adapter's open-drain lines and a 5 V clock, which the AUX0 line reaches
through a 74AHCT buffer on the adapter.

The eight start-up links on the keyboard board (V: Hardware Guide, section 4)
present themselves to MOS as keys at internal key numbers &02 to &09. They are
not normally fitted on a Model B. The bridge reports them through the matrix
report's link byte; a DIP switch on the adapter or configuration in the bridge
supplies them. Whether the B+ has the same links is U. LED polarity and the
series resistors are U.

### Master 128

The Master 128's keyboard is a raw matrix on two 15-pin Molex connectors, PL11
and PL24, with the scan encoder IC16 on the main board (V: Master Series Service
Manual, keyboard section). Columns are open collector, rows have pull-ups to
the encoder's supply, and the matrix is 8 rows by 13 or more columns.

| PL11 | Signal | PL24 | Signal |
| --- | --- | --- | --- |
| 1 | C6 | 1 | C8 |
| 2 | BAT | 2 | C7 |
| 3 | R0 | 3 | C3 |
| 4 | R6 | 4 | C1 |
| 5 | R7 | 5 | R5 |
| 6 | R2 | 6 | R4 |
| 7 | R1 | 7 | R3 |
| 8 | C11 | 8 | "C" (digit lost) |
| 9 | C10 | 9 | SHIFT LOCK |
| 10 | C12 | 10 | CAPS LOCK |
| 11 | C0 | 11 | POWER |
| 12 | C2 | 12 | "S" (digit lost) |
| 13 | C9 | 13 | KBD SW |
| 14 | C4 | 14 | 0VB |
| 15 | C5 | 15 | +5VB |

The extracted text lost the digits of the two entries on PL24 pins 8 and 12.
They are likely C13 and C14, since the manual elsewhere lists C0 to C14, and are
U until the figure is read. The meaning of BAT and KBD SW is U.

The adapter reads the matrix directly: 15 scan outputs, 8 sense inputs and
three LEDs, 26 signals, plus BREAK, which on the Master is a separate switch
with a mechanical lock. That does not fit the 26 GPIOs of a Pico beside the
other duties, which is why Board A scans through shift registers. The matrix
has no diodes, so open-drain scan lines are required. The row pull-up values
are inside the encoder and are U; Board A's sense buffers see them through the
keyboard cable at 5 V. The Master has no start-up links: its configuration is
in battery-backed CMOS RAM (the emulator already models this).

The Master's rollover is two keys (V). A
variant of the Master has the encoder on the keyboard and a 17-way connector
(V: service manual section 7.1.8); it is not covered by this adapter.

### Master Compact

The Compact uses the Master 128 matrix and the same slow-bus protocol (S: a
jsbeeb issue flags the position of "@" as unverified). Its keyboard support
chips are on the main board, with eight row inputs and a key-detect line on CA2
(V: Master Compact Service Manual, keyboard). Its keyboard connector pin list is
a figure that is not readable as text: U. The Compact has no start-up links
(its configuration is in an I2C EEPROM), no user port, no 1 MHz bus and no Tube.

### Atom

The Atom reads its keyboard through an 8255: port A bits 0 to 3 select one of
ten rows, port B bits 0 to 5 read six columns, bits 6 and 7 read CTRL and
SHIFT, and port C bit 6 reads REPT (S: MAME `atom.cpp`). That is 10 rows, 6
columns, three modifier lines, REPT and BREAK, about 20 signals if the row decoder
is on the main board (U). No Atom manual with the keyboard connector was read:
the connector, the decoder part and the supply are U. The adapter is expected to
use the standard connector with a ten-line scan and six-line sense, and is
designed last.

### Reference table

| Machine | Matrix | Scan | Sense | LEDs | Other | Status |
| --- | --- | --- | --- | --- | --- | --- |
| Electron | 14 by 4, diodes | 14 | 4 | 1 | BREAK | First; pinout V from schematic, order U |
| BBC B, B+ | Slow bus | 7 plus enable | 2 | 3 | 1 MHz clock, links, BREAK | Pinout U |
| Master 128 | 15 by 8 raw | 15 | 8 | 3 | BREAK | Two pins U |
| Master Compact | As Master | | | | | Connector U |
| Atom | 10 by 6 | 10 | 8 | | REPT, BREAK | Connector U |

## 6. Board B: the universal expansion bridge

A separate and later project, in outline only. Intended scope:

- Electron: the 50-way expansion connector, Plus 1, Plus 3, ROM cartridges,
  sideways RAM and ROM boards, the AP5, the Slogger Master RAM Board, the OSTC
  and the 1 MHz bus.
- BBC: the 1 MHz bus, the User Port, ROM and expansion facilities.
- Other machines through their own adapters as support develops.

### What USB cannot do

The expansion bus has real-time timing. A 6502 bus cycle is a microsecond or
less. The Pi cannot answer individual cycles over USB, and a Pico must not
wait for the Pi to answer a bus transaction. The USB link carries inventory,
configuration, status and bulk ROM transfer. That is all.

### Parts

```text
 Pi GPIO header                                     machine connector
+---------------+   +--------------+   +--------------------------+
| core on a     |   | level        |   | CPLD or FPGA             |
| dedicated CPU +-->| shifters     +-->| address decode, data     +--> bus
| lockstep      |   | 3.3 V to 5 V |   | buffering, direction,    |    transceivers
+---------------+   +--------------+   | timing, isolation        |
                                       +------------+-------------+
 Pi USB                                             |
+---------------+   +--------------+                | enable, status
| host          |<->| management   |<---------------+
+---------------+   | Pico 2       |
                    +--------------+
```

| Function | Candidate | Status |
| --- | --- | --- |
| Level shifting between the Pi and the board | Fixed-direction buffers; the choice depends on the signal speed | U: not selected |
| Bus logic | CPLD or small FPGA with 5 V tolerant or buffered I/O | U: not selected |
| Bus transceivers | Direction-controlled 5 V parts with output enable | U: not selected |
| Management | Pico 2 on USB, using the same vendor interface and AHAL messages as Board A | design |
| Isolation | Output enable on every transceiver, forced off by a pull-up and by a watchdog | design |

Prior art for the arrangement: PiTubeDirect, which uses two chips as level
shifters between the Pi's GPIO and the Tube connector (S: README), and Pi1MHz
for the 1 MHz bus, which serves bus cycles from the Pi's fast interrupt (V:
source). Neither design's timing was read for this document.

### Three physical modes

| Mode | Meaning | Needs |
| --- | --- | --- |
| ROM import | Read a physical ROM and map the image in the emulator | Pico management; local logic to read |
| Peripheral bridge | Local logic answers supported transactions for a real peripheral | Local bus logic |
| True bus passthrough | The physical hardware takes part in the bus | Local bus logic, real-time Pi side |

The menu and the inventory keep these distinct. A ROM import does not make the
physical ROM part of every bus access.

### Live participation and the Pi's pins

Live participation needs the Pi's own GPIO, driven from a dedicated core and
kept in lockstep with real time while the device is in use. That changes the
emulation loop: today each 20 ms field runs as a burst of about 10 ms and then
waits, so the emulated CPU runs ahead of the wall clock inside a field. A
machine with a live device cannot run ahead. The [AHAL
specification](ahal.md) says what changes.

It also changes which Pi boards can do the job. The bus uses most of the
header, and so does the 15 kHz video output (section 8). A Pi 4 can run one or
the other on the shared pins, not both, unless the video mode and the bus fit
the pins left over. On the Pi 5, Pi 500 and Pi 500+ the header is driven
through the RP1 I/O chip, and the access latency available to a bare-metal
bus engine is U. Whether live bus participation is worth supporting on those
boards is an open question (section 11).

### Electrical safety

Acorn expansion connectors carry more than 5 V logic, and some pins carry
power that needs special handling. The interface needs a verified connector
pinout, a power-domain analysis, level translation, bus transceivers with
direction control, contention protection, safe handling of external supplies
and grounds, and a clear reset and isolation strategy. Physical providers
start electrically isolated; enabling one is an explicit user action.

The constraints that follow from live participation:

- No GPIO of the Pi or the Pico meets a 5 V or higher line directly.
- A 6502 cycle is about a microsecond, so every bus decision is made in the
  CPLD, never in software over USB.
- Two drivers must never be enabled on one line. The CPLD enforces it; the
  host's check is advisory.
- Machine power is separate from the Pi's supply. Grounds are joined at one
  point and the 1 MHz bus buffer is not powered from the Pi.

## 7. The Pi's GPIO header as a resource

DPI video, a live bus and a serial console all want the same 40-way header.
AHAL treats the header as a resource whose pins each have one owner; the claim
rule is in the AHAL specification (section 3).

On the Pi 3B+ and Pi 4, DPI is a 24-bit parallel RGB interface on GPIO 0 to 27
under alternate function 2: GPIO 0 is the pixel clock, GPIO 1 data enable, GPIO
2 vertical sync, GPIO 3 horizontal sync, and GPIO 4 to 27 the data lines
DPI_D0 to DPI_D23 (V: Raspberry Pi documentation, display parallel
interface). The GPU drives the display, but the pins are switched to
alternate function 2 by a device tree overlay (`dpi24` for all of GPIO 0 to 27,
`vga666` for GPIO 4 to 21) or by a `gpio=` line in `config.txt`, for example
`gpio=0-27=a2` (V: Raspberry Pi documentation, display parallel interface and
`config.txt` GPIO control).

| `dpi_output_format` | Colour | GPIO the format uses | Leaves free |
| --- | --- | --- | --- |
| 2 | RGB565 | 0 to 19 | 20 to 27 |
| 3 | RGB565 | 0 to 24 | 25 to 27 |
| 4 | RGB565 | 0 to 25 (GPIO 4 is not used) | 26, 27 |
| 5 | RGB666 | 0 to 21 | 22 to 27 |
| 6 | RGB666 | 0 to 25 | 26, 27 |
| 7 | RGB888 | 0 to 27 | none |

V: the per-mode table in the display parallel interface page, read from the
page revision before the Bookworm rewrite; the current page lists only the
pin-to-function table. The Board C design uses format 2.

Which pins are switched is the user's choice in `config.txt`. The stock
overlays switch the whole group, so the group is claimed as a unit. A narrower
`gpio=` list that switches only the pins Board C wires (GPIO 0 to 3 and the
three colour MSBs) would leave the rest free for a live bus. Whether the
firmware then drives the display correctly with the other data pins left as
GPIO is U and is item 1 of section 12.

What each mode removes from other uses:

- GPIO 0 and 1 are the HAT ID EEPROM pins; GPIO 2 and 3 are I2C1.
- GPIO 14 and 15 are the UART that a serial console uses, so serial and DPI
  are exclusive. There is no serial lead on the test bench anyway.
- GPIO 8 to 11 are SPI0 and GPIO 12, 13, 18, 19 are PWM and PCM.
- A live bus such as the Tube or the 1 MHz bus needs most of the same group
  (S: prior art). The Pi cannot carry both a DPI display and a header-attached
  bus unless the display uses a narrow mode and the bus fits in the pins that
  remain.

A cooling fan switched by a pin (`fan_pin` in `acorn.ini`) is one more owner.
It is refused on GPIO 0 to 3, 7 to 11, 15, 18 and 19 and accepted on GPIO 4 to
6, 12, 13, 16, 17 and 20 to 27, which includes pins DPI format 2 leaves free
(20 to 27) and pins it takes (4 to 6, 12, 13, 16, 17), so a build with DPI
video or a bus board must choose a pin from 20 to 27. GPIO 14, the official
case fan's wire, is the serial transmit pin and a DPI data pin.

AHAL therefore models each header pin as a resource with an owner: DPI,
`bus`, serial or free. A provider declares the pins it needs. The resolver
refuses an assignment that shares a pin and says which owner holds it (AHAL
section 5). Diagnostics never use the header: they go to a file on the SD card
and to the screen.

The Pi 5, Pi 500 and Pi 500+ reach DPI through the RP1 chip, with the
`vc4-kms-dpi-generic` overlay under Linux, and Circle has no driver for it (S:
project notes; not checked in the Raspberry Pi documentation). On those boards
15 kHz video is deferred, and with it the question of live bus work.

## 8. 15 kHz RGB video output

The original machines drove a 15 kHz monitor or television. The emulator can
do the same from the Pi, for the whole Acorn 8-bit range. HDMI stays the
default and the standard test output; this is an additional provider for the
`video.out` choice in AHAL.

### Source: the Pi's DPI

DPI is driven by the GPU from `config.txt` and needs no Linux driver (V:
Raspberry Pi documentation, display parallel interface). A bare-metal kernel
such as Circle then draws into the firmware's frame buffer and needs no driver
for the output (U: not read in Circle). The parameters: `enable_dpi_lcd=1`,
`dpi_group=2`, `dpi_mode=87`, `dpi_output_format=2` and `dpi_timings`, plus
`gpio=0-19=a2` to switch the pins (section 7). Both the `dpi_*` names and the
`gpio` directive are in the legacy `config.txt` pages (V). The `dpi_timings` fields are, in order:
horizontal active, horizontal sync polarity, front porch, sync pulse, back
porch, then the vertical set in the same order, three zeros, the frame rate, a
zero, the pixel clock in hertz and the aspect (V: legacy video options).

Two things are not established and are the first test on hardware (U):

- Whether the legacy DPI parameters still work on current firmware for the Pi
  3B+ and Pi 4 when no KMS overlay is loaded. The documentation's DPI page notes
  that the Bookworm and later KMS stack replaced them with an overlay; it does
  not say whether the firmware path survives for a bare-metal kernel. Whether
  `display_default_lcd=1` is needed for the frame buffer to appear on DPI, and
  whether it also appears on HDMI at the same time, are also U.
- Whether the firmware can produce an exact 16 MHz pixel clock. The clock is
  divided from a PLL, so the achieved value is read back with a frequency
  counter. A few tenths of a percent error still gives a legal monitor signal.

Colour. The Acorn machines have one bit per colour channel and eight colours.
DPI in RGB565 mode (`dpi_output_format` 2) puts the red MSB on GPIO 19, green on
GPIO 14 and blue on GPIO 8 (V: the format 2 row of the pin table, with the
default RGB order). Wiring only those three MSBs and
leaving the other data pins open gives the eight colours, because the
emulator's palette uses full-scale values and the MSB decides each channel
(D).

### Timing per machine

A 16 MHz pixel clock with 1024 pixels per line gives the original 64 us line
and a 15.625 kHz line rate. With 312 lines per frame the field rate is 16 000
000 / (1024 times 312) = 50.08 Hz (D). Pixel positions use the original sync
widths: horizontal sync 4.7 us is 75 pixels (V: B+ Service Manual, sync
duration).

| Machine | Standard | Line | Lines | Field | Pixel clock | `dpi_timings` start |
| --- | --- | --- | --- | --- | --- | --- |
| Electron | 50 Hz | 64 us | 312 | 50.08 Hz | 16 MHz | 800 1 40 75 109 272 1 8 3 29 |
| BBC B, B+ | 50 Hz | 64 us | 312 | 50.08 Hz | 16 MHz | as above |
| Master 128 | 50 Hz | 64 us | 312 | 50.08 Hz | 16 MHz | as above |
| Master Compact | 50 Hz | 64 us | 312 | 50.08 Hz | 16 MHz | as above |
| Atom | 60 Hz | 63.56 us | 262 | 60.05 Hz | 16 MHz | 800 1 40 75 102 224 1 6 3 29 |

The 50 Hz timing is D: 800 active, 40 front, 75 sync and 109 back pixels total
1024; vertically 272 active, 8 front, 3 sync and 29 back lines total 312. The
firmware documents `pixel_freq` as the product of the two totals and the frame
rate, which at 50 Hz gives 15 974 400 Hz, not 16 MHz. Put 16000000 in
`pixel_freq` and 50 in `frame_rate`; whether the firmware uses the clock as
given or recomputes it from the frame rate is U, and a clock 0.16 percent low
is harmless to a monitor (V: legacy video options; D). Sync
polarity, centring and the active window are set when a monitor is attached;
the sync widths and porches here are starting values, not measured ones. The
Electron's own line and field figures are not confirmed from its ULA text and
are U; the same timing is assumed for all five machines because they share
the BBC's 625-line, 312-line-per-field scan (D).

The Atom's video chip is the MC6847, which scans one field of 262 lines 60
times per second from a 3.579545 MHz clock at 227.5 clocks per line (V:
Motorola MC6847 datasheet). That is 63.56 us per line and 60.05 Hz (D). A 1017 pixel line at
16 MHz matches it (1017 times 262 gives 60.05 Hz). Whether a UK Atom runs at
50 Hz with a different VDG clock is U, and the Atom mode is added after the
BBC family.

### Composite sync

A monitor's DIN lead carries composite sync: horizontal and vertical sync
superimposed, on pin 4 (V: Acorn Application Note 238; Master Series Service
Manual). DPI delivers separate HSYNC (GPIO 3) and VSYNC (GPIO 2). Two ways to
combine them:

- An exclusive-OR gate on Board C (a 74AHCT86 class part, U: not read).
- The `dpi_output_format` bit 8, documented as "combined syncs", which might put
  composite sync on the data enable pin, GPIO 1, with no gate (V: the field
  name; U: the waveform and its polarity, which must be seen on a scope).

If the second works, Board C loses a gate and a GPIO input. Polarity is
selected on Board C: the Acorn machines have a sync polarity link (Electron LK3,
BBC link S31, Master LK5, Compact PL10), and the polarity a given monitor needs is
U until one is attached.

### Board C: DIN-6 TTL adapter

Acorn's 6-pin DIN RGB socket is the same on the Electron, BBC B, B+, Master 128
and Master Compact: pin 1 red, 2 green, 3 blue, 4 composite sync, 5 0 V, 6 +5
V (V: Acorn Application Note 238; Master Compact Service Manual, SKT9). The
levels are TTL, with RGB high true and sync either polarity by link (V: B+
Service Manual: "TTL levels ... sync is link selectable as high or low true,
pulse duration 4.7 microseconds"; Electron Service Manual). The BBC manual
says pin 6 should not supply more than a few milliamps (V).

```text
 Pi GPIO header                          6-pin DIN socket (monitor lead)
 GPIO19 (R MSB) --+                         1 R
 GPIO14 (G MSB) --+--> 74AHCT244 (5 V) --+--> 2 G
 GPIO 8 (B MSB) --+     series 100 ohm   |   3 B
 GPIO 3 HSYNC --+                        |
                +--> XOR (or GPIO1) ---> 4 sync (polarity jumper)
 GPIO 2 VSYNC --+                           5 0 V
                                            6 +5 V (not connected by default)
```

Board C is a small PCB in the family: a socket over the Pi's 40-way header
(or a ribbon), one 5 V buffer and a gate, the DIN socket and a polarity
jumper. The buffer is a 74AHCT244 or 74AHCT245 running at 5 V from the Pi's 5 V
pin, so the output swings fully to 5 V and the Pi's pins never see the
monitor's pin 6 (V: AHCT inputs accept TTL levels, VIH 2 V; a 3.3 V output is at least 2.62 V, V).
Pin 6 is left unconnected by default, with a solder jumper, because a monitor
may expect to supply or draw power there and the manual limits it to a few
milliamps (U for any monitor). The series resistor is a placeholder: the input
impedance of the target monitor is U. The Pi's GPIO has 3.3 V logic, so the
buffer is the protection.

### SCART and analogue

A television or monitor with a SCART input takes analogue RGB at 0.7 V into 75
ohm plus composite sync. Candidates:

- RGB-Pi, Pi2SCART and similar DPI-to-analogue boards. They convert an RGB666
  DPI signal and combine the syncs. Their pins and levels are U: manufacturer
  documents were not found.
- The VGA666 board, which wires GPIO 2 to 21 to a binary-weighted resistor ladder
  at 700 mV into 75 ohm, with the Pi in output mode 5 (V: Fen Logic manual). It
  needs the whole of GPIO 2 to 21, which is more than the one-bit signal needs.
- A resistor network on Board C: one series resistor per colour from the MSB, of
  about 278 ohm into 75 ohm (D: Rs = 3.3 / 0.7 times 75 minus 75), plus a sync
  divider.

SCART's signal pins are (S, standard EN 50049, not read for this document, U):
15 red, 11 green, 7 blue, 20 composite video or sync, 16 fast blanking, 8
function select, with grounds on the other pins. The blanking and function
pins need levels set for a given television.

### Composite as a first test

The Pi 3B+ and Pi 4 have a 3.5 mm AV jack. On the Pi 4 composite is available
only with `enable_tvout=1`, which turns HDMI off (V: Raspberry Pi
documentation, config.txt video options), so it cannot be used while the
standard HDMI monitor is the display. Progressive PAL (`sdtv_mode=18`) gives 50
Hz frames (D: line count U). The Pi 500 has no composite output at all (V). The
AV jack's pin order is U, taken from the Pi 4 schematic before a cable is made.

Composite proves 50 Hz output and the emulator's pacing on a common television
with no new hardware, and is the first step of section 10. It is not RGB
quality and it is not available on the Pi 500.

### Pi 5, Pi 500 and Pi 500+

DPI on these boards runs through the RP1 chip and has no Circle driver. The
Pi 500's only 15 kHz route is DPI over its header (it has no composite jack, V).
This is deferred. Board C's design does not depend on it: the same GPIO
signals feed the same buffer when a driver exists.

## 9. Licences

| Part | Licence |
| --- | --- |
| The emulator, including AHAL and the Circle patches | GPLv3 |
| The bridge firmware (a separate project) | MIT |
| BTstack inside the bridge firmware | The Raspberry Pi agreement in the pico-sdk (`LICENSE.RP`) |

The bridge firmware is its own repository, with the Pico SDK, TinyUSB for the
device stack and BTstack for Bluetooth. A sensible layout is `firmware/` with
`usb/`, `bluetooth/`, `keyboard/` per profile and `config/`; `hardware/` with
one folder per adapter; and `docs/` with the protocol, connector
specifications and assembly.

BTstack. The source as BlueKitchen publishes it is under a BSD-style licence
with a fourth clause limiting use to personal benefit and no commercial
purpose, with commercial licences on request (V: BTstack `LICENSE`). That is
not the licence the Pico SDK ships. The pico-sdk's `pico_btstack` component
carries `LICENSE.RP`, an agreement under which Raspberry Pi grants a Customer,
meaning any purchaser of a Pico W, Pico WH, Pico 2 W, Pico 2 WH or RM2, a
non-exclusive, non-transferable, non-sublicensable, irrevocable, perpetual,
worldwide licence to use, copy, store, develop, modify and transmit BTstack in
order to use it with or integrate it into those products or Customer Products
(products the Customer makes or distributes that use or derive from them), and
to distribute BTstack as part of those products or their documentation or
SDKs. All use is limited to those products (V: pico-sdk, `LICENSE.RP`).

Reading, which is not legal advice (D): MIT firmware that links BTstack and
runs on a Pico 2 W is allowed. Three conditions follow.

- The firmware targets a Pico W, Pico WH, Pico 2 W, Pico 2 WH or RM2 module,
  and the licensee is a purchaser of one. Not an RP2040 board without the
  radio, and not a Pi. The licence names no fee, attribution or field-of-use
  limit beyond that.
- The licence is non-sublicensable, so the MIT licence covers the bridge's own
  code only. BTstack's files stay under `LICENSE.RP` and keep BlueKitchen's
  notices. The licence does not require it, but the repository ships the text
  of `LICENSE.RP` beside them.
- Anyone who rebuilds the firmware for another board needs BlueKitchen's terms
  for that build. The Pico and Pico 2 builds of Board A therefore leave
  Bluetooth out.

The GPLv3 emulator never contains BTstack. On the Pi the bridge is a USB
device and the emulator sees only its descriptors and frames. Codecs beyond SBC
(aptX, LDAC, AAC) carry their own licences and are not used; BTstack ships SBC
only (V).

## 10. Phases

1. Prove the input interface. Read and measure the Electron keyboard (section
   12), then fix the standard adapter connector and the pin allocation. Build the
   Electron adapter and Board A. Write keyboard scanning and the USB keyboard,
   bind the vendor interface in Circle, and test all keys, modifiers,
   rollover, BREAK and the caps LED against the Pi. The emulator's Electron model
   is being built alongside and is the consumer of the matrix report.
2. Composite video test. Enable the Pi 4's composite output with
   `enable_tvout=1` and check 50 Hz output and pacing on a television.
3. DPI proof. On a Pi 4, set the legacy DPI parameters from `config.txt` under
   Circle, read the pixel clock and the sync pins with a scope, test the
   combined-sync bit, then build Board C for a monitor with a DIN-6 input.
4. Generalise input. Matrix report for every profile. BBC, Master, Master Compact
   and Atom adapters. Diagnostics and configuration. Bluetooth input as an
   optional addition on the Pico 2 W.
5. Emulator mouse. USB HID mouse on the Pi, common mouse events, an AMX backend
   on a user port, checked with original AMX ROMs.
6. AHAL. Inventory, resolver, ownership and conflict handling, ROM and RAM
   mapping, GPIO resource ownership, configuration and menu.
7. Electron expansions in the emulator: Plus 1, Plus 3, AP5, Slogger Master RAM
   Board and the OSTC, as virtual providers first.
8. Physical expansion. Document the Electron and BBC expansion connectors
   electrically, choose the local bus logic, build a safe bus monitor, add ROM
   import, then live peripherals, then true passthrough where needed.
9. Bluetooth audio. A2DP source, once the radio-sharing cost is measured.
10. Pi 5, Pi 500 and Pi 500+ DPI, when a driver exists. The super Electron is
    pinned for after the original hardware is complete.

Bluetooth input and the DPI proof are independent of each other and are done in
whichever order the hardware arrives.

## 11. Open questions for the user

1. Splitting an AP5. The AP5 has one 6522 chip at &FCB0. The 2014 redesign adds
   a second socket for the same chip, so its "two ports" are the A side and the
   B side of one 6522 and share its timers, interrupt flags and IRQ line. The
   emulator treats the chip as the unit that has one owner. Board B could only
   give one side to a virtual device and keep the other physical if it routes
   individual registers between the emulator and the real chip, and nothing may
   then need the shared registers on the side it does not own. Do you want
   Board B designed with per-register routing, or is one owner per VIA enough?
   The specifications currently assume one owner per VIA.
2. Pi 5 and Pi 500 live GPIO. Live bus work needs the Pi's header driven in real
   time, and the header on those boards sits behind the RP1 chip. Do you want
   Board B to support the Pi 5, Pi 500 and Pi 500+ at all, or only the Pi 3B+
   and Pi 4, with the newer boards limited to USB devices?
3. Gamepads. A Bluetooth gamepad can feed the Acorn analogue port (joystick
   axes and fire buttons), a user-port joystick, or keyboard keys. Which should
   be the default, and should the analogue port be real hardware on Board A (the
   spare ADC pins) or only virtual?
4. Keyboard checks. Which machines can be opened and measured: an Electron
   (pin order, diode orientation, sense voltage), a BBC (the PL13 pin list and
   LED polarity), a Master 128 (two PL24 pins) and a Master Compact (the
   connector)? Each answer removes a U from section 5.
5. Mounting. Does the Pi stay outside the Electron case, with Board A and the
   keyboard inside, or is the Pi to go inside? The Pi 500 cannot go inside;
   the Pi 4 might.
6. Video. Which 15 kHz displays do you have for the DPI test: an Acorn monitor
   with a DIN-6 TTL input, a SCART television, or only composite?

Smaller points left to the schematic and layout: the connector maker and pitch
for each adapter, the final USB vendor and product ID, the hot-plug policy, ROM
identification, the first supported expansion hardware, and the measured cost
of A2DP and the HID host sharing the radio.

## 12. To measure or read before a PCB

1. Pi 4 DPI under Circle with the legacy `config.txt` path: does the firmware
   produce a DPI signal, on which pins, and does a 16 MHz pixel clock appear at
   16.000 MHz with the 1024 by 312 timing? Does `dpi_output_format` bit 8 put
   combined sync on GPIO 1, and with what polarity? Is `display_default_lcd=1`
   needed, and does a `gpio=` list covering only the wired pins work? On the
   Pi 3B+, does DPI plus HDMI need `max_framebuffers=2` (V: legacy video
   options; the Pi 4 default is 2)?
2. Pi 500: whether DPI is reachable from a bare-metal kernel at all.
3. Electron keyboard: diode orientation and drop, the low level on a sense line
   with its scan line driven low, the caps LED and BREAK behaviour with the
   original keyboard on a running machine, and the pin order of A0 to A4 on pins
   18 to 22 on the physical cable.
4. The BBC PL13 pin list, the Master PL24 pins 8 and 12, KBD SW and BAT, the
   Master Compact keyboard connector and the Atom keyboard connector.
5. The Acorn RGB inputs of the target monitor: threshold against a 3.3 V and a
   5 V swing, input impedance, the sync polarity it needs, and whether pin 6
   must supply or draw power.
6. Pico 2 W radio current with Bluetooth active (HID host and A2DP source), the
   whole-board 3V3 load, and the RP2350 stepping against erratum RP2350-E9.
7. The Electron's internal dimensions and whether a metal shield exists.
8. Supply sequencing: the keyboard's 5 V and the Pico's 3.3 V come up together
   from one USB feed; confirm no pad sees 5 V without IOVDD.
9. Pi2SCART and RGB-Pi pins and levels, the SCART levels for fast blanking and
   function select, and the Pi 4 AV jack pin order.
10. The AMX, Plus 1 and AP5 hardware facts marked U in the AHAL specification.
11. The 74LVC07 class open-drain buffer, the FET and the TVS part against their
    datasheets.

## 13. Cautions

1. Verify every connector pinout against the primary schematic and the physical
   hardware before connecting anything. The pin tables here are not
   manufacturing data.
2. Pico GPIO is 3.3 V and, on the RP2040, not 5 V tolerant. Keep it away from
   5 V and from legacy expansion signals.
3. Do not connect legacy expansion power pins to a controller without a full
   power-domain design.
4. USB is for HID and management. It is not for 6502 bus cycles.
5. A detected board is not an identified board. Probing that writes to legacy
   hardware can at best say "inferred".
6. An imported ROM image is not a live physical ROM.
7. Never let two devices drive one bus resource. Ownership is explicit. The same
   goes for pins on the Pi's header.
8. A user port has one owner. The 6522 behind it is shared state; the
   specifications say where a port can be split from its neighbour and where it
   cannot.
9. Keep original keyboards and cables; adapters are reversible.
10. Do not set `NO_USB_SOF_INTR` in the Circle build. On the Pi 1 to 3 it clamps
    interrupt endpoint intervals to 20 ms.
11. Keep the Pico 2 W antenna at a board edge, clear of metal and copper.
12. Do not enable `enable_tvout` on a Pi 4 expecting HDMI to remain.

## 14. References

Primary documents:

- Acorn Electron Service Manual (0405001): keyboard circuit, connector, RGB
  and composite outputs.
- Acorn Support Group Application Note 238: port pinouts of the Electron, BBC B,
  B+, Master 128 and Master Compact.
- Acorn Electron Application Note 015: expansion bus and timing.
- BBC Microcomputer Service Manual, and A. D. Derrick, A Hardware Guide for the
  BBC Microcomputer: keyboard, user port, 1 MHz bus.
- Master Series and Master Compact service manuals.
- Motorola MC6847 datasheet.
- Pico, Pico 2 and Pico 2 W datasheets; RP2350 and RP2040 datasheets; pico-sdk
  board headers and `LICENSE.RP`.
- Raspberry Pi documentation: config.txt video options, display parallel
  interface, power supplies, Pi 500 product brief.
- TI SN74LVC245A, SN74AHCT245, SN74HC595, SN74HC165 and TXB0108 datasheets;
  Microchip MCP23017 (DS20001952).

Software:

- [pico-sdk](https://github.com/raspberrypi/pico-sdk)
- [TinyUSB](https://github.com/hathach/tinyusb)
- [BTstack](https://github.com/bluekitchen/btstack)
- [Circle](https://github.com/rsta2/circle)
- [Pi1MHz](https://github.com/hoglet67/Pi1MHz) and
  [PiTubeDirect](https://github.com/hoglet67/PiTubeDirect): prior art for the
  1 MHz bus and the Tube over GPIO.
- [VGA666](https://github.com/fenlogic/vga666): a DPI to analogue board.
