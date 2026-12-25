#include "bus_beebsid.h"

#include <stdlib.h>
#include <string.h>

#include "../../audio/fastsid/fastsid.h"
#include "../../audio/fastsid/maincpu.h"

/* FastSID reads the master clock for its register timing. */
CLOCK maincpu_clk;

#define LOG_MAX 1024
#define SID_REGS 25u

typedef struct
{
    uint64_t at;
    uint8_t reg;
    uint8_t value;
} logged_write_t;

struct bus_beebsid
{
    sound_t *psid;
    BYTE state[32];
    logged_write_t log[LOG_MAX];
    unsigned log_head, log_count;
    uint64_t latest;
    uint64_t base;
    int based;
};

/* Host cycles per output frame, in 1/256ths: 2 MHz over 48 kHz. */
#define CYCLES_PER_FRAME_Q8 ((2000000u * 256u) / BUS_BEEBSID_RATE)

static int sid_start(bus_beebsid_t *s)
{
    maincpu_clk = 0;
    memset(s->state, 0, sizeof s->state);
    s->psid = fastsid_hooks.open(s->state);
    if (s->psid == NULL)
    {
        return -1;
    }
    /* A factor of 1000 makes one sample per output frame. */
    if (!fastsid_hooks.init(s->psid, (int)BUS_BEEBSID_RATE, 1000000, 1000))
    {
        fastsid_hooks.close(s->psid);
        s->psid = NULL;
        return -1;
    }
    fastsid_hooks.reset(s->psid, maincpu_clk);
    return 0;
}

bus_beebsid_t *bus_beebsid_create(void)
{
    bus_beebsid_t *s = (bus_beebsid_t *)calloc(1, sizeof *s);

    if (s != NULL && sid_start(s) != 0)
    {
        free(s);
        return NULL;
    }
    return s;
}

void bus_beebsid_destroy(bus_beebsid_t *s)
{
    if (s != NULL)
    {
        if (s->psid != NULL)
        {
            fastsid_hooks.close(s->psid);
        }
        free(s);
    }
}

static uint8_t sid_read(void *ctx, unsigned addr, uint64_t now, int effects)
{
    (void)ctx;
    (void)addr;
    (void)now;
    (void)effects;
    return 0xFF;
}

static void sid_write(void *ctx, unsigned addr, uint8_t value, uint64_t now)
{
    bus_beebsid_t *s = (bus_beebsid_t *)ctx;
    unsigned reg = addr - BUS_BEEBSID_BASE;

    if (now > s->latest)
    {
        s->latest = now;
    }
    if (reg >= SID_REGS)
    {
        return;
    }
    if (s->log_count == LOG_MAX)
    {
        const logged_write_t *w = &s->log[s->log_head];

        fastsid_hooks.store(s->psid, w->reg, w->value);
        s->log_head = (s->log_head + 1u) % LOG_MAX;
        s->log_count--;
    }
    {
        logged_write_t *w = &s->log[(s->log_head + s->log_count) % LOG_MAX];

        w->at = now;
        w->reg = (uint8_t)reg;
        w->value = value;
        s->log_count++;
    }
}

static void apply_until(bus_beebsid_t *s, uint64_t t)
{
    while (s->log_count > 0 && s->log[s->log_head].at <= t)
    {
        const logged_write_t *w = &s->log[s->log_head];

        fastsid_hooks.store(s->psid, w->reg, w->value);
        s->log_head = (s->log_head + 1u) % LOG_MAX;
        s->log_count--;
    }
}

static void sid_audio(void *ctx, int32_t *lr, unsigned frames)
{
    bus_beebsid_t *s = (bus_beebsid_t *)ctx;
    uint64_t span = ((uint64_t)frames * CYCLES_PER_FRAME_Q8) >> 8;
    unsigned f = 0;
    SWORD chunk[256];

    if (!s->based || s->latest > s->base + 4u * span ||
        s->latest + 4u * span < s->base)
    {
        s->base = s->latest > span ? s->latest - span : 0u;
        s->based = 1;
    }
    while (f < frames)
    {
        unsigned n = frames - f;
        int delta = 0;

        /* Render up to the next register write, then apply it. */
        if (s->log_count != 0)
        {
            uint64_t at = s->log[s->log_head].at;
            uint64_t now = s->base + (((uint64_t)f * CYCLES_PER_FRAME_Q8) >> 8);

            if (at > now)
            {
                uint64_t ahead = ((at - now) << 8) / CYCLES_PER_FRAME_Q8;

                n = ahead < n ? (unsigned)ahead : n;
                n = n == 0u ? 1u : n;
            }
            else
            {
                n = 0;
            }
        }
        if (n > 256u)
        {
            n = 256u;
        }
        if (n > 0u)
        {
            maincpu_clk += (CLOCK)(((uint64_t)n * 1000000u) / BUS_BEEBSID_RATE);
            (void)fastsid_hooks.calculate_samples(s->psid, chunk, (int)n, 1,
                                                  &delta);
            for (unsigned k = 0; k < n; k++)
            {
                lr[2u * (f + k)] += chunk[k];
                lr[2u * (f + k) + 1u] += chunk[k];
            }
            f += n;
        }
        apply_until(s, s->base + (((uint64_t)f * CYCLES_PER_FRAME_Q8) >> 8));
    }
    s->base += span;
    apply_until(s, s->base);
}

static void sid_reset(void *ctx, int cold)
{
    bus_beebsid_t *s = (bus_beebsid_t *)ctx;

    (void)cold;
    s->log_head = s->log_count = 0;
    s->based = 0;
    fastsid_hooks.reset(s->psid, maincpu_clk);
}

static void sid_destroy(void *ctx)
{
    bus_beebsid_destroy((bus_beebsid_t *)ctx);
}

void bus_beebsid_device(bus_beebsid_t *s, bus1m_device_t *out)
{
    *out = (bus1m_device_t){0};
    out->id = "beebsid";
    out->fred_lo = BUS_BEEBSID_BASE;
    out->fred_hi = BUS_BEEBSID_BASE + 0x1Fu;
    out->read = sid_read;
    out->write = sid_write;
    out->reset = sid_reset;
    out->audio = sid_audio;
    out->destroy = sid_destroy;
    out->ctx = s;
}
