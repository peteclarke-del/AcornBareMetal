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

unsigned bbc_cost_options_k(bbc_picture_t picture, bbc_scanlines_t scanlines)
{
    return bbc_cost_picture_k(picture) + bbc_cost_scanlines_k(scanlines);
}

int bbc_cost_fits(const bbc_host_t *host, bbc_picture_t picture,
                  bbc_scanlines_t scanlines)
{
    unsigned extra = bbc_cost_options_k(picture, scanlines);

    if (extra == 0u)
    {
        return 1;
    }
    return BBC_COST_BASE_K + extra * BBC_COST_MARGIN_X10 / 10u <=
           host->budget_k;
}

void bbc_cost_effective(const bbc_host_t *host, bbc_picture_t picture,
                        bbc_scanlines_t scanlines, bbc_picture_t *picture_out,
                        bbc_scanlines_t *scanlines_out)
{
    if (!bbc_cost_fits(host, picture, BBC_SCANLINES_OFF))
    {
        picture = BBC_PICTURE_4_3;
    }
    if (!bbc_cost_fits(host, picture, scanlines))
    {
        scanlines = BBC_SCANLINES_OFF;
    }
    *picture_out = picture;
    *scanlines_out = scanlines;
}

void bbc_cost_latch_init(bbc_cost_latch_t *latch)
{
    latch->picture = -1;
    latch->scanlines = -1;
}

unsigned bbc_cost_resolve(const bbc_host_t *board, bbc_host_family_t override,
                          bbc_picture_t picture, bbc_scanlines_t scanlines,
                          bbc_cost_latch_t *latch, bbc_picture_t *picture_out,
                          bbc_scanlines_t *scanlines_out)
{
    bbc_host_t host = *board;
    unsigned due = 0u;

    if (override != BBC_HOST_UNKNOWN)
    {
        bbc_host_make(&host, override, 0u);
    }
    bbc_cost_effective(&host, picture, scanlines, picture_out, scanlines_out);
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
    return due;
}

const char *bbc_cost_needs(bbc_picture_t picture, bbc_scanlines_t scanlines)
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
        if (bbc_cost_fits(&host, picture, scanlines))
        {
            return k_text[f];
        }
    }
    return "a faster board";
}
