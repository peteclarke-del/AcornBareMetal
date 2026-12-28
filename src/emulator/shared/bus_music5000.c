/* Music 5000 emulation, after the model in the Pi1MHz project.
 *
 * Copyright (C) 2016 Darren Izzard (B-Em model, from Beech)
 * Copyright (C) 2015 Darren Izzard (Beech)
 * Adapted for this emulator: the channel update, antilog table and pan
 * table are the original's; the register store, write replay and output
 * stage are new.
 *
 * This program is free software; you can redistribute it and/or modify it
 * under the terms of the GNU General Public License as published by the
 * Free Software Foundation; either version 2 of the License, or (at your
 * option) any later version.
 *
 * This program is distributed in the hope that it will be useful, but
 * WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the GNU General
 * Public License for more details. */

#include "bus_music5000.h"
#include "bus_wlog.h"

#include <stdlib.h>
#include <string.h>

/* Waveform n, entry a, in the 4 KB of JIM RAM the synth owns. The hardware
 * ignores one address bit, so waveforms interleave with the registers. */
#define WAVEFORM(n, a) \
    (((unsigned)(n) << 8) | (((unsigned)(n) << 7) & 128u) | (unsigned)(a))
#define WFTOP 0x0E00u

#define FREQ_LO(c) (*((c) + 0x00))
#define FREQ_MID(c) (*((c) + 0x10))
#define FREQ_HI(c) (*((c) + 0x20))
#define WAVESEL_REG(c) (*((c) + 0x50))
#define AMP(c) (*((c) + 0x60))
#define CTL(c) (*((c) + 0x70))
#define FREQ(c) \
    ((uint32_t)FREQ_LO(c) | ((uint32_t)FREQ_MID(c) << 8) | \
     ((uint32_t)FREQ_HI(c) << 16))
#define PHASESET(c) ((FREQ_LO(c) & 1u) != 0u)
#define WAVESEL(c) (WAVESEL_REG(c) >> 4)
#define MODULATE(c) ((CTL(c) & 0x20u) != 0u)
#define INVERT(c) ((CTL(c) & 0x10u) != 0u)
#define PAN(c) (CTL(c) & 0xFu)

/* The chip clocks at 6 MHz / 128 = 46875 Hz; the host runs at 48000, so
 * every phase increment is scaled by 125/128. */
#define FREQ_MUL 125u

/* Mix to 16-bit range: 2^22 over the reference PWM range of 5333. */
#define OUT_SCALE ((int32_t)(4194304 / 5333))

#define REST_RECHECK 128u

struct bus_music5000
{
    unsigned gain;
    uint8_t cpu_ram[0x1000]; /* what the host reads back */
    uint8_t ram[0x1000];     /* what the synth sees, after replay */
    uint32_t phase[16];
    uint8_t amplitude[16];
    uint8_t modulate;    /* channel 7's output: channel 0's bank next sample */
    uint8_t modulate_hi; /* channel 15's output: channel 8's bank */
    int sleft, sright;
    int32_t err_left, err_right;
    /* The host side logs writes; audio_post hands them to the synth side,
     * which may run on another core while the host runs the next field. */
    bus_wlog_t cpu_log;
    bus_wlog_t synth_log;
    int resync;        /* the host log overflowed: copy cpu_ram across */
    int posted;        /* audio_post ran and audio has not */
    uint64_t latest;   /* newest host time seen */
    uint64_t base;     /* host time of the next frame to hand out */
    uint64_t job_base; /* host time of the first frame of this render */
    int based;
};

static const uint8_t k_pan[16] = {0, 0, 0, 0, 0, 0, 0, 0,
                                  6, 6, 6, 5, 4, 3, 2, 1};
static int k_antilog[128];
static int antilog_ready;

static void antilog_init(void)
{
    /* 12-bit antilog as per the AM6070 datasheet. */
    for (unsigned n = 0; n < 128u; n++)
    {
        unsigned s = n & 15u;
        unsigned c = n >> 4;

        k_antilog[n] = (int)((1u << c) * ((s << 1) + 33u)) - 33;
    }
    antilog_ready = 1;
}

bus_music5000_t *bus_music5000_create(unsigned gain)
{
    bus_music5000_t *m = (bus_music5000_t *)calloc(1, sizeof *m);

    if (m == NULL)
    {
        return NULL;
    }
    if (!antilog_ready)
    {
        antilog_init();
    }
    m->gain = gain > 256u ? 256u : gain;
    return m;
}

void bus_music5000_destroy(bus_music5000_t *m)
{
    free(m);
}

static int synth_silent(const bus_music5000_t *m)
{
    const uint8_t *c = m->ram + WFTOP;

    if ((m->modulate | m->modulate_hi) != 0u)
    {
        return 0;
    }
    for (int i = 0; i < 16; i++, c++)
    {
        if ((m->amplitude[i] | AMP(c) | (CTL(c) & 0x20u)) != 0u)
        {
            return 0;
        }
    }
    return 1;
}

static void update_channels(bus_music5000_t *m)
{
    int sleft = 0;
    int sright = 0;
    uint8_t modulate = m->modulate;

    for (int i = 0; i < 16; i++)
    {
        const uint8_t *c;
        int c4d;
        int sample;
        int sign;

        if (i == 8)
        {
            /* Channel 7 feeds channel 0, channel 15 feeds channel 8. */
            m->modulate = modulate;
            modulate = m->modulate_hi;
        }
        c = m->ram + WFTOP + modulate + i;
        if (!PHASESET(c))
        {
            uint32_t sum = ((FREQ(c) * FREQ_MUL) >> 7) + m->phase[i];

            m->phase[i] = sum & 0xFFFFFFu;
            c4d = (sum & (1u << 24)) != 0u;
            if (c4d)
            {
                m->amplitude[i] = AMP(c);
            }
        }
        else
        {
            m->phase[i] = FREQ(c);
            c4d = 0;
        }
        if (m->amplitude[i] == 0u && !MODULATE(c))
        {
            modulate = 0;
            continue;
        }
        sample = m->ram[WAVEFORM(WAVESEL(c), m->phase[i] >> 17)];
        sign = sample & 0x80;

        /* Amplitude and wave combine in the log domain, as one 8-bit
         * add; a result with the sign bit unchanged is too small to hear. */
        sample += m->amplitude[i];
        modulate = (MODULATE(c) && (sign != 0 || c4d)) ? 128u : 0u;
        if (((sign ^ sample) & 0x80) != 0)
        {
            int pan = k_pan[PAN(c)];

            sample = k_antilog[sample & 0x7F];
            if (INVERT(c))
            {
                sign ^= 0x80;
            }
            if (sign != 0)
            {
                sample = -sample;
            }
            sleft += sample * pan;
            sright += sample * (6 - pan);
        }
    }
    m->sleft = sleft;
    m->sright = sright;
    m->modulate_hi = modulate;
}

static int32_t to_out(bus_music5000_t *m, int v, int32_t *err)
{
    int64_t acc = (int64_t)(v * (int)m->gain) * OUT_SCALE + *err;
    int32_t out = (int32_t)(acc >> 16);

    *err = (int32_t)(acc - ((int64_t)out * 65536));
    if (out < -32768)
    {
        out = -32768;
        *err = 0;
    }
    if (out > 32767)
    {
        out = 32767;
        *err = 0;
    }
    return out;
}

static uint8_t m5_read(void *ctx, unsigned addr, uint64_t now, int effects)
{
    bus_music5000_t *m = (bus_music5000_t *)ctx;

    (void)effects;
    if (now > m->latest)
    {
        m->latest = now;
    }
    return m->cpu_ram[(((addr >> 8) & 0xFu) << 8) | (addr & 0xFFu)];
}

static void m5_write(void *ctx, unsigned addr, uint8_t value, uint64_t now)
{
    bus_music5000_t *m = (bus_music5000_t *)ctx;
    unsigned off = (((addr >> 8) & 0xFu) << 8) | (addr & 0xFFu);

    if (now > m->latest)
    {
        m->latest = now;
    }
    m->cpu_ram[off] = value;
    if (bus_wlog_full(&m->cpu_log))
    {
        /* Out of room: the writes land early, as one copy at the next post. */
        m->resync = 1;
        bus_wlog_clear(&m->cpu_log);
    }
    bus_wlog_push(&m->cpu_log, now, off, value);
}

static void replay_until(bus_music5000_t *m, uint64_t t)
{
    const bus_wlog_entry_t *w;

    while ((w = bus_wlog_front(&m->synth_log)) != NULL && w->at <= t)
    {
        m->ram[w->reg] = w->value;
        bus_wlog_pop(&m->synth_log);
    }
}

/* Host cycles per output frame, in 1/256ths: 2 MHz over 48 kHz. */
#define CYCLES_PER_FRAME_Q8 ((2000000u * 256u) / BUS_MUSIC5000_RATE)

/* Host side: fix the output window for 'frames' and pass on the writes
 * logged so far. The synth side may then run without touching the host's
 * state. */
static void m5_post(void *ctx, unsigned frames)
{
    bus_music5000_t *m = (bus_music5000_t *)ctx;
    uint64_t span = ((uint64_t)frames * CYCLES_PER_FRAME_Q8) >> 8;

    /* Keep the replay clock close behind the newest write, so a field's
     * writes land inside the field that follows them. */
    if (!m->based || m->latest > m->base + 4u * span ||
        m->latest + 4u * span < m->base)
    {
        m->base = m->latest > span ? m->latest - span : 0u;
        m->based = 1;
    }
    m->job_base = m->base;
    m->base += span;
    if (m->resync)
    {
        memcpy(m->ram, m->cpu_ram, sizeof m->ram);
        bus_wlog_clear(&m->synth_log);
        bus_wlog_clear(&m->cpu_log);
        m->resync = 0;
    }
    while (m->cpu_log.count != 0u)
    {
        const bus_wlog_entry_t *w = bus_wlog_front(&m->cpu_log);

        if (bus_wlog_full(&m->synth_log))
        {
            const bus_wlog_entry_t *old = bus_wlog_front(&m->synth_log);

            m->ram[old->reg] = old->value;
            bus_wlog_pop(&m->synth_log);
        }
        bus_wlog_push(&m->synth_log, w->at, w->reg, w->value);
        bus_wlog_pop(&m->cpu_log);
    }
    m->posted = 1;
}

static void m5_audio(void *ctx, int32_t *lr, unsigned frames)
{
    bus_music5000_t *m = (bus_music5000_t *)ctx;
    uint64_t span = ((uint64_t)frames * CYCLES_PER_FRAME_Q8) >> 8;
    unsigned f = 0;

    if (!m->posted)
    {
        m5_post(ctx, frames);
    }
    m->posted = 0;
    while (f < frames)
    {
        unsigned n = frames - f;
        uint64_t t;

        if (m->synth_log.count == 0 && synth_silent(m))
        {
            break;
        }
        if (n > REST_RECHECK && m->synth_log.count == 0)
        {
            n = REST_RECHECK;
        }
        for (unsigned k = 0; k < n; k++, f++)
        {
            t = m->job_base + (((uint64_t)f * CYCLES_PER_FRAME_Q8) >> 8);
            if (m->synth_log.count != 0)
            {
                replay_until(m, t);
            }
            update_channels(m);
            lr[2u * f] += to_out(m, m->sleft, &m->err_left);
            lr[2u * f + 1u] += to_out(m, m->sright, &m->err_right);
        }
    }
    replay_until(m, m->job_base + span);
}

static void m5_reset(void *ctx, int cold)
{
    bus_music5000_t *m = (bus_music5000_t *)ctx;

    (void)cold;
    memset(m->cpu_ram, 0, sizeof m->cpu_ram);
    memset(m->ram, 0, sizeof m->ram);
    memset(m->phase, 0, sizeof m->phase);
    memset(m->amplitude, 0, sizeof m->amplitude);
    m->modulate = m->modulate_hi = 0;
    bus_wlog_clear(&m->cpu_log);
    bus_wlog_clear(&m->synth_log);
    m->resync = m->posted = 0;
    m->based = 0;
}

static void m5_destroy(void *ctx)
{
    bus_music5000_destroy((bus_music5000_t *)ctx);
}

void bus_music5000_device(bus_music5000_t *m, bus1m_device_t *out)
{
    *out = (bus1m_device_t){0};
    out->id = "music5000";
    out->jim = 1;
    out->jim_shadow = 1;
    out->jim_lo = BUS_MUSIC5000_PAGE_LO;
    out->jim_hi = BUS_MUSIC5000_PAGE_HI;
    out->read = m5_read;
    out->write = m5_write;
    out->reset = m5_reset;
    out->audio_post = m5_post;
    out->audio = m5_audio;
    out->destroy = m5_destroy;
    out->ctx = m;
}
