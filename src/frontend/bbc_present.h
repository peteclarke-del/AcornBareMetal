#ifndef BBC_PRESENT_H
#define BBC_PRESENT_H

/* The pixel work of the presenter, apart from the frame buffer: one source
 * line of physical colours (0 to 7 in the low bits) becomes one output line
 * of packed pixels. */

#include <stdint.h>

#include "bbc_fps.h"
#include "bbc_scale.h"
#include "bbc_video.h"

/* Widen src to out_w pixels of 16 bit (bytes 2) or 32 bit (bytes 4) colour
 * in dst. scale is the output pixels per source pixel, or 0 to take each
 * output column from xmap, as a stretched picture does. colour maps the
 * eight physical colours. dst holds out_w pixels and is 4 byte aligned. */
void bbc_present_line(const uint8_t *src, unsigned scale, const uint16_t *xmap,
                      const uint32_t *colour, unsigned bytes, unsigned out_w,
                      uint32_t *dst);

/* What the picture rows of one present need. */
typedef struct {
    const bbc_frame_t *frame;
    const bbc_scale_plan_t *plan;
    const uint8_t *shade;   /* per output row: sixteenths lost; NULL for none */
    unsigned bytes;         /* 2 or 4 per pixel */
    unsigned out_w;
    unsigned out_h;
    unsigned x0;            /* picture origin in the frame buffer */
    unsigned y0;
    unsigned bar_y;         /* rows from here down are not the picture's */
    unsigned pitch;         /* frame buffer bytes per row */
    bbc_fps_rect_t hole;    /* kept clear of picture pixels; w 0 for none */
    int full;               /* redraw every row */
    uint32_t seen;          /* the frame serial last presented */
    const uint16_t *xmap;
    const uint32_t *colour;
    uint8_t *base;          /* frame buffer */
    uint32_t *line;         /* scratch of out_w pixels each */
    uint32_t *dim;
} bbc_present_job_t;

/* Draw the picture rows that changed since seen, or all of them when full,
 * into the frame buffer. Nothing is drawn when the frame is unchanged. */
void bbc_present_rows(const bbc_present_job_t *job);

#endif
