# Input bridge hardware, revision B

Status: connectivity specification, not built. No schematic or PCB exists and
nothing here is a manufacturing release.

Design data for the wired keyboard bridge described in the
[hardware design notes](../../docs/hardware-design-notes.md), sections 4 and 5:

- Board A, the carrier for a Pico, Pico 2 or Pico 2 W, with the scan drivers,
  the sense conditioning, four LED sinks and the 40-way adapter connector.
- The Electron adapter, which takes the original 22-way keyboard cable to the
  40-way connector and carries the identification EEPROM.

The USB side is in the [input bridge protocol](../../docs/input-bridge-protocol.md).

| File | Holds |
| --- | --- |
| [electrical-design.md](electrical-design.md) | The circuits, values and layout constraints |
| [adapter-id.md](adapter-id.md) | The 16-byte descriptor in the adapter's EEPROM |
| [test-plan.md](test-plan.md) | Bring-up stages and acceptance criteria |
| [open-items.md](open-items.md) | What must be closed before a board is ordered |
| `design/connector_40way.csv` | The 40-way pinout, the reference for this revision |
| `design/electron_22way.csv` | The Electron keyboard connector, with how each pin is known |
| `design/board_a_net_schedule.csv`, `design/electron_adapter_net_schedule.csv` | Signal-level connectivity of each board |
| `design/bom_board_a.csv`, `design/bom_electron_adapter.csv` | Candidate parts; every line is provisional |
| `netlists/*.xml` | KiCad-format netlists of the connectors and ICs |
| `schematics/*.svg` | Block diagrams |

## Against revision A

Revision A put the keyboard's sense lines straight into a 74LVC245 at 3.3 V.
A pressed Electron key pulls its row low through a series diode, to about
0.7 V, against an input low limit of 0.8 V. Revision B puts a 5 V Schmitt
trigger in front:

1. Two 74HC14 at 5 V take R0 to R7; their outputs feed the 74LVC245, which
   now only translates 5 V logic to 3.3 V.
2. The 74HC14 inverts, so the firmware inverts the sampled sense byte.
3. Board A adds a 47 kohm pull-up to +5 V on each of R0 to R7. The Electron
   keyboard keeps its own 15 kohm pull-ups.
4. Pin 2 of the 40-way connector is +3V3, as in the design notes.

## The netlists

The XML files import into the KiCad PCB editor (File, Import, Netlist) and
carry references, values and pin-to-net membership for the connectors, ICs,
FETs, fuse, button and status LED. They are a starting point for a schematic,
not a substitute for one:

- No resistor or capacitor is in them. The series resistors, pull-ups, gate
  resistors and decouplers of [electrical-design.md](electrical-design.md) and
  the bills of materials are added in the schematic. Until then each connector
  pin joins its IC pin directly.
- The debug UART (GP0, GP1) has no header in the Board A netlist.
- The unused inputs of U5 (pins 11, 13) and U7 (pins 5, 9, 11, 13) are open and
  must be tied to a rail.
- The EEPROM's write-protect pin has no pull-up or pad on its net.
- The Electron adapter's 22-way footprint is a placeholder.

IC pin numbers were checked against the SOIC pinouts of the 74HC595, 74LVC07,
74HC14, 74LVC245 and 74HC165, and the Pico pins against the GPIO allocation in
the design notes.

## Before a board is ordered

Everything in [open-items.md](open-items.md) marked critical or high: the
22-way connector identified and measured, the order of A0 to A4 checked on the
cable, the sense thresholds measured on a real keyboard, the current measured,
exact parts and footprints chosen, a KiCad schematic and layout that pass ERC
and DRC, and the case fit checked.
