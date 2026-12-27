/* The presenter's line builder matches the divide-per-pixel loop it
 * replaced, for every scale, depth and width. */

#include "bbc_present.h"
#include "bbc_scale.h"

#include <stdint.h>
#include <stdio.h>
#include <string.h>

static uint32_t rng_state = 12345u;

static uint32_t rng(void)
{
    rng_state ^= rng_state << 13;
    rng_state ^= rng_state >> 17;
    rng_state ^= rng_state << 5;
    return rng_state;
}

/* The same builder compiled with the NEON path over the scalar shim. */
void present_line_neon(const uint8_t *src, unsigned scale, const uint16_t *xmap,
                       const uint32_t *colour, unsigned bytes, unsigned out_w,
                       uint32_t *dst);

/* The loops as the presenter first had them. */
static void old_line(const uint8_t *src, unsigned scale, const uint16_t *xmap,
                     const uint32_t *colour, unsigned bytes, unsigned out_w,
                     uint32_t *line)
{
    if (bytes == 2u) {
        uint16_t *dst = (uint16_t *)line;

        for (unsigned x = 0; x < out_w; x++) {
            dst[x] = (uint16_t)colour[src[scale == 0u ? xmap[x] : x / scale] &
                                      7u];
        }
    } else {
        for (unsigned x = 0; x < out_w; x++) {
            line[x] = colour[src[scale == 0u ? xmap[x] : x / scale] & 7u];
        }
    }
}

int main(void)
{
    static uint8_t src[1024];
    static uint16_t xmap[2048];
    static uint32_t a[2048];
    static uint32_t b[2048];
    uint32_t colour[8];
    int failures = 0;

    for (unsigned i = 0; i < 8; i++) {
        colour[i] = 0xFF000000u | (rng() & 0xFFFFFFu);
    }
    for (unsigned i = 0; i < sizeof(src); i++) {
        src[i] = (uint8_t)(rng() | (i & 8u ? 0xF8u : 0u));
    }
    for (unsigned bytes = 2; bytes <= 4; bytes += 2) {
        for (unsigned scale = 0; scale <= 6; scale++) {
            for (unsigned src_w = 1; src_w <= 640; src_w += src_w < 20 ? 1 : 37) {
                unsigned out_w = scale != 0u ? src_w * scale : src_w * 3u / 2u + 1u;

                if (out_w > 2048u) {
                    continue;
                }
                if (scale == 0u) {
                    bbc_scale_xmap(xmap, out_w, src_w);
                }
                memset(a, 0xA5, sizeof(a));
                memset(b, 0xA5, sizeof(b));
                old_line(src, scale, xmap, colour, bytes, out_w, a);
                bbc_present_line(src, scale, xmap, colour, bytes, out_w, b);
                if (memcmp(a, b, sizeof(a)) != 0) {
                    printf("FAIL bytes %u scale %u width %u\n", bytes, scale,
                           src_w);
                    failures++;
                }
                memset(b, 0xA5, sizeof(b));
                present_line_neon(src, scale, xmap, colour, bytes, out_w, b);
                if (memcmp(a, b, sizeof(a)) != 0) {
                    printf("FAIL neon bytes %u scale %u width %u\n", bytes,
                           scale, src_w);
                    failures++;
                }
                /* A line cut short of a whole source pixel. */
                if (scale > 1u && out_w > 1u) {
                    memset(a, 0xA5, sizeof(a));
                    memset(b, 0xA5, sizeof(b));
                    old_line(src, scale, xmap, colour, bytes, out_w - 1u, a);
                    bbc_present_line(src, scale, xmap, colour, bytes,
                                     out_w - 1u, b);
                    memset(b, 0xA5, sizeof(b));
                    present_line_neon(src, scale, xmap, colour, bytes,
                                      out_w - 1u, b);
                    if (memcmp(a, b, sizeof(a)) != 0) {
                        printf("FAIL cut bytes %u scale %u width %u\n", bytes,
                               scale, src_w);
                        failures++;
                    }
                }
            }
        }
    }
    if (failures != 0) {
        return 1;
    }
    printf("present tests passed\n");
    return 0;
}
