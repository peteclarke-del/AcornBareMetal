/* Byte exact regression for the field renderer: each state is drawn and the
 * frame reduced to a 64 bit FNV-1a hash. A change that alters any pixel of
 * any state fails. Run with --print to list the hashes of the current tree. */

#include "bbc_crtc.h"
#include "bbc_video.h"

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

static bbc_frame_t frame;
static uint8_t ram[0x8000];
static uint8_t shadow[0x8000];
static uint8_t crtc[18];
static uint8_t palette[16];
static uint8_t font[BBC_VIDEO_TELETEXT_FONT_SIZE];
static uint32_t rng_state;
static bbc_vidlog_t log_;

static uint32_t rng(void)
{
    rng_state ^= rng_state << 13;
    rng_state ^= rng_state >> 17;
    rng_state ^= rng_state << 5;
    return rng_state;
}

static uint64_t hash_frame(void)
{
    uint64_t h = 1469598103934665603ull;
    size_t n = (size_t)frame.width * frame.height;
    uint32_t head[4] = {frame.width, frame.height, frame.line_repeat,
                        frame.teletext};

    for (size_t i = 0; i < sizeof(head); i++) {
        h = (h ^ ((const uint8_t *)head)[i]) * 1099511628211ull;
    }
    for (size_t i = 0; i < n; i++) {
        h = (h ^ frame.pixels[i]) * 1099511628211ull;
    }
    return h;
}

static void fill_ram(uint32_t seed)
{
    rng_state = seed;
    for (size_t i = 0; i < sizeof(ram); i++) {
        ram[i] = (uint8_t)rng();
        shadow[i] = (uint8_t)rng();
    }
}

static void random_palette(uint32_t seed)
{
    rng_state = seed;
    for (unsigned i = 0; i < 16; i++) {
        palette[i] = (uint8_t)((i << 4) | (rng() & 0x0Fu));
    }
}

/* Registers for a bitmap picture: r1 characters, r6 rows, r9 lines - 1. */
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

static void cursor(unsigned mode, unsigned start, unsigned end, unsigned ma)
{
    crtc[10] = (uint8_t)((mode << 5) | start);
    crtc[11] = (uint8_t)end;
    crtc[14] = (uint8_t)(ma >> 8);
    crtc[15] = (uint8_t)ma;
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
    s.ram_shadow = shadow;
    s.teletext_font = font;
    s.field = field;
    return s;
}

static void draw(uint8_t ula, uint32_t field)
{
    bbc_video_state_t s = state(ula, field);

    memset(&frame, 0, offsetof(bbc_frame_t, pixels));
    bbc_video_render(&s, &frame);
}

static void bitmap_modes(unsigned which)
{
    /* ULA control, characters, scan lines per row for MODE 0 to 6. */
    static const struct { uint8_t ula; uint8_t chars; uint8_t r9; } m[] = {
        {0x9C, 80, 7}, {0xD8, 80, 7}, {0xF4, 80, 7}, {0x9C, 80, 9},
        {0x88, 40, 7}, {0xC4, 40, 7}, {0xE0, 40, 9},
    };

    fill_ram(100u + which);
    random_palette(200u + which);
    setup(m[which].chars, 25, m[which].r9, 0x3000 / 8);
    draw(m[which].ula, 0);
}

static void m0(void) { bitmap_modes(0); }
static void m1(void) { bitmap_modes(1); }
static void m2(void) { bitmap_modes(2); }
static void m3(void) { bitmap_modes(3); }
static void m4(void) { bitmap_modes(4); }
static void m5(void) { bitmap_modes(5); }
static void m6(void) { bitmap_modes(6); }

static void flash_off(void)
{
    fill_ram(1);
    random_palette(2);
    setup(80, 10, 7, 0x3000 / 8);
    draw(0x9D, 0);
}

static void flash_off_ula(void)
{
    fill_ram(1);
    random_palette(2);
    setup(80, 10, 7, 0x3000 / 8);
    draw(0x9C, 0);
}

static void cursor_blocks(void)
{
    fill_ram(3);
    random_palette(4);
    setup(80, 12, 7, 0x3000 / 8);
    cursor(0, 0, 7, 0x600 + 5);
    draw(0xFC, 0);
}

static void cursor_blink(void)
{
    fill_ram(3);
    random_palette(4);
    setup(40, 12, 9, 0x3000 / 8);
    cursor(2, 2, 8, 0x600 + 0x100 + 7);
    draw(0xE8, 0);
}

static void cursor_blink_hidden(void)
{
    fill_ram(3);
    random_palette(4);
    setup(40, 12, 9, 0x3000 / 8);
    cursor(2, 2, 8, 0x600 + 0x100 + 7);
    draw(0xE8, 8);
}

static void cursor_fast_blink(void)
{
    fill_ram(3);
    random_palette(4);
    setup(40, 12, 9, 0x3000 / 8);
    cursor(3, 1, 9, 0x600 + 0x100 + 39);
    draw(0xC8, 8);
}

static void cursor_off(void)
{
    fill_ram(3);
    random_palette(4);
    setup(80, 12, 7, 0x3000 / 8);
    cursor(1, 0, 7, 0x600 + 5);
    draw(0xFC, 0);
}

/* The start address wraps through the top of display memory. */
static void scroll_wrap(void)
{
    fill_ram(5);
    random_palette(6);
    setup(80, 32, 7, 0x7C00 / 8 + 0x1E0);
    crtc[12] = 0x2F;
    crtc[13] = 0xF0;
    draw(0x9C, 0);
}

static void wrap_sizes(void)
{
    fill_ram(7);
    random_palette(8);
    setup(40, 32, 7, 0x3000 / 8);
    crtc[12] = 0x2F;
    crtc[13] = 0xF0;
    draw(0xC8, 0);
}

static void tt_setup(void)
{
    rng_state = 77;
    for (size_t i = 0; i < sizeof(font); i++) {
        font[i] = (uint8_t)rng();
    }
    memset(crtc, 0, sizeof(crtc));
    crtc[0] = 63;
    crtc[1] = 40;
    crtc[6] = 25;
    crtc[9] = 18;
    crtc[10] = 0x20;
    crtc[12] = 0x28;
    crtc[13] = 0x00;
    memset(palette, 0, sizeof(palette));
}

static void tt_text(void)
{
    tt_setup();
    memset(ram, 0, sizeof(ram));
    for (unsigned i = 0; i < 1000u; i++) {
        ram[0x7C00 + i] = (uint8_t)(0x20u + rng() % 0x60u);
    }
    draw(0x4A, 0);
}

static void tt_codes(uint32_t seed, uint32_t field)
{
    tt_setup();
    rng_state = seed;
    for (unsigned i = 0; i < 1000u; i++) {
        uint32_t r = rng();

        ram[0x7C00 + i] = (uint8_t)(r % 5u == 0u ? r >> 8 : 0x20u + (r >> 8) % 0x60u);
    }
    draw(0x4A, field);
}

static void tt_random_a(void) { tt_codes(11, 0); }
static void tt_random_flash_hidden(void) { tt_codes(12, 3); }
static void tt_random_flash_shown(void) { tt_codes(12, 40); }

static void tt_double(void)
{
    tt_setup();
    memset(ram, 0x20, sizeof(ram));
    for (unsigned row = 2; row < 22; row += 3) {
        for (unsigned r = row; r < row + 2; r++) {
            ram[0x7C00 + r * 40] = 0x0D;
            for (unsigned c = 1; c < 30; c++) {
                ram[0x7C00 + r * 40 + c] = (uint8_t)('A' + (c + r) % 26u);
            }
        }
    }
    draw(0x4A, 20);
}

static void tt_graphics(void)
{
    tt_setup();
    memset(ram, 0x20, sizeof(ram));
    for (unsigned r = 0; r < 25; r++) {
        ram[0x7C00 + r * 40] = (uint8_t)(0x11u + r % 7u);
        ram[0x7C00 + r * 40 + 1] = r % 3u == 0u ? 0x1A : 0x19;
        ram[0x7C00 + r * 40 + 2] = r % 2u ? 0x1E : 0x1F;
        for (unsigned c = 3; c < 38; c++) {
            ram[0x7C00 + r * 40 + c] = (uint8_t)(0x20u + (r * 7u + c * 3u) % 0x60u);
        }
        ram[0x7C00 + r * 40 + 20] = 0x1D;
        ram[0x7C00 + r * 40 + 25] = 0x18;
    }
    draw(0x4A, 30);
}

static void tt_cursor(void)
{
    tt_codes(13, 0);
    cursor(0, 0, 17, 0x2800 + 40 * 3 + 5);
    draw(0x4A, 0);
}

static void tt_cursor_blink(void)
{
    tt_codes(13, 0);
    cursor(2, 0, 17, 0x2800 + 40 * 6 + 9);
    draw(0x4A, 0);
}

static void tt_cursor_hidden(void)
{
    tt_codes(13, 0);
    cursor(2, 0, 17, 0x2800 + 40 * 6 + 9);
    draw(0x4A, 8);
}

/* Log path: build a frame by hand, running the CRTC model. */
static void log_start(unsigned r1, unsigned r6, unsigned r9, uint8_t ula)
{
    setup(r1, r6, r9, 0x3000 / 8);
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
    log_.model.ma = log_.model.ma_row = (uint16_t)(0x3000 / 8);
    log_.exact = 1;
}

static void log_event(uint32_t cycle, unsigned kind, unsigned reg, unsigned v)
{
    bbc_videv_t *e = &log_.ev[log_.count++];

    e->cycle = cycle;
    e->kind = (uint8_t)kind;
    e->reg = (uint8_t)reg;
    e->value = (uint8_t)v;
}

static void log_draw(uint32_t field)
{
    bbc_video_state_t s = state(log_.ula_control, field);

    memset(&frame, 0, offsetof(bbc_frame_t, pixels));
    if (!bbc_video_render_log(&log_, &s, &frame)) {
        bbc_video_render(&s, &frame);
    }
}

static void log_plain(void)
{
    fill_ram(21);
    random_palette(22);
    log_start(80, 25, 7, 0x9C);
    log_event(10, BBC_VEV_PALETTE, 0, 0x0F);
    log_draw(0);
}

static void log_palette_mid(void)
{
    fill_ram(21);
    random_palette(22);
    log_start(80, 25, 7, 0x9C);
    for (unsigned i = 0; i < 30; i++) {
        log_event(2000u + 160u * i + (i * 37u) % 120u, BBC_VEV_PALETTE, 0,
                  (i % 16u) << 4 | (i * 5u & 15u));
    }
    log_draw(0);
}

static void log_start_address(void)
{
    fill_ram(23);
    random_palette(24);
    log_start(80, 25, 7, 0x9C);
    log_event(9000, BBC_VEV_CRTC, 12, 0x08);
    log_event(9001, BBC_VEV_CRTC, 13, 0x40);
    log_event(20000, BBC_VEV_CRTC, 1, 40);
    log_draw(0);
}

static void log_mode_change(void)
{
    fill_ram(25);
    random_palette(26);
    log_start(80, 25, 7, 0x9C);
    log_event(15000, BBC_VEV_ULA, 0, 0xC4);
    log_event(30000, BBC_VEV_ULA, 0, 0x9C);
    log_event(31000, BBC_VEV_LATCH, 4, 1);
    log_event(32000, BBC_VEV_SHADOW, 0, 1);
    log_draw(0);
}

static void log_interlace(void)
{
    fill_ram(27);
    random_palette(28);
    setup(80, 31, 7, 0x3000 / 8);
    crtc[8] = 0x03;
    log_start(80, 31, 7, 0x9C);
    log_.crtc[8] = 0x03;
    bbc_crtc_write(&log_.model, 8, 0x03);
    log_event(500, BBC_VEV_PALETTE, 0, 0x1A);
    log_draw(0);
}

static void log_cursor(void)
{
    fill_ram(29);
    random_palette(30);
    log_start(80, 25, 7, 0xFC);
    log_.crtc[10] = 0x00;
    log_.crtc[11] = 7;
    log_.crtc[15] = 40;
    log_event(12000, BBC_VEV_CRTC, 15, 41);
    log_draw(0);
}

static const struct {
    const char *name;
    void (*run)(void);
    uint64_t hash;
} cases[] = {
    {"mode0", m0, 0xe139414cd0e83744ull}, {"mode1", m1, 0x834d728ff0b44a27ull}, {"mode2", m2, 0x124068887636d347ull}, {"mode3", m3, 0x656c48c0b361f2c4ull},
    {"mode4", m4, 0x3a87773a3a70dd2dull}, {"mode5", m5, 0x3e17ccd5515498e7ull}, {"mode6", m6, 0x9d8ab632cd0e1469ull},
    {"flash off", flash_off, 0xd6243011de4b6b07ull}, {"flash ula off", flash_off_ula, 0x39ad24a1d1a98251ull},
    {"cursor blocks", cursor_blocks, 0x00e6de2c7af54883ull}, {"cursor blink", cursor_blink, 0xedf5e8a4642e9a19ull}, {"cursor blink hidden", cursor_blink_hidden, 0xd94b75a1598837a5ull},
    {"cursor fast blink", cursor_fast_blink, 0xfc17adf9d7cc3185ull}, {"cursor off", cursor_off, 0x140a9c49d73486d3ull},
    {"scroll wrap", scroll_wrap, 0x65087124cec6cb83ull}, {"wrap sizes", wrap_sizes, 0xf7e537f4e6e763eaull},
    {"tt text", tt_text, 0x79bcee55c8375887ull}, {"tt random", tt_random_a, 0xa2b124102360c065ull},
    {"tt flash hidden", tt_random_flash_hidden, 0x1aee09026d81c45dull},
    {"tt flash shown", tt_random_flash_shown, 0x72dcc6737c627e75ull},
    {"tt double", tt_double, 0xfc2b8e3cb6e73b47ull}, {"tt graphics", tt_graphics, 0x7885ca5be3692377ull},
    {"tt cursor", tt_cursor, 0xd7f23d66662d3635ull}, {"tt cursor blink", tt_cursor_blink, 0x206bc961ca3f367dull}, {"tt cursor hidden", tt_cursor_hidden, 0xc5571a208022028dull},
    {"log plain", log_plain, 0x21c798202f5d1db8ull}, {"log palette mid", log_palette_mid, 0x75b582faea46412full},
    {"log start address", log_start_address, 0x42d25a1b52149c8bull},
    {"log mode change", log_mode_change, 0x49c79ff5c862ccc0ull},
    {"log interlace", log_interlace, 0xd8565ffe41484960ull}, {"log cursor", log_cursor, 0x3074bb90f9d508b3ull},
};

int main(int argc, char **argv)
{
    int print = argc > 1 && strcmp(argv[1], "--print") == 0;
    int failures = 0;

    for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
        uint64_t h;

        cases[i].run();
        h = hash_frame();
        if (print) {
            printf("    {\"%s\", 0x%016llxull},\n", cases[i].name,
                   (unsigned long long)h);
        } else if (h != cases[i].hash) {
            printf("not ok - %s: %016llx, expected %016llx\n", cases[i].name,
                   (unsigned long long)h, (unsigned long long)cases[i].hash);
            failures++;
        }
    }
    if (failures == 0 && !print) {
        printf("ok - %zu picture states\n", sizeof(cases) / sizeof(cases[0]));
    }
    return failures != 0;
}
