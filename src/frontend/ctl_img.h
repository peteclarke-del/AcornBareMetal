#ifndef CTL_IMG_H
#define CTL_IMG_H

/* A screenshot as a PPM or an uncompressed PNG, produced in order a few
 * bytes at a time from a row source, so the whole image is never held. */

#include <stddef.h>
#include <stdint.h>

#define CTL_IMG_MAX_WIDTH 2048

typedef enum
{
    CTL_IMG_PPM,
    CTL_IMG_PNG
} ctl_img_fmt_t;

/* Fills rgb with the three bytes of each pixel of row y. */
typedef void (*ctl_img_row_t)(void *ctx, unsigned y, uint8_t *rgb);

typedef struct
{
    ctl_img_fmt_t fmt;
    unsigned width;
    unsigned height;
    ctl_img_row_t row;
    void *ctx;
    unsigned stage; /* header, rows, trailer, done */
    unsigned y;
    uint32_t adler_a;
    uint32_t adler_b;
    uint32_t idat_crc;
    size_t have; /* bytes staged in buf */
    size_t pos;  /* bytes of buf already taken */
    uint8_t buf[CTL_IMG_MAX_WIDTH * 3 + 64];
} ctl_img_t;

/* Returns 0, or -1 when the size is zero or over CTL_IMG_MAX_WIDTH. */
int ctl_img_start(ctl_img_t *img, ctl_img_fmt_t fmt, unsigned width,
                  unsigned height, ctl_img_row_t row, void *ctx);
/* Total bytes the image will take. */
size_t ctl_img_size(const ctl_img_t *img);
/* Up to cap bytes of the image; returns 0 at the end. At most one row is
 * built per call. */
size_t ctl_img_next(ctl_img_t *img, uint8_t *out, size_t cap);
const char *ctl_img_name(ctl_img_fmt_t fmt);

#endif
