#ifndef BBC_TOAST_H
#define BBC_TOAST_H

/* One line of notice text over the bottom of the picture, drawn the way the
 * frame rate counter is: into a surface of 1, 2 or 4 bytes per pixel with
 * the same glyph callback and style. */

#include "bbc_fps.h"

/* The area bbc_toast_draw() covers. The bar is centred between left and
 * right, sits just above bottom, and the text is cut to fit. Returns 0 and
 * leaves rect alone if nothing would be drawn. */
int bbc_toast_rect(const bbc_fps_surface_t *surface,
                   const bbc_fps_style_t *style, const char *text,
                   unsigned left, unsigned right, unsigned bottom,
                   bbc_fps_rect_t *rect);

void bbc_toast_draw(const bbc_fps_surface_t *surface,
                    const bbc_fps_style_t *style, const char *text,
                    unsigned left, unsigned right, unsigned bottom);

#endif
