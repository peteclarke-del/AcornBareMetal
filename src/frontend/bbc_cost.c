#include "bbc_cost.h"

#include <stddef.h>

/* Picture size, measured at 720p on the MODE 7 prompt (stretch +4800, whole
 * +2380), scaled by 2.25 for the pixels of a 1080p screen. */
static const unsigned k_picture_k[BBC_PICTURE_COUNT] = {
    0u,     /* 4:3 */
    10800u, /* stretch */
    5400u,  /* whole */
};

/* Scanlines: measured at 720p at 240 for a MODE 2 loop and 444 for the
 * MODE 7 prompt stretched, scaled by 2.25 for a 1080p screen. Light and
 * strong run the same code. */
static const unsigned k_scanlines_k[BBC_SCANLINES_COUNT] = {
    0u,
    1000u,
    1000u,
};

/* Status bar: about 1 k a field to read the machine's front panel, and one
 * row redrawn (about 60 k) when a field changes it. Averaged over a busy
 * disc loop; the "statusbar" scenario of qemu-perf measures it. */
static const unsigned k_statusbar_k[BBC_STATUSBAR_COUNT] = {
    0u,
    100u, /* on */
    100u, /* only on activity */
};

unsigned bbc_cost_picture_k(bbc_picture_t picture)
{
    return (unsigned)picture < BBC_PICTURE_COUNT ? k_picture_k[picture]
                                                 : k_picture_k[BBC_PICTURE_STRETCH];
}

unsigned bbc_cost_scanlines_k(bbc_scanlines_t scanlines)
{
    return (unsigned)scanlines < BBC_SCANLINES_COUNT
               ? k_scanlines_k[scanlines]
               : k_scanlines_k[BBC_SCANLINES_STRONG];
}

unsigned bbc_cost_statusbar_k(bbc_statusbar_mode_t bar)
{
    return (unsigned)bar < BBC_STATUSBAR_COUNT ? k_statusbar_k[bar]
                                               : k_statusbar_k[BBC_STATUSBAR_ON];
}

unsigned bbc_cost_options_k(bbc_picture_t picture, bbc_scanlines_t scanlines,
                            bbc_statusbar_mode_t bar)
{
    return bbc_cost_picture_k(picture) + bbc_cost_scanlines_k(scanlines) +
           bbc_cost_statusbar_k(bar);
}

int bbc_cost_fits(const bbc_host_t *host, bbc_picture_t picture,
                  bbc_scanlines_t scanlines, bbc_statusbar_mode_t bar)
{
    unsigned extra = bbc_cost_options_k(picture, scanlines, bar);

    if (extra == 0u)
    {
        return 1;
    }
    return BBC_COST_BASE_K + extra * BBC_COST_MARGIN_X10 / 10u <=
           host->budget_k;
}

void bbc_cost_effective(const bbc_host_t *host, bbc_picture_t picture,
                        bbc_scanlines_t scanlines, bbc_statusbar_mode_t bar,
                        bbc_picture_t *picture_out,
                        bbc_scanlines_t *scanlines_out,
                        bbc_statusbar_mode_t *bar_out)
{
    if (!bbc_cost_fits(host, picture, BBC_SCANLINES_OFF, BBC_STATUSBAR_OFF))
    {
        picture = BBC_PICTURE_4_3;
    }
    if (!bbc_cost_fits(host, picture, scanlines, BBC_STATUSBAR_OFF))
    {
        scanlines = BBC_SCANLINES_OFF;
    }
    if (!bbc_cost_fits(host, picture, scanlines, bar))
    {
        bar = BBC_STATUSBAR_OFF;
    }
    *picture_out = picture;
    *scanlines_out = scanlines;
    *bar_out = bar;
}

void bbc_cost_latch_init(bbc_cost_latch_t *latch)
{
    latch->picture = -1;
    latch->scanlines = -1;
    latch->bar = -1;
}

unsigned bbc_cost_resolve(const bbc_host_t *board, bbc_host_family_t override,
                          bbc_picture_t picture, bbc_scanlines_t scanlines,
                          bbc_statusbar_mode_t bar, bbc_cost_latch_t *latch,
                          bbc_picture_t *picture_out,
                          bbc_scanlines_t *scanlines_out,
                          bbc_statusbar_mode_t *bar_out)
{
    bbc_host_t host = *board;
    unsigned due = 0u;

    if (override != BBC_HOST_UNKNOWN)
    {
        bbc_host_make(&host, override, 0u);
    }
    bbc_cost_effective(&host, picture, scanlines, bar, picture_out,
                       scanlines_out, bar_out);
    if (*picture_out != picture)
    {
        if (latch->picture != (int)picture)
        {
            due |= BBC_COST_DROPPED_PICTURE;
        }
        latch->picture = (int)picture;
    }
    else
    {
        latch->picture = -1;
    }
    if (*scanlines_out != scanlines)
    {
        if (latch->scanlines != (int)scanlines)
        {
            due |= BBC_COST_DROPPED_SCANLINES;
        }
        latch->scanlines = (int)scanlines;
    }
    else
    {
        latch->scanlines = -1;
    }
    if (*bar_out != bar)
    {
        if (latch->bar != (int)bar)
        {
            due |= BBC_COST_DROPPED_BAR;
        }
        latch->bar = (int)bar;
    }
    else
    {
        latch->bar = -1;
    }
    return due;
}

const char *bbc_cost_needs(bbc_picture_t picture, bbc_scanlines_t scanlines,
                           bbc_statusbar_mode_t bar)
{
    static const char *const k_text[BBC_HOST_FAMILIES] = {
        "any board", "any board", "a Pi 3 or later", "a Pi 4 or later",
        "a Pi 5 or later",
    };

    /* Families run weakest to strongest; unknown counts as the Zero 2 W. */
    for (unsigned f = BBC_HOST_ZERO2W; f < BBC_HOST_FAMILIES; f++)
    {
        bbc_host_t host;

        bbc_host_make(&host, (bbc_host_family_t)f, 0u);
        if (bbc_cost_fits(&host, picture, scanlines, bar))
        {
            return k_text[f];
        }
    }
    return "a faster board";
}
