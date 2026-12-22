#ifndef SN76489_H
#define SN76489_H

/* SN76489 sound generator of the BBC Micro and Master: three square-wave
 * tone channels and a noise channel, clocked at 4 MHz / 16 = 250 kHz. The
 * register behaviour follows beebjit: a tone period of 0 counts as 1024,
 * the 15-bit noise shift register restarts on every noise write, and the
 * attenuation steps are 2 dB with 15 silent.
 *
 * Output is mono signed 16-bit at 48 kHz. The 250 kHz output goes through
 * two passes of a 7.2 kHz Butterworth low-pass, as in beebjit, so periods
 * too short to hear do not alias. Each sample is the average of the
 * filtered output over its 250/48 chip ticks, through a DC blocker, so a
 * 50 Hz field of 5000 ticks gives exactly 960 samples. Samples collect in a
 * ring that keeps the newest SN76489_RING of them. */

#include <stddef.h>
#include <stdint.h>

#define SN76489_CLOCK 250000u
#define SN76489_RATE 48000u
#define SN76489_RING 8192u

typedef struct
{
    uint16_t period[4];
    uint16_t counter[4];
    uint8_t output[4];
    uint8_t volume[4];
    uint8_t latched;
    uint8_t noise_control;
    uint16_t noise_rng;

    uint32_t phase;
    int32_t sum;
    uint32_t sum_count;
    int32_t lp_x[2][2];
    int64_t lp_y[2][2];
    int32_t dc_in;
    int32_t dc_out;

    int16_t ring[SN76489_RING];
    size_t head;
    size_t count;
} sn76489_t;

/* Power-on state: every channel at full volume on its lowest tone and
 * periodic noise, as beebjit starts, which MOS silences during boot. */
void sn76489_reset(sn76489_t *sn);

/* One byte from the slow data bus while write enable is low. */
void sn76489_write(sn76489_t *sn, uint8_t value);

/* Advance by 'ticks' 250 kHz chip clocks, adding samples to the ring. */
void sn76489_run(sn76489_t *sn, uint32_t ticks);

/* Move up to 'cap' of the oldest samples in the ring to 'out'. */
size_t sn76489_take(sn76489_t *sn, int16_t *out, size_t cap);

#endif
