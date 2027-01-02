#include "bbc_present.h"

#include <string.h>

#if defined(BBC_PRESENT_NEON_SHIM)
#include "neon_shim.h"
#define PRESENT_NEON 1
#elif defined(__aarch64__)
#include <arm_neon.h>
#define PRESENT_NEON 1
#endif

#ifdef PRESENT_NEON
/* Sixteen source pixels a step for scales 1 to 8: the eight colours are
 * split into byte planes, looked up with one table read per plane, and
 * stored interleaved. Scales above 2 spread the indices with a fixed
 * shuffle for each sixteen output pixels. Returns the source pixels done. */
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
    uint8x16_t pat[8];

    for (unsigned k = 0; scale > 2u && k < scale; k++) {
        uint8_t p[16];

        for (unsigned j = 0; j < 16; j++) {
            p[j] = (uint8_t)((16u * k + j) / scale);
        }
        pat[k] = vld1q_u8(p);
    }
    for (; (done + 16u) * scale <= out_w; done += 16u) {
        uint8x16_t idx = vandq_u8(vld1q_u8(src + done), mask);

        if (scale > 2u) {
            uint8_t *o = dst + done * scale * bytes;

            for (unsigned k = 0; k < scale; k++, o += 16u * bytes) {
                uint8x16_t e = vqtbl1q_u8(idx, pat[k]);

                if (planes == 2u) {
                    vst2q_u8(o, (uint8x16x2_t){{vqtbl1q_u8(t[0], e),
                                                vqtbl1q_u8(t[1], e)}});
                } else {
                    vst4q_u8(o, (uint8x16x4_t){{vqtbl1q_u8(t[0], e),
                                                vqtbl1q_u8(t[1], e),
                                                vqtbl1q_u8(t[2], e),
                                                vqtbl1q_u8(t[3], e)}});
                }
            }
        } else if (planes == 2u) {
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
        T *row = (T *)dst;                                                    \
        unsigned x = 0;                                                       \
                                                                              \
        for (; x + (n) <= out_w; x += (n), src++) {                           \
            T c = (T)colour[*src & 7u];                                       \
                                                                              \
            for (unsigned k = 0; k < (n); k++) {                              \
                row[x + k] = c;                                                 \
            }                                                                 \
        }                                                                     \
        if (x < out_w) {                                                      \
            T c = (T)colour[*src & 7u];                                       \
                                                                              \
            for (; x < out_w; x++) {                                          \
                row[x] = c;                                                     \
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
    if (scale >= 1u && scale <= 8u) {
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

#ifndef BBC_PRESENT_NEON_SHIM
void bbc_present_rows(const bbc_present_job_t *j)
{
    const bbc_frame_t *frame = j->frame;
    const bbc_scale_plan_t *plan = j->plan;
    unsigned out_h = j->out_h;
    unsigned built = ~0u;
    unsigned dimmed_sy = ~0u;
    unsigned dimmed_sh = 0u;
    /* A stretch to a whole multiple of the source width is a pixel repeat. */
    unsigned scale = plan->scale_x;

    if (scale == 0u && frame->width != 0u && j->out_w % frame->width == 0u) {
        scale = j->out_w / frame->width;
    }
    if (!j->full && !bbc_frame_changed_since(frame, j->seen)) {
        return;
    }
    for (unsigned row_y = 0; row_y < out_h;) {
        unsigned sy;
        unsigned copies;

        if (plan->lines != 0u) {
            sy = row_y / plan->lines;
            copies = out_h - row_y;
            if (copies > plan->lines) {
                copies = plan->lines;
            }
        } else {
            sy = bbc_scale_srcrow(plan, row_y, frame->height);
            copies = 1u;
        }
        if (!j->full && !bbc_frame_row_changed_since(frame, sy, j->seen)) {
            row_y += copies;
            continue;
        }
        if (sy != built) {
            bbc_present_line(&frame->pixels[sy * frame->width], scale,
                             j->xmap, j->colour, j->bytes, j->out_w, j->line);
            built = sy;
        }
        for (unsigned c = 0; c < copies; c++) {
            unsigned row = j->y0 + row_y + c;
            uint8_t *dst = j->base + (size_t)row * j->pitch;
            const uint8_t *line = (const uint8_t *)j->line;
            const bbc_fps_rect_t *skip = NULL;

            if (row >= j->bar_y) {
                continue;
            }
            if (j->shade != NULL && j->shade[row_y + c] != 0u) {
                unsigned sh = j->shade[row_y + c];

                if (dimmed_sy != sy || dimmed_sh != sh) {
                    if (j->bytes == 2u) {
                        bbc_scale_dim16((uint16_t *)j->dim,
                                        (const uint16_t *)j->line, j->out_w,
                                        16u - sh);
                    } else {
                        bbc_scale_dim32(j->dim, j->line, j->out_w, 16u - sh);
                    }
                    dimmed_sy = sy;
                    dimmed_sh = sh;
                }
                line = (const uint8_t *)j->dim;
            }
            if (j->hole.w != 0u && row >= j->hole.y &&
                row < j->hole.y + j->hole.h) {
                skip = &j->hole;
            }
            if (skip != NULL) {
                memcpy(dst + j->x0 * j->bytes, line,
                       (skip->x - j->x0) * j->bytes);
                memcpy(dst + (skip->x + skip->w) * j->bytes,
                       line + (skip->x + skip->w - j->x0) * j->bytes,
                       (j->x0 + j->out_w - skip->x - skip->w) * j->bytes);
            } else {
                memcpy(dst + j->x0 * j->bytes, line, j->out_w * j->bytes);
            }
        }
        row_y += copies;
    }
}
#endif
