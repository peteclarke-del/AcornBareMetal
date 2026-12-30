# Prototype test plan, revision B

## 0. Unpowered

1. Check IC orientation, connector keying and solder bridges.
2. Check there is no continuity from +5V or +3V3 to GND, or between them.
3. Check the 40-way connector's orientation and pin 1 mark.

## 1. Power, no keyboard

1. Power from a 5 V USB supply limited to 100 mA.
2. Measure +5V and +3V3 and record the idle current.
3. Check the 595 output enable is high through reset and every S line is
   released.
4. Check every R input settles high through its 47 kohm pull-up.
5. Check the 74HC14 outputs are low and U8's outputs are valid 3.3 V levels.
6. Check BREAK reads high and the LED sinks are off.

## 2. Scan driver

1. Capture SCAN_SER, SCAN_SRCLK, SCAN_RCLK and SCAN_OE_N on a logic analyser.
2. Drive one S line low at a time and check the rest stay released.
3. Check no two S lines are low together during an Electron scan.
4. Measure the low level and sink current into a 5 V pull-up with a
   representative load.

## 3. Sense path on a fixture

1. Pull each R input to 5 V through 15 kohm.
2. Switch each R input to ground through a diode, as the keyboard does.
3. Measure the 74HC14 input voltage and output state, released and pressed.
4. Check U8's outputs never pass 3.3 V and meet U9's input thresholds.
5. Check the firmware's inversion gives a 1 bit for a pressed key.

## 4. A real Electron keyboard

1. Check the connector pinout and diode direction by continuity before
   applying power.
2. Check the +5 V, ground and caps lock LED wiring.
3. Scan every key and compare with its legend.
4. Check key combinations and ghosting.
5. Check BREAK and the caps lock LED.
6. Capture the row waveform for the weakest pressed case and record its
   margin to the 74HC14 thresholds.
7. Tune the debounce from its 5 ms start with repeated presses.

## 5. USB and protocol

1. Check the composite device enumerates: the boot keyboard and the vendor
   interface.
2. Check the boot keyboard works on a host with no vendor driver.
3. Check the adapter descriptor is read and validated before scanning starts.
4. Check matrix snapshots, sequence numbers, the 1 ms report limit and the
   100 ms heartbeat.
5. Check `HELLO` brings an immediate snapshot and that losing the host
   releases every key.
6. Measure peak current against `bMaxPower`.
7. Check the emulator's vendor-class driver binds on the Pi 3B+, Pi 4 and
   Pi 5.

## Acceptance

- No Pico GPIO ever sees 5 V.
- The scan lines are released in reset and while no adapter is accepted.
- Every Electron key and BREAK reads correctly over repeated scans.
- The sense inputs have a recorded noise margin, pressed and released.
- The boot keyboard fallback works.
- Current, connectors, footprints and case fit are recorded.
