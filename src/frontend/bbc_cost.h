#ifndef BBC_COST_H
#define BBC_COST_H

/* What the display options that cost emulation time need from the board.
 *
 * Costs are thousands of AArch64 instructions per 20 ms field, the unit of
 * bbc_host_t.budget_k. An option is offered only when the busiest machine
 * with it on still fits the board's budget, with a margin on the option's
 * own cost for the spread between boards. Options that cost nothing are never
 * held back. */

#include "bbc_host.h"
#include "bbc_machine.h"
#include "bbc_scale.h"
#include "bbc_speed.h"
#include "bbc_statusbar.h"

/* The busiest machine with every option off: a peak in a real game, not a
 * BASIC loop. The loops measured 7.5 to 9.7 ms on a Pi 3B+ (8.4M to 10.9M); a
 * Pi 3B+ held 15 minutes of Boulder Dash at 2x and stretch with fields up to
 * 18.7 ms (21M), which this base plus the options and 2x predicts as 24M. */
#define BBC_COST_BASE_K 16300u

/* Extra cost on top of an option's figure, times ten: the spread between
 * boards of one family. */
#define BBC_COST_MARGIN_X10 11u

/* Extra cost of the picture size, of scanlines and of the status bar. */
unsigned bbc_cost_picture_k(bbc_picture_t picture);
unsigned bbc_cost_scanlines_k(bbc_scanlines_t scanlines);
unsigned bbc_cost_statusbar_k(bbc_statusbar_mode_t bar);

/* Extra cost of all three together. */
unsigned bbc_cost_options_k(bbc_picture_t picture, bbc_scanlines_t scanlines,
                            bbc_statusbar_mode_t bar);

/* Whether the host holds 50 Hz on the busiest machine with these options. */
int bbc_cost_fits(const bbc_host_t *host, bbc_picture_t picture,
                  bbc_scanlines_t scanlines, bbc_statusbar_mode_t bar);

/* The options to use for what was asked: the picture is judged first, with
 * the rest off, then the scanlines with the picture that resulted, then the
 * bar with both. What does not fit falls back to 4:3, off and off. */
void bbc_cost_effective(const bbc_host_t *host, bbc_picture_t picture,
                        bbc_scanlines_t scanlines, bbc_statusbar_mode_t bar,
                        bbc_picture_t *picture_out,
                        bbc_scanlines_t *scanlines_out,
                        bbc_statusbar_mode_t *bar_out);

/* What display_options last reported, so a drop is logged once, not on every
 * call. Start it with bbc_cost_latch_init. */
typedef struct
{
    int picture;
    int scanlines;
    int bar;
    int overclock;
} bbc_cost_latch_t;

/* Bits of bbc_cost_resolve's result: a line is due for each. */
#define BBC_COST_DROPPED_PICTURE 1
#define BBC_COST_DROPPED_SCANLINES 2
#define BBC_COST_DROPPED_BAR 4
#define BBC_COST_DROPPED_OVERCLOCK 8

void bbc_cost_latch_init(bbc_cost_latch_t *latch);

/* bbc_cost_effective for the board, or for the family named by "override"
 * when that is not unknown. Returns the drops not yet reported. */
unsigned bbc_cost_resolve(const bbc_host_t *board, bbc_host_family_t override,
                          bbc_picture_t picture, bbc_scanlines_t scanlines,
                          bbc_statusbar_mode_t bar, bbc_cost_latch_t *latch,
                          bbc_picture_t *picture_out,
                          bbc_scanlines_t *scanlines_out,
                          bbc_statusbar_mode_t *bar_out);

/* The weakest family that holds the options, as "a Pi 4 or later", or
 * "any board" when they cost nothing. */
const char *bbc_cost_needs(bbc_picture_t picture, bbc_scanlines_t scanlines,
                           bbc_statusbar_mode_t bar);

/* The base load of a machine on core 0: a BBC model or the Electron. */
unsigned bbc_cost_base_k(bbc_model_t model);

/* CPU overclock, judged per machine: the Electron costs less than a BBC.
 * Each extra CPU tick per hardware cycle costs the same, so the figure grows
 * with the ratio. It adds to the display options, which are judged first: a
 * rate that fits alone but not beside them is lowered. */
unsigned bbc_cost_overclock_k(bbc_model_t model, bbc_overclock_t rate);

/* Whether the host holds 50 Hz on the busiest machine at this rate with the
 * display options on. Off always fits; max fits when 2x does. */
int bbc_cost_overclock_fits(const bbc_host_t *host, bbc_model_t model,
                            bbc_overclock_t rate,
                            bbc_picture_t picture, bbc_scanlines_t scanlines,
                            bbc_statusbar_mode_t bar);

/* The rate to use for what was asked: the asked rate if it fits, else the
 * next lower that does, else off. */
bbc_overclock_t bbc_cost_overclock_effective(const bbc_host_t *host,
                                             bbc_model_t model,
                                             bbc_overclock_t wanted,
                                             bbc_picture_t picture,
                                             bbc_scanlines_t scanlines,
                                             bbc_statusbar_mode_t bar);

/* The same, with the display options given as their cost in k and whether the
 * picture is scaled (anything but 4:3). */
bbc_overclock_t bbc_cost_overclock_effective_k(const bbc_host_t *host,
                                               bbc_model_t model,
                                               bbc_overclock_t wanted,
                                               unsigned extra_k, int scaled);

/* The largest power of two up to BBC_OVERCLOCK_CEILING the host holds with
 * the display options on; 1 when none does. The ceiling for "max". */
#define BBC_OVERCLOCK_CEILING 64u
unsigned bbc_cost_overclock_ceiling(const bbc_host_t *host,
                                    bbc_model_t model,
                                    bbc_picture_t picture,
                                    bbc_scanlines_t scanlines,
                                    bbc_statusbar_mode_t bar);

/* bbc_cost_overclock_effective for the board, or for the family named by
 * "override" when that is not unknown. Returns BBC_COST_DROPPED_OVERCLOCK
 * when a drop has not been reported. */
unsigned bbc_cost_resolve_overclock(const bbc_host_t *board,
                                    bbc_host_family_t override,
                                    bbc_model_t model,
                                    bbc_overclock_t wanted,
                                    bbc_picture_t picture,
                                    bbc_scanlines_t scanlines,
                                    bbc_statusbar_mode_t bar,
                                    bbc_cost_latch_t *latch,
                                    bbc_overclock_t *out);

/* The weakest family that holds the rate beside the display options, as "a
 * Pi 4 or later", or "any board" for off. */
const char *bbc_cost_overclock_needs(bbc_model_t model, bbc_overclock_t rate,
                                     bbc_picture_t picture,
                                     bbc_scanlines_t scanlines,
                                     bbc_statusbar_mode_t bar);

#endif
