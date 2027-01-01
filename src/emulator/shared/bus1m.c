#include "bus1m.h"

#include <stdlib.h>
#include <string.h>

#define PAGE_SELECT 0xFCFDu
#define PAGE_HIGH 0xFCFEu
#define PAGE_LOW 0xFCFFu

struct bus1m
{
    unsigned window;
    bus1m_device_t dev[BUS1M_MAX_DEVICES];
    int count;
    uint8_t select;
    uint8_t page_high;
    uint8_t page_low;
    /* Sound rendered by another core, one chunk behind the machine. */
    int audio_async;
    void (*wake)(void *);
    void *wake_ctx;
    int job_state;        /* JOB_*, shared with the worker */
    int stalled;          /* the worker did not finish in time */
    unsigned job_frames;
    int32_t job_mix[2 * BUS1M_AUDIO_CHUNK];
};

enum { JOB_IDLE, JOB_POSTED, JOB_RUNNING, JOB_DONE };

static int job_settle(bus1m_t *b);

bus1m_t *bus1m_create(unsigned window_kind)
{
    bus1m_t *b = (bus1m_t *)calloc(1, sizeof *b);

    if (b != NULL)
    {
        b->window = window_kind;
    }
    return b;
}

void bus1m_destroy(bus1m_t *b)
{
    if (b == NULL)
    {
        return;
    }
    if (job_settle(b) != 0)
    {
        return; /* the worker may still hold the buffers: leave them */
    }
    for (int i = 0; i < b->count; i++)
    {
        if (b->dev[i].destroy != NULL)
        {
            b->dev[i].destroy(b->dev[i].ctx);
        }
    }
    free(b);
}

/* The window the AP5 is believed to pass; see the design notes. */
static int narrow_ok(unsigned a)
{
    return (a >= 0xFC00u && a <= 0xFC0Fu) || (a >= 0xFC80u && a <= 0xFC8Fu) ||
           (a >= 0xFCA0u && a <= 0xFCAFu) || a == PAGE_LOW;
}

static int in_window(const bus1m_t *b, unsigned lo, unsigned hi)
{
    if (b->window == BUS1M_WIDE)
    {
        return lo >= 0xFC00u && hi <= 0xFCFFu && lo <= hi;
    }
    for (unsigned a = lo; a <= hi && a <= 0xFCFFu; a++)
    {
        if (!narrow_ok(a))
        {
            return 0;
        }
    }
    return hi <= 0xFCFFu && lo >= 0xFC00u && lo <= hi;
}

int bus1m_add(bus1m_t *b, const bus1m_device_t *dev)
{
    if (b == NULL || dev == NULL || b->count >= BUS1M_MAX_DEVICES)
    {
        return -1;
    }
    if (dev->fred_hi != 0u || dev->fred_lo != 0u)
    {
        if (!in_window(b, dev->fred_lo, dev->fred_hi))
        {
            return -1;
        }
    }
    if (dev->jim)
    {
        /* The page registers must pass the window. */
        if (!in_window(b, PAGE_SELECT, PAGE_LOW) || dev->jim_lo > dev->jim_hi)
        {
            return -1;
        }
    }
    for (int i = 0; i < b->count; i++)
    {
        const bus1m_device_t *o = &b->dev[i];

        if (dev->fred_hi != 0u && o->fred_hi != 0u &&
            dev->fred_lo <= o->fred_hi && o->fred_lo <= dev->fred_hi)
        {
            return -1;
        }
        if (dev->jim && o->jim && !dev->jim_shadow && !o->jim_shadow &&
            dev->jim_lo <= o->jim_hi && o->jim_lo <= dev->jim_hi)
        {
            return -1;
        }
    }
    b->dev[b->count] = *dev;
    return b->count++;
}

int bus1m_count(const bus1m_t *b)
{
    return b->count;
}

static const bus1m_device_t *find_fred(const bus1m_t *b, unsigned addr)
{
    for (int i = 0; i < b->count; i++)
    {
        const bus1m_device_t *d = &b->dev[i];

        if (d->fred_hi != 0u && addr >= d->fred_lo && addr <= d->fred_hi)
        {
            return d;
        }
    }
    return NULL;
}

static const bus1m_device_t *find_jim(const bus1m_t *b, unsigned page)
{
    const bus1m_device_t *found = NULL;

    for (int i = 0; i < b->count; i++)
    {
        const bus1m_device_t *d = &b->dev[i];

        if (d->jim && page >= d->jim_lo && page <= d->jim_hi)
        {
            if (d->jim_shadow)
            {
                return d;
            }
            found = d;
        }
    }
    return found;
}

unsigned bus1m_jim_page(const bus1m_t *b)
{
    return ((unsigned)b->page_high << 8) | b->page_low;
}

unsigned bus1m_device_select(const bus1m_t *b)
{
    return b->select;
}

int bus1m_read(bus1m_t *b, uint16_t addr, uint64_t now, int effects,
               uint8_t *value)
{
    const bus1m_device_t *d;

    if (addr >= 0xFD00u && addr <= 0xFDFFu)
    {
        unsigned page = bus1m_jim_page(b);

        d = find_jim(b, page);
        if (d == NULL || d->read == NULL)
        {
            return 0;
        }
        *value = d->read(d->ctx, BUS1M_JIM | (page << 8) | (addr & 0xFFu), now,
                         effects);
        return 1;
    }
    if (addr < 0xFC00u || addr > 0xFCFFu)
    {
        return 0;
    }
    d = find_fred(b, addr);
    if (d != NULL && d->read != NULL)
    {
        *value = d->read(d->ctx, addr, now, effects);
        return 1;
    }
    if (b->count > 0 && addr >= PAGE_SELECT)
    {
        *value = addr == PAGE_SELECT ? b->select
                 : addr == PAGE_HIGH ? b->page_high
                                     : b->page_low;
        return 1;
    }
    return 0;
}

int bus1m_write(bus1m_t *b, uint16_t addr, uint8_t value, uint64_t now)
{
    const bus1m_device_t *d;

    if (addr >= 0xFD00u && addr <= 0xFDFFu)
    {
        unsigned page = bus1m_jim_page(b);

        d = find_jim(b, page);
        if (d == NULL)
        {
            return 0;
        }
        if (d->write != NULL)
        {
            d->write(d->ctx, BUS1M_JIM | (page << 8) | (addr & 0xFFu), value,
                     now);
        }
        return 1;
    }
    if (addr < 0xFC00u || addr > 0xFCFFu)
    {
        return 0;
    }
    d = find_fred(b, addr);
    if (d != NULL)
    {
        if (d->write != NULL)
        {
            d->write(d->ctx, addr, value, now);
        }
        return 1;
    }
    if (b->count > 0 && addr >= PAGE_SELECT)
    {
        if (addr == PAGE_SELECT)
        {
            b->select = value;
        }
        else if (addr == PAGE_HIGH)
        {
            b->page_high = value;
        }
        else
        {
            b->page_low = value;
        }
        return 1;
    }
    return 0;
}

void bus1m_run(bus1m_t *b, uint64_t now)
{
    for (int i = 0; i < b->count; i++)
    {
        if (b->dev[i].run != NULL)
        {
            b->dev[i].run(b->dev[i].ctx, now);
        }
    }
}

int bus1m_irq(bus1m_t *b, uint64_t now)
{
    for (int i = 0; i < b->count; i++)
    {
        if (b->dev[i].irq != NULL && b->dev[i].irq(b->dev[i].ctx, now))
        {
            return 1;
        }
    }
    return 0;
}

uint64_t bus1m_due(const bus1m_t *b, uint64_t now)
{
    uint64_t due = UINT64_MAX;

    for (int i = 0; i < b->count; i++)
    {
        const bus1m_device_t *d = &b->dev[i];
        uint64_t t;

        if (d->run == NULL && d->irq == NULL)
        {
            continue;
        }
        t = d->due != NULL ? d->due(d->ctx, now) : now + 1u;
        if (t < due)
        {
            due = t;
        }
    }
    return due;
}

int bus1m_has_audio(const bus1m_t *b)
{
    for (int i = 0; b != NULL && i < b->count; i++)
    {
        if (b->dev[i].audio != NULL)
        {
            return 1;
        }
    }
    return 0;
}

static int job_claim(bus1m_t *b)
{
    int want = JOB_POSTED;

    return __atomic_compare_exchange_n(&b->job_state, &want, JOB_RUNNING, 0,
                                       __ATOMIC_ACQUIRE, __ATOMIC_RELAXED);
}

static void job_run(bus1m_t *b)
{
    bus1m_audio(b, b->job_mix, b->job_frames);
    __atomic_store_n(&b->job_state, JOB_DONE, __ATOMIC_RELEASE);
}

/* Finish any job in flight: run it here if the worker has not started it,
 * else wait for the worker, for a bounded time. Leaves the state DONE or IDLE
 * and returns 0, or returns -1 with the worker still inside. */
#define JOB_WAIT_SPINS 20000000u

static int job_settle(bus1m_t *b)
{
    if (job_claim(b))
    {
        job_run(b);
    }
    for (unsigned spins = 0;
         __atomic_load_n(&b->job_state, __ATOMIC_ACQUIRE) == JOB_RUNNING;
         spins++)
    {
        if (spins >= JOB_WAIT_SPINS)
        {
            return -1;
        }
    }
    return 0;
}

static int16_t clamp16(int32_t v)
{
    return (int16_t)(v > 32767 ? 32767 : v < -32768 ? -32768 : v);
}

size_t bus1m_audio_mix(bus1m_t *b, const int16_t *mono, size_t n, int16_t *lr,
                       size_t cap)
{
    size_t out = 0;

    if (n > BUS1M_AUDIO_CHUNK)
    {
        n = BUS1M_AUDIO_CHUNK;
    }
    if (!b->audio_async)
    {
        for (size_t i = 0; i < n; i++)
        {
            b->job_mix[2 * i] = b->job_mix[2 * i + 1] = mono[i];
        }
        bus1m_audio(b, b->job_mix, (unsigned)n);
        for (size_t i = 0; i < 2 * n && i < cap; i++)
        {
            lr[i] = clamp16(b->job_mix[i]);
        }
        return n < cap / 2 ? n : cap / 2;
    }
    /* A worker that does not finish costs one wait; after that the sound is
     * silent until it does, so the fields keep their time. */
    if (b->stalled && __atomic_load_n(&b->job_state, __ATOMIC_ACQUIRE) == JOB_RUNNING)
    {
        out = n < cap / 2 ? n : cap / 2;
        memset(lr, 0, 2 * out * sizeof *lr);
        return out;
    }
    b->stalled = job_settle(b) != 0;
    if (b->stalled)
    {
        out = n < cap / 2 ? n : cap / 2;
        memset(lr, 0, 2 * out * sizeof *lr);
        return out;
    }
    if (__atomic_load_n(&b->job_state, __ATOMIC_ACQUIRE) == JOB_DONE)
    {
        out = b->job_frames < cap / 2 ? b->job_frames : cap / 2;
        for (size_t i = 0; i < 2 * out; i++)
        {
            lr[i] = clamp16(b->job_mix[i]);
        }
        __atomic_store_n(&b->job_state, JOB_IDLE, __ATOMIC_RELAXED);
    }
    else
    {
        /* Nothing rendered yet: a chunk of silence keeps the count. */
        out = n < cap / 2 ? n : cap / 2;
        memset(lr, 0, 2 * out * sizeof *lr);
    }
    for (size_t i = 0; i < n; i++)
    {
        b->job_mix[2 * i] = b->job_mix[2 * i + 1] = mono[i];
    }
    b->job_frames = (unsigned)n;
    for (int i = 0; i < b->count; i++)
    {
        if (b->dev[i].audio_post != NULL)
        {
            b->dev[i].audio_post(b->dev[i].ctx, (unsigned)n);
        }
    }
    __atomic_store_n(&b->job_state, JOB_POSTED, __ATOMIC_RELEASE);
    if (b->wake != NULL)
    {
        b->wake(b->wake_ctx);
    }
    return out;
}

void bus1m_audio_async(bus1m_t *b, void (*wake)(void *), void *ctx)
{
    b->wake = wake;
    b->wake_ctx = ctx;
    b->audio_async = 1;
}

void bus1m_audio_sync(bus1m_t *b)
{
    job_settle(b);
    __atomic_store_n(&b->job_state, JOB_IDLE, __ATOMIC_RELAXED);
    b->audio_async = 0;
    b->wake = NULL;
}

int bus1m_audio_step(bus1m_t *b)
{
    if (!job_claim(b))
    {
        return 0;
    }
    job_run(b);
    return 1;
}

void bus1m_audio(bus1m_t *b, int32_t *lr, unsigned frames)
{
    for (int i = 0; i < b->count; i++)
    {
        if (b->dev[i].audio != NULL)
        {
            b->dev[i].audio(b->dev[i].ctx, lr, frames);
        }
    }
}

void bus1m_reset(bus1m_t *b, int cold)
{
    job_settle(b);
    __atomic_store_n(&b->job_state, JOB_IDLE, __ATOMIC_RELAXED);
    if (cold)
    {
        b->select = b->page_high = b->page_low = 0;
    }
    for (int i = 0; i < b->count; i++)
    {
        if (b->dev[i].reset != NULL)
        {
            b->dev[i].reset(b->dev[i].ctx, cold);
        }
    }
}
