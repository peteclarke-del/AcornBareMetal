# Electrical design, revision B

Marks as in the [hardware design notes](../../docs/hardware-design-notes.md):
**V** read in a primary source, **D** derived, **U** unverified. Unmarked
statements are design intent. Part numbers are candidates until the open
items are closed.

## Partition

Board A is the reusable carrier. A machine adapter presents that machine's
keyboard connector and an identification EEPROM on the 40-way connector. The
original keyboard and its ribbon are not modified. The Electron adapter is
the first.

## Controller pins

The GPIO allocation is the table in section 4 of the design notes. In short:
GP2 to GP5 drive the scan registers (data, shift clock, latch, output enable),
GP6 to GP8 read the sense register (data, clock, load), GP9 to GP12 gate the
LED sinks, GP13 is BREAK, GP14 and GP15 are the adapter's I2C bus, GP16 and
GP17 are AUX0 and AUX1, GP18 is the pairing button and GP19 the status LED.
GP0 and GP1 are the debug UART. GP20 to GP22 go to test pads and GP26 to GP28
stay free for a joystick adapter.

The firmware keeps the scan outputs disabled through reset and until both
shift registers hold the all-released pattern.

## Scan path

U1 and U2 are 74HC595 at 3.3 V, chained for 16 bits: U1 Q0 to Q7 are S0 to
S7, U2 Q0 to Q7 are S8 to S15. Their outputs feed U3 to U5, three 74LVC07A
hex open-drain buffers. Each buffer input has 10 kohm to 3V3, so a 595 output
that is high impedance at power-up reads as released. Each S line has 220 ohm
in series near the connector.

The 595 output enable is active low with 10 kohm to 3V3. Board A never drives
a scan line high; any pull-up is on the keyboard or the adapter. One line is
low at a time: select, sample the rows, release.

The Electron uses S0 to S13.

## Sense path

A pressed Electron key pulls its row low through the keyboard's series diode,
to about 0.7 V (D, design notes section 4). That is too close to the 0.8 V
input low limit of a 74LVC245 to rely on.

1. R0 to R7 each pass 220 ohm and enter a 74HC14 Schmitt-trigger inverter (U6,
   U7) powered from +5 V.
2. The 74HC14 outputs, at 5 V logic, drive the A side of U8, a 74LVC245A at
   3.3 V with DIR tied for A to B and output enable tied active. Its inputs
   accept 5.5 V (V: TI SN74LVC245A).
3. U8's B side feeds U9, a 74HC165 at 3.3 V.
4. The 74HC14 inverts, so the firmware inverts the sampled byte.

Board A has 47 kohm from each of R0 to R7 to +5 V, which defines the rows an
adapter leaves open (R4 to R7 on the Electron). In parallel with the
keyboard's 15 kohm it changes little.

The margin is the gap between the pressed-row voltage and the lowest
negative-going threshold the chosen 74HC14 guarantees at its supply, not the
typical figure (U: read the threshold table for the exact part, and measure
the row on a real keyboard). Unused 74HC14 inputs are tied to a rail.

## Sense timing

U9's load is GP8, its clock GP7 and its output GP6. The first target is a
5 MHz shift clock from PIO and a full 16-line pass in under 1 ms, a 1 kHz
matrix scan, with 5 ms eager debounce. All are targets until measured on the
board.

## LEDs, BREAK and AUX

LED0 to LED3 are low-side sinks, a BSS138-class N-channel FET each, with
100 ohm in series with the gate and 100 kohm from gate to ground. The LED's
supply and resistor are on the keyboard or the adapter. The Electron's caps
lock LED is LED0.

BREAK has 10 kohm to 3V3 on Board A and reaches GP13 through 1 kohm. The
Electron's BREAK switch grounds it.

AUX0 and AUX1 are 3.3 V lines with 100 ohm in series. They are not 5 V
tolerant.

## Adapter identification

The EEPROM is on the adapter. Its contents are in [adapter-id.md](adapter-id.md).

## Power and protection

The Pico's VBUS pin supplies +5 V. A resettable fuse feeds connector pin 1
and the 74HC14s. The 3V3 rail comes from the Pico module and serves the
logic and the adapter's EEPROM; the adapter's share stays under 50 mA. Each
IC has 100 nF beside it, and +5 V and +3V3 each have 10 uF near where they
are distributed.

A 0.5 A hold fuse is a candidate only. The fuse and the USB descriptor's
`bMaxPower` are set from measured inrush and steady current, with the Pico 2
W's radio on. ESD protection at the cable connectors is added if bench
handling shows the need, with a part whose capacitance suits these slow
lines.

## 40-way connector

The pinout is `design/connector_40way.csv` and matches the design notes. A
shrouded, keyed 2 by 20 header at 2.54 mm with a keyed cable. The key
orientation and the footprint need a mechanical check.

## Layout

- The Pico footprint and USB overhang follow the mechanical drawing of the
  module fitted.
- With a Pico 2 W, the antenna end sits at a board edge with the module's
  keep-out clear of copper, parts and ground pour.
- U1 to U5 sit by the scan pins of the 40-way connector; U6 to U9 sit
  together with short sense runs.
- The fuse sits at the VBUS entry, and the keyboard's +5 V is routed apart
  from the 3V3 logic.
- The adapter connector is at a board edge, with test pads for S0 to S15, R0
  to R7, BRK, LED0 to LED3, +5V, +3V3 and GND.
- Mounting holes and outline wait for a measured case.
