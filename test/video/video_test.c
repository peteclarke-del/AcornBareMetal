/* Unit tests for the field renderer, using register and memory state set up
 * by hand. No ROM images are needed. */

#include "bbc_video.h"

#include <stdio.h>
#include <string.h>

static int failures;
static bbc_frame_t frame;
static uint8_t ram[0x8000];
static uint8_t crtc[18];
static uint8_t palette[16];
static uint8_t font[BBC_VIDEO_TELETEXT_FONT_SIZE];

#define CHECK(cond, what)                                                  \
    do {                                                                   \
        if (!(cond)) {                                                     \
            printf("not ok - %s (line %d)\n", what, __LINE__);            \
            failures++;                                                    \
        }                                                                  \
    } while (0)

static bbc_video_state_t state(uint8_t ula_control)
{
    bbc_video_state_t s;

    memset(&s, 0, sizeof(s));
    s.crtc = crtc;
    s.ula_control = ula_control;
    s.ula_palette = palette;
    s.ram_low = ram;
    s.ram_high = ram;
    s.teletext_font = font;
    return s;
}

static uint8_t pixel(int x, int y)
{
    return frame.pixels[(size_t)y * frame.width + (size_t)x];
}

/* Palette entry for a logical colour: physical colour EOR 7 in the low
 * nibble, as the MOS writes it. */
static void set_palette(unsigned logical, unsigned physical)
{
    palette[logical] = (uint8_t)((logical << 4) | ((physical & 7u) ^ 7u));
}

static void bitmap_setup(uint8_t r1, uint16_t start_ma)
{
    memset(ram, 0, sizeof(ram));
    memset(crtc, 0, sizeof(crtc));
    memset(palette, 0x07, sizeof(palette));
    crtc[1] = r1;
    crtc[6] = 2;
    crtc[9] = 7;
    crtc[10] = 0x20; /* no cursor */
    crtc[12] = (uint8_t)(start_ma >> 8);
    crtc[13] = (uint8_t)start_ma;
}

static void test_mode0_pixels(void)
{
    bbc_video_state_t s;

    bitmap_setup(80, 0x3000 / 8);
    set_palette(0, 0);
    for (unsigned i = 8; i < 16; i++) {
        set_palette(i, 7);
    }
    ram[0x3000] = 0x81;
    ram[0x3000 + 8 + 1] = 0xFF; /* second character, second line */
    s = state(0x9C);
    bbc_video_render(&s, &frame);
    CHECK(frame.width == 640 && frame.height == 16, "MODE 0 size");
    CHECK(frame.line_repeat == 2 && frame.teletext == 0, "MODE 0 kind");
    CHECK(pixel(0, 0) == 7 && pixel(1, 0) == 0 && pixel(7, 0) == 7,
          "MODE 0 bits map to pixels left to right");
    CHECK(pixel(8, 0) == 0 && pixel(8, 1) == 7 && pixel(15, 1) == 7,
          "MODE 0 next character and raster");
}

static void test_mode1_colours(void)
{
    bbc_video_state_t s;

    bitmap_setup(80, 0x3000 / 8);
    /* MODE 1 logical colour 1 uses palette entries with bits 3 and 1 of
     * the four-bit index: program all of them. */
    for (unsigned i = 0; i < 16; i++) {
        unsigned logical = ((i >> 2) & 2u) | ((i >> 1) & 1u);
        static const unsigned physical[4] = {0, 1, 3, 7};
        set_palette(i, physical[logical]);
    }
    ram[0x3000] = 0x0F; /* low bits set: colours 1, 1, 1, 1 */
    ram[0x3008] = 0xF0; /* high bits set: colours 2, 2, 2, 2 */
    s = state(0xD8);
    bbc_video_render(&s, &frame);
    CHECK(frame.width == 640, "MODE 1 width");
    CHECK(pixel(0, 0) == 1 && pixel(1, 0) == 1 && pixel(6, 0) == 1,
          "MODE 1 colour 1 is red, two pixels wide");
    CHECK(pixel(8, 0) == 3 && pixel(15, 0) == 3, "MODE 1 colour 2 is yellow");
}

static void test_flash(void)
{
    bbc_video_state_t s;

    bitmap_setup(80, 0x3000 / 8);
    palette[0] = 0x08 | (1u ^ 7u); /* red, flashing */
    s = state(0x9C);
    bbc_video_render(&s, &frame);
    CHECK(pixel(0, 0) == 1, "flash phase 0 shows the first colour");
    s = state(0x9D);
    bbc_video_render(&s, &frame);
    CHECK(pixel(0, 0) == 6, "flash phase 1 shows the complement");
}

static void test_scroll_wrap(void)
{
    bbc_video_state_t s;

    /* MODE 1 screen (20 KB from &3000) scrolled so the second character
     * row starts past &7FFF: the address wraps back by 20 KB. */
    bitmap_setup(80, (0x8000 - 80 * 8) / 8);
    for (unsigned i = 0; i < 16; i++) {
        set_palette(i, (i & 8u) ? 7u : 0u);
    }
    ram[0x3000] = 0x80;
    s = state(0x9C);
    s.screen_size_bits = 1; /* 20 KB */
    bbc_video_render(&s, &frame);
    CHECK(pixel(0, 8) == 7 && pixel(1, 8) == 0,
          "row past &7FFF wraps to &3000 for a 20 KB screen");
}

static void test_cursor(void)
{
    bbc_video_state_t s;

    bitmap_setup(80, 0x3000 / 8);
    set_palette(0, 0);
    crtc[10] = 0x07; /* steady, rasters 7 to 7 */
    crtc[11] = 0x07;
    crtc[14] = (uint8_t)((0x3000 / 8 + 2) >> 8);
    crtc[15] = (uint8_t)(0x3000 / 8 + 2);
    s = state(0x9C);
    bbc_video_render(&s, &frame);
    CHECK(pixel(16, 7) == 7 && pixel(23, 7) == 7 && pixel(24, 7) == 0,
          "cursor inverts its character on its rasters");
    CHECK(pixel(16, 6) == 0, "cursor leaves other rasters");
}

static void teletext_setup(void)
{
    memset(ram, ' ', sizeof(ram));
    memset(crtc, 0, sizeof(crtc));
    memset(font, 0, sizeof(font));
    crtc[1] = 40;
    crtc[6] = 25;
    crtc[9] = 18;
    crtc[10] = 0x20;
    crtc[12] = 0x28;
    crtc[13] = 0x00;
    /* 'A' is a solid 5x10 block in this test font. */
    memset(font + ('A' - 0x20) * 10, 0x1F, 10);
}

static void put_text(unsigned row, unsigned col, const char *text)
{
    memcpy(ram + 0x7C00 + row * 40 + col, text, strlen(text));
}

static void test_teletext_text_and_colour(void)
{
    bbc_video_state_t s;

    teletext_setup();
    put_text(0, 0, "A\x01" "A");
    s = state(0x4B);
    bbc_video_render(&s, &frame);
    CHECK(frame.width == 480 && frame.height == 500, "MODE 7 size");
    CHECK(frame.teletext == 1 && frame.line_repeat == 1, "MODE 7 kind");
    CHECK(pixel(0, 0) == 7 && pixel(9, 0) == 7 && pixel(10, 0) == 0,
          "alpha character is ten half-dots of white and a gap");
    CHECK(pixel(12, 0) == 0 && pixel(21, 0) == 0,
          "colour code is shown as a space");
    CHECK(pixel(24, 0) == 1, "red applies after the code");
    CHECK(pixel(0, 20) == 0, "next row starts white on black");
}

static void test_teletext_background(void)
{
    bbc_video_state_t s;

    teletext_setup();
    put_text(1, 0, "\x04\x1D" " " "\x1C" " ");
    s = state(0x4B);
    bbc_video_render(&s, &frame);
    CHECK(pixel(0, 20) == 0, "background starts black");
    CHECK(pixel(12, 20) == 4 && pixel(24, 20) == 4,
          "new background takes the foreground colour at once");
    CHECK(pixel(36, 20) == 0, "black background acts at once");
}

static void test_teletext_mosaic(void)
{
    bbc_video_state_t s;

    teletext_setup();
    /* Graphics green, then a mosaic with only the top-left block (bit 0)
     * and one with every block. */
    put_text(2, 0, "\x12" "!" "\x7F");
    s = state(0x4B);
    bbc_video_render(&s, &frame);
    CHECK(pixel(12, 40) == 2 && pixel(17, 40) == 2 && pixel(18, 40) == 0,
          "top-left block fills the left half of the top third");
    CHECK(pixel(12, 46) == 0, "middle third is empty");
    CHECK(pixel(24, 40) == 2 && pixel(35, 59) == 2, "full block fills cell");
}

static void test_teletext_double_height(void)
{
    bbc_video_state_t s;

    teletext_setup();
    memset(font + ('A' - 0x20) * 10, 0, 10);
    font[('A' - 0x20) * 10 + 0] = 0x10; /* top row: left dot only */
    font[('A' - 0x20) * 10 + 9] = 0x01; /* bottom row: right dot only */
    put_text(3, 0, "\x0D" "A");
    put_text(4, 0, "\x0D" "A");
    s = state(0x4B);
    bbc_video_render(&s, &frame);
    CHECK(pixel(12, 60) == 7 && pixel(12, 63) == 7 && pixel(12, 64) == 0,
          "top half shows font row 0 over four lines");
    CHECK(pixel(20, 99) == 7 && pixel(20, 96) == 7 && pixel(12, 99) == 0,
          "row below shows the bottom half");
}

int main(void)
{
    test_mode0_pixels();
    test_mode1_colours();
    test_flash();
    test_scroll_wrap();
    test_cursor();
    test_teletext_text_and_colour();
    test_teletext_background();
    test_teletext_mosaic();
    test_teletext_double_height();
    if (failures != 0) {
        printf("%d video check(s) failed\n", failures);
        return 1;
    }
    printf("all video checks passed\n");
    return 0;
}
