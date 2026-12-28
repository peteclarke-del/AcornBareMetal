#include "ctl_img.h"

#include "inflate.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Screenshot encoding: the PPM text format, and the PNG that stores each row
 * in its own uncompressed block, checked by decoding it again. */

static int failures;

#define CHECK(cond)                                                     \
    do                                                                  \
    {                                                                   \
        if (!(cond))                                                    \
        {                                                               \
            printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);      \
            failures++;                                                 \
        }                                                               \
    } while (0)

static void row(void *ctx, unsigned y, uint8_t *rgb)
{
    unsigned w = *(unsigned *)ctx;

    for (unsigned x = 0; x < w; x++)
    {
        rgb[3 * x] = (uint8_t)(x * 5 + y);
        rgb[3 * x + 1] = (uint8_t)(y * 9);
        rgb[3 * x + 2] = (uint8_t)(255 - x);
    }
}

/* The whole image, taken 'step' bytes at a time. */
static uint8_t *render(ctl_img_fmt_t fmt, unsigned w, unsigned h, size_t step,
                       size_t *len)
{
    static unsigned width;
    ctl_img_t *img = malloc(sizeof *img);
    uint8_t *out;
    size_t total, n;

    width = w;
    CHECK(ctl_img_start(img, fmt, w, h, row, &width) == 0);
    total = ctl_img_size(img);
    out = malloc(total + 16);
    *len = 0;
    while ((n = ctl_img_next(img, out + *len, step)) > 0)
    {
        *len += n;
        if (*len > total)
            break;
    }
    CHECK(*len == total);
    CHECK(ctl_img_next(img, out, step) == 0);
    free(img);
    return out;
}

static uint32_t be32(const uint8_t *p)
{
    return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 |
           p[3];
}

static void test_ppm(void)
{
    size_t len;
    uint8_t *img = render(CTL_IMG_PPM, 3, 2, 1000, &len);
    static const char head[] = "P6\n3 2\n255\n";
    size_t hn = sizeof head - 1;

    CHECK(len == hn + 3 * 2 * 3);
    CHECK(memcmp(img, head, hn) == 0);
    /* Pixel (x=2, y=1). */
    CHECK(img[hn + (1 * 3 + 2) * 3 + 0] == 2 * 5 + 1);
    CHECK(img[hn + (1 * 3 + 2) * 3 + 1] == 9);
    CHECK(img[hn + (1 * 3 + 2) * 3 + 2] == 253);
    free(img);

    /* One byte at a time gives the same bytes. */
    {
        size_t len1;
        uint8_t *slow = render(CTL_IMG_PPM, 3, 2, 1, &len1);

        img = render(CTL_IMG_PPM, 3, 2, 4096, &len);
        CHECK(len1 == len && memcmp(slow, img, len) == 0);
        free(slow);
        free(img);
    }
}

static void test_png(unsigned w, unsigned h, size_t step)
{
    size_t len;
    uint8_t *png = render(CTL_IMG_PNG, w, h, step, &len);
    const uint8_t *p;
    uint8_t *zdata = NULL;
    size_t zlen = 0, raw_len = 0;
    uint8_t *raw = NULL;
    uint32_t a = 1, b = 0;
    int ihdr = 0, iend = 0;

    CHECK(len > 8 && memcmp(png, "\x89PNG\r\n\x1a\n", 8) == 0);
    p = png + 8;
    while (p < png + len)
    {
        uint32_t clen = be32(p);
        const uint8_t *type = p + 4;
        const uint8_t *body = p + 8;

        if (memcmp(type, "IHDR", 4) == 0)
        {
            ihdr = 1;
            CHECK(clen == 13 && be32(body) == w && be32(body + 4) == h);
            CHECK(body[8] == 8 && body[9] == 2); /* 8-bit RGB */
        }
        else if (memcmp(type, "IDAT", 4) == 0)
        {
            zdata = malloc(clen);
            memcpy(zdata, body, clen);
            zlen = clen;
        }
        else if (memcmp(type, "IEND", 4) == 0)
        {
            iend = 1;
            CHECK(clen == 0);
            /* The CRC of the bare IEND chunk is fixed by the format. */
            CHECK(be32(body) == 0xAE426082u);
        }
        /* Each chunk's CRC covers its type and body. */
        {
            extern uint32_t ctl_crc32_update(uint32_t, const void *, size_t);

            CHECK(be32(body + clen) == ctl_crc32_update(0, type, clen + 4));
        }
        p += 12 + clen;
    }
    CHECK(ihdr && iend && p == png + len);
    CHECK(zdata != NULL);

    /* zlib: header 78 01, stored blocks, Adler-32 of the raw rows. */
    CHECK(zdata[0] == 0x78 && ((zdata[0] << 8 | zdata[1]) % 31) == 0);
    CHECK(inflate_raw(zdata + 2, zlen - 6, &raw, &raw_len, 1u << 24) ==
          INFLATE_OK);
    CHECK(raw_len == (size_t)h * (1 + (size_t)w * 3));
    for (size_t i = 0; i < raw_len; i++)
    {
        a = (a + raw[i]) % 65521u;
        b = (b + a) % 65521u;
    }
    CHECK(be32(zdata + zlen - 4) == (b << 16 | a));

    for (unsigned y = 0; y < h; y++)
    {
        const uint8_t *r = raw + (size_t)y * (1 + (size_t)w * 3);

        CHECK(r[0] == 0); /* no filter */
        for (unsigned x = 0; x < w; x++)
        {
            CHECK(r[1 + 3 * x] == (uint8_t)(x * 5 + y));
            CHECK(r[2 + 3 * x] == (uint8_t)(y * 9));
            CHECK(r[3 + 3 * x] == (uint8_t)(255 - x));
        }
    }
    free(raw);
    free(zdata);
    free(png);
}

static void test_start(void)
{
    ctl_img_t *img = malloc(sizeof *img);

    CHECK(ctl_img_start(img, CTL_IMG_PNG, 0, 5, row, NULL) == -1);
    CHECK(ctl_img_start(img, CTL_IMG_PNG, 5, 0, row, NULL) == -1);
    CHECK(ctl_img_start(img, CTL_IMG_PNG, CTL_IMG_MAX_WIDTH + 1, 5, row, NULL) == -1);
    CHECK(ctl_img_start(img, CTL_IMG_PPM, CTL_IMG_MAX_WIDTH, 1, row, NULL) == 0);
    CHECK(strcmp(ctl_img_name(CTL_IMG_PNG), "png") == 0);
    CHECK(strcmp(ctl_img_name(CTL_IMG_PPM), "ppm") == 0);
    free(img);
}

int main(void)
{
    test_ppm();
    test_png(4, 3, 4096);
    test_png(4, 3, 1);
    test_png(160, 100, 100);
    test_png(1, 1, 7);
    test_start();
    if (failures != 0)
    {
        printf("%d failures\n", failures);
        return 1;
    }
    printf("ctl img tests passed\n");
    return 0;
}
