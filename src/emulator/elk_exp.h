#ifndef ELK_EXP_H
#define ELK_EXP_H

/* Devices on the Electron's 1 MHz expansion bus, &FC00 to &FDFF.
 *
 * The Plus 3 puts a WD1770 at &FCC4 with a drive control latch at &FCC0, the
 * same bits as the B+'s disc interface: bits 0 and 1 select the drive, bit 2
 * the side, bit 3 single density and bit 5 low resets the chip. The chip's
 * INTRQ and DRQ are wired to NMI. Time is counted in 2 MHz ticks. */

#include <stddef.h>
#include <stdint.h>

#include "wd1770.h"

#define ELK_EXP_PLUS3 0x02u

typedef struct
{
    unsigned flags;
    wd1770_t wdc;
    uint8_t drive_control;
} elk_exp_t;

void elk_exp_init(elk_exp_t *e);
void elk_exp_reset(elk_exp_t *e, int cold);

/* Read a bus address. Returns non-zero and sets *value when a device claims
 * it. 'effects' is zero for a debugger peek. */
int elk_exp_read(elk_exp_t *e, uint16_t addr, uint64_t now, int effects,
                 uint8_t *value);
void elk_exp_write(elk_exp_t *e, uint16_t addr, uint8_t value, uint64_t now);

/* Run timed devices up to 'now'; the level of the NMI line. */
int elk_exp_nmi(elk_exp_t *e, uint64_t now);

#endif
