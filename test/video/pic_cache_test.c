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
static uint8_t crtc[18];
static uint8_t palette[16];
static uint8_t font[BBC_VIDEO_TELETEXT_FONT_SIZE];
static uint32_t rng_state;
static int failures;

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
    s.ram_high = ram;
    s.ram_shadow = ram;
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
    bbc_video_render(s, &cold);
    bbc_video_render_cached(s, &cached);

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
    crtc[10] = 0x20;
    crtc[12] = (uint8_t)(start_ma >> 8);
    crtc[13] = (uint8_t)start_ma;
}

static void run(uint8_t ula, unsigned r1, unsigned r9, unsigned start_ma,
                uint32_t seed)
{
    bbc_video_state_t s;

    rng_state = seed;
    for (size_t i = 0; i < sizeof(ram); i++) {
        ram[i] = (uint8_t)rng();
    }
    for (unsigned i = 0; i < 16; i++) {
        palette[i] = (uint8_t)((i << 4) | (rng() & 0x0Fu));
    }
    for (size_t i = 0; i < sizeof(font); i++) {
        font[i] = (uint8_t)rng();
    }
    setup(r1, 25, r9, start_ma);
    for (unsigned n = 0; n < 40; n++) {
        s = state(ula, n);
        field(&s, n);
        /* A few cells change per field, and some fields change nothing. */
        for (unsigned k = rng() % 4u; n % 5u != 4u && k > 0; k--) {
            ram[0x3000u + rng() % 0x4000u] = (uint8_t)rng();
        }
        if (n == 20) {
            palette[3] ^= 0x07u;
        }
    }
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
    if (failures != 0) {
        printf("%d failures\n", failures);
        return 1;
    }
    printf("picture cache tests passed\n");
    return 0;
}
