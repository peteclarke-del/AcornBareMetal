#include "sn76489.h"

#include <string.h>

/* Output level of one channel at each attenuation, 2 dB a step, scaled so
 * four channels at full volume stay inside 16 bits. */
static const int16_t k_level[16] = {8191, 6506, 5168, 4105, 3261, 2590,
                                    2057, 1634, 1298, 1031, 819,  651,
                                    517,  411,  326,  0};

/* DC blocker pole, 0.9995 in 1.15 fixed point: a corner near 4 Hz. */
#define DC_POLE 32752
#define DC_ONE 32768

/* Butterworth low-pass at 7.2 kHz for a 250 kHz input, coefficients in
 * 4.28 fixed point. LP_A1 is set so the DC gain is exactly 1. Fixed point
 * keeps the output bit-identical on every build. */
#define LP_SHIFT 28
#define LP_B0 1944088
#define LP_A1 (-468486385)
#define LP_A2 207827281

static uint16_t noise_period(const sn76489_t *sn)
{
    switch (sn->noise_control & 3u)
    {
    case 0:
        return 0x10u;
    case 1:
        return 0x20u;
    case 2:
        return 0x40u;
    default:
        return sn->period[2];
    }
}

void sn76489_reset(sn76489_t *sn)
{
    memset(sn, 0, sizeof(*sn));
    sn->noise_control = 2u;
    sn->period[3] = 0x40u;
}

void sn76489_write(sn76489_t *sn, uint8_t value)
{
    int channel;

    if ((value & 0x80u) != 0u)
    {
        sn->latched = (uint8_t)(value & 0x70u);
    }
    channel = (sn->latched >> 5) & 3;
    if ((sn->latched & 0x10u) != 0u)
    {
        sn->volume[channel] = (uint8_t)(value & 0x0Fu);
        return;
    }
    if (channel == 3)
    {
        sn->noise_control = (uint8_t)(value & 0x07u);
        sn->period[3] = noise_period(sn);
        sn->noise_rng = 1u << 14;
        return;
    }
    if ((value & 0x80u) != 0u)
    {
        sn->period[channel] =
            (uint16_t)((sn->period[channel] & 0x3F0u) | (value & 0x0Fu));
    }
    else
    {
        sn->period[channel] = (uint16_t)((sn->period[channel] & 0x00Fu) |
                                         ((value & 0x3Fu) << 4));
    }
    if (channel == 2 && (sn->noise_control & 3u) == 3u)
    {
        sn->period[3] = sn->period[2];
    }
}

/* One 250 kHz tick: returns the summed output of the four channels. The
 * noise counter runs at half the listed rate and the shift register moves
 * on every second expiry, so the noise periods fit in ten bits. */
static int32_t tick(sn76489_t *sn)
{
    int32_t level = 0;

    for (int c = 0; c < 4; c++)
    {
        uint16_t counter = (uint16_t)((sn->counter[c] - 1u) & 0x3FFu);
        uint8_t out;

        if (counter == 0u)
        {
            counter = sn->period[c];
            sn->output[c] ^= 1u;
            if (c == 3 && sn->output[3] != 0u)
            {
                if ((sn->noise_control & 4u) == 0u)
                {
                    sn->noise_rng >>= 1;
                    if (sn->noise_rng == 0u)
                    {
                        sn->noise_rng = 1u << 14;
                    }
                }
                else
                {
                    unsigned bit = (sn->noise_rng ^ (sn->noise_rng >> 1)) & 1u;

                    sn->noise_rng =
                        (uint16_t)((sn->noise_rng >> 1) | (bit << 14));
                }
            }
        }
        sn->counter[c] = counter;
        out = c == 3 ? (uint8_t)(sn->noise_rng & 1u) : sn->output[c];
        if (out != 0u)
        {
            level += k_level[sn->volume[c]];
        }
    }
    return level;
}

/* One biquad pass. x is a whole sample, the result and y history are in
 * 16.16 fixed point. */
static int64_t lowpass(int32_t *xh, int64_t *yh, int32_t x)
{
    int64_t in = (int64_t)x + 2 * (int64_t)xh[0] + xh[1];
    int64_t y = (LP_B0 * (in * 65536) - (int64_t)LP_A1 * yh[0] -
                 (int64_t)LP_A2 * yh[1] + ((int64_t)1 << (LP_SHIFT - 1))) >>
                LP_SHIFT;

    xh[1] = xh[0];
    xh[0] = x;
    yh[1] = yh[0];
    yh[0] = y;
    return y;
}

static int32_t filter(sn76489_t *sn, int32_t x)
{
    int64_t y = lowpass(sn->lp_x[0], sn->lp_y[0], x);

    y = lowpass(sn->lp_x[1], sn->lp_y[1], (int32_t)((y + 32768) >> 16));
    return (int32_t)((y + 32768) >> 16);
}

static void emit(sn76489_t *sn, int32_t x)
{
    int32_t y = x - sn->dc_in +
                (int32_t)((int64_t)sn->dc_out * DC_POLE / DC_ONE);

    sn->dc_in = x;
    sn->dc_out = y;
    if (y > INT16_MAX)
    {
        y = INT16_MAX;
    }
    else if (y < INT16_MIN)
    {
        y = INT16_MIN;
    }
    audio_ring_push(&sn->ring, (int16_t)y);
}

/* A low-pass stage fed zero that returns the state it holds, and whose
 * output rounds to zero. Fixed point leaves the state at a small constant
 * after the input stops, not at zero. */
static int stage_at_rest(const int32_t *xh, const int64_t *yh)
{
    int64_t y = (-(int64_t)LP_A1 * yh[0] - (int64_t)LP_A2 * yh[1] +
                 ((int64_t)1 << (LP_SHIFT - 1))) >>
                LP_SHIFT;

    return xh[0] == 0 && xh[1] == 0 && y == yh[0] && yh[0] == yh[1] &&
           yh[0] > -32768 && yh[0] < 32768;
}

/* True when every channel is at attenuation 15 and the filters and the
 * sample sum are at rest: the output stays zero whatever the tone and noise
 * state does, so only that state and the DC blocker need to move on. */
static int at_rest(const sn76489_t *sn)
{
    for (int c = 0; c < 4; c++)
    {
        if (k_level[sn->volume[c]] != 0)
        {
            return 0;
        }
    }
    return sn->sum == 0 && stage_at_rest(sn->lp_x[0], sn->lp_y[0]) &&
           stage_at_rest(sn->lp_x[1], sn->lp_y[1]);
}

/* Skip 'n' ticks of a muted chip in which no counter reaches its expiry:
 * the counters step down and the samples that fall due are all zero input
 * to the DC blocker. */
static void skip_quiet(sn76489_t *sn, uint32_t n)
{
    uint64_t total = (uint64_t)sn->phase + (uint64_t)n * SN76489_RATE;
    uint64_t emits = total / SN76489_CLOCK;

    for (int c = 0; c < 4; c++)
    {
        sn->counter[c] = (uint16_t)((sn->counter[c] - n) & 0x3FFu);
    }
    if (emits == 0u)
    {
        sn->sum_count += n;
    }
    else
    {
        /* Tick at which the last sample fell due, counting from 1. */
        uint64_t last = (emits * SN76489_CLOCK - sn->phase + SN76489_RATE - 1u) /
                        SN76489_RATE;

        sn->sum_count = (uint32_t)(n - last);
        for (uint64_t i = 0; i < emits; i++)
        {
            emit(sn, 0);
        }
    }
    sn->phase = (uint32_t)(total % SN76489_CLOCK);
}

/* Ticks until the next counter expiry, counting that tick. */
static uint32_t quiet_span(const sn76489_t *sn)
{
    uint32_t span = 1024u;

    for (int c = 0; c < 4; c++)
    {
        uint32_t left = sn->counter[c] == 0u ? 1024u : sn->counter[c];

        if (left < span)
        {
            span = left;
        }
    }
    return span;
}

void sn76489_run(sn76489_t *sn, uint32_t ticks)
{
    while (ticks != 0u)
    {
        if (at_rest(sn))
        {
            uint32_t span = quiet_span(sn) - 1u;

            if (span > ticks)
            {
                span = ticks;
            }
            if (span != 0u)
            {
                skip_quiet(sn, span);
                ticks -= span;
                continue;
            }
        }
        ticks--;
        sn->sum += filter(sn, tick(sn));
        sn->sum_count++;
        sn->phase += SN76489_RATE;
        if (sn->phase >= SN76489_CLOCK)
        {
            sn->phase -= SN76489_CLOCK;
            emit(sn, sn->sum / (int32_t)sn->sum_count);
            sn->sum = 0;
            sn->sum_count = 0;
        }
    }
}

size_t sn76489_take(sn76489_t *sn, int16_t *out, size_t cap)
{
    return audio_ring_take(&sn->ring, out, cap);
}
