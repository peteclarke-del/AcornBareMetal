#include "ctl_img.h"

#include "format.h"
#include <string.h>

#include "ctl_proto.h"

/* The PNG holds one stored (uncompressed) deflate block per row, so a row
 * is built and sent on its own. */

enum
{
    STAGE_HEAD,
    STAGE_ROWS,
    STAGE_TAIL,
    STAGE_DONE
};

static void put32be(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)(v >> 24);
    p[1] = (uint8_t)(v >> 16);
    p[2] = (uint8_t)(v >> 8);
    p[3] = (uint8_t)v;
}

static size_t png_row_bytes(const ctl_img_t *img)
{
    return 6 + (size_t)img->width * 3;
}

size_t ctl_img_size(const ctl_img_t *img)
{
    if (img->fmt == CTL_IMG_PNG)
    {
        return 63 + (size_t)img->height * png_row_bytes(img);
    }
    return (size_t)bbc_snprintf(NULL, 0, "P6\n%u %u\n255\n", img->width,
                            img->height) +
           (size_t)img->width * img->height * 3;
}

const char *ctl_img_name(ctl_img_fmt_t fmt)
{
    return fmt == CTL_IMG_PNG ? "png" : "ppm";
}

int ctl_img_start(ctl_img_t *img, ctl_img_fmt_t fmt, unsigned width,
                  unsigned height, ctl_img_row_t row, void *ctx)
{
    if (width == 0 || height == 0 || width > CTL_IMG_MAX_WIDTH)
    {
        return -1;
    }
    memset(img, 0, sizeof *img);
    img->fmt = fmt;
    img->width = width;
    img->height = height;
    img->row = row;
    img->ctx = ctx;
    img->adler_a = 1;
    return 0;
}

static uint8_t *chunk_start(uint8_t *p, uint32_t len, const char *type)
{
    put32be(p, len);
    memcpy(p + 4, type, 4);
    return p + 8;
}

static void stage_head(ctl_img_t *img)
{
    uint8_t *p = img->buf;

    if (img->fmt == CTL_IMG_PPM)
    {
        img->have = (size_t)bbc_snprintf((char *)p, sizeof img->buf,
                                     "P6\n%u %u\n255\n", img->width,
                                     img->height);
        return;
    }
    memcpy(p, "\x89PNG\r\n\x1a\n", 8);
    p = chunk_start(p + 8, 13, "IHDR");
    put32be(p, img->width);
    put32be(p + 4, img->height);
    p[8] = 8; /* bit depth */
    p[9] = 2; /* RGB */
    p[10] = p[11] = p[12] = 0;
    put32be(p + 13, ctl_crc32_update(0, p - 4, 17));
    p += 17;
    /* IDAT: zlib header, the row blocks, the Adler-32. */
    p = chunk_start(p, (uint32_t)(2 + img->height * png_row_bytes(img) + 4),
                    "IDAT");
    img->idat_crc = ctl_crc32_update(0, p - 4, 4);
    p[0] = 0x78;
    p[1] = 0x01;
    img->idat_crc = ctl_crc32_update(img->idat_crc, p, 2);
    img->have = (size_t)(p + 2 - img->buf);
}

static void adler_update(ctl_img_t *img, const uint8_t *data, size_t len)
{
    while (len-- > 0)
    {
        img->adler_a = (img->adler_a + *data++) % 65521u;
        img->adler_b = (img->adler_b + img->adler_a) % 65521u;
    }
}

static void stage_row(ctl_img_t *img)
{
    size_t n = (size_t)img->width * 3;

    if (img->fmt == CTL_IMG_PPM)
    {
        img->row(img->ctx, img->y, img->buf);
        img->have = n;
        return;
    }
    {
        uint8_t *p = img->buf;
        unsigned len = (unsigned)(n + 1);

        p[0] = img->y + 1 == img->height ? 1 : 0; /* BFINAL, stored */
        p[1] = (uint8_t)len;
        p[2] = (uint8_t)(len >> 8);
        p[3] = (uint8_t)~len;
        p[4] = (uint8_t)(~len >> 8);
        p[5] = 0; /* filter: none */
        img->row(img->ctx, img->y, p + 6);
        adler_update(img, p + 5, n + 1);
        img->idat_crc = ctl_crc32_update(img->idat_crc, p, n + 6);
        img->have = n + 6;
    }
}

static void stage_tail(ctl_img_t *img)
{
    uint8_t *p = img->buf;

    if (img->fmt == CTL_IMG_PPM)
    {
        img->have = 0;
        return;
    }
    put32be(p, (img->adler_b << 16) | img->adler_a);
    img->idat_crc = ctl_crc32_update(img->idat_crc, p, 4);
    put32be(p + 4, img->idat_crc);
    p = chunk_start(p + 8, 0, "IEND");
    put32be(p, ctl_crc32_update(0, p - 4, 4));
    img->have = (size_t)(p + 4 - img->buf);
}

size_t ctl_img_next(ctl_img_t *img, uint8_t *out, size_t cap)
{
    size_t n;

    while (img->pos >= img->have)
    {
        img->pos = 0;
        img->have = 0;
        if (img->stage == STAGE_HEAD)
        {
            stage_head(img);
            img->stage = STAGE_ROWS;
        }
        else if (img->stage == STAGE_ROWS)
        {
            stage_row(img);
            if (++img->y == img->height)
            {
                img->stage = STAGE_TAIL;
            }
        }
        else if (img->stage == STAGE_TAIL)
        {
            stage_tail(img);
            img->stage = STAGE_DONE;
        }
        else
        {
            return 0;
        }
    }
    n = img->have - img->pos;
    if (n > cap)
    {
        n = cap;
    }
    memcpy(out, img->buf + img->pos, n);
    img->pos += n;
    return n;
}
