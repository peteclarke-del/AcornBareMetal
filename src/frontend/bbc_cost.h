#ifndef BBC_COST_H
#define BBC_COST_H

/* What the display options that cost emulation time need from the board.
 *
 * Costs are thousands of AArch64 instructions per 20 ms field, the unit of
 * bbc_host_t.budget_k. An option is offered only when the busiest machine
 * with it on still fits the board's budget, with a margin on the option's
 * own cost because most figures are scaled, not measured. Options that cost
 * nothing are never held back. */

#include "bbc_host.h"
#include "bbc_scale.h"

/* The busiest machine with every option off. */
#define BBC_COST_BASE_K 16000u

/* Extra cost on top of an option's figure, times ten. */
#define BBC_COST_MARGIN_X10 13u

/* Extra cost of the picture size and of scanlines. */
unsigned bbc_cost_picture_k(bbc_picture_t picture);
unsigned bbc_cost_scanlines_k(bbc_scanlines_t scanlines);

/* Extra cost of both together. */
unsigned bbc_cost_options_k(bbc_picture_t picture, bbc_scanlines_t scanlines);

/* Whether the host holds 50 Hz on the busiest machine with these options. */
int bbc_cost_fits(const bbc_host_t *host, bbc_picture_t picture,
                  bbc_scanlines_t scanlines);

/* The picture and scanlines to use for what was asked: the picture is judged
 * first, with scanlines off, then the scanlines with the picture that
 * resulted. What does not fit falls back to 4:3 and off. */
void bbc_cost_effective(const bbc_host_t *host, bbc_picture_t picture,
                        bbc_scanlines_t scanlines, bbc_picture_t *picture_out,
                        bbc_scanlines_t *scanlines_out);

/* What display_options last reported, so a drop is logged once, not on every
 * call. Start it with bbc_cost_latch_init. */
typedef struct
{
    int picture;
    int scanlines;
} bbc_cost_latch_t;

/* Bits of bbc_cost_resolve's result: a line is due for each. */
#define BBC_COST_DROPPED_PICTURE 1
#define BBC_COST_DROPPED_SCANLINES 2

void bbc_cost_latch_init(bbc_cost_latch_t *latch);

/* bbc_cost_effective for the board, or for the family named by "override"
 * when that is not unknown. Returns the drops not yet reported. */
unsigned bbc_cost_resolve(const bbc_host_t *board, bbc_host_family_t override,
                          bbc_picture_t picture, bbc_scanlines_t scanlines,
                          bbc_cost_latch_t *latch, bbc_picture_t *picture_out,
                          bbc_scanlines_t *scanlines_out);

/* The weakest family that holds the options, as "a Pi 4 or later", or
 * "any board" when they cost nothing. */
const char *bbc_cost_needs(bbc_picture_t picture, bbc_scanlines_t scanlines);

#endif
