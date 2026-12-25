#include "tape_pcm.h"

#define SILENCE_SPAN (256 * 256)

static uint32_t decay_shift(uint32_t rate)
{
    return rate <= 12000u ? 12u : (rate <= 24000u ? 13u : 14u);
}

void tape_pcm_reset(tape_pcm_t *p)
{
    uint32_t rate = p->rate;

    *p = (tape_pcm_t){0};
    p->rate = rate;
    p->decay = decay_shift(rate);
}

int tape_pcm_init(tape_pcm_t *p, uint32_t rate)
{
    if (rate < TAPE_PCM_MIN_RATE || rate > TAPE_PCM_MAX_RATE)
    {
        return -1;
    }
    p->rate = rate;
    tape_pcm_reset(p);
    return 0;
}

/* Sample index (16 fractional bits) to 16 MHz ticks. */
static uint64_t to_ticks(const tape_pcm_t *p, uint64_t t)
{
    uint64_t whole = t >> 16;
    uint64_t frac = t & 0xFFFFu;
    uint64_t rate = p->rate;

    return (whole / rate) * 16000000u +
           ((whole % rate) * 16000000u) / rate +
           (frac * 16000000u) / (rate << 16);
}

static void emit(tape_pcm_t *p)
{
    uint64_t e = to_ticks(p, p->crossed);

    if (e <= p->last_edge && p->last_edge != 0)
    {
        e = p->last_edge + 1u;
    }
    p->last_edge = e;
    p->queue[(p->head + p->count) % TAPE_PCM_QUEUE] = e;
    p->count++;
}

static void step(tape_pcm_t *p, int32_t sample)
{
    int32_t s = sample * 256;
    int32_t span, mid, x, trigger;

    if (!p->started)
    {
        p->started = 1;
        p->hi = p->lo = s;
    }
    if (s > p->hi)
    {
        p->hi = s;
    }
    if (s < p->lo)
    {
        p->lo = s;
    }
    span = p->hi - p->lo;
    p->hi -= span >> p->decay;
    p->lo += span >> p->decay;
    mid = (p->hi + p->lo) / 2;
    x = s - mid;
    p->level = (unsigned)(span / 256 / 128);
    if (p->level > 255u)
    {
        p->level = 255u;
    }
    if (p->index != 0 && ((p->prev < 0) != (x < 0)))
    {
        int64_t d = (int64_t)p->prev - x; /* never 0: the signs differ */
        int64_t f = d != 0 ? ((int64_t)(p->prev < 0 ? -p->prev : p->prev) *
                              65536) / (d < 0 ? -d : d)
                           : 0;

        p->crossed = ((p->index - 1u) << 16) + (uint64_t)f;
        p->have_cross = 1;
    }
    p->prev = x;
    p->index++;
    if (span < SILENCE_SPAN)
    {
        p->state = 0;
        p->have_cross = 0;
        return;
    }
    trigger = span / 4;
    if (x > trigger && p->state <= 0)
    {
        if (p->state != 0 && p->have_cross)
        {
            emit(p);
        }
        p->state = 1;
    }
    else if (x < -trigger && p->state >= 0)
    {
        if (p->state != 0 && p->have_cross)
        {
            emit(p);
        }
        p->state = -1;
    }
}

size_t tape_pcm_push(tape_pcm_t *p, const int16_t *samples, size_t count)
{
    size_t i;

    for (i = 0; i < count && p->count + 1u < TAPE_PCM_QUEUE; i++)
    {
        step(p, samples[i]);
    }
    return i;
}

int tape_pcm_pop(tape_pcm_t *p, uint64_t *edge)
{
    if (p->count == 0)
    {
        return 0;
    }
    *edge = p->queue[p->head];
    p->head = (p->head + 1u) % TAPE_PCM_QUEUE;
    p->count--;
    return 1;
}

int tape_pcm_ready(const tape_pcm_t *p)
{
    return p->count != 0;
}

unsigned tape_pcm_level(const tape_pcm_t *p)
{
    return p->level;
}
