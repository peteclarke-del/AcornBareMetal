#include "ctl_bmp.h"

#include <string.h>

static void put16(uint8_t *p, unsigned v)
{
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
}

static void put32(uint8_t *p, uint32_t v)
{
    put16(p, v & 0xFFFFu);
    put16(p + 2, v >> 16);
}

unsigned ctl_bmp_height(const bbc_frame_t *f)
{
    return (unsigned)f->height * (f->line_repeat != 0 ? f->line_repeat : 1u);
}

size_t ctl_bmp_row_size(const bbc_frame_t *f)
{
    return ((size_t)f->width + 3u) & ~(size_t)3u;
}

size_t ctl_bmp_size(const bbc_frame_t *f)
{
    return CTL_BMP_HEADER_SIZE + ctl_bmp_row_size(f) * ctl_bmp_height(f);
}

void ctl_bmp_header(const bbc_frame_t *f, uint8_t *out)
{
    memset(out, 0, CTL_BMP_HEADER_SIZE);
    out[0] = 'B';
    out[1] = 'M';
    put32(out + 2, (uint32_t)ctl_bmp_size(f));
    put32(out + 10, CTL_BMP_HEADER_SIZE);
    put32(out + 14, 40);
    put32(out + 18, f->width);
    put32(out + 22, ctl_bmp_height(f));
    put16(out + 26, 1);
    put16(out + 28, 8);
    put32(out + 34, (uint32_t)(ctl_bmp_row_size(f) * ctl_bmp_height(f)));
    put32(out + 46, 8);
    /* Physical colours: bit 0 red, bit 1 green, bit 2 blue; BGRA order. */
    for (unsigned c = 0; c < 8; c++)
    {
        uint8_t *e = out + 54 + c * 4;

        e[0] = (c & 4u) != 0 ? 255 : 0;
        e[1] = (c & 2u) != 0 ? 255 : 0;
        e[2] = (c & 1u) != 0 ? 255 : 0;
    }
}

void ctl_bmp_rgb_row(const bbc_frame_t *f, unsigned y, uint8_t *rgb)
{
    unsigned repeat = f->line_repeat != 0 ? f->line_repeat : 1u;
    const uint8_t *src = f->pixels + (size_t)(y / repeat) * f->width;

    for (unsigned x = 0; x < f->width; x++)
    {
        uint32_t c = bbc_video_rgb(src[x] & 7u);

        rgb[3 * x] = (uint8_t)(c >> 16);
        rgb[3 * x + 1] = (uint8_t)(c >> 8);
        rgb[3 * x + 2] = (uint8_t)c;
    }
}

void ctl_bmp_row(const bbc_frame_t *f, unsigned y, uint8_t *out)
{
    unsigned repeat = f->line_repeat != 0 ? f->line_repeat : 1u;
    const uint8_t *src = f->pixels + (size_t)(y / repeat) * f->width;
    size_t size = ctl_bmp_row_size(f);

    memcpy(out, src, f->width);
    memset(out + f->width, 0, size - f->width);
}
