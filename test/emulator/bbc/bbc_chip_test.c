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
 * set in BCD as MOS 3.20 expects, register C clears on a read and drives the
 * IRQ line. */
static void test_rtc(void)
{
    bbc_machine_t *m = bbc_machine_create();

    bbc_machine_set_model(m, BBC_MODEL_MASTER128);
    bbc_rtc_set_time(m, 24, 12, 31, 23, 59, 58);
    CHECK(rtc_get(m, 0) == 0x58);
    m->cycles += 2u * BBC_RTC_CYCLES_PER_SECOND;
    CHECK(rtc_get(m, 0) == 0 && rtc_get(m, 2) == 0 && rtc_get(m, 4) == 0);
    CHECK(rtc_get(m, 9) == 0x25 && rtc_get(m, 8) == 1 && rtc_get(m, 7) == 1);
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

/* ACR bit 1 latches IRB on a CB1 edge from the pins; the system VIA's
 * pins are the fire buttons (R6522 datasheet, input latching). */
static void test_system_latching(void)
{
    bbc_machine_t *m = bbc_machine_create();
    via6522_t *v = &m->sysvia;
    joy_stick_t stick;

    bbc_machine_set_model(m, BBC_MODEL_B);
    m->system_rom_active = 1;
    v->ddrb = 0x0F;
    v->acr = 0x02;
    v->pcr = 0x00;
    memset(&stick, 0, sizeof stick);
    stick.buttons = JOY_FIRE1;
    bbc_machine_set_stick(m, 0, &stick);
    via6522_set_cb1(v, 1);
    via6522_set_cb1(v, 0);                      /* falling edge: latch */
    stick.buttons = 0;
    bbc_machine_set_stick(m, 0, &stick);
    CHECK((bbc_via_read(m, v, 0, 0) & 0x10u) == 0);   /* latched, not live */
    v->acr = 0x00;
    CHECK((bbc_via_read(m, v, 0, 0) & 0x10u) != 0);
    bbc_machine_destroy(m);
}

/* PB6 as an input shows the level T2 counts (R6522 datasheet, PB6). */
static void test_user_pb6(void)
{
    bbc_machine_t *m = bbc_machine_create();

    bbc_machine_set_model(m, BBC_MODEL_B);
    CHECK((bbc_via_read(m, &m->uservia, 0, 1) & 0x40u) != 0);
    bbc_machine_via_pin(m, BBC_VIA_PIN_PB6, 0);
    CHECK((bbc_via_read(m, &m->uservia, 0, 1) & 0x40u) == 0);
    m->uservia.ddrb = 0x40;                     /* output: the latch */
    m->uservia.orb = 0x40;
    CHECK((bbc_via_read(m, &m->uservia, 0, 1) & 0x40u) != 0);
    bbc_machine_destroy(m);
}

/* Seconds since 1970 to the clock; the day clamps to the month. */
static void test_rtc_unix(void)
{
    static const struct
    {
        uint64_t secs;
        unsigned f[6];
    } rows[] = {
        {946684800u, {2000, 1, 1, 0, 0, 0}},
        {1709210096u, {2024, 2, 29, 12, 34, 56}},
        {4102444799u, {2099, 12, 31, 23, 59, 59}},
    };
    bbc_machine_t *m = bbc_machine_create();
    unsigned g[6], f[6] = {2025, 2, 31, 0, 0, 0};

    bbc_machine_set_model(m, BBC_MODEL_MASTER128);
    for (unsigned i = 0; i < sizeof rows / sizeof rows[0]; i++)
    {
        CHECK(bbc_machine_rtc_set_unix(m, rows[i].secs) == 0);
        CHECK(bbc_machine_rtc_get(m, g) == 0 &&
              memcmp(g, rows[i].f, sizeof g) == 0);
    }
    CHECK(bbc_machine_rtc_set_unix(m, 946684799u) == -1);
    CHECK(bbc_machine_rtc_set(m, f) == 0);
    CHECK(bbc_machine_rtc_get(m, g) == 0 && g[1] == 2 && g[2] == 28);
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
 * read as down (no reference emulator is followed: this models the
 * physical matrix, where a pressed key joins its row and column wires). SHIFT is separate. */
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

/* MC6850 datasheet, control and status registers. Frame formats: 000 and
 * 001 are 7 bits with even and odd parity and 2 stop bits, 010 and 011 the
 * same with one, 100 and 101 are 8 bits without parity, 110 and 111 are 8
 * bits with even and odd parity. */
static void test_acia_errors(void)
{
    static const struct
    {
        unsigned format, shift;
        int stop;
        uint8_t errors;
    } rows[] = {
        { 2, 0x00, 1, 0 },                          /* 7E1, zero ones */
        { 2, 0x7F, 1, ACIA_ST_PE },                 /* seven ones */
        { 2, 0x41, 1, 0 },                          /* two ones, parity 0 */
        { 2, 0x01, 1, ACIA_ST_PE },                 /* one one, parity 0 */
        { 2, 0x81, 1, 0 },                          /* one one, parity 1 */
        { 3, 0x01, 1, 0 },                          /* odd: one one is ok */
        { 3, 0x03, 1, ACIA_ST_PE },
        { 5, 0xFF, 1, 0 },                          /* 8N1: no parity */
        { 4, 0x00, 0, ACIA_ST_FE },                 /* 8N2, stop low */
        { 6, 0x101, 1, 0 },                         /* 8E1 */
        { 6, 0x001, 1, ACIA_ST_PE },
        { 7, 0x001, 0, ACIA_ST_FE },                /* 8O1: odd, stop low */
        { 2, 0x01, 0, ACIA_ST_PE | ACIA_ST_FE },
    };
    unsigned i;
    bbc_machine_t *m = bbc_machine_create();

    for (i = 0; i < sizeof rows / sizeof rows[0]; i++)
    {
        CHECK(bbc_acia_frame_errors(rows[i].format, rows[i].shift,
                                    rows[i].stop) == rows[i].errors);
    }

    /* Errors stay with the character until RDR is read; a second frame
     * with RDR full is an overrun and is lost, the first character
     * staying in RDR (MC6850 datasheet, status register, bit 5). */
    bbc_machine_set_model(m, BBC_MODEL_B);
    m->acia_control = 0x15;
    bbc_acia_receive_frame(m, 0x41, ACIA_ST_PE);
    CHECK((bbc_acia_read(m, 0xFE08) & 0x41u) == 0x41u);
    bbc_acia_receive_frame(m, 0x42, 0);
    CHECK((bbc_acia_read(m, 0xFE08) & 0x20u) != 0);
    CHECK(bbc_acia_read(m, 0xFE09) == 0x41);
    CHECK((bbc_acia_read(m, 0xFE08) & 0x71u) == 0);
    bbc_acia_receive_frame(m, 0x43, ACIA_ST_FE);
    CHECK((bbc_acia_read(m, 0xFE08) & 0x11u) == 0x11u);
    bbc_acia_read(m, 0xFE09);
    bbc_acia_receive_frame(m, 0x44, 0);
    CHECK((bbc_acia_read(m, 0xFE08) & 0x51u) == 0x01u); /* stale FE gone */
    bbc_machine_destroy(m);
}

/* Serial ULA (&FE10, write only): bits 2-0 transmit and bits 5-3 receive
 * baud, bit 6 selects RS423 (clear: cassette), bit 7 the cassette motor
 * (BBC Microcomputer Advanced User Guide, serial ULA). Only the selected
 * source feeds the ACIA, and a frame lasts one bit time per bit. */
static void test_serial_ula(void)
{
    bbc_machine_t *m = bbc_machine_create();
    const uint8_t byte = 0x5A;
    size_t n;

    bbc_machine_set_model(m, BBC_MODEL_B);
    m->system_rom_active = 1;
    bbc_acia_write(m, 0xFE08, 0x02);            /* master reset */
    bbc_acia_write(m, 0xFE08, 0x16);            /* /64, 8N1 */
    bbc_ula_write(m, 0x40 | (4u << 3));         /* RS423, receive 9600 */
    m->cycles = 1000;
    bbc_machine_serial_rx(m, &byte, 1);
    m->cycles += 2000;                          /* frame is 2083 cycles */
    bbc_serial_rx_run(m);
    CHECK((bbc_acia_read(m, 0xFE08) & 1u) == 0);
    m->cycles += 100;
    bbc_serial_rx_run(m);
    CHECK((bbc_acia_read(m, 0xFE08) & 1u) != 0);
    CHECK(bbc_acia_read(m, 0xFE09) == byte);

    /* 75 baud takes 128 times as long. */
    bbc_ula_write(m, 0x40 | (7u << 3));
    bbc_machine_serial_rx(m, &byte, 1);
    m->cycles += 100000;
    bbc_serial_rx_run(m);
    CHECK((bbc_acia_read(m, 0xFE08) & 1u) == 0);
    m->cycles += 2000000u * 10u / 75u;
    bbc_serial_rx_run(m);
    CHECK((bbc_acia_read(m, 0xFE08) & 1u) != 0);
    bbc_acia_read(m, 0xFE09);

    /* With the cassette selected the queue is held, however late. */
    bbc_ula_write(m, 4u << 3);
    bbc_machine_serial_rx(m, &byte, 1);
    m->cycles += 1000000;
    bbc_serial_rx_run(m);
    CHECK((bbc_acia_read(m, 0xFE08) & 1u) == 0);
    bbc_ula_write(m, 0x40 | (4u << 3));
    bbc_serial_rx_run(m);
    CHECK((bbc_acia_read(m, 0xFE08) & 1u) != 0);
    bbc_acia_read(m, 0xFE09);

    /* Transmit data leaves by RS423 only when it is selected and CTS is up. */
    bbc_machine_set_serial_line(m, BBC_SERIAL_LINE_CTS, 1);
    bbc_acia_write(m, 0xFE09, 0x31);
    bbc_machine_serial_tx(m, &n);
    CHECK(n == 1);
    bbc_ula_write(m, 0x00);
    bbc_acia_write(m, 0xFE09, 0x32);
    bbc_machine_serial_tx(m, &n);
    CHECK(n == 1);
    CHECK(m->acia_pending == 1);                /* waits for the tape */
    bbc_machine_destroy(m);
}

/* B+ shadow RAM (Acorn B+ Guide, &FE34 bit 7): data accesses to
 * &3000-&7FFF reach the shadow screen only while the code runs in the MOS
 * VDU routines at &C000-&DFFF or in paged RAM at &A000-&AFFF (ROMSEL bit 7
 * set). The same rule as b-em's B+ handler. */
static void test_bplus_shadow(void)
{
    bbc_machine_t *m = bbc_machine_create();

    bbc_machine_set_model(m, BBC_MODEL_BPLUS);
    m->system_rom_active = 1;
    mem_write(m, 0xFE34, 0x80);
    m->prev_fetch_hazel = 0;
    m->prev_fetch_paged = 0;
    mem_write(m, 0x3000, 0x11);                 /* user code: main RAM */
    CHECK(m->base[0x3000] == 0x11 && m->lynne[0] != 0x11);
    m->prev_fetch_hazel = 1;                    /* MOS VDU code */
    mem_write(m, 0x3000, 0x22);
    CHECK(m->lynne[0] == 0x22 && m->base[0x3000] == 0x11);
    CHECK(mem_read(m, 0x3000) == 0x22);
    mem_write(m, 0x8000, 0x00);
    mem_write(m, 0x7FFF, 0x33);
    CHECK(m->lynne[0x4FFF] == 0x33);
    m->prev_fetch_hazel = 0;
    m->prev_fetch_paged = 1;                    /* paged RAM, ROMSEL bit 7 clear */
    mem_write(m, 0x3001, 0x44);
    CHECK(m->base[0x3001] == 0x44);
    m->romsel = 0x80;
    mem_write(m, 0x3001, 0x55);
    CHECK(m->lynne[1] == 0x55 && m->base[0x3001] == 0x44);
    mem_write(m, 0xFE34, 0x00);                 /* shadow off */
    mem_write(m, 0x3001, 0x66);
    CHECK(m->base[0x3001] == 0x66);
    bbc_machine_destroy(m);
}

/* Master Reference Manual Part 1, ACCCON bit 4 (ITU): the internal Tube
 * answers with it set, the external one with it clear; the Model B has only
 * the external. */
static void test_tube_select(void)
{
    bbc_machine_t *m = bbc_machine_create();
    tube_t *fake = (tube_t *)(uintptr_t)0x10; /* never dereferenced here */

    bbc_machine_set_model(m, BBC_MODEL_MASTER128);
    m->tube = fake;
    m->tube_internal = 0;
    m->acccon = 0x00;
    CHECK(bbc_tube_visible(m));
    m->acccon = 0x10;
    CHECK(!bbc_tube_visible(m));
    m->tube_internal = 1;
    CHECK(bbc_tube_visible(m));
    m->acccon = 0x00;
    CHECK(!bbc_tube_visible(m));
    m->tube = NULL;
    bbc_machine_set_model(m, BBC_MODEL_B);
    bbc_machine_destroy(m);
}

/* BREAK leaves the system VIA as it is (the MOS reads its IER to tell a warm
 * start from power-on) and clears the user VIA; power-on clears both. */
static void test_break_vias(void)
{
    bbc_machine_t *m = bbc_machine_create();

    bbc_machine_set_model(m, BBC_MODEL_B);
    m->sysvia.ier = 0x7Fu;
    m->uservia.ier = 0x18u;
    bbc_machine_reset(m, BBC_MACHINE_RESET_BREAK);
    CHECK(m->sysvia.ier == 0x7Fu);
    CHECK(m->uservia.ier == 0u);
    bbc_machine_reset(m, BBC_MACHINE_RESET_COLD);
    CHECK(m->sysvia.ier == 0u);
    bbc_machine_destroy(m);
}

/* The red keys by name, numbered as the keyboard matrix has them. */
static void test_function_key_names(void)
{
    static const int ikn[10] = {0x20, 0x71, 0x72, 0x73, 0x14,
                                0x74, 0x75, 0x16, 0x76, 0x77};
    char name[4] = "f0";

    for (int i = 0; i < 10; i++)
    {
        name[1] = (char)('0' + i);
        CHECK(bbc_machine_key_number(name) == ikn[i]);
    }
    CHECK(bbc_machine_key_number("f10") == 0x20);
    CHECK(bbc_machine_key_number("f11") == -1);
    CHECK(bbc_machine_key_number("f1x") == -1);
    CHECK(bbc_machine_key_number("f") != 0x20);
}

int main(void)
{
    test_function_key_names();
    test_tube_select();
    test_serial_ula();
    test_bplus_shadow();
    test_acia_errors();
    test_master_sheila();
    test_master_tst_ifj();
    test_ghosting();
    test_keyboard_ca2();
    test_system_port_b();
    test_rtc();
    test_rtc_api();
    test_rtc_unix();
    test_system_latching();
    test_user_pb6();
    test_break_vias();
    if (failures != 0)
    {
        printf("bbc chip test: %d failure(s)\n", failures);
        return 1;
    }
    printf("bbc chip test: ok\n");
    return 0;
}
