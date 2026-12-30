# Open items before a board is ordered

| Priority | Item | Why | Closed by |
| --- | --- | --- | --- |
| Critical | Identify the 22-way keyboard cable connector | Gender, pitch, contact side and orientation set the footprint | Photographs of the cable end and a measured pitch, or the part number |
| Critical | Confirm the order of A0 to A4 on pins 18 to 22 | Read from a schematic image only | Continuity from the cable contacts to the matrix columns |
| Critical | Measure the sense levels | The pressed-row voltage and diode direction are unmeasured, and the margin to the 74HC14 threshold rests on them | Oscilloscope readings, pressed and released, for the worst keys |
| Critical | Read the datasheets of the exact 74HC14 and 74LVC245A parts | Thresholds at the supply used, 5 V input tolerance, pinout | Datasheet figures recorded against the part numbers |
| High | Measure current on a Pico, Pico 2 and Pico 2 W | Sets `bMaxPower` and the fuse | Readings at idle, scanning, pairing and streaming |
| High | Check the 3V3 budget | The adapter shares the Pico's regulator | Measured worst case under the limit |
| High | Choose connectors and footprints | A wrong footprint wastes a board | Maker's drawings against the footprints |
| High | Confirm the scan and sense timing | 1 kHz and 5 MHz are targets | Logic analyser capture and firmware counters |
| High | Draw the schematic and PCB in KiCad | The netlists hold connectivity for the ICs only | A project that passes ERC and DRC, reviewed |
| High | Measure the case | No dimensions or mounting points are known | A fit check in a real case |
| Medium | Decide the ESD protection | A handled cable can carry a discharge | A decision from cable length, enclosure and bench tests |
| Medium | Allocate the USB vendor and product ID and set `bMaxPower` | The test ID cannot ship and the current is unmeasured | An allocated ID and a measured figure |
| Medium | Check the emulator's vendor-class driver on the Pi 3B+, Pi 4 and Pi 5 | The host side has not run against hardware | Enumeration and report-interval logs from each board |
| Medium | Check the Electron key legends and cursor positions on a keyboard | Some positions in the profile are unverified | A key-by-key record |
