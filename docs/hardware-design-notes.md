# Hardware design notes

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
