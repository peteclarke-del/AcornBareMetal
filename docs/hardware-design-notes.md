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
