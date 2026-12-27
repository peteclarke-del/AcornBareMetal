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

/* Status bar: measured at 720p in a disc loop with the bar on, +34k a
 * field (only the items that changed are redrawn; idle it is +1k), scaled by
 * 2.25 for 1080p. The same for the bar on activity. */
static const unsigned k_statusbar_k[BBC_STATUSBAR_COUNT] = {
    0u,
    80u, /* on */
    80u, /* only on activity */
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
    latch->overclock = -1;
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

/* Measured instruction counts per field (k) of the overclocked loop on the
 * MODE 7 prompt: 5682 at 2x, 29408-16294 at 4x on the Master, 33088 at 8x.
 * A line through the 2x and 8x points, which sits above the 4x one. */
#define OVERCLOCK_FIXED_K 1114u
#define OVERCLOCK_TICK_K 4568u

static unsigned ratio_k(unsigned ratio)
{
    return ratio <= 1u ? 0u : OVERCLOCK_FIXED_K + (ratio - 1u) * OVERCLOCK_TICK_K;
}

unsigned bbc_cost_overclock_k(bbc_overclock_t rate)
{
    /* Max starts at 2x and climbs only while the fields stay short, so 2x is
     * its floor. */
    return rate == BBC_OVERCLOCK_MAX ? ratio_k(2u) : ratio_k(bbc_overclock_ratio(rate));
}

static int ratio_fits_k(const bbc_host_t *host, unsigned ratio, unsigned extra_k)
{
    return ratio <= 1u ||
           BBC_COST_BASE_K + (extra_k + ratio_k(ratio)) * BBC_COST_MARGIN_X10 / 10u <=
               host->budget_k;
}

static int ratio_fits(const bbc_host_t *host, unsigned ratio,
                      bbc_picture_t picture, bbc_scanlines_t scanlines,
                      bbc_statusbar_mode_t bar)
{
    return ratio_fits_k(host, ratio,
                        bbc_cost_options_k(picture, scanlines, bar));
}

int bbc_cost_overclock_fits(const bbc_host_t *host, bbc_overclock_t rate,
                            bbc_picture_t picture, bbc_scanlines_t scanlines,
                            bbc_statusbar_mode_t bar)
{
    unsigned ratio = rate == BBC_OVERCLOCK_MAX ? 2u : bbc_overclock_ratio(rate);

    return ratio_fits(host, ratio, picture, scanlines, bar);
}

bbc_overclock_t bbc_cost_overclock_effective_k(const bbc_host_t *host,
                                               bbc_overclock_t wanted,
                                               unsigned extra_k)
{
    if ((unsigned)wanted >= BBC_OVERCLOCK_COUNT)
    {
        return BBC_OVERCLOCK_OFF;
    }
    if (wanted == BBC_OVERCLOCK_MAX)
    {
        return ratio_fits_k(host, 2u, extra_k) ? BBC_OVERCLOCK_MAX
                                               : BBC_OVERCLOCK_OFF;
    }
    while (wanted != BBC_OVERCLOCK_OFF &&
           !ratio_fits_k(host, bbc_overclock_ratio(wanted), extra_k))
    {
        wanted = (bbc_overclock_t)(wanted - 1);
    }
    return wanted;
}

bbc_overclock_t bbc_cost_overclock_effective(const bbc_host_t *host,
                                             bbc_overclock_t wanted,
                                             bbc_picture_t picture,
                                             bbc_scanlines_t scanlines,
                                             bbc_statusbar_mode_t bar)
{
    return bbc_cost_overclock_effective_k(
        host, wanted, bbc_cost_options_k(picture, scanlines, bar));
}

unsigned bbc_cost_overclock_ceiling(const bbc_host_t *host,
                                    bbc_picture_t picture,
                                    bbc_scanlines_t scanlines,
                                    bbc_statusbar_mode_t bar)
{
    unsigned ratio = 1u;

    while (ratio < BBC_OVERCLOCK_CEILING &&
           ratio_fits(host, ratio * 2u, picture, scanlines, bar))
    {
        ratio *= 2u;
    }
    return ratio;
}

unsigned bbc_cost_resolve_overclock(const bbc_host_t *board,
                                    bbc_host_family_t override,
                                    bbc_overclock_t wanted,
                                    bbc_picture_t picture,
                                    bbc_scanlines_t scanlines,
                                    bbc_statusbar_mode_t bar,
                                    bbc_cost_latch_t *latch,
                                    bbc_overclock_t *out)
{
    bbc_host_t host = *board;
    unsigned due = 0u;

    if (override != BBC_HOST_UNKNOWN)
    {
        bbc_host_make(&host, override, 0u);
    }
    *out = bbc_cost_overclock_effective(&host, wanted, picture, scanlines, bar);
    if (*out != wanted)
    {
        if (latch->overclock != (int)wanted)
        {
            due = BBC_COST_DROPPED_OVERCLOCK;
        }
        latch->overclock = (int)wanted;
    }
    else
    {
        latch->overclock = -1;
    }
    return due;
}

const char *bbc_cost_overclock_needs(bbc_overclock_t rate,
                                     bbc_picture_t picture,
                                     bbc_scanlines_t scanlines,
                                     bbc_statusbar_mode_t bar)
{
    static const char *const k_text[BBC_HOST_FAMILIES] = {
        "any board", "any board", "a Pi 3 or later", "a Pi 4 or later",
        "a Pi 5 or later",
    };

    if (rate == BBC_OVERCLOCK_OFF)
    {
        return k_text[0];
    }
    for (unsigned f = BBC_HOST_ZERO2W; f < BBC_HOST_FAMILIES; f++)
    {
        bbc_host_t host;

        bbc_host_make(&host, (bbc_host_family_t)f, 0u);
        if (bbc_cost_overclock_fits(&host, rate, picture, scanlines, bar))
        {
            return k_text[f];
        }
    }
    return "a faster board";
}
