/* Two pages drawn alternately, with fields skipped and overlays changing,
 * always equal a full redraw of the same state. */

#include "bbc_present.h"
#include "bbc_scale.h"
#include "bbc_track.h"

#include <stdint.h>
#include <stdio.h>
#include <string.h>

enum { FB_W_MAX = 800, FB_H_MAX = 500, BYTES = 4 };

static uint32_t rng_state = 99u;

static uint32_t rng(void)
{
    rng_state ^= rng_state << 13;
    rng_state ^= rng_state >> 17;
    rng_state ^= rng_state << 5;
    return rng_state;
}

static bbc_frame_t frame;
static uint8_t page[2][FB_W_MAX * FB_H_MAX * BYTES];
static uint8_t ref[FB_W_MAX * FB_H_MAX * BYTES];
static uint32_t line_buf[2048];
static uint32_t dim_buf[2048];
static uint16_t xmap[2048];
static uint32_t colour[8];

static const unsigned sizes[2][2] = {{640, 400}, {800, 500}};
static unsigned fb_w, fb_h;

enum { BAR_H = 16 };

/* Draw one overlay's stripe: a band whose colour is its generation. */
static void stripe(uint8_t *fb, bbc_overlay_t kind, uint32_t gen)
{
    unsigned y0 = fb_h - BAR_H + (unsigned)kind * 3u;

    for (unsigned y = y0; y < y0 + 3u && y < fb_h; y++) {
        for (unsigned x = 0; x < fb_w; x++) {
            uint32_t v = 0xff000000u | (gen & 0xffu) << 8 | kind;

            memcpy(fb + ((size_t)y * fb_w + x) * BYTES, &v, BYTES);
        }
    }
}

static void picture(uint8_t *fb, const bbc_scale_plan_t *plan, int full,
                    uint32_t seen)
{
    bbc_present_job_t j;

    memset(&j, 0, sizeof j);
    j.frame = &frame;
    j.plan = plan;
    j.scanlines = BBC_SCANLINES_OFF;
    j.bytes = BYTES;
    j.out_w = plan->out_w;
    j.out_h = plan->out_h;
    j.x0 = plan->x0;
    j.y0 = plan->y0;
    j.bar_y = fb_h - BAR_H;
    j.pitch = fb_w * BYTES;
    j.full = full;
    j.seen = seen;
    j.xmap = xmap;
    j.colour = colour;
    j.base = fb;
    j.line = line_buf;
    j.dim = dim_buf;
    bbc_present_rows(&j);
}

static void mutate(bbc_frame_t *f, unsigned n)
{
    bbc_frame_geom_t saved;

    bbc_frame_begin(f, &saved);
    for (unsigned k = 0; k < n; k++) {
        unsigned y = rng() % f->height;

        f->pixels[y * f->width + rng() % f->width] ^= 5u;
        bbc_frame_mark_row(f, y);
    }
    bbc_frame_end(f, &saved, 1);
}

int main(void)
{
    int failures = 0;
    bbc_track_t track[2];
    bbc_overlays_t ov;
    unsigned front = 0;
    unsigned layout = 0;
    bbc_scale_plan_t plan;

    for (unsigned i = 0; i < 8; i++) {
        colour[i] = 0xff000000u | (i * 0x202020u);
    }
    bbc_overlays_init(&ov);
    bbc_track_init(&track[0]);
    bbc_track_init(&track[1]);
    frame.width = 320;
    frame.height = 256;
    frame.line_repeat = 2;
    for (unsigned i = 0; i < 320u * 256u; i++) {
        frame.pixels[i] = (uint8_t)(rng() & 7u);
    }
    {
        bbc_frame_geom_t saved;

        bbc_frame_begin(&frame, &saved);
        for (unsigned y = 0; y < 256; y++) {
            bbc_frame_mark_row(&frame, y);
        }
        bbc_frame_end(&frame, &saved, 1);
    }

    for (unsigned field = 0; field < 3000; field++) {
        unsigned back = 1u - front;
        uint32_t sig, seen;
        int full;

        if (rng() % 97u == 0u) {
            /* A layout change invalidates both pages, as a mode change
             * does. */
            layout ^= 1u;
            bbc_track_invalidate(&track[0]);
            bbc_track_invalidate(&track[1]);
        }
        fb_w = sizes[layout][0];
        fb_h = sizes[layout][1];
        bbc_scale_plan(BBC_PICTURE_4_3, 320, 256, 2, fb_w, fb_h - BAR_H, 2048,
                       &plan);
        sig = (fb_w << 12) ^ fb_h;
        if (rng() % 3u == 0u) {
            mutate(&frame, rng() % 12u);
        }
        if (rng() % 11u == 0u) {
            bbc_overlays_bump(&ov, (bbc_overlay_t)(rng() % BBC_OVERLAY_COUNT));
        }
        if (rng() % 4u == 0u) {
            /* A repeated field: nothing is drawn or swapped. */
            continue;
        }

        full = bbc_track_plan(&track[back], sig, &seen);
        if (full) {
            memset(page[back], 0x11, (size_t)fb_w * fb_h * BYTES);
            for (unsigned k = 0; k < BBC_OVERLAY_COUNT; k++) {
                track[back].applied[k] = 0;
            }
        }
        picture(page[back], &plan, full, seen);
        bbc_track_done(&track[back], frame.serial, sig);
        for (unsigned k = 0; k < BBC_OVERLAY_COUNT; k++) {
            if (bbc_track_overlay_stale(&track[back], &ov, (bbc_overlay_t)k)) {
                stripe(page[back], (bbc_overlay_t)k, ov.gen[k]);
                bbc_track_overlay_done(&track[back], &ov, (bbc_overlay_t)k);
            }
        }

        memset(ref, 0x11, (size_t)fb_w * fb_h * BYTES);
        picture(ref, &plan, 1, 0);
        for (unsigned k = 0; k < BBC_OVERLAY_COUNT; k++) {
            stripe(ref, (bbc_overlay_t)k, ov.gen[k]);
        }
        if (memcmp(page[back], ref, (size_t)fb_w * fb_h * BYTES) != 0) {
            printf("FAIL field %u page %u differs from a full redraw\n", field,
                   back);
            failures++;
            break;
        }
        front = back;
    }

    /* A page never drawn is drawn whole. */
    {
        bbc_track_t t;
        uint32_t seen;

        bbc_track_init(&t);
        if (!bbc_track_plan(&t, 1, &seen)) {
            printf("FAIL fresh page not full\n");
            failures++;
        }
        bbc_track_done(&t, 5, 1);
        if (bbc_track_plan(&t, 1, &seen) || seen != 5u) {
            printf("FAIL drawn page not incremental\n");
            failures++;
        }
        if (!bbc_track_plan(&t, 2, &seen)) {
            printf("FAIL layout change not full\n");
            failures++;
        }
    }
    if (failures != 0) {
        printf("track: %d failures\n", failures);
        return 1;
    }
    printf("track: ok\n");
    return 0;
}
