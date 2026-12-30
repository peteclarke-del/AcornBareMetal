#ifndef BBC_HUDCLK_H
#define BBC_HUDCLK_H

/* The speed readout's clock line: the emulated CPU clock and the ARM clock
 * the emulator is running on, as "2.00 MHz  Pi 1400". */

#include <stddef.h>

/* The longest line, "16.00 MHz  Pi 2400", with its terminator. */
#define BBC_HUDCLK_MAX 19

typedef struct
{
    unsigned emulated_khz; /* the 6502's clock in force, 2000 for stock */
    unsigned host_mhz;     /* the ARM clock; 0 when it cannot be read */
} bbc_hudclk_in_t;

/* Write the line, truncated to cap. Values are clamped so the text never
 * exceeds BBC_HUDCLK_MAX - 1 characters. */
void bbc_hudclk_format(char *out, size_t cap, const bbc_hudclk_in_t *in);

#endif
