#include "bus_beebsid.h"
#include "bus_wlog.h"

#include <stdlib.h>
#include <string.h>

#include "../../audio/fastsid/fastsid.h"
#include "../../audio/fastsid/maincpu.h"

/* FastSID reads the master clock for its register timing. */
CLOCK maincpu_clk;

#define SID_REGS 25u

struct bus_beebsid
{
    sound_t *psid;
    BYTE state[32];
    /* As in the Music 5000: the host logs writes and audio_post hands them
     * to the synth side. */
    bus_wlog_t cpu_log;
    bus_wlog_t synth_log;
    uint8_t shadow[SID_REGS]; /* last value written, for a resync */
    int resync;
    int posted;
    uint64_t latest;
    uint64_t base;
    uint64_t job_base;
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
    s->shadow[reg] = value;
    if (bus_wlog_full(&s->cpu_log))
    {
        s->resync = 1;
        bus_wlog_clear(&s->cpu_log);
    }
    bus_wlog_push(&s->cpu_log, now, reg, value);
}

static void apply_until(bus_beebsid_t *s, uint64_t t)
{
    const bus_wlog_entry_t *w;

    while ((w = bus_wlog_front(&s->synth_log)) != NULL && w->at <= t)
    {
        fastsid_hooks.store(s->psid, (int)w->reg, w->value);
        bus_wlog_pop(&s->synth_log);
    }
}

/* Host side: fix the output window and pass on the logged writes. */
static void sid_post(void *ctx, unsigned frames)
{
    bus_beebsid_t *s = (bus_beebsid_t *)ctx;
    uint64_t span = ((uint64_t)frames * CYCLES_PER_FRAME_Q8) >> 8;

    if (!s->based || s->latest > s->base + 4u * span ||
        s->latest + 4u * span < s->base)
    {
        s->base = s->latest > span ? s->latest - span : 0u;
        s->based = 1;
    }
    s->job_base = s->base;
    s->base += span;
    if (s->resync)
    {
        for (unsigned r = 0; r < SID_REGS; r++)
        {
            fastsid_hooks.store(s->psid, (WORD)r, (WORD)s->shadow[r]);
        }
        bus_wlog_clear(&s->synth_log);
        bus_wlog_clear(&s->cpu_log);
        s->resync = 0;
    }
    while (s->cpu_log.count != 0u)
    {
        const bus_wlog_entry_t *w = bus_wlog_front(&s->cpu_log);

        if (bus_wlog_full(&s->synth_log))
        {
            const bus_wlog_entry_t *old = bus_wlog_front(&s->synth_log);

            fastsid_hooks.store(s->psid, (int)old->reg, old->value);
            bus_wlog_pop(&s->synth_log);
        }
        bus_wlog_push(&s->synth_log, w->at, w->reg, w->value);
        bus_wlog_pop(&s->cpu_log);
    }
    s->posted = 1;
}

static void sid_audio(void *ctx, int32_t *lr, unsigned frames)
{
    bus_beebsid_t *s = (bus_beebsid_t *)ctx;
    uint64_t span = ((uint64_t)frames * CYCLES_PER_FRAME_Q8) >> 8;
    unsigned f = 0;
    SWORD chunk[256];

    if (!s->posted)
    {
        sid_post(ctx, frames);
    }
    s->posted = 0;
    while (f < frames)
    {
        unsigned n = frames - f;
        int delta = 0;

        /* Render up to the next register write, then apply it. */
        if (s->synth_log.count != 0)
        {
            uint64_t at = bus_wlog_front(&s->synth_log)->at;
            uint64_t now = s->job_base + (((uint64_t)f * CYCLES_PER_FRAME_Q8) >> 8);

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
        apply_until(s, s->job_base + (((uint64_t)f * CYCLES_PER_FRAME_Q8) >> 8));
    }
    apply_until(s, s->job_base + span);
}

static void sid_reset(void *ctx, int cold)
{
    bus_beebsid_t *s = (bus_beebsid_t *)ctx;

    (void)cold;
    bus_wlog_clear(&s->cpu_log);
    bus_wlog_clear(&s->synth_log);
    s->resync = s->posted = 0;
    memset(s->shadow, 0, sizeof s->shadow);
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
    out->audio_post = sid_post;
    out->audio = sid_audio;
    out->destroy = sid_destroy;
    out->ctx = s;
}
