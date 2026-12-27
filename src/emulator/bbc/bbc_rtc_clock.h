#ifndef BBC_RTC_CLOCK_H
#define BBC_RTC_CLOCK_H

/* The time-keeping half of the Master 128's MC146818: the ten time and
 * alarm registers advance from emulated CPU cycles, and the A, B and C
 * registers behave as the datasheet describes (divider, UIP, the periodic,
 * alarm and update flags, BCD or binary, 12 or 24 hour).
 *
 * The registers live in a byte array indexed as on the chip. Time is
 * counted in CPU cycles at 2 MHz. */

#include <stdint.h>

#define BBC_RTC_CYCLES_PER_SECOND 2000000u

typedef struct
{
    uint64_t origin;  /* the cycle at which the oscillator count was zero */
    uint64_t ticks;   /* 32.768 kHz ticks processed so far */
} bbc_rtc_clock_t;

/* Start counting from this cycle. */
void bbc_rtc_clock_start(bbc_rtc_clock_t *c, uint64_t now);

/* Bring the registers up to the cycle 'now'. */
void bbc_rtc_clock_advance(bbc_rtc_clock_t *c, uint8_t *regs, uint64_t now);

/* Register A as read: UIP is set in the 244 us before an update. */
uint8_t bbc_rtc_clock_reg_a(const bbc_rtc_clock_t *c, const uint8_t *regs,
                            uint64_t now);

/* Register C as read: returns the flags and clears them. */
uint8_t bbc_rtc_clock_read_c(uint8_t *regs);

/* Recompute register C bit 7 after a write to register B. */
void bbc_rtc_clock_update_irq(uint8_t *regs);

/* The interrupt output (register C bit 7). */
int bbc_rtc_clock_irq(const uint8_t *regs);

/* Set the time in the format register B selects. year is 0 to 99, month
 * 1 to 12, day 1 to 31, hour 0 to 23. The day of the week is computed. */
void bbc_rtc_clock_set(uint8_t *regs, unsigned year, unsigned month,
                       unsigned day, unsigned hour, unsigned minute,
                       unsigned second);

/* The time as set by bbc_rtc_clock_set, decoded from the registers. */
void bbc_rtc_clock_get(const uint8_t *regs, unsigned *year, unsigned *month,
                       unsigned *day, unsigned *hour, unsigned *minute,
                       unsigned *second);

#endif
