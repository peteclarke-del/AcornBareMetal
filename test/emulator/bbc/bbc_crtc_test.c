#include "bbc_crtc.h"

#include <stdio.h>
#include <string.h>

static int failures;

#define CHECK(cond)                                                            \
    do                                                                         \
    {                                                                          \
        if (!(cond))                                                           \
        {                                                                      \
            printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);             \
            failures++;                                                        \
        }                                                                      \
    } while (0)

static void program(bbc_crtc_t *c, const uint8_t *regs)
{
    unsigned i;

    for (i = 0; i < 16; i++)
        bbc_crtc_write(c, i, regs[i]);
}

/* MODE 1 as the MOS programs it. */
static const uint8_t mode1[16] = { 127, 80, 98, 0x28, 38, 0, 32, 34,
                                   1, 7, 0x67, 8, 0x0B, 0x00, 0, 0 };
/* MODE 7: interlace sync and video, teletext. */
static const uint8_t mode7[16] = { 63, 40, 51, 0x24, 30, 2, 25, 28,
                                   0x93, 18, 0x72, 19, 0x28, 0x00, 0, 0 };

static unsigned lines_per_frame(bbc_crtc_t *c, unsigned frames, uint64_t *cycles)
{
    uint64_t start = c->origin;
    unsigned lines = 0;

    while (frames) {
        uint32_t len = bbc_crtc_line_cycles(c);
        unsigned f = bbc_crtc_end_line(c);

        c->origin += len;
        lines++;
        if (f & BBC_CRTC_FRAME)
            frames--;
    }
    *cycles = c->origin - start;
    return lines;
}

static void test_frame_length(void)
{
    bbc_crtc_t c;
    uint64_t cycles;

    bbc_crtc_reset(&c, 0);
    program(&c, mode1);
    CHECK(lines_per_frame(&c, 1, &cycles) == 312);
    CHECK(cycles == 312u * 256u);
    CHECK(lines_per_frame(&c, 1, &cycles) == 312);
}

static void test_adjust_lines(void)
{
    bbc_crtc_t c;
    uint64_t cycles;

    bbc_crtc_reset(&c, 0);
    program(&c, mode1);
    bbc_crtc_write(&c, 5, 3);
    CHECK(lines_per_frame(&c, 1, &cycles) == 39u * 8u + 3u);
    bbc_crtc_write(&c, 5, 0);
    CHECK(lines_per_frame(&c, 1, &cycles) == 39u * 8u);
}

static void test_interlace_frame(void)
{
    bbc_crtc_t c;
    uint64_t cycles;
    unsigned lines;

    bbc_crtc_reset(&c, 0);
    program(&c, mode7);
    c.char_cycles = 2;
    lines = lines_per_frame(&c, 1, &cycles);
    CHECK(lines == 312);
    CHECK(cycles == 40000);
    lines = lines_per_frame(&c, 1, &cycles);
    CHECK(cycles == 40000);
}

static void test_vsync(void)
{
    bbc_crtc_t c;
    unsigned f, line = 0, on = 0, off = 0;

    bbc_crtc_reset(&c, 0);
    program(&c, mode1);
    for (;;) {
        f = bbc_crtc_end_line(&c);
        line++;
        if (f & BBC_CRTC_VSYNC_ON)
            on = line;
        if (f & BBC_CRTC_VSYNC_OFF) {
            off = line;
            break;
        }
    }
    /* R7 = 34 rows of 8 lines; R3 high nibble 2 lines. */
    CHECK(on == 34u * 8u);
    CHECK(off - on == 2);

    /* A vsync width of 0 means 16 lines. */
    bbc_crtc_reset(&c, 0);
    program(&c, mode1);
    bbc_crtc_write(&c, 3, 0x08);
    on = off = line = 0;
    for (;;) {
        f = bbc_crtc_end_line(&c);
        line++;
        if (f & BBC_CRTC_VSYNC_ON)
            on = line;
        if (f & BBC_CRTC_VSYNC_OFF) {
            off = line;
            break;
        }
    }
    CHECK(off - on == 16);
}

static void test_display_enable(void)
{
    bbc_crtc_t c;
    unsigned shown = 0, f;

    bbc_crtc_reset(&c, 0);
    program(&c, mode1);
    bbc_crtc_end_line(&c);
    bbc_crtc_reset(&c, 0);
    program(&c, mode1);
    c.vdispen = 1;
    do {
        if (c.vdispen)
            shown++;
        f = bbc_crtc_end_line(&c);
    } while (!(f & BBC_CRTC_FRAME));
    CHECK(shown == 32u * 8u);
}

/* R6 above R4 is never reached in a frame, so display stays on to the end
 * of the frame: the vertical total decides, not R6. */
static void test_rupture(void)
{
    bbc_crtc_t c;
    unsigned shown = 0, f;

    bbc_crtc_reset(&c, 0);
    program(&c, mode1);
    bbc_crtc_write(&c, 6, 60);
    c.vdispen = 1;
    do {
        if (c.vdispen)
            shown++;
        f = bbc_crtc_end_line(&c);
    } while (!(f & BBC_CRTC_FRAME));
    CHECK(shown == 39u * 8u);

    /* A row count moved past the running counter makes the row counter wrap
     * through 127: R4 below the current row. */
    bbc_crtc_reset(&c, 0);
    program(&c, mode1);
    c.vc = 10;
    bbc_crtc_write(&c, 4, 5);
    {
        unsigned lines = 0;

        do {
            f = bbc_crtc_end_line(&c);
            lines++;
        } while (!(f & BBC_CRTC_FRAME) && lines < 20000);
        CHECK(lines == (128u - 10u + 5u + 1u) * 8u - 0u);
    }
}

static void test_start_address(void)
{
    bbc_crtc_t c;
    unsigned f;

    bbc_crtc_reset(&c, 0);
    program(&c, mode1);
    c.vdispen = 1;
    c.ma = c.ma_row = 0x0B00;
    /* MA advances by R1 per row and returns to the row start each line. */
    bbc_crtc_end_line(&c);
    CHECK(c.ma == 0x0B00);
    while (c.sc != 7)
        bbc_crtc_end_line(&c);
    bbc_crtc_end_line(&c);
    CHECK(c.ma == 0x0B00 + 80);
    bbc_crtc_write(&c, 12, 0x0C);
    bbc_crtc_write(&c, 13, 0x40);
    do {
        f = bbc_crtc_end_line(&c);
    } while (!(f & BBC_CRTC_FRAME));
    CHECK(c.ma == 0x0C40);
}

static void test_reads(void)
{
    bbc_crtc_t c;

    bbc_crtc_reset(&c, 0);
    program(&c, mode1);
    CHECK(bbc_crtc_read(&c, 0) == 0);
    CHECK(bbc_crtc_read(&c, 11) == 0);
    CHECK(bbc_crtc_read(&c, 12) == 0x0B);
    bbc_crtc_write(&c, 14, 0xFF);
    CHECK(bbc_crtc_read(&c, 14) == 0x3F);
    c.r[16] = 0x12;
    CHECK(bbc_crtc_read(&c, 16) == 0x12);
    bbc_crtc_write(&c, 16, 0x55);
    CHECK(bbc_crtc_read(&c, 16) == 0x12);
}

/* MC6845 datasheet, registers R16/R17 and the status register. */
static void test_light_pen(void)
{
    bbc_crtc_t c;

    bbc_crtc_reset(&c, 0);
    program(&c, mode1);
    CHECK((bbc_crtc_status(&c) & 0x40) == 0);
    bbc_crtc_light_pen(&c, 0x2ABC);
    CHECK((bbc_crtc_status(&c) & 0x40) != 0);
    CHECK(bbc_crtc_read(&c, 16) == 0x2A && bbc_crtc_read(&c, 17) == 0xBC);
    CHECK((bbc_crtc_status(&c) & 0x40) != 0);       /* a const read keeps it */
    CHECK(bbc_crtc_read_clear(&c, 12) == 0x0B);
    CHECK((bbc_crtc_status(&c) & 0x40) != 0);
    CHECK(bbc_crtc_read_clear(&c, 17) == 0xBC);
    CHECK((bbc_crtc_status(&c) & 0x40) == 0);
    bbc_crtc_light_pen(&c, 0xFFFF);                 /* 14 bit address */
    CHECK(bbc_crtc_read(&c, 16) == 0x3F);
    c.vdispen = 0;
    CHECK((bbc_crtc_status(&c) & 0x20) != 0);
}

/* R2 and R3 bits 3:0 as the renderer reads them; R8 modes 01 and 11. */
static void test_sync_registers(void)
{
    bbc_crtc_t c;

    bbc_crtc_reset(&c, 0);
    bbc_crtc_write(&c, 2, 98);
    bbc_crtc_write(&c, 3, 0x24);
    CHECK(bbc_crtc_hsync_start(&c) == 98 && bbc_crtc_hsync_width(&c) == 4);
    bbc_crtc_write(&c, 8, 0x01);
    CHECK(bbc_crtc_interlace_sync(&c) && !bbc_crtc_interlace_video(&c));
    bbc_crtc_write(&c, 8, 0x93);
    CHECK(!bbc_crtc_interlace_sync(&c) && bbc_crtc_interlace_video(&c));
    bbc_crtc_write(&c, 8, 0x00);
    CHECK(!bbc_crtc_interlace_sync(&c) && !bbc_crtc_interlace_video(&c));
}

struct count { unsigned lines; uint64_t last_start; };

static void count_sink(void *ctx, const bbc_crtc_t *c, uint64_t start, uint32_t len)
{
    struct count *n = ctx;

    (void)c;
    (void)len;
    n->lines++;
    n->last_start = start;
}

static void test_run_to(void)
{
    bbc_crtc_t c;
    struct count n = { 0, 0 };
    unsigned f;

    bbc_crtc_reset(&c, 1000);
    program(&c, mode1);
    CHECK(bbc_crtc_run_to(&c, 1000 + 255, 0, count_sink, &n) == 0);
    CHECK(n.lines == 0);
    bbc_crtc_run_to(&c, 1000 + 256 * 3 + 10, 0, count_sink, &n);
    CHECK(n.lines == 3);
    CHECK(c.origin == 1000 + 256 * 3);
    f = bbc_crtc_run_to(&c, 1000000, BBC_CRTC_VSYNC_ON, NULL, NULL);
    CHECK(f & BBC_CRTC_VSYNC_ON);
    CHECK(c.origin == 1000 + 256u * 34u * 8u);

    bbc_crtc_reset(&c, 0);
    CHECK(!bbc_crtc_running(&c));
    CHECK(bbc_crtc_run_to(&c, 1000000, 0, NULL, NULL) == 0);
}

int main(void)
{
    test_light_pen();
    test_sync_registers();
    test_frame_length();
    test_adjust_lines();
    test_interlace_frame();
    test_vsync();
    test_display_enable();
    test_rupture();
    test_start_address();
    test_reads();
    test_run_to();
    if (failures) {
        printf("%d failures\n", failures);
        return 1;
    }
    printf("bbc_crtc_test: ok\n");
    return 0;
}
