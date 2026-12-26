#ifndef BBC_TIMING_H
#define BBC_TIMING_H

#include <stdint.h>

/* Bus cycle timing of the BBC family. The CPU runs at 2 MHz. The 6522s, the
 * 6845, the ACIA, the serial ULA and the ADC are 1 MHz parts, and the 1 MHz
 * bus carries more of them, so an access to any of those holds the CPU clock
 * until the next 1 MHz edge and then lasts one 1 MHz cycle: two 2 MHz cycles,
 * or three when the access starts on the odd half of the 1 MHz cycle.
 *
 * The slow ranges follow the Model B page &FE memory map. The B+ keeps them;
 * the Master 128 moves its ADC to &FE18, inside the &FE00 range, and leaves
 * &FEC0-&FEDF unused, so holding it there costs nothing real. None of this
 * has been measured on hardware:
 *
 *   &FC00-&FDFF  FRED and JIM, the 1 MHz bus
 *   &FE00-&FE1F  6845, ACIA and serial ULA, ADC on the Master
 *   &FE40-&FE7F  system and user VIAs
 *   &FEC0-&FEDF  ADC on the B and B+
 *
 * The video ULA, ROM select, FDC, Econet and Tube run at 2 MHz. */

static inline int bbc_slow_address(uint16_t addr)
{
    return (addr >= 0xFC00u && addr <= 0xFE1Fu) ||
           (addr >= 0xFE40u && addr <= 0xFE7Fu) ||
           (addr >= 0xFEC0u && addr <= 0xFEDFu);
}

/* 2 MHz cycles the access at addr takes when it starts on machine cycle
 * 'cycles', whose even values are the 1 MHz edges (where the VIAs tick). */
static inline unsigned bbc_cycle_cost(uint16_t addr, uint64_t cycles)
{
    if (addr < 0xFC00u || !bbc_slow_address(addr))
    {
        return 1u;
    }
    return 2u + (unsigned)(cycles & 1u);
}

#endif
