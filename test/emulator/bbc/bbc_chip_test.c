#include "../../../src/emulator/bbc/bbc_machine.c"

#include <stdio.h>

/* Chip-level behaviour of the BBC machine seen through its own registers. */

static int failures;

#define CHECK(cond)                                                     \
    do                                                                  \
    {                                                                   \
        if (!(cond))                                                    \
        {                                                               \
            printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);      \
            failures++;                                                 \
        }                                                               \
    } while (0)

static uint8_t rtc_get(bbc_machine_t *m, uint8_t reg)
{
    m->rtc_address = reg;
    return bbc_rtc_read(m);
}

static void rtc_put(bbc_machine_t *m, uint8_t reg, uint8_t value)
{
    m->rtc_address = reg;
    bbc_rtc_write(m, value);
}

/* The Master's clock runs from emulated cycles, TIME and date read back as
 * set, register C clears on a read and drives the IRQ line. */
static void test_rtc(void)
{
    bbc_machine_t *m = bbc_machine_create();

    bbc_machine_set_model(m, BBC_MODEL_MASTER128);
    bbc_rtc_set_time(m, 24, 12, 31, 23, 59, 58);
    CHECK(rtc_get(m, 0) == 58);
    m->cycles += 2u * BBC_RTC_CYCLES_PER_SECOND;
    CHECK(rtc_get(m, 0) == 0 && rtc_get(m, 2) == 0 && rtc_get(m, 4) == 0);
    CHECK(rtc_get(m, 9) == 25 && rtc_get(m, 8) == 1 && rtc_get(m, 7) == 1);
    CHECK(rtc_get(m, 10) == 0x26); /* UIP clear well before the update */
    m->cycles += BBC_RTC_CYCLES_PER_SECOND - 100u;
    CHECK((rtc_get(m, 10) & 0x80u) != 0);

    /* The update flag raises IRQ once enabled; reading C drops it. */
    rtc_get(m, 12);
    rtc_put(m, 11, 0x06 | 0x10);
    CHECK(m->rtc_irq == 0);
    m->cycles += 200u;
    bbc_rtc_run(m);
    CHECK(m->rtc_irq == 1);
    CHECK((rtc_get(m, 12) & 0x90u) == 0x90u);
    CHECK(m->rtc_irq == 0);

    /* Writes to the time registers stick; UIP does not. */
    rtc_put(m, 10, 0xA6);
    CHECK(rtc_get(m, 10) == 0x26);
    bbc_machine_destroy(m);
}

/* The control port's view of the clock. */
static void test_rtc_api(void)
{
    bbc_machine_t *m = bbc_machine_create();
    unsigned f[6] = { 2024, 12, 31, 23, 59, 58 };
    unsigned g[6];

    bbc_machine_set_model(m, BBC_MODEL_B);
    CHECK(bbc_machine_rtc_get(m, g) == -1 && bbc_machine_rtc_set(m, f) == -1);
    bbc_machine_set_model(m, BBC_MODEL_MASTER128);
    CHECK(bbc_machine_rtc_set(m, f) == 0);
    m->cycles += 3u * BBC_RTC_CYCLES_PER_SECOND;
    CHECK(bbc_machine_rtc_get(m, g) == 0);
    CHECK(g[0] == 2025 && g[1] == 1 && g[2] == 1 && g[3] == 0 && g[4] == 0 &&
          g[5] == 1);
    f[1] = 13;
    CHECK(bbc_machine_rtc_set(m, f) == -1);
    bbc_machine_destroy(m);
}

/* System VIA IRB: output bits read the latch and input bits the pins, so
 * DDRB decides. PB4 and PB5 follow the fire buttons, PB6 and PB7 float high
 * (BBC Microcomputer User Guide, system VIA; b-em sysvia.c). */
static void test_system_port_b(void)
{
    bbc_machine_t *m = bbc_machine_create();
    via6522_t *v = &m->sysvia;
    joy_stick_t stick;

    bbc_machine_set_model(m, BBC_MODEL_B);
    m->system_rom_active = 1;
    v->orb = 0x05;
    v->ddrb = 0x0F;
    CHECK(bbc_via_read(m, v, 0, 0) == 0xF5);
    memset(&stick, 0, sizeof stick);
    stick.buttons = JOY_FIRE1;
    bbc_machine_set_stick(m, 0, &stick);
    CHECK(bbc_via_read(m, v, 0, 0) == 0xE5);
    v->orb = 0x00;
    v->ddrb = 0xFF; /* every pin an output: the latch only */
    CHECK(bbc_via_read(m, v, 0, 0) == 0x00);
    v->ddrb = 0xC0;
    v->orb = 0x80;
    CHECK(bbc_via_read(m, v, 0, 0) == 0xAF);
    bbc_machine_destroy(m);
}

static void key_event(bbc_machine_t *m, int ikn, int down)
{
    bbc_machine_key(m, ikn, down);
    m->cycles += 100000u;
    bbc_key_events_run(m);
}

/* BBC Microcomputer Advanced User Guide, keyboard: in autoscan the encoder
 * raises CA2 while a key is down (not SHIFT or CTRL, row 0); with scanning
 * off (addressable latch bit 3 low) CA2 reflects the column written to port
 * A, 0 to 9, through the 'any key in the column' line. */
static void test_keyboard_ca2(void)
{
    bbc_machine_t *m = bbc_machine_create();
    via6522_t *v = &m->sysvia;

    bbc_machine_set_model(m, BBC_MODEL_B);
    m->system_rom_active = 1;
    m->via_latch[3] = 1;                       /* autoscan */
    key_event(m, 0x00, 1);                     /* SHIFT */
    CHECK((v->ifr & 0x01u) == 0);
    key_event(m, 0x41, 1);                     /* A: row 4 column 1 */
    CHECK((v->ifr & 0x01u) != 0);
    v->ifr = 0;
    key_event(m, 0x41, 0);
    CHECK((v->ifr & 0x01u) == 0);              /* a release is no event */
    key_event(m, 0x00, 0);

    m->via_latch[3] = 0;                       /* manual scan */
    key_event(m, 0x41, 1);
    CHECK((v->ifr & 0x01u) == 0);
    bbc_via_write(m, v, 1, 0x02, 0);           /* column 2: empty */
    CHECK((v->ifr & 0x01u) == 0);
    bbc_via_write(m, v, 1, 0x01, 0);           /* column 1 holds A */
    CHECK((v->ifr & 0x01u) != 0);
    bbc_via_write(m, v, 1, 0x41, 0);
    CHECK(bbc_via_read(m, v, 1, 0) == 0xC1u);  /* bit 7: that key is down */
    bbc_via_write(m, v, 1, 0x51, 0);
    CHECK(bbc_via_read(m, v, 1, 0) == 0x51u);
    bbc_machine_destroy(m);
}

/* Three keys at the corners of a rectangle of the matrix make the fourth
 * read as down (MAME has no such model; this follows the physical matrix,
 * where a pressed key joins its row and column wires). SHIFT is separate. */
static void test_ghosting(void)
{
    bbc_machine_t *m = bbc_machine_create();

    bbc_machine_set_model(m, BBC_MODEL_B);
    m->system_rom_active = 1;
    m->via_latch[3] = 1;
    key_event(m, 0x41, 1);                      /* row 4 column 1 */
    key_event(m, 0x43, 1);                      /* row 4 column 3 */
    key_event(m, 0x52, 1);                      /* row 5 column 2 */
    CHECK(bbc_key_is_down(m, 0x41) && !bbc_key_is_down(m, 0x51));
    bbc_machine_set_key_ghosting(m, 1);
    key_event(m, 0x51, 0);
    CHECK(!bbc_key_is_down(m, 0x53));
    key_event(m, 0x51, 1);                      /* the real fourth corner */
    key_event(m, 0x51, 0);
    /* Corners (4,1) (4,3) (5,1): (5,3) ghosts. */
    key_event(m, 0x52, 0);
    key_event(m, 0x51, 1);
    CHECK(bbc_key_is_down(m, 0x53));
    CHECK(!bbc_key_is_down(m, 0x52));
    key_event(m, 0x51, 0);
    CHECK(!bbc_key_is_down(m, 0x53));
    key_event(m, 0x00, 1);                      /* SHIFT joins no rectangle */
    key_event(m, 0x41, 1);
    key_event(m, 0x43, 1);
    CHECK(!bbc_key_is_down(m, 0x01) && !bbc_key_is_down(m, 0x03));
    bbc_machine_set_key_ghosting(m, 0);
    key_event(m, 0x51, 1);
    CHECK(!bbc_key_is_down(m, 0x53));
    bbc_machine_destroy(m);
}

/* Master 128 SHEILA decode. Mirrors follow the Master Reference Manual
 * Part 1 memory map and b-em's master memory handler: VIAs repeat every 16
 * bytes in their 32 byte windows, ROMSEL and ACCCON every 4, the CRTC every 2. */
static void test_master_sheila(void)
{
    bbc_machine_t *m = bbc_machine_create();

    bbc_machine_set_model(m, BBC_MODEL_MASTER128);
    m->system_rom_active = 1;
    mem_write(m, 0xFE02, 0x0D);                 /* CRTC address mirror */
    CHECK(m->crtc_address == 0x0D && mem_read(m, 0xFE00) == 0x0D);
    mem_write(m, 0xFE31, 0x05);                 /* ROMSEL mirror */
    CHECK(m->romsel == 0x05 && mem_read(m, 0xFE32) == 0x05);
    mem_write(m, 0xFE30, 0x00);
    mem_write(m, 0xFE35, 0x01);                 /* ACCCON mirror */
    CHECK(m->acccon == 0x01 && mem_read(m, 0xFE37) == 0x01);
    mem_write(m, 0xFE34, 0x00);
    mem_write(m, 0xFE52, 0xFF);                 /* system VIA DDRB, 2nd mirror */
    CHECK(m->sysvia.ddrb == 0xFF);
    mem_write(m, 0xFE72, 0xF0);                 /* user VIA DDRB mirror */
    CHECK(m->uservia.ddrb == 0xF0);
    CHECK(mem_read(m, 0xFE60 + 0x12) == mem_read(m, 0xFE62));
    CHECK(mem_read(m, 0xFE80) == 0xFF);         /* no FDC at &FE80 */
    CHECK(mem_read(m, 0xFEC0) == 0xFF);
    bbc_machine_destroy(m);
}

/* ACCCON bit 6 (TST) shows the MOS ROM in &FC00-&FEFF; bit 5 (IFJ) moves
 * FRED and JIM to the cartridge side, where an empty slot floats high. */
static void test_master_tst_ifj(void)
{
    bbc_machine_t *m = bbc_machine_create();
    uint16_t a;

    bbc_machine_set_model(m, BBC_MODEL_MASTER128);
    m->system_rom_active = 1;
    for (a = 0xFC00; a < 0xFF00; a++)
    {
        m->system_rom[a - 0xC000u] = (uint8_t)(a ^ 0x5A);
    }
    mem_write(m, 0xFE34, 0x40);
    CHECK(mem_read(m, 0xFC10) == (uint8_t)(0xFC10 ^ 0x5A));
    CHECK(mem_read(m, 0xFE40) == (uint8_t)(0xFE40 ^ 0x5A));
    CHECK(bbc_machine_peek_memory(m, 0xFEF0) == (uint8_t)(0xFEF0 ^ 0x5A));
    CHECK(bbc_machine_peek_memory(m, 0xFD00) == (uint8_t)(0xFD00 ^ 0x5A));
    mem_write(m, 0xFE34, 0x00);
    CHECK(mem_read(m, 0xFE40) != (uint8_t)(0xFE40 ^ 0x5A));
    mem_write(m, 0xFE34, 0x20);
    CHECK(mem_read(m, 0xFC10) == 0xFF && mem_read(m, 0xFD10) == 0xFF);
    bbc_machine_destroy(m);
}

int main(void)
{
    test_master_sheila();
    test_master_tst_ifj();
    test_ghosting();
    test_keyboard_ca2();
    test_system_port_b();
    test_rtc();
    test_rtc_api();
    if (failures != 0)
    {
        printf("bbc chip test: %d failure(s)\n", failures);
        return 1;
    }
    printf("bbc chip test: ok\n");
    return 0;
}
