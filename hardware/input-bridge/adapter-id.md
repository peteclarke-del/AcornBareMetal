# Adapter identification descriptor, format 1.0

Each machine adapter carries a 24LC02B-compatible 2 kbit I2C EEPROM at 7-bit
address 0x50 (A0 to A2 grounded), powered from the connector's +3V3. Board A
pulls SDA and SCL up with 4.7 kohm. Write protect is held high by 10 kohm on
the adapter, with a pad to ground it while programming.

The descriptor is bytes 0 to 15. The rest of the EEPROM is reserved and reads
0xFF.

| Offset | Size | Meaning | Electron adapter |
| ---: | ---: | --- | --- |
| 0 | 4 | Magic, ASCII | `ACIN` |
| 4 | 1 | Format major | 0x01 |
| 5 | 1 | Format minor | 0x00 |
| 6 | 1 | Keyboard profile, as in the [bridge protocol](../../docs/input-bridge-protocol.md): 1 Electron, 2 BBC B or B+, 3 Master, 4 Master Compact, 5 Atom | 0x01 |
| 7 | 1 | Adapter type | 0x01, Electron keyboard adapter |
| 8 | 1 | Adapter hardware revision | 0x01 |
| 9 | 1 | Capabilities: bit 0 LED0, bit 1 BREAK, others zero | 0x03 |
| 10 | 2 | Adapter current budget in mA, little-endian; 0 is unspecified | 0x0000 until measured |
| 12 | 2 | Reserved, zero | 0x0000 |
| 14 | 2 | CRC-16/CCITT-FALSE of bytes 0 to 13, little-endian | 0x8576 |

The CRC has polynomial 0x1021, initial value 0xFFFF, no reflection and no
final XOR. The Electron descriptor is:

```
41 43 49 4E 01 00 01 01 01 03 00 00 00 00 76 85
```

The firmware reads the descriptor before it enables the scan outputs. On a
missing EEPROM, a bad magic or CRC, an unknown major version, profile or
adapter type it leaves the scan outputs disabled and the LEDs off, and reports
the fault over USB. The `profile` setting of the bridge protocol overrides the
descriptor for testing.

The programming tool and the firmware must build and check the descriptor
from this one definition.
