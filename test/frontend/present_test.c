/* The presenter's line builder matches the divide-per-pixel loop it
 * replaced, for every scale, depth and width. */

#include "bbc_present.h"
#include "bbc_scale.h"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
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
void present_line_neon(const uint8_t *src, unsigned scale,
                       const bbc_colmap_t *map, const uint32_t *colour,
                       unsigned bytes, unsigned out_w, uint32_t *dst);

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

enum { FB_MAX_W = 1920, FB_MAX_H = 1080 };

static unsigned fb_w, fb_h, fb_pitch;

static bbc_frame_t frame;
static uint8_t fb_inc[FB_MAX_H * FB_MAX_W * 4];
static uint8_t fb_full[FB_MAX_H * FB_MAX_W * 4];
static uint32_t line_buf[2048];
static uint32_t dim_buf[2048];
static bbc_colmap_t cmap;
static uint32_t colour[8];
static uint8_t shade_buf[2048];

static void present(uint8_t *fb, const bbc_scale_plan_t *plan, unsigned bytes,
                    bbc_scanlines_t sl, const bbc_fps_rect_t *hole,
                    unsigned bar_y, int full, uint32_t seen)
{
    bbc_present_job_t j;

    memset(&j, 0, sizeof j);
    j.frame = &frame;
    j.plan = plan;
    if (sl != BBC_SCANLINES_OFF && bbc_scale_scan_drawn(plan, frame.height)) {
        bbc_scale_shades(plan, frame.height, sl, shade_buf);
        j.shade = shade_buf;
    }
    j.bytes = bytes;
    j.out_w = plan->out_w;
    j.out_h = plan->out_h;
    j.x0 = plan->x0;
    j.y0 = plan->y0;
    j.bar_y = bar_y;
    j.pitch = fb_pitch;
    j.hole = *hole;
    j.full = full;
    j.seen = seen;
    j.map = &cmap;
    j.colour = colour;
    j.base = fb;
    j.line = line_buf;
    j.dim = dim_buf;
    bbc_present_rows(&j);
}

/* Redrawing only the rows that changed leaves the buffer as a full redraw
 * does, for every picture mode, scan line setting and depth, with a panel
 * hole and a status bar; a frame that did not change draws
 * nothing. A scroll that stamps only the rows whose content changed is
 * drawn the same, at three panel sizes, for a bitmap picture and a
 * teletext one. */
static int rows_geom(unsigned g)
{
    static const bbc_picture_t modes[] = {BBC_PICTURE_4_3, BBC_PICTURE_STRETCH,
                                          BBC_PICTURE_WHOLE};
    static const unsigned sizes[][2] = {{700, 600}, {1280, 720}, {1920, 1080}};
    /* A bitmap picture of 8 line character rows, and a teletext one: 480 by
     * 500 with one output line to a source line and rows of 20. */
    static const struct { unsigned w, h, repeat, cell, tele; } geoms[] = {
        {320, 256, 2, 8, 0}, {480, 500, 1, 20, 1}};
    int failures = 0;

    const unsigned fw = geoms[g].w, fh = geoms[g].h, cell = geoms[g].cell;

    for (unsigned r = 0; r < 3; r++) {
        fb_w = sizes[r][0];
        fb_h = sizes[r][1];
        fb_pitch = fb_w * 4u;
        for (unsigned m = 0; m < 3; m++) {
            for (unsigned sl = 0; sl < BBC_SCANLINES_COUNT; sl++) {
                for (unsigned bytes = 2; bytes <= 4; bytes += 2) {
                    bbc_scale_plan_t plan;
                    bbc_fps_rect_t hole = {0, 0, 0, 0};
                    bbc_frame_geom_t saved;
                    unsigned bar_y = fb_h - 24u;
                    uint32_t seen;

                    memset(&frame, 0, sizeof frame);
                    frame.width = (uint16_t)fw;
                    frame.height = (uint16_t)fh;
                    frame.line_repeat = (uint8_t)geoms[g].repeat;
                    frame.teletext = (uint8_t)geoms[g].tele;
                    bbc_scale_plan(modes[m], fw, fh, geoms[g].repeat, fb_w, fb_h,
                                   2048, &plan);
                    if (plan.scale_x == 0u) {
                        bbc_colmap_build(&cmap, plan.out_w, fw);
                    }
                    hole.x = plan.x0 + plan.out_w / 2u;
                    hole.y = plan.y0 + 10u;
                    hole.w = 40;
                    hole.h = 16;
                    for (unsigned i = 0; i < fw * fh; i++) {
                        frame.pixels[i] = (uint8_t)(rng() & 7u);
                    }
                    bbc_frame_begin(&frame, &saved);
                    for (unsigned y = 0; y < fh; y++) {
                        bbc_frame_mark_row(&frame, y);
                    }
                    bbc_frame_end(&frame, &saved, 1);
                    memset(fb_inc, 0x11, (size_t)fb_pitch * fb_h);
                    present(fb_inc, &plan, bytes, (bbc_scanlines_t)sl, &hole,
                            bar_y, 1, 0);
                    seen = frame.serial;
                    for (unsigned step = 0; step < 6; step++) {
                        bbc_frame_begin(&frame, &saved);
                        if (step >= 4u) {
                            /* A scroll: the picture moves up a text row, the new
                             * bottom row is filled, and only the rows whose
                             * content changed are stamped. */
                            static uint8_t old[BBC_VIDEO_MAX_WIDTH *
                                               BBC_VIDEO_MAX_HEIGHT];

                            memcpy(old, frame.pixels, (size_t)fw * fh);
                            memmove(frame.pixels, frame.pixels + cell * fw,
                                    (size_t)(fh - cell) * fw);
                            for (unsigned i = (fh - cell) * fw; i < fh * fw;
                                 i++) {
                                frame.pixels[i] = (uint8_t)(rng() & 7u);
                            }
                            for (unsigned y = 0; y < fh; y++) {
                                if (memcmp(old + y * fw, frame.pixels + y * fw,
                                           fw) != 0) {
                                    bbc_frame_mark_row(&frame, y);
                                }
                            }
                        }
                        for (unsigned k = 0; step < 4u && k < 9; k++) {
                            unsigned y = rng() % fh;

                            frame.pixels[y * fw + rng() % fw] ^= 5u;
                            bbc_frame_mark_row(&frame, y);
                        }
                        bbc_frame_end(&frame, &saved, 1);
                        present(fb_inc, &plan, bytes, (bbc_scanlines_t)sl, &hole,
                            bar_y, 0, seen);
                        seen = frame.serial;
                        memset(fb_full, 0x11, (size_t)fb_pitch * fb_h);
                        present(fb_full, &plan, bytes, (bbc_scanlines_t)sl, &hole,
                            bar_y, 1, 0);
                        if (memcmp(fb_inc, fb_full, (size_t)fb_pitch * fb_h) != 0) {
                            printf("FAIL rows mode %u scan %u bytes %u step %u\n",
                                   m, sl, bytes, step);
                            failures++;
                        }
                    }
                    /* Nothing changed: the buffer is not touched. */
                    memset(fb_inc, 0x22, (size_t)fb_pitch * fb_h);
                    present(fb_inc, &plan, bytes, (bbc_scanlines_t)sl, &hole,
                            bar_y, 0, frame.serial);
                    for (size_t i = 0; i < (size_t)fb_pitch * fb_h; i++) {
                        if (fb_inc[i] != 0x22u) {
                            printf("FAIL unchanged frame drew, mode %u\n", m);
                            failures++;
                            break;
                        }
                    }
                    /* The hole and the rows below the bar stay as they were. */
                    for (unsigned y = hole.y; y < hole.y + hole.h; y++) {
                        for (unsigned x = hole.x; x < hole.x + hole.w; x++) {
                            if (fb_full[y * fb_pitch + x * bytes] != 0x11u) {
                                printf("FAIL hole drawn, mode %u\n", m);
                                failures++;
                                y = fb_h;
                                break;
                            }
                        }
                    }
                    for (unsigned y = bar_y; y < fb_h; y++) {
                        if (fb_full[y * fb_pitch] != 0x11u) {
                            printf("FAIL bar row drawn, mode %u\n", m);
                            failures++;
                            break;
                        }
                    }
                }
            }
        }
    }
    return failures;
}

/* Scanlines drawn through the presenter at each output size and picture.
 * Every row's expected dimming comes from the geometry alone: a scanline is
 * 2h units with its dark half last, a row is 2n units (n scanlines over h
 * rows), a row's ideal loss is m times the dark part of it, and the loss is
 * carried as a running total rounded to sixteenths. Where the height is a
 * whole number of rows to a scanline the dark rows are the last half of them.
 * The picture's centre pixel is compared with the row's own colour dimmed by
 * that many sixteenths, and nothing is drawn outside the picture. */
static unsigned scan_of(unsigned height)
{
    return height > 256u ? 2u : 1u;
}

static uint64_t dark_above(uint64_t h, uint64_t n, uint64_t y)
{
    uint64_t d = 0;

    /* Dark length above row boundary y, summed scanline by scanline. */
    for (uint64_t k = 0; k < n; k++) {
        uint64_t top = (2u * k + 1u) * h;
        uint64_t bot = (2u * k + 2u) * h;
        uint64_t at = 2u * n * y;

        if (at > top) {
            d += (at < bot ? at : bot) - top;
        }
    }
    return d;
}

static unsigned expect_shade(const bbc_scale_plan_t *p, unsigned y,
                             unsigned src_h, unsigned m)
{
    uint64_t n = src_h / scan_of(src_h);
    uint64_t h = p->out_h;

    if (h < 2u * n) {
        return 0;
    }
    if (h % n == 0u) {
        uint64_t per = h / n;

        return y % per >= per - per / 2u ? m : 0u;
    }
    return (unsigned)(((dark_above(h, n, y + 1u) * m + n) / (2u * n)) -
                      ((dark_above(h, n, y) * m + n) / (2u * n)));
}

/* A colour with each channel reduced to keep / 16 as the sum of its shifts. */
static uint32_t expect_px(uint32_t c, unsigned keep, unsigned bytes)
{
    uint32_t out = 0;

    if (bytes == 2u) {
        unsigned ch[3] = {(c >> 11) & 31u, (c >> 5) & 63u, c & 31u};

        for (unsigned k = 0; k < 3; k++) {
            unsigned v = 0;

            for (unsigned t = 1; t <= 4; t++) {
                v += (keep >> (4 - t)) & 1u ? ch[k] >> t : 0u;
            }
            ch[k] = v;
        }
        return (ch[0] << 11) | (ch[1] << 5) | ch[2];
    }
    for (unsigned k = 0; k < 3; k++) {
        unsigned v = 0;

        for (unsigned t = 1; t <= 4; t++) {
            v += (keep >> (4 - t)) & 1u ? ((c >> (8 * k)) & 255u) >> t : 0u;
        }
        out |= v << (8 * k);
    }
    return out | (c & 0xFF000000u);
}

static int golden_scan(void)
{
    static const bbc_picture_t modes[] = {BBC_PICTURE_4_3, BBC_PICTURE_STRETCH,
                                          BBC_PICTURE_WHOLE};
    static const unsigned sizes[][2] = {{1280, 720}, {1920, 1080}, {720, 576},
                                        {1024, 768}};
    static const struct { unsigned w, h, repeat; } geoms[] = {
        {640, 256, 2}, {320, 256, 2}, {480, 500, 1}, {640, 512, 1}};
    static const char *names[] = {"4:3", "stretch", "whole"};
    int failures = 0;

    for (unsigned g = 0; g < 4; g++) {
        for (unsigned r = 0; r < 4; r++) {
            for (unsigned m = 0; m < 3; m++) {
                for (unsigned sl = 1; sl < BBC_SCANLINES_COUNT; sl++) {
                    for (unsigned bytes = 2; bytes <= 4; bytes += 2) {
                        bbc_scale_plan_t plan;
                        bbc_fps_rect_t hole = {0, 0, 0, 0};
                        bbc_frame_geom_t saved;
                        unsigned depth =
                            16u - bbc_scale_level_keep((bbc_scanlines_t)sl);

                        fb_w = sizes[r][0];
                        fb_h = sizes[r][1];
                        fb_pitch = fb_w * 4u;
                        memset(&frame, 0, sizeof frame);
                        frame.width = (uint16_t)geoms[g].w;
                        frame.height = (uint16_t)geoms[g].h;
                        frame.line_repeat = (uint8_t)geoms[g].repeat;
                        bbc_scale_plan(modes[m], geoms[g].w, geoms[g].h,
                                       geoms[g].repeat, fb_w, fb_h, 2048,
                                       &plan);
                        if (plan.scale_x == 0u) {
                            bbc_colmap_build(&cmap, plan.out_w, geoms[g].w);
                        }
                        /* Scanlines alternate two colours, so a line drawn
                         * on the wrong rows or a shifted page shows. */
                        for (unsigned y = 0; y < geoms[g].h; y++) {
                            memset(frame.pixels + (size_t)y * geoms[g].w,
                                   ((y / scan_of(geoms[g].h)) & 1u) ? 7 : 1,
                                   geoms[g].w);
                        }
                        bbc_frame_begin(&frame, &saved);
                        for (unsigned y = 0; y < geoms[g].h; y++) {
                            bbc_frame_mark_row(&frame, y);
                        }
                        bbc_frame_end(&frame, &saved, 1);
                        memset(fb_full, 0x5A, (size_t)fb_pitch * fb_h);
                        present(fb_full, &plan, bytes, (bbc_scanlines_t)sl,
                                &hole, fb_h, 1, 0);
                        for (unsigned y = 0; y < fb_h; y++) {
                            const uint8_t *row = fb_full + (size_t)y * fb_pitch;
                            unsigned in =
                                y >= plan.y0 && y < plan.y0 + plan.out_h;
                            unsigned cx = (plan.x0 + plan.out_w / 2u) * bytes;
                            uint32_t px = bytes == 2u
                                              ? *(const uint16_t *)(row + cx)
                                              : *(const uint32_t *)(row + cx);

                            if (!in) {
                                if ((bytes == 2u ? px != 0x5A5Au
                                                 : px != 0x5A5A5A5Au)) {
                                    printf("FAIL outside row %u g %u %s\n", y,
                                           g, names[m]);
                                    failures++;
                                }
                                continue;
                            }
                            {
                                unsigned line =
                                    (unsigned)((uint64_t)(y - plan.y0) *
                                               (geoms[g].h /
                                                scan_of(geoms[g].h)) /
                                               plan.out_h);
                                uint32_t own = colour[(line & 1u) ? 7 : 1];
                                unsigned sh = expect_shade(&plan, y - plan.y0,
                                                           geoms[g].h, depth);
                                uint32_t want =
                                    expect_px(bytes == 2u ? own & 0xFFFFu : own,
                                              16u - sh, bytes);

                                if (sh == 0u) {
                                    want = bytes == 2u ? own & 0xFFFFu : own;
                                }
                                if (px != want) {
                                    printf("FAIL row %u g %u size %u %s level "
                                           "%u bytes %u: %08x want %08x\n",
                                           y, g, r, names[m], sl, bytes, px,
                                           want);
                                    failures++;
                                    break;
                                }
                            }
                        }
                    }
                }
            }
        }
    }
    return failures;
}

static int rows_test(void)
{
    return rows_geom(0) + rows_geom(1) + golden_scan();
}

/* A stretch to a whole multiple of the source width draws what the column
 * map gives, for every row of the picture. */
static int stretch_multiple(void)
{
    static const unsigned sizes[][2] = {{1280, 720}, {1920, 1080}};
    static const unsigned widths[] = {320, 640};
    static uint32_t want[2048];
    int failures = 0;

    for (unsigned r = 0; r < 2; r++) {
        for (unsigned w = 0; w < 2; w++) {
            for (unsigned bytes = 2; bytes <= 4; bytes += 2) {
                bbc_scale_plan_t plan;
                bbc_fps_rect_t hole = {0, 0, 0, 0};
                bbc_frame_geom_t saved;
                const unsigned fh = 256;

                fb_w = sizes[r][0];
                fb_h = sizes[r][1];
                fb_pitch = fb_w * 4u;
                memset(&frame, 0, sizeof frame);
                frame.width = (uint16_t)widths[w];
                frame.height = (uint16_t)fh;
                frame.line_repeat = 2;
                bbc_scale_plan(BBC_PICTURE_STRETCH, widths[w], fh, 2, fb_w, fb_h,
                               2048, &plan);
                bbc_colmap_build(&cmap, plan.out_w, widths[w]);
                for (unsigned i = 0; i < widths[w] * fh; i++) {
                    frame.pixels[i] = (uint8_t)(rng() & 7u);
                }
                bbc_frame_begin(&frame, &saved);
                for (unsigned y = 0; y < fh; y++) {
                    bbc_frame_mark_row(&frame, y);
                }
                bbc_frame_end(&frame, &saved, 1);
                memset(fb_full, 0, (size_t)fb_pitch * fb_h);
                present(fb_full, &plan, bytes, BBC_SCANLINES_OFF, &hole, fb_h, 1,
                        0);
                for (unsigned y = 0; y < plan.out_h; y++) {
                    unsigned sy = bbc_scale_srcrow(&plan, y, fh);

                    old_line(&frame.pixels[sy * widths[w]], 0, cmap.xmap, colour,
                             bytes, plan.out_w, want);
                    if (memcmp(fb_full + (size_t)(plan.y0 + y) * fb_pitch +
                                   plan.x0 * bytes,
                               want, plan.out_w * bytes) != 0) {
                        printf("FAIL stretch multiple %ux%u w %u bytes %u row %u\n",
                               fb_w, fb_h, widths[w], bytes, y);
                        failures++;
                        break;
                    }
                }
            }
        }
    }
    return failures;
}

/* A stretched line through the column map's shuffles, or the repeat when the
 * width is whole, is the column map pixel for pixel: at each source width and
 * screen width, both depths, a source line that starts 0 to 3 pixels into its
 * buffer, and output cut short of the full width. */
static int stretch_vector(void)
{
    static const unsigned src_ws[] = {320, 480, 640};
    static const unsigned out_ws[] = {1280, 1920, 720, 1024};
    static uint32_t want[4096], got[4096], neon[4096];
    int failures = 0;

    for (unsigned s = 0; s < 3; s++) {
        for (unsigned o = 0; o < 4; o++) {
            for (unsigned bytes = 2; bytes <= 4; bytes += 2) {
                for (unsigned edge = 0; edge < 4; edge++) {
                    for (unsigned cut = 0; cut < 20; cut += 7) {
                        unsigned src_w = src_ws[s], out_w = out_ws[o] - cut;
                        uint8_t *buf = malloc(src_w + edge);
                        const uint8_t *src = buf + edge;

                        for (unsigned i = 0; i < src_w + edge; i++) {
                            buf[i] = (uint8_t)(rng() | 0xF8u * (i & 1u));
                        }
                        bbc_colmap_build(&cmap, out_ws[o], src_w);
                        old_line(src, 0, cmap.xmap, colour, bytes, out_w, want);
                        bbc_present_line(src, 0, &cmap, colour, bytes, out_w,
                                         got);
                        present_line_neon(src, 0, &cmap, colour, bytes, out_w,
                                          neon);
                        if (memcmp(want, got, out_w * bytes) != 0 ||
                            memcmp(want, neon, out_w * bytes) != 0) {
                            printf("FAIL stretch vector src %u out %u bytes %u "
                                   "edge %u cut %u\n", src_w, out_w, bytes,
                                   edge, cut);
                            failures++;
                        }
                        free(buf);
                    }
                }
            }
        }
    }
    return failures;
}

int main(void)
{
    static uint8_t src[1024];
    static uint32_t a[2048];
    static uint32_t b[2048];
    int failures = 0;

    for (unsigned i = 0; i < 8; i++) {
        colour[i] = 0xFF000000u | (rng() & 0xFFFFFFu);
    }
    for (unsigned i = 0; i < sizeof(src); i++) {
        src[i] = (uint8_t)(rng() | (i & 8u ? 0xF8u : 0u));
    }
    for (unsigned bytes = 2; bytes <= 4; bytes += 2) {
        for (unsigned scale = 0; scale <= 9; scale++) {
            for (unsigned src_w = 1; src_w <= 640; src_w += src_w < 20 ? 1 : 37) {
                unsigned out_w = scale != 0u ? src_w * scale : src_w * 3u / 2u + 1u;

                if (out_w > 2048u) {
                    continue;
                }
                if (scale == 0u) {
                    bbc_colmap_build(&cmap, out_w, src_w);
                }
                memset(a, 0xA5, sizeof(a));
                memset(b, 0xA5, sizeof(b));
                old_line(src, scale, cmap.xmap, colour, bytes, out_w, a);
                bbc_present_line(src, scale, &cmap, colour, bytes, out_w, b);
                if (memcmp(a, b, sizeof(a)) != 0) {
                    printf("FAIL bytes %u scale %u width %u\n", bytes, scale,
                           src_w);
                    failures++;
                }
                memset(b, 0xA5, sizeof(b));
                present_line_neon(src, scale, &cmap, colour, bytes, out_w, b);
                if (memcmp(a, b, sizeof(a)) != 0) {
                    printf("FAIL neon bytes %u scale %u width %u\n", bytes,
                           scale, src_w);
                    failures++;
                }
                /* A line cut short of a whole source pixel. */
                if (scale > 1u && out_w > 1u) {
                    memset(a, 0xA5, sizeof(a));
                    memset(b, 0xA5, sizeof(b));
                    old_line(src, scale, cmap.xmap, colour, bytes, out_w - 1u, a);
                    bbc_present_line(src, scale, &cmap, colour, bytes,
                                     out_w - 1u, b);
                    memset(b, 0xA5, sizeof(b));
                    present_line_neon(src, scale, &cmap, colour, bytes,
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
    failures += rows_test();
    failures += stretch_multiple();
    failures += stretch_vector();
    if (failures != 0) {
        return 1;
    }
    printf("present tests passed\n");
    return 0;
}
