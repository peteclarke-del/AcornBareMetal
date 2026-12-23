#ifndef ELK_TIMING_H
#define ELK_TIMING_H

/* Bus cycle timing of the Electron. The ULA drives the CPU from either the
 * 2 MHz or the 1 MHz clock, both always running, so a 1 MHz cycle begins on
 * an even 2 MHz tick and a 2 MHz to 1 MHz change can lose one tick waiting
 * for the clocks to line up.
 *
 * A RAM access runs at 1 MHz. In modes 0 to 3 the ULA also reads the screen
 * during the first 40 us of every scan line with pixels, 80 ticks, and
 * holds the CPU's clock until it finishes. ROM runs at 2 MHz; the keyboard,
 * read through ROM space, and the 1 MHz bus at &FC00 to &FDFF run at 1 MHz.
 * (Timing as described in the MAME driver's ULA notes, from the ElectrEm
 * documentation.) */

typedef enum
{
    ELK_CLASS_RAM = 0,   /* motherboard RAM, &0000 to &7FFF */
    ELK_CLASS_FAST,      /* RAM the ULA does not see: 2 MHz, never held */
    ELK_CLASS_ROM,       /* OS, BASIC and expansion ROM */
    ELK_CLASS_KEYBOARD,  /* keyboard read in ROM space: 1 MHz */
    ELK_CLASS_BUS,       /* &FC00 to &FDFF, the 1 MHz bus */
    ELK_CLASS_ULA        /* &FE00 to &FEFF */
} elk_class_t;

/* Ticks per scan line and ticks the ULA spends fetching on each. */
#define ELK_LINE_TICKS 128u
#define ELK_FETCH_TICKS 80u
#define ELK_FIELD_LINES 312u
#define ELK_FIELD_TICKS (ELK_LINE_TICKS * ELK_FIELD_LINES)

/* Whether I/O at &FE00 runs at 1 MHz. The references disagree and neither
 * measured it, so the ULA registers are left at 2 MHz. */
#define ELK_ULA_REGISTERS_1MHZ 0
/* Whether the two blank lines in each mode 3 and 6 character row still hold
 * the CPU off RAM. */
#define ELK_BLANK_LINES_CONTEND 1

/* Ticks a bus cycle takes when the CPU starts it at tick 'tick' (0 to 127)
 * of scan line 'line' of the field in display mode 'mode'. The access
 * completes on the last of these ticks. */
unsigned elk_cycle_ticks(unsigned mode, unsigned line, unsigned tick,
                         elk_class_t access);

#endif
