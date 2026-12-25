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
};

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
