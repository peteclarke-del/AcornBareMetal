#include "bbc_present.h"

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
    if (bytes == 2u) {
        LINE(uint16_t);
    } else {
        LINE(uint32_t);
    }
}
