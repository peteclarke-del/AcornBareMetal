/* The cached render entry points draw what a cold render draws, and the
 * change stamps name exactly the rows that moved since the last picture. */

#include "bbc_crtc.h"
#include "bbc_video.h"

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static bbc_frame_t cached;
static bbc_frame_t cold;
static bbc_frame_t prev;
static uint8_t ram[0x8000];
static uint8_t ram2[0x8000];
static const uint8_t *high_view;
static uint8_t crtc[18];
static uint8_t palette[16];
static uint8_t font[BBC_VIDEO_TELETEXT_FONT_SIZE];
static uint32_t rng_state;
static int failures;
static unsigned skipped;
static bbc_vidlog_t log_;
static int use_log;
static unsigned crtc_cursor = 0x20;

static uint32_t rng(void)
{
    rng_state ^= rng_state << 13;
    rng_state ^= rng_state >> 17;
    rng_state ^= rng_state << 5;
    return rng_state;
}

static void check(int ok, const char *what, unsigned field)
{
    if (!ok) {
        printf("FAIL %s (field %u)\n", what, field);
        failures++;
    }
}

static int rows_equal(const bbc_frame_t *a, const bbc_frame_t *b, unsigned y)
{
    return a->width == b->width &&
           memcmp(a->pixels + (size_t)y * a->width,
                  b->pixels + (size_t)y * b->width, a->width) == 0;
}

static bbc_video_state_t state(uint8_t ula, uint32_t field)
{
    bbc_video_state_t s;

    memset(&s, 0, sizeof(s));
    s.crtc = crtc;
    s.ula_control = ula;
    s.ula_palette = palette;
    s.ram_low = ram;
    s.ram_high = high_view != NULL ? high_view : ram;
    s.ram_shadow = ram2;
    s.teletext_font = font;
    s.field = field;
    return s;
}

/* Draw one field both ways and compare pixels and stamps with the previous
 * picture. */
static void field(const bbc_video_state_t *s, unsigned n)
{
    uint32_t before = cached.serial;
    unsigned h;

    memset(&cold, 0, offsetof(bbc_frame_t, pixels));
    if (!use_log || !bbc_video_render_log(&log_, s, &cold)) {
        bbc_video_render(s, &cold);
    }
    if (!use_log || !bbc_video_render_log_cached(&log_, s, &cached)) {
        bbc_video_render_cached(s, &cached);
    }

    check(cached.serial == before + 1u, "serial advances", n);
    check(cached.width == cold.width && cached.height == cold.height &&
              cached.line_repeat == cold.line_repeat &&
              cached.teletext == cold.teletext,
          "geometry", n);
    h = cold.height;
    for (unsigned y = 0; y < h; y++) {
        int moved = prev.width != cold.width || prev.height != cold.height ||
                    !rows_equal(&prev, &cold, y);

        check(rows_equal(&cached, &cold, y), "row pixels", n);
        check(bbc_frame_row_changed_since(&cached, y, before) == moved,
              "row stamp", n);
    }
    check(bbc_frame_changed_since(&cached, before) ==
              (prev.width != cold.width || prev.height != cold.height ||
               memcmp(prev.pixels, cold.pixels,
                      (size_t)cold.width * cold.height) != 0),
          "frame stamp", n);
    skipped += !bbc_frame_changed_since(&cached, before);
    memcpy(&prev, &cold, sizeof(prev));
}

static void setup(unsigned r1, unsigned r6, unsigned r9, unsigned start_ma)
{
    memset(crtc, 0, sizeof(crtc));
    crtc[0] = 127;
    crtc[1] = (uint8_t)r1;
    crtc[4] = 38;
    crtc[6] = (uint8_t)r6;
    crtc[9] = (uint8_t)r9;
    crtc[10] = (uint8_t)crtc_cursor;
    crtc[11] = 7;
    crtc[14] = (uint8_t)((start_ma + 45u) >> 8);
    crtc[15] = (uint8_t)(start_ma + 45u);
    crtc[12] = (uint8_t)(start_ma >> 8);
    crtc[13] = (uint8_t)start_ma;
}

static void log_start(uint8_t ula, unsigned start_ma)
{
    memset(&log_, 0, sizeof(log_));
    memcpy(log_.crtc, crtc, sizeof(crtc));
    log_.ula_control = ula;
    memcpy(log_.palette, palette, sizeof(palette));
    bbc_crtc_reset(&log_.model, 0);
    for (unsigned i = 0; i < 16; i++) {
        bbc_crtc_write(&log_.model, i, crtc[i]);
    }
    log_.model.char_cycles = (ula & 0x10u) != 0u ? 1u : 2u;
    log_.model.vdispen = 1;
    log_.model.ma = log_.model.ma_row = (uint16_t)start_ma;
    log_.exact = 1;
}

static void log_palette(uint32_t cycle, unsigned v)
{
    bbc_videv_t *e = &log_.ev[log_.count++];

    e->cycle = cycle;
    e->kind = BBC_VEV_PALETTE;
    e->value = (uint8_t)v;
}

static void run(uint8_t ula, unsigned r1, unsigned r9, unsigned start_ma,
                uint32_t seed)
{
    bbc_video_state_t s;

    rng_state = seed;
    for (size_t i = 0; i < sizeof(ram); i++) {
        ram[i] = (uint8_t)rng();
        ram2[i] = (uint8_t)rng();
    }
    high_view = NULL;
    for (unsigned i = 0; i < 16; i++) {
        palette[i] = (uint8_t)((i << 4) | (rng() & 0x0Fu));
    }
    for (size_t i = 0; i < sizeof(font); i++) {
        font[i] = (uint8_t)rng();
    }
    setup(r1, 25, r9, start_ma);
    for (unsigned n = 0; n < 90; n++) {
        s = state(ula, n);
        if (use_log) {            log_start(ula, start_ma);
            log_palette(2000, 0x1F);
            if (n % 7u == 6u) {
                log_palette(9000, 0x2A + n);
            }
        }
        field(&s, n);
        /* A few cells change per field, and some fields change nothing. */
        for (unsigned k = rng() % 4u; n % 5u != 4u && k > 0; k--) {
            ram[0x3000u + rng() % 0x4000u] = (uint8_t)rng();
            ram[0x7C00u + rng() % 0x400u] = (uint8_t)rng();
        }
        if (n == 20) {
            palette[3] ^= 0x07u;
        }
        if (n == 50) {
            font[100] ^= 0x1Fu;
        }
        if (n == 60) {
            high_view = ram2;
        }
    }
}

/* A repeated logged picture is skipped only when its events and the memory
 * its model reads match: the value of a palette event and a second display
 * window each decide the picture. */
static void logged_keys(void)
{
    bbc_video_state_t s;
    unsigned start = 0x3000 / 8;
    unsigned n = 0;

    memset(&cached, 0, sizeof(cached));
    memset(&prev, 0, sizeof(prev));
    rng_state = 77;
    for (size_t i = 0; i < sizeof(ram); i++) {
        ram[i] = (uint8_t)rng();
    }
    for (unsigned i = 0; i < 16; i++) {
        palette[i] = (uint8_t)((i << 4) | (rng() & 0x07u));
    }
    high_view = NULL;
    setup(80, 25, 7, start);
    use_log = 1;
    s = state(0x9C, 0);
    log_start(0x9C, start);
    log_palette(2000, 0x35);
    field(&s, n++);
    field(&s, n++);
    log_start(0x9C, start);
    log_palette(2000, 0x32);
    field(&s, n++);

    /* The model starts the picture one row away from R12/R13. */
    log_start(0x9C, start);
    log_.model.ma_row = (uint16_t)(start + 80u);
    log_.model.ma = log_.model.ma_row;
    log_palette(2000, 0x32);
    field(&s, n++);
    field(&s, n++);
    for (unsigned i = 0; i < 80u * 8u; i++) {
        ram[(start + 25u * 80u) * 8u + i] ^= 0x5Au;
    }
    field(&s, n++);
    use_log = 0;
}

int main(void)
{
    memset(&cached, 0, sizeof(cached));
    memset(&prev, 0, sizeof(prev));
    run(0x9C, 80, 7, 0x3000 / 8, 1);
    run(0xD8, 80, 7, 0x3000 / 8, 2);
    run(0xE0, 40, 9, 0x3000 / 8, 3);
    run(0x9E, 40, 9, 0x7C00, 4);
    run(0x9C, 80, 7, 0x3000 / 8, 5);
    crtc_cursor = 0x40;
    run(0xDE, 40, 9, 0x7C00, 10);
    crtc_cursor = 0x60;
    run(0xDE, 40, 9, 0x7C00, 11);
    crtc_cursor = 0x40;
    run(0x9C, 80, 7, 0x3000 / 8, 6);
    crtc_cursor = 0x60;
    run(0xD8, 80, 7, 0x3000 / 8, 7);
    crtc_cursor = 0x20;
    use_log = 1;
    run(0x9C, 80, 7, 0x3000 / 8, 8);
    run(0xE0, 40, 9, 0x3000 / 8, 9);
    use_log = 0;
    logged_keys();
    if (skipped < 300u) {
        printf("FAIL only %u unchanged fields\n", skipped);
        failures++;
    }
    if (failures != 0) {
        printf("%d failures\n", failures);
        return 1;
    }
    printf("picture cache tests passed\n");
    return 0;
}
