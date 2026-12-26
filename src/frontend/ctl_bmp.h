#ifndef CTL_BMP_H
#define CTL_BMP_H

/* A screen frame as an 8-bit palette BMP, produced a row at a time so a
 * writer on the card never holds the whole file. */

#include <stddef.h>
#include <stdint.h>

#include "bbc_video.h"

#define CTL_BMP_HEADER_SIZE 1078 /* file and info headers, 256-entry palette */

/* Size of the whole file for this frame. */
size_t ctl_bmp_size(const bbc_frame_t *frame);
/* The headers; out holds CTL_BMP_HEADER_SIZE bytes. */
void ctl_bmp_header(const bbc_frame_t *frame, uint8_t *out);
/* Row y, counted from the top of the picture, padded to four bytes; out must
 * hold ctl_bmp_row_size bytes. BMP stores rows bottom first: write the last
 * row first. */
size_t ctl_bmp_row_size(const bbc_frame_t *frame);
void ctl_bmp_row(const bbc_frame_t *frame, unsigned y, uint8_t *out);
/* Row y, counted from the top, as three RGB bytes per pixel, line doubling
 * applied. */
void ctl_bmp_rgb_row(const bbc_frame_t *frame, unsigned y, uint8_t *rgb);
/* Picture height in rows, after line doubling. */
unsigned ctl_bmp_height(const bbc_frame_t *frame);

#endif
