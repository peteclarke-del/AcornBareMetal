#include "via6522.h"

#include <stddef.h>
#include <stdio.h>
#include <string.h>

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

enum { DDRB = 2, T1CL = 4, T1CH = 5, T1LL = 6, T1LH = 7, T2CL = 8, T2CH = 9, SR = 10,
       ACR = 11, PCR = 12, IFR = 13, IER = 14 };

static int hooks;

static void count_wires(void *ctx)
{
    (void)ctx;
    hooks++;
}

static void fresh(via6522_t *v)
{
    memset(v, 0, sizeof(*v));
    via6522_reset(v);
    v->cb1_ext = 1;
}

static void run(via6522_t *v, int n)
{
    while (n-- > 0)
    {
        via6522_tick(v);
    }
}

static void test_t1(void)
{
    via6522_t v;

    fresh(&v);
    via6522_write(&v, IER, 0xC0);
    via6522_write(&v, T1CL, 5);
    via6522_write(&v, T1CH, 0);
    /* The flag rises on the underflow, N + 1 cycles after the load. */
    run(&v, 5);
    CHECK(via6522_irq(&v) == 0);
    run(&v, 1);
    CHECK(via6522_irq(&v) == 1);
    CHECK(via6522_read(&v, IFR, 1) == 0xC0);
    /* One shot: stopped, and a read of T1 low clears the flag. */
    CHECK(v.t1_running == 0);
    CHECK(via6522_read(&v, T1CL, 0) == 0xFF && via6522_irq(&v) == 1);
    /* The counter runs on past the timeout. */
    run(&v, 1);
    CHECK(via6522_read(&v, T1CL, 0) == 0xFE);
    via6522_read(&v, T1CL, 1);
    CHECK(via6522_irq(&v) == 0);
    /* Free run reloads from the latch. */
    via6522_write(&v, ACR, 0x40);
    via6522_write(&v, T1CL, 3);
    via6522_write(&v, T1CH, 0);
    run(&v, 3);
    CHECK((v.ifr & 0x40u) == 0);
    run(&v, 1);
    CHECK((v.ifr & 0x40u) != 0 && v.t1_counter == 0xFFFF && v.t1_running == 1);
    run(&v, 1);
    CHECK(v.t1_counter == 3);
    /* The period is N + 2. */
    via6522_write(&v, IFR, 0x40);
    run(&v, 3);
    CHECK((v.ifr & 0x40u) == 0);
    run(&v, 1);
    CHECK((v.ifr & 0x40u) != 0);
    via6522_write(&v, ACR, 0);
    CHECK(v.t1_running == 0);
}

static void test_t2_and_ier(void)
{
    via6522_t v;

    fresh(&v);
    via6522_write(&v, IER, 0xA0);
    CHECK(via6522_read(&v, IER, 1) == 0xA0);
    via6522_write(&v, IER, 0x20);
    CHECK(via6522_read(&v, IER, 1) == 0x80);
    via6522_write(&v, IER, 0xA0);
    via6522_write(&v, T2CL, 2);
    via6522_write(&v, T2CH, 0);
    run(&v, 2);
    CHECK(via6522_irq(&v) == 0);
    run(&v, 1);
    CHECK((via6522_read(&v, IFR, 1) & 0xA0u) == 0xA0u);
    via6522_write(&v, IFR, 0x20);
    CHECK(via6522_irq(&v) == 0);
    /* With PB6 counting selected the timer holds still. */
    via6522_write(&v, ACR, 0x20);
    via6522_write(&v, T2CL, 9);
    via6522_write(&v, T2CH, 0);
    run(&v, 5);
    CHECK(v.t2_counter == 9);
}

static void test_cb1_wire(void)
{
    via6522_t v;

    fresh(&v);
    v.pb1_is_clock = 1;
    CHECK(via6522_cb1_level(&v) == 1);
    via6522_write(&v, DDRB, 0x02);
    CHECK(via6522_cb1_level(&v) == 0);
    v.orb = 0x02;
    CHECK(via6522_cb1_level(&v) == 1);
    v.pb1_is_clock = 0;
    v.orb = 0;
    CHECK(via6522_cb1_level(&v) == 1);        /* the external level */
}

static void test_sr_internal_clock(void)
{
    via6522_t v;
    int rises = 0;
    int last = 1;
    int i;

    fresh(&v);
    v.wires = count_wires;
    hooks = 0;
    via6522_write(&v, ACR, 0x18);              /* shift out under the system clock */
    via6522_write(&v, SR, 0xA5);
    CHECK(v.sr_run == 1);
    for (i = 0; i < 32; i++)
    {
        int level;

        via6522_tick(&v);
        level = via6522_cb1_level(&v);
        rises += last == 0 && level == 1;
        last = level;
    }
    CHECK(rises == 8);
    CHECK((v.ifr & 0x04u) != 0);
    CHECK(v.sr_run == 0);
    CHECK(hooks > 0);
    /* Reading SR clears the flag and starts again. */
    via6522_read(&v, SR, 1);
    CHECK((v.ifr & 0x04u) == 0 && v.sr_run == 1);
}

static void test_sr_external_clock(void)
{
    via6522_t v;

    fresh(&v);
    via6522_write(&v, ACR, 0x0C);              /* shift in on CB1 */
    via6522_read(&v, SR, 1);
    v.cb2_ext = 1;
    v.cb1_ext = 0;
    via6522_wire_update(&v);
    v.cb1_ext = 1;
    via6522_wire_update(&v);
    CHECK(v.sr == 1 && v.sr_count == 7);
    /* PCR bit 4 clear: the falling edge flagged the CB1 interrupt. */
    CHECK((v.ifr & 0x10u) != 0);
}

static void test_cb2_edge(void)
{
    via6522_t v;

    fresh(&v);
    v.cb2_ext = 1;
    via6522_set_cb2(&v, 0);
    CHECK((v.ifr & 0x08u) != 0);               /* falling edge, PCR mode 0 */
    v.ifr = 0;
    via6522_write(&v, PCR, 0x40);              /* mode 2: rising edge */
    via6522_set_cb2(&v, 1);
    CHECK((v.ifr & 0x08u) != 0);
    v.ifr = 0;
    v.pcr = 0x20;                              /* mode 1: independent, falling */
    via6522_set_cb2(&v, 0);
    CHECK((v.ifr & 0x08u) != 0);
}

static void test_cb1_edge(void)
{
    via6522_t v;

    fresh(&v);
    via6522_set_cb1(&v, 1);
    CHECK((v.ifr & 0x10u) == 0);               /* rising, PCR selects falling */
    via6522_set_cb1(&v, 0);
    CHECK((v.ifr & 0x10u) != 0);
    v.ifr = 0;
    via6522_write(&v, PCR, 0x10);              /* rising edge */
    via6522_set_cb1(&v, 0);
    CHECK((v.ifr & 0x10u) == 0);               /* no change, no edge */
    via6522_set_cb1(&v, 1);
    CHECK((v.ifr & 0x10u) != 0);
}

/* Rockwell R6522 datasheet, register summary: a write to T1C-H or T1L-H
 * clears the T1 flag; a write to T1C-L or T1L-L does not. */
static void test_t1_flag_clears(void)
{
    static const struct { unsigned reg; int clears; } rows[] = {
        { T1CL, 0 }, { T1LL, 0 }, { T1LH, 1 }, { T1CH, 1 }
    };
    size_t i;

    for (i = 0; i < sizeof(rows) / sizeof(rows[0]); i++)
    {
        via6522_t v;

        fresh(&v);
        v.ifr = 0x40u;
        via6522_write(&v, rows[i].reg, 0x12);
        CHECK(((v.ifr & 0x40u) == 0u) == (rows[i].clears != 0));
    }
}

/* Rockwell R6522 datasheet, ACR bit 7 and the T1 PB7 output: a T1C-H write
 * drives PB7 low; one-shot raises it at the underflow; free run toggles it
 * at every underflow. b-em via.c does the same. */
static void test_pb7(void)
{
    via6522_t v;

    fresh(&v);
    CHECK(via6522_pb7_merge(&v, 0x7Fu) == 0x7Fu); /* ACR7 clear: pins pass */
    via6522_write(&v, ACR, 0x80);
    via6522_write(&v, T1CL, 3);
    via6522_write(&v, T1CH, 0);
    CHECK(via6522_pb7_merge(&v, 0xFFu) == 0x7Fu);
    run(&v, 4);
    CHECK(via6522_pb7_merge(&v, 0x00u) == 0x80u);
    run(&v, 100);
    CHECK(via6522_pb7_merge(&v, 0x00u) == 0x80u); /* one shot stays high */

    fresh(&v);
    via6522_write(&v, ACR, 0xC0);
    via6522_write(&v, T1CL, 3);
    via6522_write(&v, T1CH, 0);
    CHECK(v.pb7_out == 0);
    run(&v, 4);
    CHECK(v.pb7_out == 1);
    run(&v, 5); /* period N + 2 */
    CHECK(v.pb7_out == 0);
    run(&v, 5);
    CHECK(v.pb7_out == 1);
}

/* Rockwell R6522 datasheet, ACR bit 5: T2 counts falling edges on PB6 and
 * flags once when the count passes zero; b-em via.c counts the same way. */
static void test_t2_pulse_count(void)
{
    via6522_t v;
    int i;

    fresh(&v);
    via6522_write(&v, ACR, 0x20);
    via6522_write(&v, T2CL, 2);
    via6522_write(&v, T2CH, 0);
    run(&v, 50);
    CHECK(v.t2_counter == 2 && (v.ifr & 0x20u) == 0); /* the clock does not count */
    via6522_set_pb6(&v, 0);
    via6522_set_pb6(&v, 1); /* rising edge counts nothing */
    via6522_set_pb6(&v, 0);
    CHECK(v.t2_counter == 0 && (v.ifr & 0x20u) == 0);
    via6522_set_pb6(&v, 1);
    via6522_set_pb6(&v, 0);
    CHECK((v.ifr & 0x20u) != 0 && v.t2_running == 0);
    v.ifr = 0;
    for (i = 0; i < 3; i++)
    {
        via6522_set_pb6(&v, 1);
        via6522_set_pb6(&v, 0);
    }
    CHECK((v.ifr & 0x20u) == 0); /* flags once per load */

    fresh(&v);
    via6522_write(&v, T2CL, 9); /* timed mode ignores PB6 */
    via6522_write(&v, T2CH, 0);
    via6522_set_pb6(&v, 0);
    CHECK(v.t2_counter == 9);
}

static uint8_t fake_pins_a, fake_pins_b;

static uint8_t pins_cb(void *ctx, int port_b)
{
    (void)ctx;
    return port_b != 0 ? fake_pins_b : fake_pins_a;
}

/* Rockwell R6522 datasheet, ACR bits 0 and 1: the active CA1 or CB1 edge
 * latches the port input, and reads return the latch until the next edge.
 * PCR bit 0 and bit 4 select the active edge. */
static void test_input_latch(void)
{
    via6522_t v;

    fresh(&v);
    v.pins = pins_cb;
    v.ca1_in = 1;
    fake_pins_a = 0x11;
    CHECK(via6522_port_a_latched(&v, 0x22) == 0x22);   /* ACR0 clear: live */
    via6522_write(&v, ACR, 0x01);
    via6522_set_ca1(&v, 0);                            /* falling: active */
    CHECK((v.ifr & 0x02u) != 0);
    fake_pins_a = 0x33;
    CHECK(via6522_port_a_latched(&v, 0x33) == 0x11);
    via6522_set_ca1(&v, 1);                            /* rising: ignored */
    CHECK(via6522_port_a_latched(&v, 0x33) == 0x11);
    via6522_write(&v, PCR, 0x01);
    via6522_set_ca1(&v, 0);
    via6522_set_ca1(&v, 1);                            /* rising now active */
    CHECK(via6522_port_a_latched(&v, 0x44) == 0x33);

    fresh(&v);
    v.pins = pins_cb;
    via6522_write(&v, ACR, 0x02);
    via6522_write(&v, DDRB, 0xF0);
    fake_pins_b = 0xA5;
    via6522_set_cb1(&v, 0);                            /* falling: active */
    fake_pins_b = 0xFF;
    /* Output bits read the register, input bits the latch. */
    CHECK(via6522_port_b_latched(&v, 0x5F) == 0x55);
}

/* CA2 as an input follows the PCR edge select like CB2. */
static void test_ca2_edge(void)
{
    static const struct { uint8_t pcr; int level; int flag; } rows[] = {
        { 0x00, 0, 1 }, { 0x02, 0, 1 }, { 0x04, 0, 0 }, { 0x06, 0, 0 },
        { 0x00, 1, 0 }, { 0x04, 1, 1 }, { 0x06, 1, 1 }, { 0x08, 0, 0 },
    };
    size_t i;

    for (i = 0; i < sizeof(rows) / sizeof(rows[0]); i++)
    {
        via6522_t v;

        fresh(&v);
        /* Start from the level that makes the row an edge. */
        v.ca2_in = (uint8_t)(rows[i].level == 0);
        v.pcr = rows[i].pcr;
        via6522_set_ca2(&v, rows[i].level);
        CHECK(((v.ifr & 0x01u) != 0u) == (rows[i].flag != 0));
    }
}

/* R6522 datasheet, ORA/ORB access and PCR: reading or writing ORA clears the
 * CA1 flag and the CA2 flag, except that independent modes (PCR 001, 011)
 * leave CA2 alone; ORB does the same for CB1 and CB2. */
static void test_flag_clears(void)
{
    static const struct { uint8_t pcr; uint8_t left_a, left_b; } rows[] = {
        { 0x00, 0x00, 0x00 }, { 0x02, 0x01, 0x00 }, { 0x06, 0x01, 0x00 },
        { 0x04, 0x00, 0x00 }, { 0x20, 0x00, 0x08 }, { 0x60, 0x00, 0x08 },
        { 0x40, 0x00, 0x00 },
    };
    size_t i;

    for (i = 0; i < sizeof(rows) / sizeof(rows[0]); i++)
    {
        via6522_t v;

        fresh(&v);
        v.pcr = rows[i].pcr;
        v.ifr = 0x1B;
        via6522_port_a_access(&v, 1);
        CHECK((v.ifr & 0x03u) == rows[i].left_a);
        CHECK((v.ifr & 0x18u) == 0x18u);
        via6522_port_b_access(&v, 0);
        CHECK((v.ifr & 0x18u) == rows[i].left_b);
    }
}

/* CA2 output modes: 100 goes low on an ORA access and high on the CA1 edge;
 * 101 is low for one cycle; 110 and 111 hold low and high. Likewise CB2 on
 * an ORB write. */
static void test_handshake(void)
{
    via6522_t v;

    fresh(&v);
    via6522_write(&v, PCR, 0x08);
    CHECK(via6522_ca2_level(&v) == 1);
    via6522_port_a_access(&v, 0);
    CHECK(via6522_ca2_level(&v) == 1);   /* register F: no handshake */
    via6522_port_a_access(&v, 1);
    CHECK(via6522_ca2_level(&v) == 0);
    run(&v, 20);
    CHECK(via6522_ca2_level(&v) == 0);
    via6522_set_ca1(&v, 1);              /* PCR bit 0 clear: falling edge */
    CHECK(via6522_ca2_level(&v) == 0);
    via6522_set_ca1(&v, 0);
    CHECK(via6522_ca2_level(&v) == 1);

    via6522_write(&v, PCR, 0x0A);
    via6522_port_a_access(&v, 1);
    CHECK(via6522_ca2_level(&v) == 0);
    run(&v, 1);
    CHECK(via6522_ca2_level(&v) == 1);

    via6522_write(&v, PCR, 0x0C);
    CHECK(via6522_ca2_level(&v) == 0);
    via6522_write(&v, PCR, 0x0E);
    CHECK(via6522_ca2_level(&v) == 1);

    fresh(&v);
    via6522_write(&v, PCR, 0x80);
    via6522_port_b_access(&v, 0);
    CHECK(via6522_cb2_level(&v) == 1);   /* a read does not start CB2 */
    via6522_port_b_access(&v, 1);
    CHECK(via6522_cb2_level(&v) == 0);
    via6522_set_cb1(&v, 1);
    via6522_set_cb1(&v, 0);              /* CB1 falling edge ends it */
    CHECK(via6522_cb2_level(&v) == 1);
    via6522_write(&v, PCR, 0xA0);
    via6522_port_b_access(&v, 1);
    CHECK(via6522_cb2_level(&v) == 0);
    run(&v, 1);
    CHECK(via6522_cb2_level(&v) == 1);
    via6522_write(&v, PCR, 0xC0);
    CHECK(via6522_cb2_level(&v) == 0);
}

int main(void)
{
    test_flag_clears();
    test_handshake();
    test_input_latch();
    test_ca2_edge();
    test_t2_pulse_count();
    test_pb7();
    test_t1();
    test_t1_flag_clears();
    test_t2_and_ier();
    test_cb1_wire();
    test_sr_internal_clock();
    test_sr_external_clock();
    test_cb2_edge();
    test_cb1_edge();
    if (failures != 0)
    {
        printf("via6522 test: %d failure(s)\n", failures);
        return 1;
    }
    printf("via6522 test: ok\n");
    return 0;
}
