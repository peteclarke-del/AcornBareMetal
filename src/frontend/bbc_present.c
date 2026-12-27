#include "bbc_present.h"

#if defined(BBC_PRESENT_NEON_SHIM)
#include "neon_shim.h"
#define PRESENT_NEON 1
#elif defined(__aarch64__)
#include <arm_neon.h>
#define PRESENT_NEON 1
#endif

#ifdef PRESENT_NEON
/* Sixteen source pixels a step for scales 1 and 2: the eight colours are
 * split into byte planes, looked up with one table read per plane, and
 * stored interleaved. Returns the source pixels done. */
static unsigned neon_span(const uint8_t *src, unsigned scale,
                          const uint32_t *colour, unsigned bytes,
                          unsigned out_w, uint8_t *dst)
{
    uint8_t plane[4][16] = {{0}};
    uint8x16_t mask = vdupq_n_u8(7), zero = vdupq_n_u8(0);
    uint8x16_t t[4] = {zero, zero, zero, zero};
    unsigned planes = bytes, done = 0;

    for (unsigned i = 0; i < 8; i++) {
        for (unsigned p = 0; p < planes; p++) {
            plane[p][i] = (uint8_t)(colour[i] >> (8u * p));
        }
    }
    for (unsigned p = 0; p < planes; p++) {
        t[p] = vld1q_u8(plane[p]);
    }
    for (; (done + 16u) * scale <= out_w; done += 16u) {
        uint8x16_t idx = vandq_u8(vld1q_u8(src + done), mask);

        if (planes == 2u) {
            uint8x16_t lo = vqtbl1q_u8(t[0], idx), hi = vqtbl1q_u8(t[1], idx);

            if (scale == 1u) {
                vst2q_u8(dst + done * 2u, (uint8x16x2_t){{lo, hi}});
            } else {
                vst2q_u8(dst + done * 4u,
                         (uint8x16x2_t){{vzip1q_u8(lo, lo), vzip1q_u8(hi, hi)}});
                vst2q_u8(dst + done * 4u + 32u,
                         (uint8x16x2_t){{vzip2q_u8(lo, lo), vzip2q_u8(hi, hi)}});
            }
        } else {
            uint8x16_t b0 = vqtbl1q_u8(t[0], idx), b1 = vqtbl1q_u8(t[1], idx);
            uint8x16_t b2 = vqtbl1q_u8(t[2], idx), b3 = vqtbl1q_u8(t[3], idx);

            if (scale == 1u) {
                vst4q_u8(dst + done * 4u, (uint8x16x4_t){{b0, b1, b2, b3}});
            } else {
                vst4q_u8(dst + done * 8u,
                         (uint8x16x4_t){{vzip1q_u8(b0, b0), vzip1q_u8(b1, b1),
                                         vzip1q_u8(b2, b2), vzip1q_u8(b3, b3)}});
                vst4q_u8(dst + done * 8u + 64u,
                         (uint8x16x4_t){{vzip2q_u8(b0, b0), vzip2q_u8(b1, b1),
                                         vzip2q_u8(b2, b2), vzip2q_u8(b3, b3)}});
            }
        }
    }
    return done;
}
#endif

/* One source pixel repeated n times, stopping at the end of the line. */
#define REPEAT(T, n)                                                          \
    do {                                                                      \
        T *o = (T *)dst;                                                      \
        unsigned x = 0;                                                       \
                                                                              \
        for (; x + (n) <= out_w; x += (n), src++) {                           \
            T c = (T)colour[*src & 7u];                                       \
                                                                              \
            for (unsigned k = 0; k < (n); k++) {                              \
                o[x + k] = c;                                                 \
            }                                                                 \
        }                                                                     \
        if (x < out_w) {                                                      \
            T c = (T)colour[*src & 7u];                                       \
                                                                              \
            for (; x < out_w; x++) {                                          \
                o[x] = c;                                                     \
            }                                                                 \
        }                                                                     \
    } while (0)

#define LINE(T)                                                               \
    do {                                                                      \
        T *o = (T *)dst;                                                      \
                                                                              \
        switch (scale) {                                                      \
        case 0:                                                               \
            for (unsigned x = 0; x < out_w; x++) {                            \
                o[x] = (T)colour[src[xmap[x]] & 7u];                          \
            }                                                                 \
            break;                                                            \
        case 1:                                                               \
            for (unsigned x = 0; x < out_w; x++) {                            \
                o[x] = (T)colour[src[x] & 7u];                                \
            }                                                                 \
            break;                                                            \
        case 2:                                                               \
            REPEAT(T, 2u);                                                    \
            break;                                                            \
        case 3:                                                               \
            REPEAT(T, 3u);                                                    \
            break;                                                            \
        case 4:                                                               \
            REPEAT(T, 4u);                                                    \
            break;                                                            \
        default: {                                                            \
            unsigned x = 0;                                                   \
                                                                              \
            for (; x < out_w; src++) {                                        \
                for (unsigned k = 0; k < scale && x < out_w; k++) {           \
                    o[x++] = (T)colour[*src & 7u];                            \
                }                                                             \
            }                                                                 \
        }                                                                     \
        }                                                                     \
    } while (0)

void bbc_present_line(const uint8_t *src, unsigned scale, const uint16_t *xmap,
                      const uint32_t *colour, unsigned bytes, unsigned out_w,
                      uint32_t *dst)
{
#ifdef PRESENT_NEON
    if (scale == 1u || scale == 2u) {
        unsigned done = neon_span(src, scale, colour, bytes, out_w,
                                  (uint8_t *)dst);

        src += done;
        dst = (uint32_t *)((uint8_t *)dst + done * scale * bytes);
        out_w -= done * scale;
    }
#endif
    if (bytes == 2u) {
        LINE(uint16_t);
    } else {
        LINE(uint32_t);
    }
}
