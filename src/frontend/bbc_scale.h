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

/* Whether scanlines can be drawn evenly at this size: every source scanline
 * covers at least two output rows. When not, no row is dark. */
int bbc_scale_scan_drawn(const bbc_scale_plan_t *plan, unsigned src_h);

/* Whether output row y (counted from the top of the picture) is one of the
 * dark rows between scanlines. Each source scanline (a frame taller than one
 * field, MODE 7, holds two rows for each) owns the output rows it shows, and
 * the last half of them, rounded down, are dark, so every scanline has the
 * same number of dark rows give or take one row of stretch rounding and the
 * bright part stays centred on the line. Dark rows have one brightness;
 * nothing is blended.
 * The test is made per row, so nothing is built when scanlines are off. */
int bbc_scale_row_dark(const bbc_scale_plan_t *plan, unsigned y,
                       unsigned src_h);

/* Darken n pixels. The 16 bit form is RGB565, the 32 bit form 0xAARRGGBB
 * with alpha kept. Shifts and masks only, no multiplies. */
void bbc_scale_dim16(uint16_t *dst, const uint16_t *src, unsigned n,
                     bbc_scanlines_t level);
void bbc_scale_dim32(uint32_t *dst, const uint32_t *src, unsigned n,
                     bbc_scanlines_t level);

#endif
