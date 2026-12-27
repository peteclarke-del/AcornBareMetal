#ifndef BBC_PRESENT_H
#define BBC_PRESENT_H

/* The pixel work of the presenter, apart from the frame buffer: one source
 * line of physical colours (0 to 7 in the low bits) becomes one output line
 * of packed pixels. */

#include <stdint.h>

/* Widen src to out_w pixels of 16 bit (bytes 2) or 32 bit (bytes 4) colour
 * in dst. scale is the output pixels per source pixel, or 0 to take each
 * output column from xmap, as a stretched picture does. colour maps the
 * eight physical colours. dst holds out_w pixels and is 4 byte aligned. */
void bbc_present_line(const uint8_t *src, unsigned scale, const uint16_t *xmap,
                      const uint32_t *colour, unsigned bytes, unsigned out_w,
                      uint32_t *dst);

#endif
