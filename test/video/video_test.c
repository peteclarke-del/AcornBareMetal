/* Unit tests for the field renderer, using register and memory state set up
 * by hand. No ROM images are needed. */

#include "bbc_crtc.h"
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

    /* The latch bits the MOS writes: MODE 3 clears both, MODE 6 sets C0,
     * MODE 0 to 2 set C1, MODE 4 and 5 set both. */
    CHECK(bbc_video_wrap_size(0) == 0x4000u &&
              bbc_video_wrap_size(1) == 0x2000u &&
              bbc_video_wrap_size(2) == 0x5000u &&
              bbc_video_wrap_size(3) == 0x2800u,
          "latch bits select the 16, 8, 20 and 10 KB rings");
    /* MODE 1 screen (20 KB from &3000) scrolled so the second character
     * row starts past &7FFF: the address wraps back by 20 KB. */
    bitmap_setup(80, (0x8000 - 80 * 8) / 8);
    for (unsigned i = 0; i < 16; i++) {
        set_palette(i, (i & 8u) ? 7u : 0u);
    }
    ram[0x3000] = 0x80;
    s = state(0x9C);
    s.screen_size_bits = 2; /* 20 KB */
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
    CHECK(pixel(0, 0) == 0 && pixel(1, 0) == 0 && pixel(2, 0) == 7 &&
              pixel(11, 0) == 7,
          "alpha character is ten half-dots of white after a gap");
    CHECK(pixel(12, 0) == 0 && pixel(21, 0) == 0,
          "colour code is shown as a space");
    CHECK(pixel(26, 0) == 1, "red applies after the code");
    CHECK(pixel(0, 20) == 0, "next row starts white on black");
}

/* Flashing text is hidden for 16 fields in 64, as the SAA5050's six bit
 * counter does. */
static void test_teletext_flash(void)
{
    bbc_video_state_t s;

    teletext_setup();
    put_text(0, 0, "\x08" "A");
    s = state(0x4B);
    s.field = 15;
    bbc_video_render(&s, &frame);
    CHECK(pixel(12, 0) == 0 && pixel(14, 0) == 0, "flash text hidden at field 15");
    s.field = 16;
    bbc_video_render(&s, &frame);
    CHECK(pixel(14, 0) == 7, "flash text shown at field 16");
    s.field = 63;
    bbc_video_render(&s, &frame);
    CHECK(pixel(14, 0) == 7, "flash text shown at field 63");
    s.field = 64;
    bbc_video_render(&s, &frame);
    CHECK(pixel(12, 0) == 0, "flash text hidden again at field 64");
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
    CHECK(pixel(14, 60) == 7 && pixel(14, 63) == 7 && pixel(14, 64) == 0,
          "top half shows font row 0 over four lines");
    CHECK(pixel(22, 99) == 7 && pixel(22, 96) == 7 && pixel(14, 99) == 0,
          "row below shows the bottom half");
}


/* SAA5050 character rounding on a hand-worked glyph: a dot at column 3 of
 * font row 0 and one at column 4 of row 1. Each dot is two half-dots wide.
 * The second line of row 0 and the first line of row 1 add the half-dots that
 * fill the diagonal step between them. */
static void test_teletext_rounding(void)
{
    bbc_video_state_t s;
    unsigned line1 = 0;
    unsigned line2 = 0;

    teletext_setup();
    memset(font + ('A' - 0x20) * 10, 0, 10);
    font[('A' - 0x20) * 10 + 0] = 0x04;
    font[('A' - 0x20) * 10 + 1] = 0x02;
    put_text(0, 0, "A");
    s = state(0x4B);
    bbc_video_render(&s, &frame);
    for (int x = 0; x < 12; x++) {
        line1 |= (unsigned)(pixel(x, 1) != 0) << x;
        line2 |= (unsigned)(pixel(x, 2) != 0) << x;
    }
    CHECK(line1 == ((1u << 6) | (1u << 7) | (1u << 8)),
          "second line of a row rounds towards the next row");
    CHECK(line2 == ((1u << 7) | (1u << 8) | (1u << 9)),
          "first line of a row rounds towards the previous row");
}

/* A frame log for MODE 0 timing (2 MHz character clock, 128 cycles a line)
 * with registers as bitmap_setup left them, five character rows of eight
 * lines of which the first three show. The counters start at line 0. */
static bbc_vidlog_t log_store;

static bbc_vidlog_t *log_start(uint8_t ula_control)
{
    bbc_vidlog_t *l = &log_store;
    bbc_crtc_t *c = &l->model;

    memset(l, 0, sizeof(*l));
    if (crtc[0] == 0u) {
        crtc[0] = 127;
    }
    if (crtc[4] == 0u) {
        crtc[4] = 4;
    }
    memcpy(l->crtc, crtc, 18);
    memcpy(l->palette, palette, sizeof(palette));
    l->ula_control = ula_control;
    l->exact = 1;
    bbc_crtc_reset(c, 1000);
    for (unsigned i = 0; i < 16; i++) {
        bbc_crtc_write(c, i, crtc[i]);
    }
    c->char_cycles = (ula_control & 0x10u) != 0u ? 1u : 2u;
    c->ma = c->ma_row = (uint16_t)((crtc[12] << 8) | crtc[13]);
    c->vdispen = crtc[6] != 0u;
    return l;
}

static void log_event(bbc_vidlog_t *l, unsigned cycle, bbc_vev_kind_t kind,
                      unsigned reg, unsigned value)
{
    bbc_videv_t *e = &l->ev[l->count++];

    e->cycle = cycle;
    e->kind = (uint8_t)kind;
    e->reg = (uint8_t)reg;
    e->value = (uint8_t)value;
}

/* With nothing logged the replay draws what the whole-field renderer draws. */
static void test_log_matches_field(void)
{
    static bbc_frame_t whole;
    bbc_video_state_t s;
    bbc_vidlog_t *l;

    bitmap_setup(80, 0x0100);
    for (unsigned i = 0; i < sizeof(ram); i++) {
        ram[i] = (uint8_t)(i * 7u + (i >> 5));
    }
    set_palette(1, 1);
    set_palette(5, 2);
    s = state(0x9Cu);
    bbc_video_render(&s, &whole);
    l = log_start(0x9Cu);
    s.crtc = crtc;
    CHECK(bbc_video_render_log(l, &s, &frame) == 1, "log replays");
    CHECK(frame.width == whole.width && frame.height == whole.height,
          "log frame size");
    CHECK(memcmp(frame.pixels, whole.pixels,
                 (size_t)whole.width * whole.height) == 0,
          "log frame matches the field render");

    bitmap_setup(40, 0x0300);
    for (unsigned i = 0; i < sizeof(ram); i++) {
        ram[i] = (uint8_t)(i * 13u + (i >> 3));
    }
    crtc[10] = 0x07;
    crtc[11] = 0x07;
    crtc[14] = 0x03;
    crtc[15] = 0x05;
    s = state(0x84u);
    bbc_video_render(&s, &whole);
    l = log_start(0x84u);
    CHECK(bbc_video_render_log(l, &s, &frame) == 1, "log replays MODE 1");
    CHECK(memcmp(frame.pixels, whole.pixels,
                 (size_t)whole.width * whole.height) == 0,
          "log frame matches with a cursor");
}

/* A palette write in the middle of line 3, as a status panel does. Logical
 * colour 0 is white until the write: the characters up to and including the
 * one on the beam stay white, the rest of the line and all later lines show
 * yellow. Lines 0 to 2 stay white. */
static void test_log_palette_split(void)
{
    bbc_video_state_t s;
    bbc_vidlog_t *l;

    bitmap_setup(80, 0);
    crtc[6] = 3;
    for (unsigned i = 0; i < 16; i++) {
        palette[i] = (uint8_t)(i << 4);
    }
    s = state(0x9Cu);
    l = log_start(0x9Cu);
    /* Cycle 40 of line 3: character 40 is on the beam, so 41 characters of
     * eight pixels keep the old colour. A byte of zeroes shows logical
     * colours 0, 1, 3 and 7 as the ULA shifts ones in, so the program writes
     * those four entries, as the MOS palette setup does for a two colour
     * mode. */
    for (unsigned i = 0; i < 8; i++) {
        if (i == 0 || i == 1 || i == 3 || i == 7) {
            log_event(l, 3u * 128u + 40u, BBC_VEV_PALETTE, 0, (i << 4) | 4u);
        }
    }
    CHECK(bbc_video_render_log(l, &s, &frame) == 1, "palette split replays");
    CHECK(frame.height == 24, "palette split height");
    CHECK(pixel(0, 0) == 7 && pixel(639, 2) == 7, "before the split is white");
    CHECK(pixel(0, 3) == 7 && pixel(327, 3) == 7, "left of the write is white");
    CHECK(pixel(328, 3) == 3 && pixel(639, 3) == 3, "right of the write is yellow");
    CHECK(pixel(0, 4) == 3 && pixel(639, 23) == 3 && frame.height == 24, "later lines are yellow");
}

/* At the end of line 7 the program switches to MODE 1 timing and 40
 * characters a line. The picture keeps the width it started with: lines 8
 * on fill half of it and the rest is black. */
static void test_log_mode_split(void)
{
    bbc_video_state_t s;
    bbc_vidlog_t *l;

    bitmap_setup(80, 0);
    crtc[6] = 3;
    memset(ram, 0xFF, sizeof(ram));
    for (unsigned i = 0; i < 16; i++) {
        palette[i] = (uint8_t)(i << 4);
    }
    s = state(0x9Cu);
    l = log_start(0x9Cu);
    log_event(l, 8u * 128u - 1u, BBC_VEV_ULA, 0, 0x98u);
    log_event(l, 8u * 128u - 1u, BBC_VEV_CRTC, 1, 40);
    CHECK(bbc_video_render_log(l, &s, &frame) == 1, "mode split replays");
    CHECK(frame.width == 640, "mode split width");
    CHECK(pixel(0, 0) == 7 && pixel(639, 7) == 7, "first mode fills the width");
    CHECK(pixel(0, 8) == 7 && pixel(319, 8) == 7, "second mode shows 40 characters");
    CHECK(pixel(320, 8) == 0 && pixel(639, 8) == 0, "the rest of the line is black");
}

/* Ten character rows with vertical sync at row 8, two rows displayed. Screen
 * A is white at address 0, screen B black at address &100. */
static void rupture_setup(void)
{
    bitmap_setup(80, 0);
    crtc[4] = 9;
    crtc[6] = 2;
    crtc[7] = 8;
    memset(ram, 0, sizeof(ram));
    memset(ram, 0xFF, 0x500);
    for (unsigned i = 0; i < 16; i++) {
        palette[i] = (uint8_t)((i << 4) | (i == 15 ? 0u : 7u));
    }
}

static void write_crtc(bbc_vidlog_t *l, unsigned cycle, unsigned reg,
                       unsigned value)
{
    log_event(l, cycle, BBC_VEV_CRTC, reg, value);
}

/* Vertical rupture: a second screen part way down the picture. At line 10
 * the program points the start address at screen B and cuts the frame to two
 * rows, so the frame ends at line 16 and the next one starts there from B.
 * It restores the vertical total at line 20. The picture is screen A for
 * lines 0 to 15 and screen B for lines 16 to 31. */
static void test_log_rupture(void)
{
    bbc_video_state_t s;
    bbc_vidlog_t *l;

    rupture_setup();
    s = state(0x9Cu);
    l = log_start(0x9Cu);
    write_crtc(l, 10u * 128u, 12, 0x01);
    write_crtc(l, 10u * 128u, 13, 0x00);
    write_crtc(l, 10u * 128u, 4, 1);
    write_crtc(l, 20u * 128u, 4, 9);
    CHECK(bbc_video_render_log(l, &s, &frame) == 1, "rupture replays");
    CHECK(frame.height == 32, "rupture shows two frames of two rows");
    CHECK(pixel(0, 0) == 7 && pixel(639, 15) == 7, "screen A above the cut");
    CHECK(pixel(0, 16) == 0 && pixel(639, 31) == 0, "screen B below the cut");
}

/* The start address is latched at the start of a frame: writing R12 and R13
 * part way down changes nothing in this picture. */
static void test_log_start_latch(void)
{
    static bbc_frame_t before;
    bbc_video_state_t s;
    bbc_vidlog_t *l;

    rupture_setup();
    s = state(0x9Cu);
    l = log_start(0x9Cu);
    CHECK(bbc_video_render_log(l, &s, &before) == 1, "latch baseline");
    l = log_start(0x9Cu);
    write_crtc(l, 5u * 128u, 12, 0x01);
    write_crtc(l, 5u * 128u, 13, 0x00);
    CHECK(bbc_video_render_log(l, &s, &frame) == 1, "latch replays");
    CHECK(frame.height == before.height &&
              memcmp(frame.pixels, before.pixels,
                     (size_t)before.width * before.height) == 0,
          "start address change waits for the next frame");
}

/* Display end: R6 lowered to one row while row 0 is on the beam stops the
 * display at the end of that row. */
static void test_log_display_end(void)
{
    bbc_video_state_t s;
    bbc_vidlog_t *l;

    rupture_setup();
    s = state(0x9Cu);
    l = log_start(0x9Cu);
    write_crtc(l, 4u * 128u, 6, 1);
    CHECK(bbc_video_render_log(l, &s, &frame) == 1, "display end replays");
    CHECK(frame.height == 8, "one row shown");
}

/* Display skew of one character (R8 bits 5:4) delays the picture by one
 * character clock: the first character is black. */
static void test_log_skew(void)
{
    bbc_video_state_t s;
    bbc_vidlog_t *l;

    rupture_setup();
    crtc[8] = 0x10;
    s = state(0x9Cu);
    l = log_start(0x9Cu);
    CHECK(bbc_video_render_log(l, &s, &frame) == 1, "skew replays");
    CHECK(pixel(0, 0) == 0 && pixel(7, 0) == 0, "first character is blank");
    CHECK(pixel(8, 0) == 7 && pixel(639, 0) == 7, "picture starts one character in");
}

/* Interlace sync and video: each character row has four counter lines per
 * field, each standing for an even and an odd raster of the eight in memory.
 * The replayed picture shows all of them, as the whole-frame renderer does,
 * whichever field it was logged in. Memory has white only in raster 0 of each
 * character. */
static void test_log_interlace(void)
{
    static bbc_frame_t whole;
    bbc_video_state_t s;
    bbc_vidlog_t *l;

    rupture_setup();
    memset(ram, 0, sizeof(ram));
    for (unsigned i = 0; i < 0x500; i += 8) {
        ram[i] = 0xFF;
    }
    crtc[8] = 0x03;
    s = state(0x9Cu);
    l = log_start(0x9Cu);
    CHECK(bbc_video_render_log(l, &s, &frame) == 1, "even field replays");
    CHECK(frame.height == 16, "two rows of eight lines");
    CHECK(pixel(0, 0) == 7 && pixel(0, 1) == 0 && pixel(0, 7) == 0,
          "raster 0 is lit, the rest not");
    CHECK(pixel(0, 8) == 7, "and again on the next row");
    bbc_video_render(&s, &whole);
    CHECK(whole.height == frame.height &&
              memcmp(whole.pixels, frame.pixels,
                     (size_t)frame.width * frame.height) == 0,
          "same picture as the whole-frame renderer");
    l = log_start(0x9Cu);
    l->model.odd_field = 1;
    CHECK(bbc_video_render_log(l, &s, &frame) == 1, "odd field replays");
    CHECK(pixel(0, 0) == 7 && pixel(0, 8) == 7, "odd field gives the same");
}

/* The display bank changes at the end of line 7, as a Master program that
 * switches shadow RAM on does: the first row reads main RAM (white), the
 * second shadow RAM (black). Both screens start at &3000. */
static void test_log_shadow(void)
{
    static uint8_t shadow_ram[0x8000];
    bbc_video_state_t s;
    bbc_vidlog_t *l;

    bitmap_setup(80, 0x0600);
    for (unsigned i = 0; i < 16; i++) {
        palette[i] = (uint8_t)((i << 4) | (i == 15 ? 0u : 7u));
    }
    memset(ram + 0x3000, 0xFF, 0x2000);
    memset(shadow_ram, 0, sizeof(shadow_ram));
    s = state(0x9Cu);
    s.ram_shadow = shadow_ram;
    l = log_start(0x9Cu);
    log_event(l, 8u * 128u - 1u, BBC_VEV_SHADOW, 0, 1);
    CHECK(bbc_video_render_log(l, &s, &frame) == 1, "shadow switch replays");
    CHECK(pixel(0, 7) == 7 && pixel(639, 7) == 7, "main RAM before the switch");
    CHECK(pixel(0, 8) == 0 && pixel(639, 15) == 0, "shadow RAM after it");
}

/* A teletext picture: 64 characters of 2 us in 128 cycles, 25 rows of ten
 * scan lines (R9 18 with interlace sync and video), each scan line carrying
 * two virtual lines. */
static void teletext_log_setup(void)
{
    teletext_setup();
    crtc[0] = 63;
    crtc[4] = 30;
    crtc[7] = 27;
    crtc[8] = 3;
    for (unsigned i = 0; i < sizeof(font); i++) {
        font[i] = (uint8_t)(i * 5u + (i >> 3));
    }
    for (unsigned i = 0; i < 1000u; i++) {
        ram[0x7C00 + i] = (uint8_t)((i * 11u + (i >> 4)) & 0x7Fu);
    }
    put_text(2, 0, "\x0D" "A\x12" "!" "\x1E" "\x7F");
    put_text(3, 0, "\x0D" "A");
}

/* With nothing logged the teletext replay draws what the whole-field
 * renderer draws, double height rows and held graphics included. */
static void test_log_teletext_matches_field(void)
{
    static bbc_frame_t whole;
    bbc_video_state_t s;
    bbc_vidlog_t *l;

    teletext_log_setup();
    s = state(0x4Bu);
    s.field = 20;
    bbc_video_render(&s, &whole);
    l = log_start(0x4Bu);
    CHECK(bbc_video_render_log(l, &s, &frame) == 1, "teletext log replays");
    CHECK(frame.teletext == 1 && frame.line_repeat == 1 &&
              frame.width == whole.width && frame.height == whole.height,
          "teletext log frame kind and size");
    CHECK(memcmp(frame.pixels, whole.pixels,
                 (size_t)whole.width * whole.height) == 0,
          "teletext log frame matches the field render");
}

/* MODE 7 sets a display delay of one character (R8 &93). The picture is not
 * moved by any delay, whether the field carries a logged change or not. */
static void test_log_teletext_delay(void)
{
    static bbc_frame_t whole;

    for (unsigned delay = 0; delay < 4u; delay++) {
        for (unsigned kind = 0; kind < 2u; kind++) {
            bbc_video_state_t s;
            bbc_vidlog_t *l;

            teletext_log_setup();
            crtc[8] = (uint8_t)(0x03u | (delay << 4));
            s = state(0x4Bu);
            s.field = 20;
            bbc_video_render(&s, &whole);
            l = log_start(0x4Bu);
            if (kind == 0u) {
                log_event(l, 100, BBC_VEV_PALETTE, 0, 0x07);
            } else {
                log_event(l, 100, BBC_VEV_CRTC, 14, crtc[14]);
            }
            CHECK(bbc_video_render_log(l, &s, &frame) == 1,
                  "delayed teletext replays");
            CHECK(frame.width == whole.width && frame.height == whole.height &&
                      memcmp(frame.pixels, whole.pixels,
                             (size_t)whole.width * whole.height) == 0,
                  "teletext display delay does not move the picture");
        }
    }
}

/* R6 written to 8 in the middle of row 5 ends the display after eight rows. */
static void test_log_teletext_rupture(void)
{
    static bbc_frame_t whole;
    bbc_video_state_t s;
    bbc_vidlog_t *l;

    teletext_log_setup();
    s = state(0x4Bu);
    bbc_video_render(&s, &whole);
    l = log_start(0x4Bu);
    log_event(l, 55u * 128u, BBC_VEV_CRTC, 6, 8);
    CHECK(bbc_video_render_log(l, &s, &frame) == 1, "teletext rupture replays");
    CHECK(frame.height == 160, "display ends after eight rows");
    CHECK(memcmp(frame.pixels, whole.pixels, (size_t)whole.width * 160) == 0,
          "rows before the end are drawn as before");
}

/* A picture that changes between teletext and bitmap is left to the
 * whole-field renderer. */
static void test_log_teletext_switch(void)
{
    bbc_video_state_t s;
    bbc_vidlog_t *l;

    teletext_log_setup();
    s = state(0x4Bu);
    l = log_start(0x4Bu);
    log_event(l, 55u * 128u, BBC_VEV_ULA, 0, 0x9C);
    CHECK(bbc_video_render_log(l, &s, &frame) == 0,
          "teletext to bitmap is not replayed");
}

int main(void)
{
    test_mode0_pixels();
    test_mode1_colours();
    test_flash();
    test_scroll_wrap();
    test_cursor();
    test_teletext_text_and_colour();
    test_teletext_flash();
    test_teletext_background();
    test_teletext_mosaic();
    test_teletext_double_height();
    test_teletext_rounding();
    test_log_matches_field();
    test_log_palette_split();
    test_log_mode_split();
    test_log_rupture();
    test_log_start_latch();
    test_log_display_end();
    test_log_skew();
    test_log_teletext_delay();
    test_log_shadow();
    test_log_interlace();
    test_log_teletext_matches_field();
    test_log_teletext_rupture();
    test_log_teletext_switch();
    if (failures != 0) {
        printf("%d video check(s) failed\n", failures);
        return 1;
    }
    printf("all video checks passed\n");
    return 0;
}
