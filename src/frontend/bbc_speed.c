#include "bbc_speed.h"

#include <string.h>

static const char *const names[BBC_FASTFWD_COUNT] = {"off", "2x", "4x",
                                                     "unlimited"};

static const char *const rate_names[BBC_OVERCLOCK_COUNT] = {"off", "2x", "4x",
                                                            "8x", "max"};

const char *bbc_overclock_name(bbc_overclock_t rate)
{
    return (unsigned)rate < BBC_OVERCLOCK_COUNT ? rate_names[rate]
                                                : rate_names[0];
}

int bbc_overclock_parse(const char *text, bbc_overclock_t *rate)
{
    for (int i = 0; i < BBC_OVERCLOCK_COUNT; i++)
    {
        if (text != NULL && strcmp(text, rate_names[i]) == 0)
        {
            *rate = (bbc_overclock_t)i;
            return 0;
        }
    }
    return -1;
}

unsigned bbc_fastfwd_fields(bbc_fastfwd_t mode, unsigned field_us)
{
    unsigned fit;
    unsigned want;

    if (mode == BBC_FASTFWD_OFF || (unsigned)mode >= BBC_FASTFWD_COUNT)
    {
        return 1u;
    }
    fit = field_us == 0u ? BBC_FASTFWD_MAX_FIELDS
                         : BBC_FASTFWD_BUDGET_US / field_us;
    if (fit > BBC_FASTFWD_MAX_FIELDS)
    {
        fit = BBC_FASTFWD_MAX_FIELDS;
    }
    if (fit < 1u)
    {
        fit = 1u;
    }
    want = mode == BBC_FASTFWD_2X ? 2u : mode == BBC_FASTFWD_4X ? 4u : fit;
    return want < fit ? want : fit;
}

const char *bbc_fastfwd_name(bbc_fastfwd_t mode)
{
    return (unsigned)mode < BBC_FASTFWD_COUNT ? names[mode] : names[0];
}

int bbc_fastfwd_parse(const char *text, bbc_fastfwd_t *mode)
{
    for (int i = 0; i < BBC_FASTFWD_COUNT; i++)
    {
        if (text != NULL && strcmp(text, names[i]) == 0)
        {
            *mode = (bbc_fastfwd_t)i;
            return 0;
        }
    }
    return -1;
}

void bbc_governor_init(bbc_governor_t *g)
{
    g->ratio = 2u;
    g->fields = 0u;
    g->busy_us = 0u;
    g->hold = 0u;
}

unsigned bbc_governor_field(bbc_governor_t *g, unsigned busy_us,
                            unsigned ceiling)
{
    unsigned long long avg;

    if (ceiling < 2u)
    {
        ceiling = 2u;
    }
    if (g->ratio > ceiling)
    {
        g->ratio = ceiling;
    }
    g->busy_us += busy_us;
    if (++g->fields < BBC_MAX_WINDOW)
    {
        return g->ratio;
    }
    avg = g->busy_us / g->fields;
    g->fields = 0u;
    g->busy_us = 0u;
    if (avg > BBC_MAX_TARGET_US)
    {
        if (g->ratio > 2u)
        {
            g->ratio /= 2u;
            g->hold = BBC_MAX_HOLD_WINDOWS;
        }
    }
    else if (g->hold > 0u)
    {
        g->hold--;
    }
    else if (avg < BBC_MAX_RAISE_US && g->ratio < ceiling)
    {
        g->ratio *= 2u;
    }
    return g->ratio;
}
