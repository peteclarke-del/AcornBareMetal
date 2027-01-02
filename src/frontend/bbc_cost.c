#include "bbc_cost.h"

#include <stddef.h>

/* The figures below are measured on a Pi 3B+ (1400 MHz) and a Pi 4 (1500 MHz)
 * on 2026-12-29, at the 1280x720 frame buffer every card uses, as the extra
 * busiest field over the same loop with the option off. A frame buffer of
 * another size would scale them by pixel count. */

/* Picture size: stretch and whole numbers as measured on the boards; the
 * scanlines are costed with the display type. */
static const unsigned k_picture_k[BBC_PICTURE_COUNT] = {
    0u,    /* 4:3 */
    500u,  /* stretch */
    300u,  /* whole */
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

unsigned bbc_cost_display_k(bbc_display_t display)
{
    return bbc_display_info(display)->cost_k;
}

unsigned bbc_cost_statusbar_k(bbc_statusbar_mode_t bar)
{
    return (unsigned)bar < BBC_STATUSBAR_COUNT ? k_statusbar_k[bar]
                                               : k_statusbar_k[BBC_STATUSBAR_ON];
}

unsigned bbc_cost_options_k(bbc_picture_t picture, bbc_display_t display,
                            bbc_statusbar_mode_t bar)
{
    return bbc_cost_picture_k(picture) + bbc_cost_display_k(display) +
           bbc_cost_statusbar_k(bar);
}

int bbc_cost_fits(const bbc_host_t *host, bbc_picture_t picture,
                  bbc_display_t display, bbc_statusbar_mode_t bar)
{
    unsigned extra = bbc_cost_options_k(picture, display, bar);

    if (extra == 0u)
    {
        return 1;
    }
    return BBC_COST_BASE_K + extra * BBC_COST_MARGIN_X10 / 10u <=
           host->budget_k;
}

void bbc_cost_effective(const bbc_host_t *host, bbc_picture_t picture,
                        bbc_display_t display, bbc_statusbar_mode_t bar,
                        bbc_picture_t *picture_out,
                        bbc_display_t *display_out,
                        bbc_statusbar_mode_t *bar_out)
{
    if (!bbc_cost_fits(host, picture, BBC_DISPLAY_GENERIC, BBC_STATUSBAR_OFF))
    {
        picture = BBC_PICTURE_4_3;
    }
    if (!bbc_cost_fits(host, picture, display, BBC_STATUSBAR_OFF))
    {
        display = BBC_DISPLAY_GENERIC;
    }
    if (!bbc_cost_fits(host, picture, display, bar))
    {
        bar = BBC_STATUSBAR_OFF;
    }
    *picture_out = picture;
    *display_out = display;
    *bar_out = bar;
}

void bbc_cost_latch_init(bbc_cost_latch_t *latch)
{
    latch->picture = -1;
    latch->display = -1;
    latch->bar = -1;
    latch->overclock = -1;
}

unsigned bbc_cost_resolve(const bbc_host_t *board, bbc_host_family_t override,
                          bbc_picture_t picture, bbc_display_t display,
                          bbc_statusbar_mode_t bar, bbc_cost_latch_t *latch,
                          bbc_picture_t *picture_out,
                          bbc_display_t *display_out,
                          bbc_statusbar_mode_t *bar_out)
{
    bbc_host_t host = *board;
    unsigned due = 0u;

    if (override != BBC_HOST_UNKNOWN)
    {
        bbc_host_make(&host, override, 0u);
    }
    bbc_cost_effective(&host, picture, display, bar, picture_out,
                       display_out, bar_out);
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
    if (*display_out != display)
    {
        if (latch->display != (int)display)
        {
            due |= BBC_COST_DROPPED_DISPLAY;
        }
        latch->display = (int)display;
    }
    else
    {
        latch->display = -1;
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

const char *bbc_cost_needs(bbc_picture_t picture, bbc_display_t display,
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
        if (bbc_cost_fits(&host, picture, display, bar))
        {
            return k_text[f];
        }
    }
    return "a faster board";
}

/* Per machine: the load with every option off, and what the overclock costs
 * against a BBC's. The Electron's MODE 2 loop costs 0.32 to 0.36 of a Model
 * B's at the same step on both boards, but a machine-code title costs half
 * as much again as the loop: Elite at 16x ran 16.9 ms on a Pi 4B at 4:3 and
 * 17.5 ms stretched, and at 8x 15.8 ms on a Pi 3B+, where the loop ran 11.3
 * and 10.4 ms. 55% keeps both steps refused and the model above every field
 * measured. The Model B, B+ and Master differ by under 2%. */
static const struct {
    unsigned base_k;
    unsigned oc_pct;
} k_machine[2] = {
    {BBC_COST_BASE_K, 100u}, /* Model B, B+, Master 128 */
    {9800u, 55u},            /* Electron */
};

static unsigned machine_row(bbc_model_t model)
{
    return model == BBC_MODEL_ELECTRON ? 1u : 0u;
}

unsigned bbc_cost_base_k(bbc_model_t model)
{
    return k_machine[machine_row(model)].base_k;
}

/* Extra busiest field of the overclocked loop over the same loop at 1x on a
 * Model B (a MODE 2 PLOT loop, 4:3, 2027-01-02): 2.4, 5.5 and 11.9 ms at 2x,
 * 4x and 8x on a Pi 4B, 5.3M, 12.4M and 26.7M, a line of 3.56M a step. A
 * Pi 3B+ reads 4.0M and 8.8M at 2x and 4x in its own figures, so the Pi 4B
 * sets the line. */
#define OVERCLOCK_FIXED_K 1750u
#define OVERCLOCK_TICK_K 3560u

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

/* A BBC at 2x is judged on its measured field, not on the base peak plus the
 * 2x term. The base peak (a game's worst field) puts 2x out of reach of a
 * Pi 3B+, but Boulder Dash in play at 2x peaked at 13.2 ms there at 4:3 with
 * strong scanlines, 14.8M, and at 13.4 ms stretched over 15 minutes. The row
 * stands on that figure less the scanlines, all from a Pi 3B+; the budget
 * stands in for the board, so another Pi 3 gets the row only at the same
 * budget. */
#define MEASURED_2X_K 14600u

static int ratio_fits_k(const bbc_host_t *host, bbc_model_t model,
                        unsigned ratio, unsigned extra_k)
{
    if (ratio == 2u && machine_row(model) == 0u &&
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
                      bbc_picture_t picture, bbc_display_t display,
                      bbc_statusbar_mode_t bar)
{
    return ratio_fits_k(host, model, ratio,
                        bbc_cost_options_k(picture, display, bar));
}

int bbc_cost_overclock_fits(const bbc_host_t *host, bbc_model_t model,
                            bbc_overclock_t rate, bbc_picture_t picture,
                            bbc_display_t display, bbc_statusbar_mode_t bar)
{
    unsigned ratio = rate == BBC_OVERCLOCK_MAX ? 2u : bbc_overclock_ratio(rate);

    return ratio_fits(host, model, ratio, picture, display, bar);
}

bbc_overclock_t bbc_cost_overclock_effective_k(const bbc_host_t *host,
                                               bbc_model_t model,
                                               bbc_overclock_t wanted,
                                               unsigned extra_k)
{
    if ((unsigned)wanted >= BBC_OVERCLOCK_COUNT)
    {
        return BBC_OVERCLOCK_OFF;
    }
    if (wanted == BBC_OVERCLOCK_MAX)
    {
        return ratio_fits_k(host, model, 2u, extra_k) ? BBC_OVERCLOCK_MAX
                                              : BBC_OVERCLOCK_OFF;
    }
    while (wanted != BBC_OVERCLOCK_OFF &&
           !ratio_fits_k(host, model, bbc_overclock_ratio(wanted), extra_k))
    {
        wanted = (bbc_overclock_t)(wanted - 1);
    }
    return wanted;
}

bbc_overclock_t bbc_cost_overclock_effective(const bbc_host_t *host,
                                             bbc_model_t model,
                                             bbc_overclock_t wanted,
                                             bbc_picture_t picture,
                                             bbc_display_t display,
                                             bbc_statusbar_mode_t bar)
{
    return bbc_cost_overclock_effective_k(
        host, model, wanted, bbc_cost_options_k(picture, display, bar));
}

unsigned bbc_cost_overclock_ceiling(const bbc_host_t *host, bbc_model_t model,
                                    bbc_picture_t picture,
                                    bbc_display_t display,
                                    bbc_statusbar_mode_t bar)
{
    unsigned ratio = 1u;

    while (ratio < BBC_OVERCLOCK_CEILING &&
           ratio_fits(host, model, ratio * 2u, picture, display, bar))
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
                                    bbc_display_t display,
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
                                        display, bar);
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
                                     bbc_display_t display,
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
        if (bbc_cost_overclock_fits(&host, model, rate, picture, display, bar))
        {
            return k_text[f];
        }
    }
    return "a faster board";
}
