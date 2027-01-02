#ifndef BBC_SCALE_H
#define BBC_SCALE_H

/* How a machine frame is laid out on the HDMI screen.
 *
 * A frame is src_w x src_h pixels, each source line shown line_repeat times
 * (2 on the 50 Hz modes that double their lines). The plan gives the size
 * and position of the picture on a dst_w x dst_h screen. */

#include <stdint.h>

typedef enum
{
    BBC_PICTURE_4_3 = 0, /* largest whole multiple of 640x512 that fits */
    BBC_PICTURE_STRETCH, /* fill the screen, any ratio */
    BBC_PICTURE_WHOLE,   /* whole multiples on each axis, any ratio */
    BBC_PICTURE_COUNT
} bbc_picture_t;

typedef enum
{
    BBC_SCANLINES_OFF = 0,
    BBC_SCANLINES_LIGHT,  /* dark rows at 3/4 brightness */
    BBC_SCANLINES_STRONG, /* dark rows at 3/8 brightness */
    BBC_SCANLINES_COUNT
} bbc_scanlines_t;

typedef struct
{
    unsigned out_w;
    unsigned out_h;
    unsigned x0;
    unsigned y0;
    unsigned scale_x; /* output pixels per source pixel; 0 when stretched */
    unsigned lines;   /* output rows per source line; 0 when stretched */
} bbc_scale_plan_t;

/* Lay the frame out. max_w caps the width of one output line (the size of
 * the presenter's line buffer). A zero-sized frame or screen gives an empty
 * plan. */
void bbc_scale_plan(bbc_picture_t mode, unsigned src_w, unsigned src_h,
                    unsigned line_repeat, unsigned dst_w, unsigned dst_h,
                    unsigned max_w, bbc_scale_plan_t *plan);

/* Fill map[x] with the source column for each output column of a stretched
 * line. */
void bbc_scale_xmap(uint16_t *map, unsigned out_w, unsigned src_w);

/* The source line for output row y of a stretched picture. */
unsigned bbc_scale_srcrow(const bbc_scale_plan_t *plan, unsigned y,
                          unsigned src_h);

/* Whether scanlines can be drawn at this plan: at least two output rows to a
 * source scanline on average. When not, no row is dark. */
int bbc_scale_scan_drawn(const bbc_scale_plan_t *plan, unsigned src_h);

/* Steps of a row's code value, the grain a scanline's shade is chosen in. */
#define BBC_SCALE_STEPS 64u

/* Light of a row at k / 64 of its code value, k 0 to 64, as 65536 for all of
 * it: round(65536 * (k / 64) ^ 2.2). */
extern const uint32_t bbc_scale_light[BBC_SCALE_STEPS + 1u];

/* Whether the plan's scanline rows are graded in light (out_h not a whole
 * number of rows to a scanline) and not whole dark rows. */
int bbc_scale_graded(const bbc_scale_plan_t *plan, unsigned src_h);

/* Fill shade[0 .. out_h) with the 64ths of its code value each output row
 * loses, 0 to 64 - keep of the level. A scanline is one source line (two
 * source rows of a frame taller than one field), its first half bright and its
 * second half dark. Where the picture has a whole number of rows to a scanline
 * the dark rows are the last half of them, each losing the full depth.
 * Otherwise each row's shade is chosen so its light is the mix of a bright and
 * a dark row's weighted by the part of it the dark half covers, the rounding
 * carried down the screen so that no row, and no run of rows, drifts from the
 * ideal light by more than a step. */
void bbc_scale_shades(const bbc_scale_plan_t *plan, unsigned src_h,
                      bbc_scanlines_t level, uint8_t *shade);

/* How much of its code value a dimmed row keeps, in 64ths: 48 light, 24
 * strong, 64 (all of it) off. */
unsigned bbc_scale_level_keep(bbc_scanlines_t level);

/* Darken n colours to keep / 64 of each channel, rounded (keep 0 to 64). The
 * 16 bit form is RGB565, the 32 bit form 0xAARRGGBB with alpha kept. The
 * presenter dims a palette of eight, not pixels. */
void bbc_scale_dim16(uint16_t *dst, const uint16_t *src, unsigned n,
                     unsigned keep);
void bbc_scale_dim32(uint32_t *dst, const uint32_t *src, unsigned n,
                     unsigned keep);

/* The same to keep / 16, truncated, by shifts and adds: the dim of a plan that
 * is not graded, whose shades are whole dark rows (keep 0 to 15). */
void bbc_scale_trim16(uint16_t *dst, const uint16_t *src, unsigned n,
                      unsigned keep);
void bbc_scale_trim32(uint32_t *dst, const uint32_t *src, unsigned n,
                      unsigned keep);

#endif
