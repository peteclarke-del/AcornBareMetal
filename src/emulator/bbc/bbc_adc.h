#ifndef BBC_ADC_H
#define BBC_ADC_H

/* uPD7002 analogue to digital converter at &FEC0-&FEC3 on the Model B, B+
 * and Master 128. Four channels: 0 and 1 are the X and Y of the first
 * joystick, 2 and 3 of the second. Time is counted in 2 MHz cycles.
 *
 * Write &FEC0: bits 0-1 channel, bit 3 selects a 12-bit conversion (clear
 * for 8-bit). Read &FEC0 for the status: bit 7 busy, bit 6 complete, bits
 * 5-4 the top two result bits. &FEC1 and &FEC2 hold the result as a 16-bit
 * left-justified value. The end of conversion output is the system VIA's
 * CB1: high while busy, falling when the result is ready. */

#include <stdint.h>

#include "joy.h"

#define BBC_ADC_IDLE UINT64_MAX
#define BBC_ADC_CYCLES_8BIT 8000u   /* 4 ms */
#define BBC_ADC_CYCLES_12BIT 20000u /* 10 ms */

typedef struct
{
    uint8_t status;
    uint8_t high, low;
    uint8_t latch;
    uint8_t cb1;
    uint16_t chan[4];
    uint64_t done;
} bbc_adc_t;

/* Power-on state with both sticks centred. */
void bbc_adc_init(bbc_adc_t *a);
/* Power-on state of the chip; the sticks keep their positions. */
void bbc_adc_reset(bbc_adc_t *a);
/* Stick 0 or 1. Takes effect at the next conversion started. */
void bbc_adc_set_stick(bbc_adc_t *a, int port, const joy_stick_t *s);
uint8_t bbc_adc_read(const bbc_adc_t *a, unsigned reg);
void bbc_adc_write(bbc_adc_t *a, unsigned reg, uint8_t value, uint64_t now);
/* Finish a conversion that is due. Call when now >= a->done. */
void bbc_adc_run(bbc_adc_t *a, uint64_t now);

#endif
