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

enum { FB_MAX_W = 1920, FB_MAX_H = 1080 };

static unsigned fb_w, fb_h, fb_pitch;

static bbc_frame_t frame;
static uint8_t fb_inc[FB_MAX_H * FB_MAX_W * 4];
static uint8_t fb_full[FB_MAX_H * FB_MAX_W * 4];
static uint32_t line_buf[2048];
static uint32_t dim_buf[2048];
static uint16_t xmap[2048];
static uint32_t colour[8];

static void present(uint8_t *fb, const bbc_scale_plan_t *plan, unsigned bytes,
                    bbc_scanlines_t sl, const bbc_fps_rect_t *hole,
                    unsigned bar_y, int full, uint32_t seen)
{
    bbc_present_job_t j;

    memset(&j, 0, sizeof j);
    j.frame = &frame;
    j.plan = plan;
    j.scanlines = sl;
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
    j.xmap = xmap;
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
                    (sl != BBC_SCANLINES_OFF ? bbc_scale_plan_scan
                                             : bbc_scale_plan)(
                        modes[m], fw, fh, geoms[g].repeat, fb_w, fb_h, 2048,
                        &plan);
                    if (plan.scale_x == 0u) {
                        bbc_scale_xmap(xmap, plan.out_w, fw);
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

/* Scanlines drawn through the presenter at each output size and picture:
 * every source line of a flat white frame shows the same run of bright rows
 * and the same run of dark rows, in that order, and nothing is drawn outside
 * the picture. */
static unsigned scan_of(unsigned height)
{
    return height > 256u ? 2u : 1u;
}

static int golden_scan(void)
{
    static const bbc_picture_t modes[] = {BBC_PICTURE_4_3, BBC_PICTURE_STRETCH,
                                          BBC_PICTURE_WHOLE};
    static const unsigned sizes[][2] = {{1280, 720}, {1920, 1080}, {720, 576}};
    static const struct { unsigned w, h, repeat; } geoms[] = {
        {640, 256, 2}, {320, 256, 2}, {480, 500, 1}, {640, 512, 1}};
    static const char *names[] = {"4:3", "stretch", "whole"};
    int failures = 0;

    for (unsigned g = 0; g < 4; g++) {
        for (unsigned r = 0; r < 3; r++) {
            for (unsigned m = 0; m < 3; m++) {
                for (unsigned sl = 1; sl < BBC_SCANLINES_COUNT; sl++) {
                    bbc_scale_plan_t plan;
                    bbc_fps_rect_t hole = {0, 0, 0, 0};
                    bbc_frame_geom_t saved;
                    unsigned bright = 0, dark = 0, drawn;

                    fb_w = sizes[r][0];
                    fb_h = sizes[r][1];
                    fb_pitch = fb_w * 4u;
                    memset(&frame, 0, sizeof frame);
                    frame.width = (uint16_t)geoms[g].w;
                    frame.height = (uint16_t)geoms[g].h;
                    frame.line_repeat = (uint8_t)geoms[g].repeat;
                    bbc_scale_plan_scan(modes[m], geoms[g].w, geoms[g].h,
                                        geoms[g].repeat, fb_w, fb_h, 2048,
                                        &plan);
                    if (plan.scale_x == 0u) {
                        bbc_scale_xmap(xmap, plan.out_w, geoms[g].w);
                    }
                    /* A frame over 256 rows is two interlaced fields, so one
                     * scanline is two of its rows. Scanlines alternate white
                     * and colour 1, so a line
                     * drawn on the wrong rows or a shifted page shows. */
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
                    present(fb_full, &plan, 4, (bbc_scanlines_t)sl, &hole,
                            fb_h, 1, 0);
                    drawn = bbc_scale_scan_drawn(&plan, geoms[g].h);
                    for (unsigned y = 0; y < fb_h; y++) {
                        const uint32_t *row =
                            (const uint32_t *)(fb_full + (size_t)y * fb_pitch);
                        unsigned in = y >= plan.y0 && y < plan.y0 + plan.out_h;
                        uint32_t px = row[plan.x0 + plan.out_w / 2u];

                        if (!in) {
                            if (px != 0x5A5A5A5Au) {
                                printf("FAIL outside row %u drawn, g %u %s\n",
                                       y, g, names[m]);
                                failures++;
                            }
                            continue;
                        }
                        if (px == colour[7] || px == colour[1]) {
                            bright++;
                        } else {
                            dark++;
                        }
                        /* Source line i owns rows i * per to i * per + per - 1
                         * (per from the picture height alone); its bright rows
                         * come first and show its own colour, the dark rows,
                         * the last half of the group, show a dimmed one. */
                        unsigned lines_in = geoms[g].h / scan_of(geoms[g].h);

                        if (plan.out_h % lines_in == 0u) {
                            unsigned per = plan.out_h / lines_in;
                            unsigned line = (y - plan.y0) / per;
                            unsigned at = (y - plan.y0) % per;
                            uint32_t own = colour[(line & 1u) ? 7 : 1];
                            int want_dark = drawn && per >= 2u &&
                                            at >= per - per / 2u;

                            if (want_dark ? px == own : px != own) {
                                printf("FAIL row %u g %u size %u %s level %u\n",
                                       y, g, r, names[m], sl);
                                failures++;
                                break;
                            }
                        } else if (drawn) {
                            printf("FAIL drawn on a fractional height %u\n",
                                   plan.out_h);
                            failures++;
                            break;
                        }
                    }
                    if (drawn && (dark == 0u || bright < dark)) {
                        printf("FAIL rows bright %u dark %u g %u size %u %s\n",
                               bright, dark, g, r, names[m]);
                        failures++;
                    }
                    /* Both pages carry the same rows. */
                    memset(fb_inc, 0x5A, (size_t)fb_pitch * fb_h);
                    present(fb_inc, &plan, 4, (bbc_scanlines_t)sl, &hole,
                            fb_h, 1, 0);
                    if (memcmp(fb_inc, fb_full, (size_t)fb_pitch * fb_h) != 0) {
                        printf("FAIL pages differ g %u size %u %s\n", g, r,
                               names[m]);
                        failures++;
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

int main(void)
{
    static uint8_t src[1024];
    static uint16_t xmap[2048];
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
    failures += rows_test();
    if (failures != 0) {
        return 1;
    }
    printf("present tests passed\n");
    return 0;
}
