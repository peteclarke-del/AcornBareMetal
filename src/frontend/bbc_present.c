#include "bbc_present.h"

#include <string.h>

#if defined(BBC_PRESENT_NEON_SHIM)
#include "neon_shim.h"
#define PRESENT_NEON 1
#elif defined(__aarch64__)
#include <arm_neon.h>
#define PRESENT_NEON 1
#endif

#ifndef BBC_PRESENT_NEON_SHIM
int bbc_colmap_build(bbc_colmap_t *m, unsigned out_w, unsigned src_w)
{
    m->blocks = 0u;
    m->out_w = 0u;
    if (out_w > BBC_COLMAP_MAX_W || src_w > BBC_COLMAP_MAX_W) {
        return 0;
    }
    m->out_w = out_w;
    m->src_w = src_w;
    m->repeat = src_w != 0u && out_w % src_w == 0u ? out_w / src_w : 0u;
    bbc_scale_xmap(m->xmap, out_w, src_w);
    /* Sixteen outputs span at most sixteen sources when not shrinking. */
    if (src_w < 16u || out_w < src_w) {
        return 1;
    }
    m->blocks = out_w / 16u;
    for (unsigned b = 0; b < m->blocks; b++) {
        unsigned off = m->xmap[b * 16u];

        if (off > src_w - 16u) {
            off = src_w - 16u;
        }
        m->off[b] = (uint16_t)off;
        for (unsigned j = 0; j < 16u; j++) {
            m->shuf[b][j] = (uint8_t)(m->xmap[b * 16u + j] - off);
        }
    }
    return 1;
}

#endif

#ifdef PRESENT_NEON
static void load_planes(uint8x16_t *t, const uint32_t *colour,
                        unsigned planes)
{
    uint8_t plane[4][16] = {{0}};

    for (unsigned i = 0; i < 8; i++) {
        for (unsigned p = 0; p < planes; p++) {
            plane[p][i] = (uint8_t)(colour[i] >> (8u * p));
        }
    }
    for (unsigned p = 0; p < planes; p++) {
        t[p] = vld1q_u8(plane[p]);
    }
}

/* Sixteen source pixels a step for scales 1 and 2: the eight colours are
 * split into byte planes, looked up with one table read per plane, and
 * stored interleaved. Returns the source pixels done. */
static unsigned neon_span(const uint8_t *src, unsigned scale,
                          const uint32_t *colour, unsigned bytes,
                          unsigned out_w, uint8_t *dst)
{
    uint8x16_t mask = vdupq_n_u8(7), zero = vdupq_n_u8(0);
    uint8x16_t t[4] = {zero, zero, zero, zero};
    unsigned planes = bytes, done = 0;

    load_planes(t, colour, planes);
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

/* Source index of each of the 16 output pixels of block k, for scales 3 to
 * 8: (16 k + j) / scale. */
static const uint8_t repeat_pat[9][8][16] = {
    {{0}}, {{0}}, {{0}},
    {
        {0, 0, 0, 1, 1, 1, 2, 2, 2, 3, 3, 3, 4, 4, 4, 5},
        {5, 5, 6, 6, 6, 7, 7, 7, 8, 8, 8, 9, 9, 9, 10, 10},
        {10, 11, 11, 11, 12, 12, 12, 13, 13, 13, 14, 14, 14, 15, 15, 15},
    },
    {
        {0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2, 3, 3, 3, 3},
        {4, 4, 4, 4, 5, 5, 5, 5, 6, 6, 6, 6, 7, 7, 7, 7},
        {8, 8, 8, 8, 9, 9, 9, 9, 10, 10, 10, 10, 11, 11, 11, 11},
        {12, 12, 12, 12, 13, 13, 13, 13, 14, 14, 14, 14, 15, 15, 15, 15},
    },
    {
        {0, 0, 0, 0, 0, 1, 1, 1, 1, 1, 2, 2, 2, 2, 2, 3},
        {3, 3, 3, 3, 4, 4, 4, 4, 4, 5, 5, 5, 5, 5, 6, 6},
        {6, 6, 6, 7, 7, 7, 7, 7, 8, 8, 8, 8, 8, 9, 9, 9},
        {9, 9, 10, 10, 10, 10, 10, 11, 11, 11, 11, 11, 12, 12, 12, 12},
        {12, 13, 13, 13, 13, 13, 14, 14, 14, 14, 14, 15, 15, 15, 15, 15},
    },
    {
        {0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 1, 1, 2, 2, 2, 2},
        {2, 2, 3, 3, 3, 3, 3, 3, 4, 4, 4, 4, 4, 4, 5, 5},
        {5, 5, 5, 5, 6, 6, 6, 6, 6, 6, 7, 7, 7, 7, 7, 7},
        {8, 8, 8, 8, 8, 8, 9, 9, 9, 9, 9, 9, 10, 10, 10, 10},
        {10, 10, 11, 11, 11, 11, 11, 11, 12, 12, 12, 12, 12, 12, 13, 13},
        {13, 13, 13, 13, 14, 14, 14, 14, 14, 14, 15, 15, 15, 15, 15, 15},
    },
    {
        {0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 1, 1, 1, 2, 2},
        {2, 2, 2, 2, 2, 3, 3, 3, 3, 3, 3, 3, 4, 4, 4, 4},
        {4, 4, 4, 5, 5, 5, 5, 5, 5, 5, 6, 6, 6, 6, 6, 6},
        {6, 7, 7, 7, 7, 7, 7, 7, 8, 8, 8, 8, 8, 8, 8, 9},
        {9, 9, 9, 9, 9, 9, 10, 10, 10, 10, 10, 10, 10, 11, 11, 11},
        {11, 11, 11, 11, 12, 12, 12, 12, 12, 12, 12, 13, 13, 13, 13, 13},
        {13, 13, 14, 14, 14, 14, 14, 14, 14, 15, 15, 15, 15, 15, 15, 15},
    },
    {
        {0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 1, 1, 1, 1},
        {2, 2, 2, 2, 2, 2, 2, 2, 3, 3, 3, 3, 3, 3, 3, 3},
        {4, 4, 4, 4, 4, 4, 4, 4, 5, 5, 5, 5, 5, 5, 5, 5},
        {6, 6, 6, 6, 6, 6, 6, 6, 7, 7, 7, 7, 7, 7, 7, 7},
        {8, 8, 8, 8, 8, 8, 8, 8, 9, 9, 9, 9, 9, 9, 9, 9},
        {10, 10, 10, 10, 10, 10, 10, 10, 11, 11, 11, 11, 11, 11, 11, 11},
        {12, 12, 12, 12, 12, 12, 12, 12, 13, 13, 13, 13, 13, 13, 13, 13},
        {14, 14, 14, 14, 14, 14, 14, 14, 15, 15, 15, 15, 15, 15, 15, 15},
    },
};

/* The same for scales 3 to 8: the indices are spread with a fixed shuffle for
 * each sixteen output pixels. */
static unsigned neon_repeat(const uint8_t *src, unsigned scale,
                            const uint32_t *colour, unsigned bytes,
                            unsigned out_w, uint8_t *dst)
{
    uint8x16_t mask = vdupq_n_u8(7), zero = vdupq_n_u8(0);
    uint8x16_t t[4] = {zero, zero, zero, zero};
    unsigned done = 0;

    load_planes(t, colour, bytes);
    for (; (done + 16u) * scale <= out_w; done += 16u) {
        uint8x16_t idx = vandq_u8(vld1q_u8(src + done), mask);
        uint8_t *o = dst + done * scale * bytes;

        for (unsigned k = 0; k < scale; k++, o += 16u * bytes) {
            uint8x16_t e = vqtbl1q_u8(idx, vld1q_u8(repeat_pat[scale][k]));

            if (bytes == 2u) {
                vst2q_u8(o, (uint8x16x2_t){{vqtbl1q_u8(t[0], e),
                                            vqtbl1q_u8(t[1], e)}});
            } else {
                vst4q_u8(o, (uint8x16x4_t){{vqtbl1q_u8(t[0], e),
                                            vqtbl1q_u8(t[1], e),
                                            vqtbl1q_u8(t[2], e),
                                            vqtbl1q_u8(t[3], e)}});
            }
        }
    }
    return done;
}

/* A stretched line, sixteen output pixels a step from the map's shuffles.
 * Returns the output pixels done. */
static unsigned neon_map(const uint8_t *src, const bbc_colmap_t *map,
                         const uint32_t *colour, unsigned bytes,
                         unsigned out_w, uint8_t *dst)
{
    uint8x16_t mask = vdupq_n_u8(7), zero = vdupq_n_u8(0);
    uint8x16_t t[4] = {zero, zero, zero, zero};
    unsigned blocks = out_w / 16u < map->blocks ? out_w / 16u : map->blocks;

    load_planes(t, colour, bytes);
    for (unsigned b = 0; b < blocks; b++, dst += 16u * bytes) {
        uint8x16_t idx = vandq_u8(vld1q_u8(src + map->off[b]), mask);
        uint8x16_t e = vqtbl1q_u8(idx, vld1q_u8(map->shuf[b]));

        if (bytes == 2u) {
            vst2q_u8(dst, (uint8x16x2_t){{vqtbl1q_u8(t[0], e),
                                          vqtbl1q_u8(t[1], e)}});
        } else {
            vst4q_u8(dst, (uint8x16x4_t){{vqtbl1q_u8(t[0], e),
                                          vqtbl1q_u8(t[1], e),
                                          vqtbl1q_u8(t[2], e),
                                          vqtbl1q_u8(t[3], e)}});
        }
    }
    return blocks * 16u;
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
            for (unsigned x = x0; x < out_w; x++) {                           \
                o[x] = (T)colour[src[map->xmap[x]] & 7u];                     \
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

void bbc_present_line(const uint8_t *src, unsigned scale,
                      const bbc_colmap_t *map, const uint32_t *colour,
                      unsigned bytes, unsigned out_w, uint32_t *dst)
{
    /* Where a vector step left off, for the column map. */
    unsigned x0 = 0;

    if (scale == 0u && map->repeat != 0u) {
        scale = map->repeat;
    }
#ifdef PRESENT_NEON
    if (scale == 0u && map->blocks != 0u) {
        x0 = neon_map(src, map, colour, bytes, out_w, (uint8_t *)dst);
    }
    if (scale >= 1u && scale <= 8u) {
        unsigned done = scale <= 2u
                            ? neon_span(src, scale, colour, bytes, out_w,
                                        (uint8_t *)dst)
                            : neon_repeat(src, scale, colour, bytes, out_w,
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
/* The palette with a shade of scanline in it: a pixel is one of eight
 * colours, so dimming the palette is dimming the pixels, without a second
 * pass over the line. */
static void dim_palette(uint32_t *out, const uint32_t *colour, unsigned bytes,
                        unsigned keep, int graded)
{
    if (bytes == 2u) {
        uint16_t in[8], dim[8];

        for (unsigned i = 0; i < 8u; i++) {
            in[i] = (uint16_t)colour[i];
        }
        if (graded) {
            bbc_scale_dim16(dim, in, 8u, keep);
        } else {
            bbc_scale_trim16(dim, in, 8u, keep / 4u);
        }
        for (unsigned i = 0; i < 8u; i++) {
            out[i] = dim[i];
        }
    } else {
        if (graded) {
            bbc_scale_dim32(out, colour, 8u, keep);
        } else {
            bbc_scale_trim32(out, colour, 8u, keep / 4u);
        }
    }
}

void bbc_present_rows(const bbc_present_job_t *j)
{
    const bbc_frame_t *frame = j->frame;
    const bbc_scale_plan_t *plan = j->plan;
    unsigned out_h = j->out_h;
    unsigned bright_sy = ~0u;   /* the source row j->line holds */
    unsigned dimmed_sy = ~0u;   /* and j->dim, at shade dimmed_sh */
    unsigned dimmed_sh = 0u;
    unsigned pal_sh = 0u;       /* the shade pal was built for */
    uint32_t pal[8];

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
        for (unsigned c = 0; c < copies; c++) {
            unsigned row = j->y0 + row_y + c;
            uint8_t *dst = j->base + (size_t)row * j->pitch;
            const uint8_t *line = (const uint8_t *)j->line;
            const uint8_t *px = &frame->pixels[sy * frame->width];
            unsigned sh = j->shade != NULL ? j->shade[row_y + c] : 0u;
            const bbc_fps_rect_t *skip = NULL;

            if (row >= j->bar_y) {
                continue;
            }
            if (sh == 0u) {
                if (bright_sy != sy) {
                    bbc_present_line(px, plan->scale_x, j->map, j->colour,
                                     j->bytes, j->out_w, j->line);
                    bright_sy = sy;
                }
            } else {
                if (dimmed_sy != sy || dimmed_sh != sh) {
                    if (pal_sh != sh) {
                        dim_palette(pal, j->colour, j->bytes,
                                    BBC_SCALE_STEPS - sh, j->graded);
                        pal_sh = sh;
                    }
                    bbc_present_line(px, plan->scale_x, j->map, pal, j->bytes,
                                     j->out_w, j->dim);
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
