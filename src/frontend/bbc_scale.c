#include "bbc_scale.h"

#include <string.h>

#include "bbc_video.h"

static unsigned at_least_one(unsigned v)
{
    return v == 0u ? 1u : v;
}

void bbc_scale_plan(bbc_picture_t mode, unsigned src_w, unsigned src_h,
                    unsigned line_repeat, unsigned dst_w, unsigned dst_h,
                    unsigned max_w, bbc_scale_plan_t *plan)
{
    unsigned sx;
    unsigned sy;

    plan->out_w = plan->out_h = plan->x0 = plan->y0 = 0u;
    plan->scale_x = plan->lines = 0u;
    if (src_w == 0u || src_h == 0u || dst_w == 0u || dst_h == 0u ||
        max_w == 0u) {
        return;
    }
    line_repeat = at_least_one(line_repeat);
    if (mode == BBC_PICTURE_STRETCH) {
        plan->out_w = dst_w < max_w ? dst_w : max_w;
        plan->out_h = dst_h;
    } else {
        if (mode == BBC_PICTURE_WHOLE) {
            sx = at_least_one(dst_w / src_w);
            sy = at_least_one(dst_h / (src_h * line_repeat));
        } else {
            sx = dst_w / BBC_VIDEO_MAX_WIDTH;
            sy = dst_h / BBC_VIDEO_MAX_HEIGHT;
            sx = at_least_one(sx < sy ? sx : sy);
            sy = sx;
        }
        plan->scale_x = sx;
        plan->lines = line_repeat * sy;
        plan->out_w = src_w * sx;
        plan->out_h = src_h * plan->lines;
        if (plan->out_w > dst_w) {
            plan->out_w = dst_w;
        }
        if (plan->out_w > max_w) {
            plan->out_w = max_w;
        }
        if (plan->out_h > dst_h) {
            plan->out_h = dst_h;
        }
    }
    plan->x0 = (dst_w - plan->out_w) / 2u;
    plan->y0 = (dst_h - plan->out_h) / 2u;
}

void bbc_scale_xmap(uint16_t *map, unsigned out_w, unsigned src_w)
{
    for (unsigned x = 0; x < out_w; x++) {
        map[x] = (uint16_t)((uint64_t)x * src_w / out_w);
    }
}

unsigned bbc_scale_srcrow(const bbc_scale_plan_t *plan, unsigned y,
                          unsigned src_h)
{
    return (unsigned)((uint64_t)y * src_h / plan->out_h);
}

/* Source scanlines in the frame, and source rows to each. A frame taller than
 * one field holds two rows for each scanline. */
static unsigned scan_rows(unsigned src_h)
{
    return src_h > BBC_VIDEO_MAX_HEIGHT / 2u ? 2u : 1u;
}

int bbc_scale_scan_drawn(const bbc_scale_plan_t *plan, unsigned src_h)
{
    if (plan->out_h == 0u) {
        return 0;
    }
    if (plan->lines != 0u) {
        return plan->lines * scan_rows(src_h) >= 2u;
    }
    return plan->out_h >= 2u * (src_h / scan_rows(src_h));
}

/* Light of a row at k / 64 of its code value, 65536 for all of it:
 * round(65536 * (k / 64) ^ 2.2), the response of a display. */
const uint32_t bbc_scale_light[BBC_SCALE_STEPS + 1u] = {
    0, 7, 32, 78, 147, 240, 359, 504,
    676, 875, 1104, 1361, 1648, 1966, 2314, 2693,
    3104, 3547, 4022, 4530, 5072, 5646, 6255, 6897,
    7574, 8286, 9033, 9815, 10632, 11486, 12375, 13301,
    14263, 15262, 16298, 17371, 18482, 19630, 20817, 22041,
    23303, 24604, 25944, 27322, 28740, 30196, 31692, 33228,
    34803, 36418, 38073, 39768, 41504, 43280, 45097, 46955,
    48854, 50794, 52775, 54797, 56861, 58967, 61115, 63304,
    65536};

/* Dark length above output unit p, a scanline being 2h units with its dark
 * half last. */
static int64_t dark_above(int64_t p, int64_t h)
{
    int64_t r = p % (2 * h);

    return (p / (2 * h)) * h + (r > h ? r - h : 0);
}

/* The shade of each row. A row is 2n units (n scanlines over h rows) and is
 * dark over c of them; its light should be the cover-weighted mix of a bright
 * and a dark row's. Each row takes the step whose light brings the running
 * total nearest the running ideal, so the error is carried down the screen and
 * no row, or run of rows, is off by more than a step of light. Rows wholly
 * bright or wholly dark are never changed. Sums are scaled by 2n to stay
 * whole. */
static void graded_shades(unsigned h, unsigned n, unsigned keep, uint8_t *shade)
{
    int64_t unit = 2 * (int64_t)n;
    int64_t dark_light = bbc_scale_light[keep];
    int64_t err = 0;    /* light chosen less light wanted, so far */

    for (unsigned y = 0; y < h; y++) {
        int64_t c = dark_above(unit * (y + 1), h) - dark_above(unit * y, h);
        int64_t want = (unit - c) * 65536 + c * dark_light;
        unsigned pick = keep;

        if (c == 0) {
            pick = BBC_SCALE_STEPS;
        } else if (c < unit) {
            int64_t best = -1;

            for (unsigned k = keep; k <= BBC_SCALE_STEPS; k++) {
                int64_t d = err + (int64_t)bbc_scale_light[k] * unit - want;

                d = d < 0 ? -d : d;
                if (best < 0 || d < best) {
                    best = d;
                    pick = k;
                }
            }
        }
        err += (int64_t)bbc_scale_light[pick] * unit - want;
        shade[y] = (uint8_t)(BBC_SCALE_STEPS - pick);
    }
}

int bbc_scale_graded(const bbc_scale_plan_t *plan, unsigned src_h)
{
    unsigned scans = src_h / scan_rows(src_h);

    return scans != 0u && plan->out_h % scans != 0u;
}

void bbc_scale_shades(const bbc_scale_plan_t *plan, unsigned src_h,
                      bbc_scanlines_t level, uint8_t *shade)
{
    unsigned scans = src_h / scan_rows(src_h);
    unsigned keep = bbc_scale_level_keep(level);
    unsigned h = plan->out_h;

    if (keep == BBC_SCALE_STEPS || scans == 0u || !bbc_scale_scan_drawn(plan, src_h)) {
        memset(shade, 0, h);
    } else if (!bbc_scale_graded(plan, src_h)) {
        unsigned n = h / scans;

        for (unsigned y = 0; y < h; y++) {
            shade[y] = (uint8_t)(y % n >= n - n / 2u ? BBC_SCALE_STEPS - keep
                                                       : 0u);
        }
    } else {
        graded_shades(h, scans, keep, shade);
    }
}

unsigned bbc_scale_level_keep(bbc_scanlines_t level)
{
    return level == BBC_SCANLINES_STRONG  ? 24u
           : level == BBC_SCANLINES_LIGHT ? 48u
                                          : BBC_SCALE_STEPS;
}

/* keep / 16 of each channel, as the sum of shifts: bit 3 of keep is 1/2, bit
 * 2 is 1/4, bit 1 is 1/8, bit 0 is 1/16. Each term's mask drops the bits a
 * shift would carry into the next channel, and a clear bit turns its term off,
 * so the loop has no branch. The dim of a plan with a whole number of rows to
 * a scanline. */
void bbc_scale_trim16(uint16_t *dst, const uint16_t *src, unsigned n,
                      unsigned keep)
{
    static const uint16_t m[4] = {0x7BEFu, 0x39E7u, 0x18E3u, 0x0861u};
    uint16_t s0 = (uint16_t)-((keep >> 3) & 1u);
    uint16_t s1 = (uint16_t)-((keep >> 2) & 1u);
    uint16_t s2 = (uint16_t)-((keep >> 1) & 1u);
    uint16_t s3 = (uint16_t)-(keep & 1u);

    for (unsigned i = 0; i < n; i++) {
        unsigned v = src[i];

        dst[i] = (uint16_t)(((v >> 1) & m[0] & s0) + ((v >> 2) & m[1] & s1) +
                            ((v >> 3) & m[2] & s2) + ((v >> 4) & m[3] & s3));
    }
}

void bbc_scale_trim32(uint32_t *dst, const uint32_t *src, unsigned n,
                      unsigned keep)
{
    uint32_t s0 = -((keep >> 3) & 1u) & 0x007F7F7Fu;
    uint32_t s1 = -((keep >> 2) & 1u) & 0x003F3F3Fu;
    uint32_t s2 = -((keep >> 1) & 1u) & 0x001F1F1Fu;
    uint32_t s3 = -(keep & 1u) & 0x000F0F0Fu;

    for (unsigned i = 0; i < n; i++) {
        uint32_t v = src[i];

        dst[i] = (v & 0xFF000000u) + ((v >> 1) & s0) + ((v >> 2) & s1) +
                 ((v >> 3) & s2) + ((v >> 4) & s3);
    }
}

/* keep / 64 of each channel, rounded. Only the few colours of a palette go
 * through these, not pixels. */
void bbc_scale_dim16(uint16_t *dst, const uint16_t *src, unsigned n,
                     unsigned keep)
{
    for (unsigned i = 0; i < n; i++) {
        unsigned v = src[i];
        unsigned r = (((v >> 11) & 31u) * keep + 32u) >> 6;
        unsigned g = (((v >> 5) & 63u) * keep + 32u) >> 6;
        unsigned b = ((v & 31u) * keep + 32u) >> 6;

        dst[i] = (uint16_t)((r << 11) | (g << 5) | b);
    }
}

void bbc_scale_dim32(uint32_t *dst, const uint32_t *src, unsigned n,
                     unsigned keep)
{
    for (unsigned i = 0; i < n; i++) {
        uint32_t v = src[i];
        uint32_t r = (((v >> 16) & 255u) * keep + 32u) >> 6;
        uint32_t g = (((v >> 8) & 255u) * keep + 32u) >> 6;
        uint32_t b = ((v & 255u) * keep + 32u) >> 6;

        dst[i] = (v & 0xFF000000u) | (r << 16) | (g << 8) | b;
    }
}
