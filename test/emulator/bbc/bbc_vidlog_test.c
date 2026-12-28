#include "../../../src/emulator/bbc/bbc_machine.c"

#include <stdio.h>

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

/* Runs a program from C000 until it spins at the JMP at its end, and returns
 * the machine. Writes in the program: each store is the last cycle of its
 * instruction. */
static bbc_machine_t *run(bbc_model_t model, const uint8_t *code, size_t len)
{
    static uint8_t rom[2u * BBC_MACHINE_ROM_SIZE];
    uint8_t *os = rom + BBC_MACHINE_ROM_SIZE;
    bbc_machine_t *m = bbc_machine_create();

    memset(rom, 0xEA, sizeof(rom));
    memcpy(os, code, len);
    os[0x3FFC] = 0x00;
    os[0x3FFD] = 0xC0;
    bbc_machine_set_model(m, model);
    CHECK(bbc_machine_load_system_rom(m, rom, sizeof(rom)) == 0);
    bbc_machine_reset(m, BBC_MACHINE_RESET_COLD);
    while (m->tick.address != 0xC000u + len - 3u || !qe6502_is_fetch(m->tick))
    {
        step_cpu(m, 0, 1, 1);
        if (m->cycles >= 20000u)
        {
            CHECK(0);
            break;
        }
    }
    return m;
}

static void test_events(bbc_model_t model)
{
    /* LDA #1 / STA &FE20 / LDA #&17 / STA &FE21 / LDA #1 / STA &FE20 /
     * LDA #&4E / STA &FE01 (R0 selected: address register still 0) /
     * JMP self */
    static const uint8_t code[] = {
        0xA9, 0x01, 0x8D, 0x20, 0xFE,
        0xA9, 0x17, 0x8D, 0x21, 0xFE,
        0xA9, 0x01, 0x8D, 0x20, 0xFE,
        0xA9, 0x4E, 0x8D, 0x01, 0xFE,
        0x4C, 0x14, 0xC0 };
    bbc_machine_t *m = run(model, code, sizeof(code));
    const bbc_vidlog_t *log = &m->vlog[m->vlog_cur];

    CHECK(log->count == 3);
    CHECK(log->ev[0].kind == BBC_VEV_ULA && log->ev[0].value == 1);
    CHECK(log->ev[1].kind == BBC_VEV_PALETTE && log->ev[1].value == 0x17);
    /* The second ULA write repeats the value and is dropped. */
    CHECK(log->ev[2].kind == BBC_VEV_CRTC && log->ev[2].reg == 0 &&
          log->ev[2].value == 0x4E);
    CHECK(log->ev[0].cycle < log->ev[1].cycle);
    /* LDA # is 2 cycles and STA abs 4 from the reset fetch; the write is the
     * last bus cycle of the STA. */
    CHECK(log->ev[1].cycle - log->ev[0].cycle == 6);
    CHECK(log->ev[2].cycle - log->ev[1].cycle >= 12);
    CHECK(m->video_ula_palette[1] == 0x17);
    free(m);
}

static void test_frame_swap(void)
{
    static const uint8_t code[] = { 0xA9, 0x05, 0x8D, 0x20, 0xFE, 0x4C, 0x05, 0xC0 };
    bbc_machine_t *m = run(BBC_MODEL_B, code, sizeof(code));

    CHECK(m->vlog[m->vlog_cur].count == 1);
    bbc_machine_run_field(m);
    {
        const bbc_vidlog_t *now = &m->vlog[m->vlog_cur];
        const bbc_vidlog_t *last = &m->vlog[m->vlog_cur ^ 1u];

        CHECK(now->count == 0);
        CHECK(now->ula_control == 5);
        CHECK(last->count <= 1);
        CHECK(m->vlog_start % 40000u == 0);
    }
    free(m);
}

static void crtc_set(bbc_machine_t *m, unsigned reg, uint8_t value)
{
    m->crtc_address = (uint8_t)reg;
    bbc_video_crtc_write(m, value);
}

static void run_to_cycle(bbc_machine_t *m, uint64_t cycle)
{
    while (m->cycles < cycle)
    {
        step_cpu(m, 0, 1, 1);
    }
}

/* MODE 1 as the MOS programs it, at the 2 MHz character clock: 128 cycles a
 * line, 312 lines, vertical sync from line 272 for 2 lines. The system VIA
 * sees CA1 rise at the start of sync and fall at its end. */
static void test_vsync(void)
{
    static const uint8_t code[] = { 0x4C, 0x00, 0xC0 };
    static const uint8_t mode1[14] = { 127, 80, 98, 0x28, 38, 0, 32, 34,
                                       1, 7, 0x67, 8, 0x0B, 0x00 };
    bbc_machine_t *m = run(BBC_MODEL_B, code, sizeof(code));
    uint64_t t0;
    unsigned i;

    bbc_video_ula_write(m, 0x9Cu);
    m->sysvia.ifr = 0;
    /* Unprogrammed, the vertical sync keeps the 40000 cycle period. */
    CHECK(m->video_due % BBC_MACHINE_FIELD_CYCLES == 0);
    t0 = m->cycles;
    for (i = 0; i < 14; i++)
    {
        crtc_set(m, i, mode1[i]);
    }
    CHECK(m->video_due == t0 + 272u * 128u);

    /* The PCR selects the falling edge after a reset: the interrupt comes
     * when sync ends. */
    m->sysvia.pcr = 0x00;
    run_to_cycle(m, t0 + 274u * 128u - 1u);
    CHECK((m->sysvia.ifr & 0x02u) == 0u);
    run_to_cycle(m, t0 + 274u * 128u);
    CHECK((m->sysvia.ifr & 0x02u) != 0u);

    /* Rising edge: the interrupt comes when sync starts, one frame on. */
    m->sysvia.ifr = 0;
    m->sysvia.pcr = 0x01;
    run_to_cycle(m, t0 + (312u + 272u) * 128u - 1u);
    CHECK((m->sysvia.ifr & 0x02u) == 0u);
    run_to_cycle(m, t0 + (312u + 272u) * 128u);
    CHECK((m->sysvia.ifr & 0x02u) != 0u);

    /* A shorter vertical total moves the next sync. */
    m->sysvia.ifr = 0;
    t0 = m->cycles;
    crtc_set(m, 4, 20);
    crtc_set(m, 7, 18);
    CHECK(m->video_due > t0);
    free(m);
}

/* A write that shortens the line carrying a sync event puts its new due
 * cycle at or behind the current one; the event still has to happen. */
static void test_sync_in_past(void)
{
    static const uint8_t code[] = { 0x4C, 0x00, 0xC0 };
    static const uint8_t t[14] = { 63, 40, 49, 0x24, 38, 0, 32, 34,
                                   1, 7, 0x67, 8, 0x0B, 0x00 };
    bbc_machine_t *m = run(BBC_MODEL_B, code, sizeof(code));
    uint64_t t0;
    uint32_t f;
    unsigned i;

    bbc_video_ula_write(m, 0x8Cu);
    t0 = m->cycles;
    for (i = 0; i < 14; i++)
    {
        crtc_set(m, i, t[i]);
    }
    CHECK(m->video_due > t0);
    run_to_cycle(m, m->video_due - 40u);
    f = m->fields;
    bbc_video_ula_write(m, 0x9Cu);
    run_to_cycle(m, m->cycles + 100000u);
    CHECK(m->fields > f);
    free(m);
}

/* A picture with no logged change is drawn from the registers it started
 * with, not from what was written after the next one began. */
static void test_render_snapshot(void)
{
    static const uint8_t code[] = { 0x4C, 0x00, 0xC0 };
    static bbc_frame_t a, b;
    static const uint8_t mode1[14] = { 127, 80, 98, 0x28, 38, 0, 32, 34,
                                       1, 7, 0x67, 8, 0x0B, 0x00 };
    bbc_machine_t *m = run(BBC_MODEL_B, code, sizeof(code));
    unsigned i;

    bbc_video_ula_write(m, 0x9Cu);
    for (i = 0; i < 14; i++)
    {
        crtc_set(m, i, mode1[i]);
    }
    bbc_machine_run_field(m);
    bbc_machine_run_field(m);
    CHECK(m->vlog[m->vlog_cur ^ 1u].count == 0);
    CHECK(m->vlog[m->vlog_cur ^ 1u].exact != 0);
    bbc_machine_render(m, &a);
    bbc_video_ula_write(m, 0x88u);
    crtc_set(m, 1, 20);
    bbc_machine_render(m, &b);
    CHECK(memcmp(&a, &b, sizeof(a)) == 0);
    free(m);
}

/* A program that scrolls moves the start address and then clears and prints
 * into the row that was at the top. The picture that was in progress still
 * shows that row as it was. With a logged register change in the picture too
 * (the cursor, which MODE 7 text moves for each character) the log is the one
 * replayed. MODE 7 wraps at &8000 like the others do; MODE 1 is checked in
 * the main bank and, on the Master, in the shadow bank. */
static void test_scroll_keeps_picture(bbc_model_t model, int mode7, int logged,
                                      int shadow)
{
    static const uint8_t code[] = { 0x4C, 0x00, 0xC0 };
    static const uint8_t crtc7[14] = { 63, 40, 51, 0x24, 30, 2, 25, 28,
                                       0x93, 18, 0x72, 0x13, 0x28, 0x00 };
    static const uint8_t crtc1[14] = { 127, 80, 98, 0x28, 38, 0, 32, 34,
                                       1, 7, 0x67, 8, 0x06, 0x00 };
    static bbc_frame_t a, b;
    static uint8_t font[BBC_VIDEO_TELETEXT_FONT_SIZE];
    bbc_machine_t *m = run(model, code, sizeof(code));
    uint8_t *ram;
    uint16_t top = mode7 ? 0x7C00u : 0x3000u;
    unsigned len = mode7 ? 0x400u : 0x5000u;
    unsigned row = mode7 ? 40u : 640u;
    unsigned i;

    for (i = 0; i < sizeof(font); i++)
    {
        font[i] = (uint8_t)(((i / 10u) * 7u + i % 10u) & 0x3Fu) | 1u;
    }
    CHECK(bbc_machine_set_teletext_font(m, font, sizeof(font)) == 0);
    if (shadow)
    {
        m->acccon |= 1u;
    }
    ram = shadow ? m->lynne - 0x3000 : m->base;
    bbc_video_ula_write(m, mode7 ? 0x4Bu : 0xD8u);
    for (i = 0; i < 16; i++)
    {
        bbc_video_palette_write(m, (uint8_t)(i << 4 | (i & 7u)));
    }
    for (i = 0; i < 14; i++)
    {
        crtc_set(m, i, mode7 ? crtc7[i] : crtc1[i]);
    }
    for (i = 0; i < len; i++)
    {
        ram[top + i] = mode7 ? (uint8_t)(0x21u + (i / 40u) * 3u + i % 40u)
                             : (uint8_t)(i * 7u + (i >> 8));
    }
    bbc_machine_run_field(m);
    bbc_machine_run_field(m);
    bbc_machine_render(m, &a);

    video_frame_start(m);
    memset(ram + top, mode7 ? 0x20 : 0, row);
    if (logged)
    {
        bbc_video_note(m, BBC_VEV_CRTC, 15, 0x10);
    }
    video_frame_start(m);
    bbc_machine_render(m, &b);
    CHECK(a.width == b.width && a.height == b.height);
    CHECK(memcmp(a.pixels, b.pixels, (size_t)a.width * a.height) == 0);
    free(m);
}

/* A still screen is drawn once. Each field is drawn from a copy of the
 * display memory that alternates with the one before it, and the copies hold
 * the same bytes, so the picture is found unchanged and nothing is redrawn.
 * notes adds a register write that leaves the value as it was. */
static void test_still_screen(bbc_model_t model, int mode7, int notes)
{
    static const uint8_t code[] = { 0x4C, 0x00, 0xC0 };
    static const uint8_t crtc7[14] = { 63, 40, 51, 0x24, 30, 2, 25, 28,
                                       0x93, 18, 0x72, 0x13, 0x28, 0x00 };
    static const uint8_t crtc1[14] = { 127, 80, 98, 0x28, 38, 0, 32, 34,
                                       1, 7, 0x67, 8, 0x06, 0x00 };
    static bbc_frame_t frame;
    static uint8_t font[BBC_VIDEO_TELETEXT_FONT_SIZE];
    bbc_machine_t *m = run(model, code, sizeof(code));
    uint16_t top = mode7 ? 0x7C00u : 0x3000u;
    unsigned len = mode7 ? 0x400u : 0x5000u;
    unsigned drawn;
    unsigned i;

    memset(&frame, 0, sizeof(frame));
    for (i = 0; i < sizeof(font); i++)
    {
        font[i] = (uint8_t)(((i / 10u) * 7u + i % 10u) & 0x3Fu) | 1u;
    }
    CHECK(bbc_machine_set_teletext_font(m, font, sizeof(font)) == 0);
    bbc_video_ula_write(m, mode7 ? 0x4Bu : 0xD8u);
    for (i = 0; i < 16; i++)
    {
        bbc_video_palette_write(m, (uint8_t)(i << 4 | (i & 7u)));
    }
    for (i = 0; i < 14; i++)
    {
        crtc_set(m, i, mode7 ? crtc7[i] : crtc1[i]);
    }
    for (i = 0; i < len; i++)
    {
        m->base[top + i] = (uint8_t)(0x21u + i * 7u % 90u);
    }
    bbc_machine_run_field(m);
    bbc_machine_run_field(m);
    bbc_machine_render(m, &frame);
    /* The blink and flash phases change on 16 field boundaries. */
    while ((m->fields & 15u) != 0u)
    {
        bbc_machine_run_field(m);
    }
    bbc_machine_render(m, &frame);
    bbc_machine_run_field(m);
    bbc_machine_render(m, &frame);
    drawn = frame.drawn;
    for (i = 0; i < 12; i++)
    {
        bbc_machine_run_field(m);
        if (notes)
        {
            crtc_set(m, 10, mode7 ? crtc7[10] : crtc1[10]);
        }
        bbc_machine_render(m, &frame);
    }
    CHECK(frame.drawn == drawn);
    free(m);
}

/* A picture holds the display memory its registers reach, no more: a text
 * screen the ring at &7C00, a bitmap mode from the screen base. A change in
 * the picture adds what it newly reaches. */
static void test_window(void)
{
    static const uint8_t code[] = { 0x4C, 0x00, 0xC0 };
    bbc_machine_t *m = run(BBC_MODEL_B, code, sizeof(code));
    bbc_vidlog_t *log;

    bbc_video_ula_write(m, 0x4Bu);
    video_frame_start(m);
    log = &m->vlog[m->vlog_cur];
    CHECK(log->ram_lo == 0x7C00u);
    m->base[0x5000] = 0x5A;
    bbc_video_ula_write(m, 0xD8u);
    CHECK(log->ram_lo <= 0x3000u);
    CHECK(log->ram[0x5000] == 0x5A);
    video_frame_start(m);
    log = &m->vlog[m->vlog_cur];
    CHECK(log->ram_lo <= 0x3000u && log->shadow_lo == 0x8000u);
    free(m);
}

/* A line of four cycles puts the sync event more lines away than one
 * planning pass steps through; it still happens on the cycle. */
static void test_sync_far_off(void)
{
    static const uint8_t code[] = { 0x4C, 0x00, 0xC0 };
    static const uint8_t t[14] = { 1, 1, 1, 0x21, 127, 0, 100, 100,
                                   0, 7, 0x67, 8, 0x0B, 0x00 };
    bbc_machine_t *m = run(BBC_MODEL_B, code, sizeof(code));
    bbc_crtc_t c;
    uint32_t f;
    unsigned i;

    bbc_video_ula_write(m, 0x8Cu);
    for (i = 0; i < 14; i++)
    {
        crtc_set(m, i, t[i]);
    }
    video_catch_up(m);
    c = m->video;
    CHECK((bbc_crtc_run_to(&c, m->cycles + 20000u, BBC_CRTC_VSYNC_ON, NULL,
                           NULL) & BBC_CRTC_VSYNC_ON) != 0u);
    CHECK(c.origin > m->cycles + 4u * VIDEO_PLAN_LINES);
    run_to_cycle(m, c.origin - 1u);
    f = m->fields;
    run_to_cycle(m, c.origin);
    CHECK(m->fields == f + 1u);
    free(m);
}

/* R0 to R11 are write only and read as 0; R12 to R15 read back; the light pen
 * latch R16 and R17 reads 0 with no pen strobe. */
static void test_crtc_reads(bbc_model_t model)
{
    static const uint8_t code[] = { 0x4C, 0x00, 0xC0 };
    bbc_machine_t *m = run(model, code, sizeof(code));
    unsigned reg;

    for (reg = 0; reg < 18; reg++)
    {
        crtc_set(m, reg, (uint8_t)(0x31 + reg));
    }
    for (reg = 0; reg < 18; reg++)
    {
        uint8_t got;

        m->crtc_address = (uint8_t)reg;
        got = model == BBC_MODEL_MASTER128 ? bbc_master_sheila_read(m, 0xFE01)
                                           : mem_read(m, 0xFE01);
        if (reg < 12 || reg > 15)
        {
            CHECK(got == 0);
        }
        else
        {
            CHECK(got == (uint8_t)((0x31 + reg) & (reg == 12 || reg == 14 ? 0x3F : 0xFF)));
        }
    }
    /* The debugger's view shows what was written. */
    m->crtc_address = 1;
    CHECK(bbc_peek_io(m, 0xFE01) == 0x32);
    m->crtc_address = 12;
    CHECK(bbc_peek_io(m, 0xFE01) == (0x31 + 12));
    free(m);
}

int main(void)
{
    test_events(BBC_MODEL_B);
    test_events(BBC_MODEL_MASTER128);
    test_frame_swap();
    test_vsync();
    test_sync_in_past();
    test_sync_far_off();
    test_render_snapshot();
    test_scroll_keeps_picture(BBC_MODEL_B, 1, 0, 0);
    test_scroll_keeps_picture(BBC_MODEL_B, 1, 1, 0);
    test_scroll_keeps_picture(BBC_MODEL_B, 0, 0, 0);
    test_scroll_keeps_picture(BBC_MODEL_B, 0, 1, 0);
    test_scroll_keeps_picture(BBC_MODEL_MASTER128, 0, 0, 1);
    test_scroll_keeps_picture(BBC_MODEL_MASTER128, 0, 1, 1);
    test_still_screen(BBC_MODEL_B, 1, 0);
    test_still_screen(BBC_MODEL_B, 1, 1);
    test_still_screen(BBC_MODEL_B, 0, 0);
    test_still_screen(BBC_MODEL_B, 0, 1);
    test_still_screen(BBC_MODEL_MASTER128, 1, 0);
    test_window();
    test_crtc_reads(BBC_MODEL_B);
    test_crtc_reads(BBC_MODEL_MASTER128);
    if (failures) {
        printf("%d failures\n", failures);
        return 1;
    }
    printf("bbc_vidlog_test: ok\n");
    return 0;
}
