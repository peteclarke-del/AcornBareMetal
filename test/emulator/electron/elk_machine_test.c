#include "elk_machine.h"
#include "bus1m.h"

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

static uint8_t os[ELK_ROM_SIZE];

/* An OS image whose reset code is 'code', ending in JMP to itself. */
static void load_at(elk_machine_t *m, const uint8_t *code, size_t len,
                    uint16_t origin)
{
    const size_t at = origin - 0xC000u;

    memset(os, 0xEA, sizeof os);
    memcpy(os + at, code, len);
    os[at + len] = 0x4C;
    os[at + len + 1] = (uint8_t)(origin + len);
    os[at + len + 2] = (uint8_t)((origin + len) >> 8);
    os[0x3FFC] = (uint8_t)origin;
    os[0x3FFD] = (uint8_t)(origin >> 8);
    CHECK(elk_machine_load_system_rom(m, os, sizeof os) == 0);
    elk_machine_reset(m, BBC_MACHINE_RESET_COLD);
}

static void load(elk_machine_t *m, const uint8_t *code, size_t len)
{
    load_at(m, code, len, 0xC000u);
}

static void test_sound(void)
{
    /* LDA #15, STA &FE06, LDA #2, STA &FE07: sound mode, divider 15, so the
     * square wave is 1 MHz / (32 * 16) = 1953 Hz. */
    static const uint8_t code[] = {0xA9, 0x0F, 0x8D, 0x06, 0xFE,
                                   0xA9, 0x02, 0x8D, 0x07, 0xFE};
    elk_machine_t *m = elk_machine_create();
    static int16_t buf[60000];
    size_t n = 0;
    unsigned edges = 0;

    load(m, code, sizeof code);
    elk_machine_run_field(m);
    (void)elk_machine_take_audio(m, buf, 60000);
    for (int i = 0; i < 50; i++)
    {
        elk_machine_run_field(m);
        n += elk_machine_take_audio(m, buf + n, 60000 - n);
    }
    CHECK(n > 47900 && n < 48000);
    for (size_t i = 1; i < n; i++)
    {
        if (buf[i - 1] < 0 && buf[i] >= 0)
        {
            edges++;
        }
    }
    /* 50 fields last 0.9984 s. */
    CHECK(edges > 1900 && edges < 2000);
    elk_machine_destroy(m);
}

static void test_keyboard_read(void)
{
    /* Select ROM page 8, read the keyboard with A12 low and A0 low, and
     * store it in RAM. LDA #8, STA &FE05, LDA &8000 + &2FFF... the address
     * has every line high except A12 and A0: &BFFE & ~&1000 = &AFFE. */
    static const uint8_t code[] = {0xA9, 0x08, 0x8D, 0x05, 0xFE,
                                   0xAD, 0xFE, 0xAF, 0x8D, 0x00, 0x03,
                                   0x4C, 0x05, 0xC0};
    elk_machine_t *m = elk_machine_create();

    load(m, code, sizeof code);
    /* Key 4 * 12 + 2 is column 12 row 2, the A key. */
    CHECK(elk_machine_key(m, 4 * 12 + 2, 1) == 0);
    elk_machine_run_cycles(m, 400);
    CHECK(elk_machine_peek_memory(m, 0x0300) == 0x04);
    elk_machine_run_cycles(m, 400000);
    elk_machine_reset(m, BBC_MACHINE_RESET_BREAK);
    elk_machine_run_cycles(m, 400);
    CHECK(elk_machine_peek_memory(m, 0x0300) == 0x04);
    CHECK(elk_machine_key(m, ELK_KEY_BREAK, 1) == 0);
    CHECK(elk_machine_key(m, 4 * 12 + 2, 0) == 0);
    elk_machine_destroy(m);
}

/* Three keys at the corners of a rectangle of the matrix make the fourth
 * read as down, once ghosting is on. Column 0 is read with A0 low alone. */
static void test_key_ghosting(void)
{
    static const uint8_t code[] = {0xA9, 0x08, 0x8D, 0x05, 0xFE,
                                   0xAD, 0xFE, 0xBF, 0x8D, 0x00, 0x03,
                                   0x4C, 0x05, 0xC0};
    elk_machine_t *m = elk_machine_create();

    load(m, code, sizeof code);
    /* Keys 2 and 50 and 48 are column 0 row 2, column 12 row 2 and column 12
     * row 0: the fourth corner is column 0 row 0, key 0. */
    CHECK(elk_machine_key(m, 2, 1) == 0 && elk_machine_key(m, 50, 1) == 0 &&
          elk_machine_key(m, 48, 1) == 0);
    elk_machine_run_cycles(m, 400000);
    CHECK(!elk_machine_key_down(m, 0));
    CHECK(elk_machine_peek_memory(m, 0x0300) == 0x04);
    elk_machine_set_key_ghosting(m, 1);
    CHECK(elk_machine_key_down(m, 0) && !elk_machine_key_down(m, 1));
    elk_machine_run_cycles(m, 400000);
    CHECK(elk_machine_peek_memory(m, 0x0300) == 0x05);
    /* Letting go of a corner takes the ghost away. */
    CHECK(elk_machine_key(m, 48, 0) == 0);
    elk_machine_run_cycles(m, 400000);
    CHECK(!elk_machine_key_down(m, 0));
    CHECK(elk_machine_peek_memory(m, 0x0300) == 0x04);
    /* Four keys down make no ghost, and two in a row make none. */
    CHECK(elk_machine_key(m, 48, 1) == 0 && elk_machine_key(m, 0, 1) == 0);
    elk_machine_run_cycles(m, 400000);
    CHECK(!elk_machine_key_down(m, 1));
    elk_machine_set_key_ghosting(m, 0);
    CHECK(elk_machine_key_down(m, 0));
    CHECK(elk_machine_key(m, 0, 0) == 0);
    elk_machine_run_cycles(m, 400000);
    CHECK(!elk_machine_key_down(m, 0));
    /* A chain of keys through several columns conducts end to end: column 0
     * row 0, column 1 rows 0 and 1, column 2 rows 1 and 2 join column 0 to
     * row 2. */
    elk_machine_set_key_ghosting(m, 1);
    CHECK(elk_machine_key(m, 0, 1) == 0 && elk_machine_key(m, 4, 1) == 0 &&
          elk_machine_key(m, 5, 1) == 0 && elk_machine_key(m, 9, 1) == 0 &&
          elk_machine_key(m, 10, 1) == 0);
    elk_machine_run_cycles(m, 400000);
    CHECK(elk_machine_key_down(m, 2) && elk_machine_key_down(m, 1));
    CHECK(!elk_machine_key_down(m, 3));
    elk_machine_destroy(m);
}

static void test_rom_paging(void)
{
    static const uint8_t rom[16] = {0x11, 0x22};
    /* Select slot 4, read its first byte into &0300. */
    static const uint8_t code[] = {0xA9, 0x04, 0x8D, 0x05, 0xFE,
                                   0xAD, 0x00, 0x80, 0x8D, 0x00, 0x03};
    elk_machine_t *m = elk_machine_create();

    load(m, code, sizeof code);
    CHECK(elk_machine_set_slot_rom(m, 4, rom, sizeof rom) == 0);
    CHECK(elk_machine_set_slot_rom(m, 8, rom, sizeof rom) == -1);
    elk_machine_run_cycles(m, 400);
    CHECK(elk_machine_peek_memory(m, 0x0300) == 0x11);
    elk_machine_destroy(m);
}

static void test_plus3_registers(void)
{
    /* Write &55 to the WD1770 track register and read it back. */
    static const uint8_t code[] = {0xA9, 0x29, 0x8D, 0xC0, 0xFC, 0xA9, 0x55,
                                   0x8D, 0xC5, 0xFC, 0xAD, 0xC5, 0xFC,
                                   0x8D, 0x00, 0x03};
    elk_machine_t *m = elk_machine_create();

    load(m, code, sizeof code);
    elk_machine_set_expansions(m, ELK_EXP_PLUS3);
    elk_machine_run_cycles(m, 400);
    CHECK(elk_machine_peek_memory(m, 0x0300) == 0x55);
    elk_machine_destroy(m);

    m = elk_machine_create();
    load(m, code, sizeof code);
    elk_machine_run_cycles(m, 400);
    CHECK(elk_machine_peek_memory(m, 0x0300) == 0xFF);
    elk_machine_destroy(m);
}

/* The Plus 3 wires INTRQ to NMI and leaves DRQ to polling. ADFS reads DRQ in
 * a tight loop; a DRQ NMI at every byte costs it more than the 32 us a byte
 * gives it. */
static void test_plus3_nmi(void)
{
    static uint8_t img[80 * 10 * 256];
    elk_exp_t e;
    uint64_t now = 0;
    int drq_seen = 0;
    int intrq_seen = 0;

    elk_exp_init(&e);
    e.flags = ELK_EXP_PLUS3;
    CHECK(wd1770_insert(&e.wdc, 0, img, sizeof img, 1, 10, 0, 1) == 0);
    elk_exp_write(&e, 0xFCC0, 0x29, now);
    elk_exp_write(&e, 0xFCC4, 0x88, now);
    while (now < 20000000u && intrq_seen == 0)
    {
        now += 16;
        if (elk_exp_nmi(&e, now) != 0)
        {
            intrq_seen = e.wdc.intrq != 0;
            CHECK(intrq_seen != 0);
        }
        if (e.wdc.drq != 0)
        {
            drq_seen++;
            CHECK(elk_exp_nmi(&e, now) == 0);
            (void)elk_exp_read(&e, 0xFCC7, now, 1, &(uint8_t){0});
        }
    }
    CHECK(drq_seen == 256);
    CHECK(intrq_seen != 0);
}

static void test_firstbyte(void)
{
    static const uint8_t code[] = {
        0xAD, 0xC0, 0xFC, 0x8D, 0x00, 0x03}; /* LDA &FCC0, STA &0300 */
    joy_stick_t stick = {0, 0, 0};
    elk_machine_t *m = elk_machine_create();

    load(m, code, sizeof code);
    elk_machine_run_cycles(m, 400);
    CHECK(elk_machine_peek_memory(m, 0x0300) == 0xFF);
    elk_machine_set_expansions(m, ELK_EXP_FIRSTBYTE);
    stick.x = -20000;
    stick.y = 9000;
    stick.buttons = JOY_FIRE2;
    elk_machine_set_stick(m, 0, &stick);
    elk_machine_reset(m, BBC_MACHINE_RESET_COLD);
    elk_machine_run_cycles(m, 400);
    /* left, down and fire */
    CHECK(elk_machine_peek_memory(m, 0x0300) == 0xFF - 0x02 - 0x04 - 0x10);
    stick.x = 8191;
    stick.y = -8193;
    stick.buttons = 0;
    elk_machine_set_stick(m, 0, &stick);
    elk_machine_reset(m, BBC_MACHINE_RESET_COLD);
    elk_machine_run_cycles(m, 400);
    /* only up: 8191 is inside the dead band, -8193 is outside */
    CHECK(elk_machine_peek_memory(m, 0x0300) == 0xFE);
    elk_machine_set_expansions(m, ELK_EXP_FIRSTBYTE | ELK_EXP_PLUS3);
    elk_machine_reset(m, BBC_MACHINE_RESET_COLD);
    elk_machine_run_cycles(m, 400);
    CHECK(elk_machine_peek_memory(m, 0x0300) != 0xFE);
    elk_machine_destroy(m);
}

static void test_plus1(void)
{
    /* Start a conversion of channel 2, read the status at once and after a
     * delay, then the result and the fire buttons. */
    static const uint8_t code[] = {
        0xA9, 0x02, 0x8D, 0x70, 0xFC,       /* LDA #2, STA &FC70 */
        0xAD, 0x72, 0xFC, 0x8D, 0x00, 0x03, /* status into &0300 */
        0xA2, 0x00, 0xCA, 0xD0, 0xFD,       /* delay: DEX, BNE */
        0xAD, 0x72, 0xFC, 0x8D, 0x01, 0x03, /* status into &0301 */
        0xAD, 0x70, 0xFC, 0x8D, 0x02, 0x03, /* result into &0302 */
        0xA9, 0x8A, 0x8D, 0x71, 0xFC};      /* printer byte */
    uint8_t cart[16384] = {0x77};
    elk_machine_t *m = elk_machine_create();
    joy_stick_t stick;
    size_t n = 0;

    load(m, code, sizeof code);
    elk_machine_set_expansions(m, ELK_EXP_PLUS1);
    stick.x = -72 * 256;
    stick.y = 0;
    stick.buttons = 0;
    elk_machine_set_stick(m, 1, &stick);
    stick.buttons = JOY_FIRE1;
    elk_machine_set_stick(m, 0, &stick);
    elk_machine_run_cycles(m, 4000);
    CHECK(elk_machine_peek_memory(m, 0x0300) == 0x6F);
    CHECK(elk_machine_peek_memory(m, 0x0301) == 0x2F);
    CHECK(elk_machine_peek_memory(m, 0x0302) == 200);
    CHECK(elk_machine_printer_bytes(m, &n)[0] == 0x8A && n == 1);
    CHECK(elk_machine_printer_strobes(m) == 1);

    CHECK(elk_machine_set_cartridge(m, 1, cart, sizeof cart) == 0);
    CHECK(elk_machine_set_cartridge(m, 2, cart, sizeof cart) == -1);
    elk_machine_destroy(m);
}

/* A bus device that notes the longest stretch it was not run for. */
typedef struct
{
    uint64_t last;
    uint64_t gap;
    unsigned runs;
} run_watch_t;

static void watch_run(void *ctx, uint64_t now)
{
    run_watch_t *w = ctx;

    if (w->runs++ != 0u && now - w->last > w->gap)
    {
        w->gap = now - w->last;
    }
    w->last = now;
}

static void test_bus_runs_under_ula_irq(void)
{
    /* Enable the ULA's display-end and clock interrupts and spin with them
     * masked, as a filing system does through a transfer: the line stays
     * asserted from the first of them on. */
    static const uint8_t code[] = {
        0x78,                   /* SEI */
        0xA9, 0x0C, 0x8D, 0x00, 0xFE,
        0x4C, 0x06, 0xC0};      /* JMP self */
    run_watch_t watch = {0, 0, 0};
    bus1m_device_t dev;
    elk_machine_t *m = elk_machine_create();
    bus1m_t *bus = bus1m_create(BUS1M_WIDE);

    memset(os, 0xEA, sizeof os);
    memcpy(os, code, sizeof code);
    os[0x3FFC] = 0x00;
    os[0x3FFD] = 0xC0;
    CHECK(elk_machine_load_system_rom(m, os, sizeof os) == 0);
    memset(&dev, 0, sizeof dev);
    dev.id = "watch";
    dev.fred_lo = 0xFC10u;
    dev.fred_hi = 0xFC10u;
    dev.run = watch_run;
    dev.ctx = &watch;
    CHECK(bus != NULL && bus1m_add(bus, &dev) >= 0);
    elk_machine_set_expansions(m, ELK_EXP_AP5);
    elk_machine_set_bus(m, bus);
    elk_machine_reset(m, BBC_MACHINE_RESET_COLD);
    elk_machine_run_cycles(m, 3u * 40000u);
    /* Run every tick or two throughout, not held off while the line is up. */
    CHECK(watch.runs > 100000u);
    CHECK(watch.gap <= 4u);
    elk_machine_destroy(m);
}

static void test_ap5(void)
{
    /* Write DDRB and ORB, read ORB back, then arm a timer that interrupts. */
    static const uint8_t code[] = {
        0xA9, 0xFF, 0x8D, 0xB2, 0xFC,       /* DDRB = &FF */
        0xA9, 0xA5, 0x8D, 0xB0, 0xFC,       /* ORB = &A5 */
        0xAD, 0xB0, 0xFC, 0x8D, 0x00, 0x03, /* read it back */
        0xA9, 0xC0, 0x8D, 0xBE, 0xFC,       /* enable T1 */
        0xA9, 0x20, 0x8D, 0xB4, 0xFC,       /* T1 low */
        0xA9, 0x00, 0x8D, 0xB5, 0xFC,       /* T1 high: start */
        0x58};                              /* CLI */
    elk_machine_t *m = elk_machine_create();

    memset(os, 0xEA, sizeof os);
    memcpy(os, code, sizeof code);
    os[sizeof code] = 0x4C;
    os[sizeof code + 1] = (uint8_t)(sizeof code);
    os[sizeof code + 2] = 0xC0;
    os[0x0100] = 0xEE;                  /* IRQ: INC &0301, then RTI */
    os[0x0101] = 0x01;
    os[0x0102] = 0x03;
    os[0x0103] = 0xAD;
    os[0x0104] = 0xB4;                  /* LDA &FCB4 clears the flag */
    os[0x0105] = 0xFC;
    os[0x0106] = 0x40;
    os[0x3FFC] = 0x00;
    os[0x3FFD] = 0xC0;
    os[0x3FFE] = 0x00;
    os[0x3FFF] = 0xC1;
    CHECK(elk_machine_load_system_rom(m, os, sizeof os) == 0);
    elk_machine_set_expansions(m, ELK_EXP_AP5);
    elk_machine_reset(m, BBC_MACHINE_RESET_COLD);
    elk_machine_run_cycles(m, 2000);
    CHECK(elk_machine_peek_memory(m, 0x0300) == 0xA5);
    CHECK(elk_machine_peek_memory(m, 0x0301) == 1);
    elk_machine_destroy(m);

    m = elk_machine_create();
    CHECK(elk_machine_load_system_rom(m, os, sizeof os) == 0);
    elk_machine_reset(m, BBC_MACHINE_RESET_COLD);
    elk_machine_run_cycles(m, 2000);
    CHECK(elk_machine_peek_memory(m, 0x0300) == 0xFF);
    elk_machine_destroy(m);
}

/* Value written to &FC7F before the loop: bit 7 set unmaps a Slogger board. */
static uint8_t mrb_map_value;

/* Ticks to run 100 passes of INC counter, DEY, BNE in mode 6, after writing
 * &FC7F. */
static uint64_t loop_ticks(elk_board_t board, int option, int unrestricted,
                           uint16_t counter, uint16_t origin)
{
    const uint8_t code[] = {0xA9, 0x30, 0x8D, 0x07, 0xFE, /* mode 6 */
                            0xA9, mrb_map_value, 0x8D, 0x7F, 0xFC, /* &FC7F */
                            0xA0, 0x64,                   /* LDY #100 */
                            0xEE, (uint8_t)counter, (uint8_t)(counter >> 8),
                            0x88, 0xD0, 0xFA,             /* DEY, BNE */
                            0xA9, 0x55, 0x8D, 0x01, 0x03};  /* done flag */
    elk_machine_t *m = elk_machine_create();
    uint64_t ticks;

    elk_machine_set_board(m, board, option);
    elk_machine_set_unrestricted(m, unrestricted);
    load_at(m, code, sizeof code, origin);
    while (elk_machine_peek_memory(m, 0x0301) != 0x55u &&
           elk_machine_cycles(m) < 100000u)
    {
        elk_machine_run_cycles(m, 1);
    }
    ticks = elk_machine_cycles(m);
    if (board == ELK_BOARD_MRB && option == 1 && counter == 0x10u)
    {
        CHECK(elk_machine_peek_memory(m, 0x10) == 100);
    }
    printf("t %d %d %d %04X -> %llu\n", board, option, unrestricted, counter, (unsigned long long)ticks);
    elk_machine_destroy(m);
    return ticks;
}

/* Within the ticks the setup takes while mode 0 still holds the CPU. */
static int near(uint64_t a, uint64_t b)
{
    return (a > b ? a - b : b - a) <= 120u;
}

static void test_turbo_boards(void)
{
    uint64_t base = loop_ticks(ELK_BOARD_NONE, 0, 0, 0x10, 0xC000);
    uint64_t fast = loop_ticks(ELK_BOARD_NONE, 0, 1, 0x10, 0xC000);

    CHECK(base > fast + 300u);
    /* Slogger turbo: &0000 to &2FFF, mapped from reset. */
    CHECK(near(loop_ticks(ELK_BOARD_MRB, 1, 0, 0x10, 0xC000), fast));
    CHECK(near(loop_ticks(ELK_BOARD_MRB, 1, 0, 0x2FFF, 0xC000), fast));
    CHECK(near(loop_ticks(ELK_BOARD_MRB, 1, 0, 0x3000, 0xC000), base));
    CHECK(near(loop_ticks(ELK_BOARD_MRB, 0, 0, 0x10, 0xC000), base));
    mrb_map_value = 0x80;
    CHECK(near(loop_ticks(ELK_BOARD_MRB, 1, 0, 0x10, 0xC000), base));
    mrb_map_value = 0;
    /* 64K shadow covers the rest of RAM, but not for code in the MOS. */
    CHECK(near(loop_ticks(ELK_BOARD_MRB, 2, 0, 0x5000, 0xE000), fast));
    CHECK(near(loop_ticks(ELK_BOARD_MRB, 2, 0, 0x5000, 0xC000), base));
    /* OSTC: &0000 to &2FFF with the switch on. */
    CHECK(near(loop_ticks(ELK_BOARD_OSTC, 1, 0, 0x2FFF, 0xC000), fast));
    CHECK(near(loop_ticks(ELK_BOARD_OSTC, 1, 0, 0x3000, 0xC000), base));
    CHECK(near(loop_ticks(ELK_BOARD_OSTC, 0, 0, 0x10, 0xC000), base));
}

/* The picture is the 640 by 256 display area, doubled in height, so it
 * fills the 640 by 512 canvas with no offset, as the BBC's modes 0 to 2 do. */
static void test_picture_size(void)
{
    static bbc_frame_t frame;
    elk_machine_t *m = elk_machine_create();

    elk_machine_render(m, &frame);
    CHECK(frame.width == 640u);
    CHECK(frame.height == 256u);
    CHECK(frame.line_repeat == 2u);
    elk_machine_destroy(m);
}

static void test_render_stamps(void)
{
    static bbc_frame_t frame;
    elk_machine_t *m = elk_machine_create();
    uint32_t seen;

    elk_machine_render(m, &frame);
    CHECK(frame.serial == 1u);
    CHECK(bbc_frame_row_changed_since(&frame, 0, 0));
    CHECK(bbc_frame_row_changed_since(&frame, 255, 0));
    seen = frame.serial;
    elk_machine_render(m, &frame);
    CHECK(frame.serial == seen + 1u);
    CHECK(!bbc_frame_changed_since(&frame, seen));
    CHECK(!bbc_frame_row_changed_since(&frame, 7, seen));
    CHECK(frame.geom_serial == 1u);
    elk_machine_destroy(m);
}

int main(void)
{
    test_picture_size();
    test_render_stamps();
    test_sound();
    test_keyboard_read();
    test_key_ghosting();
    test_rom_paging();
    test_plus3_registers();
    test_plus3_nmi();
    test_plus1();
    test_firstbyte();
    test_ap5();
    test_bus_runs_under_ula_irq();
    test_turbo_boards();
    if (failures != 0)
    {
        printf("%d failure(s)\n", failures);
        return 1;
    }
    printf("elk machine tests passed\n");
    return 0;
}
