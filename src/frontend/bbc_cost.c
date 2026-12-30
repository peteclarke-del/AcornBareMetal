#include "bbc_cost.h"

#include <stddef.h>

/* The figures below are measured on a Pi 3B+ (1400 MHz) and a Pi 4 (1500 MHz)
 * on 2026-12-29, at the 1280x720 frame buffer every card uses, as the extra
 * busiest field over the same loop with the option off. A frame buffer of
 * another size would scale them by pixel count. */

/* Picture size: stretch with strong scanlines added 1.5 ms on the Pi 3B+
 * (1.7M) and 0.4 ms on the Pi 4; whole numbers 0.2 ms on either. */
static const unsigned k_picture_k[BBC_PICTURE_COUNT] = {
    0u,    /* 4:3 */
    1200u, /* stretch */
    300u,  /* whole */
};

/* Scanlines: the rest of stretch with strong scanlines. Light and strong run
 * the same code. */
static const unsigned k_scanlines_k[BBC_SCANLINES_COUNT] = {
    0u,
    500u,
    500u,
};

/* Status bar: +34k a field in a disc loop with the bar on (only the items
 * that changed are redrawn; idle it is +1k), measured under QEMU. The same
 * for the bar on activity. */
static const unsigned k_statusbar_k[BBC_STATUSBAR_COUNT] = {
    0u,
    40u, /* on */
    40u, /* only on activity */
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

/* Per machine: the load with every option off, and what the overclock costs
 * against a BBC's, as the same loops measured on both. The Electron runs 0.56
 * (Pi 4) to 0.64 (Pi 3B+) of a BBC's base and its overclock costs 0.37 (2x) to
 * 0.46 (8x) of a BBC's. The Model B, B+ and Master differ by under 2%. */
static const struct {
    unsigned base_k;
    unsigned oc_pct;
} k_machine[2] = {
    {BBC_COST_BASE_K, 100u}, /* Model B, B+, Master 128 */
    {9800u, 45u},            /* Electron */
};

static unsigned machine_row(bbc_model_t model)
{
    return model == BBC_MODEL_ELECTRON ? 1u : 0u;
}

unsigned bbc_cost_base_k(bbc_model_t model)
{
    return k_machine[machine_row(model)].base_k;
}

/* Extra busiest field of the overclocked loop over the unclocked one on a
 * Model B (a MODE 2 PLOT loop), mean of the two boards: 2x 5.7M, 4x 13.7M, 8x
 * 30.7M (Pi 4 only). A line through the 2x and 8x means, which runs 3% above
 * the 4x one. */
#define OVERCLOCK_FIXED_K 1530u
#define OVERCLOCK_TICK_K 4170u

static unsigned ratio_k(bbc_model_t model, unsigned ratio)
{
    unsigned k = ratio <= 1u ? 0u
                             : OVERCLOCK_FIXED_K + (ratio - 1u) * OVERCLOCK_TICK_K;

    return k * k_machine[machine_row(model)].oc_pct / 100u;
}

unsigned bbc_cost_overclock_k(bbc_model_t model, bbc_overclock_t rate)
{
    /* Max starts at 2x and climbs only while the fields stay short, so 2x is
     * its floor. */
    return rate == BBC_OVERCLOCK_MAX
               ? ratio_k(model, 2u)
               : ratio_k(model, bbc_overclock_ratio(rate));
}

/* A BBC at 2x on the 4:3 picture is judged on its measured field, not on the
 * base peak plus the 2x term. The base peak (a game's worst field) puts 2x
 * out of reach of a Pi 3B+, but 4:3 at 2x with strong scanlines ran 12.36 ms
 * (Model B) and 12.37 ms (Master), 13.9M, in the same loops that ran 14.14 ms
 * at stretch and 18.74 ms in a 15 minute stretch soak. No base separates the
 * two within the margin the other rows keep, so this row stands on its own
 * figures, all from a Pi 3B+; the budget stands in for the board, so another
 * Pi 3 gets the row only at the same budget. Stretch and whole use the
 * general rule. */
#define MEASURED_2X_K 14000u

static int ratio_fits_k(const bbc_host_t *host, bbc_model_t model,
                        unsigned ratio, unsigned extra_k, int scaled)
{
    if (ratio == 2u && !scaled && machine_row(model) == 0u &&
        (MEASURED_2X_K + extra_k) * BBC_COST_MARGIN_X10 / 10u <= host->budget_k)
    {
        return 1;
    }
    return ratio <= 1u ||
           bbc_cost_base_k(model) +
                   (extra_k + ratio_k(model, ratio)) * BBC_COST_MARGIN_X10 / 10u <=
               host->budget_k;
}

static int ratio_fits(const bbc_host_t *host, bbc_model_t model, unsigned ratio,
                      bbc_picture_t picture, bbc_scanlines_t scanlines,
                      bbc_statusbar_mode_t bar)
{
    return ratio_fits_k(host, model, ratio,
                        bbc_cost_options_k(picture, scanlines, bar),
                        picture != BBC_PICTURE_4_3);
}

int bbc_cost_overclock_fits(const bbc_host_t *host, bbc_model_t model,
                            bbc_overclock_t rate, bbc_picture_t picture,
                            bbc_scanlines_t scanlines, bbc_statusbar_mode_t bar)
{
    unsigned ratio = rate == BBC_OVERCLOCK_MAX ? 2u : bbc_overclock_ratio(rate);

    return ratio_fits(host, model, ratio, picture, scanlines, bar);
}

bbc_overclock_t bbc_cost_overclock_effective_k(const bbc_host_t *host,
                                               bbc_model_t model,
                                               bbc_overclock_t wanted,
                                               unsigned extra_k, int scaled)
{
    if ((unsigned)wanted >= BBC_OVERCLOCK_COUNT)
    {
        return BBC_OVERCLOCK_OFF;
    }
    if (wanted == BBC_OVERCLOCK_MAX)
    {
        return ratio_fits_k(host, model, 2u, extra_k, scaled) ? BBC_OVERCLOCK_MAX
                                                      : BBC_OVERCLOCK_OFF;
    }
    while (wanted != BBC_OVERCLOCK_OFF &&
           !ratio_fits_k(host, model, bbc_overclock_ratio(wanted), extra_k,
                      scaled))
    {
        wanted = (bbc_overclock_t)(wanted - 1);
    }
    return wanted;
}

bbc_overclock_t bbc_cost_overclock_effective(const bbc_host_t *host,
                                             bbc_model_t model,
                                             bbc_overclock_t wanted,
                                             bbc_picture_t picture,
                                             bbc_scanlines_t scanlines,
                                             bbc_statusbar_mode_t bar)
{
    return bbc_cost_overclock_effective_k(
        host, model, wanted, bbc_cost_options_k(picture, scanlines, bar),
        picture != BBC_PICTURE_4_3);
}

unsigned bbc_cost_overclock_ceiling(const bbc_host_t *host, bbc_model_t model,
                                    bbc_picture_t picture,
                                    bbc_scanlines_t scanlines,
                                    bbc_statusbar_mode_t bar)
{
    unsigned ratio = 1u;

    while (ratio < BBC_OVERCLOCK_CEILING &&
           ratio_fits(host, model, ratio * 2u, picture, scanlines, bar))
    {
        ratio *= 2u;
    }
    return ratio;
}

unsigned bbc_cost_resolve_overclock(const bbc_host_t *board,
                                    bbc_host_family_t override,
                                    bbc_model_t model,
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
    *out = bbc_cost_overclock_effective(&host, model, wanted, picture,
                                        scanlines, bar);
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

const char *bbc_cost_overclock_needs(bbc_model_t model, bbc_overclock_t rate,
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
        if (bbc_cost_overclock_fits(&host, model, rate, picture, scanlines, bar))
        {
            return k_text[f];
        }
    }
    return "a faster board";
}
