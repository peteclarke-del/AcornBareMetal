#include "../../../src/emulator/bbc/bbc_machine.c"

#include <stdio.h>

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

enum
{
    ORB = 0x0,
    DDRB = 0x2,
    SR = 0xA,
    ACR = 0xB,
    IFR = 0xD
};

typedef struct
{
    int calls;
    uint8_t pb;
    int clk;
    int cb2;
    int rises;
    uint8_t pins;
    /* Level the stub puts on CB2 after each falling clock edge. */
    uint8_t bits;
    int bit_pos;
    int drive;
    bbc_machine_t *m;
} stub_t;

static void stub_lines(void *ctx, uint8_t pb, int clk, int cb2)
{
    stub_t *s = (stub_t *)ctx;
    int fell = s->clk != 0 && clk == 0;

    s->calls++;
    s->pb = pb;
    s->rises += s->clk == 0 && clk != 0;
    s->clk = clk;
    s->cb2 = cb2;
    if (fell && s->drive != 0)
    {
        bbc_machine_via_pin(s->m, BBC_VIA_PIN_CB2,
                            (s->bits >> (7 - (s->bit_pos++ & 7))) & 1);
    }
}

static uint8_t stub_pins(void *ctx)
{
    return ((stub_t *)ctx)->pins;
}

static uint8_t rd(bbc_machine_t *m, uint8_t reg)
{
    return bbc_via_read(m, &m->uservia, reg, 1);
}

static void wr(bbc_machine_t *m, uint8_t reg, uint8_t v)
{
    bbc_via_write(m, &m->uservia, reg, v, 1);
}

static void via_cycles(bbc_machine_t *m, int n)
{
    int i;

    for (i = 0; i < n * 2; i++)
    {
        machine_tick(m, 1);
    }
}

static bbc_machine_t *fresh(stub_t *s)
{
    bbc_machine_t *m = bbc_machine_create();
    bbc_user_port_t dev;

    memset(s, 0, sizeof(*s));
    s->pins = 0xFFu;
    s->m = m;
    dev.ctx = s;
    dev.lines = stub_lines;
    dev.port_b_in = stub_pins;
    bbc_machine_set_user_port(m, &dev);
    return m;
}

static void test_mode0(void)
{
    stub_t s;
    bbc_machine_t *m = fresh(&s);
    int i;

    s.drive = 1;
    wr(m, DDRB, 0x03);
    wr(m, ORB, 3);
    s.rises = 0;
    s.bits = 0xA5u;
    for (i = 0; i < 8; i++)
    {
        wr(m, ORB, 1);
        wr(m, ORB, 3);
    }
    CHECK(rd(m, SR) == 0xA5u);
    CHECK((rd(m, IFR) & 0x04u) == 0);
    CHECK(s.rises == 8);
    /* One more bit shifts the register left with the new CB2 bit in. */
    s.bits = 0xFFu;
    s.bit_pos = 0;
    wr(m, ORB, 1);
    wr(m, ORB, 3);
    CHECK(rd(m, SR) == 0x4Bu);
    CHECK((rd(m, IFR) & 0x04u) == 0);
    bbc_machine_destroy(m);
}

static void test_mode2(void)
{
    stub_t s;
    bbc_machine_t *m = fresh(&s);

    s.drive = 1;
    s.bits = 0x96u;
    wr(m, DDRB, 0x01);
    wr(m, ACR, 0x08);
    CHECK(s.clk == 1);
    s.rises = 0;
    CHECK(rd(m, SR) == 0);
    /* 8 bits at 2 VIA cycles each: not done at 15, done at 16. */
    via_cycles(m, 15);
    CHECK((rd(m, IFR) & 0x04u) == 0);
    via_cycles(m, 1);
    CHECK((rd(m, IFR) & 0x04u) != 0);
    CHECK(s.rises == 8);
    CHECK(s.clk == 1);
    CHECK(rd(m, SR) == 0x96u);
    CHECK((rd(m, IFR) & 0x04u) == 0);
    /* The SR read started another group; a write restarts it. */
    via_cycles(m, 8);
    wr(m, SR, 0xFF);
    CHECK((rd(m, IFR) & 0x04u) == 0);
    via_cycles(m, 16);
    CHECK((rd(m, IFR) & 0x04u) != 0);
    /* Back to mode 0 before reading: no further shifting. */
    s.bit_pos = 0;
    s.bits = 0x00u;
    (void)rd(m, SR);
    wr(m, ACR, 0x00);
    via_cycles(m, 40);
    CHECK((rd(m, IFR) & 0x04u) == 0);
    bbc_machine_destroy(m);
}

static void test_mode6_out(void)
{
    stub_t s;
    bbc_machine_t *m = fresh(&s);
    int seen = 0;
    int i;

    wr(m, ACR, 0x18);
    wr(m, SR, 0xB4);
    for (i = 0; i < 8; i++)
    {
        int prev = s.rises;

        while (s.rises == prev)
        {
            via_cycles(m, 1);
        }
        seen = (int)((seen << 1) | s.cb2);
    }
    CHECK(seen == 0xB4);
    CHECK((rd(m, IFR) & 0x04u) != 0);
    bbc_machine_destroy(m);
}

static void test_mode3_external(void)
{
    stub_t s;
    bbc_machine_t *m = fresh(&s);
    int i;

    wr(m, ACR, 0x0C);
    (void)rd(m, SR);
    for (i = 0; i < 8; i++)
    {
        bbc_machine_via_pin(m, BBC_VIA_PIN_CB2, i & 1);
        bbc_machine_via_pin(m, BBC_VIA_PIN_CB1, 0);
        bbc_machine_via_pin(m, BBC_VIA_PIN_CB1, 1);
        CHECK(((rd(m, IFR) & 0x04u) != 0) == (i == 7));
        if (i == 7)
        {
            break;
        }
    }
    CHECK(m->uservia.sr == 0x55u);
    bbc_machine_destroy(m);
}

static void test_port_b(void)
{
    stub_t s;
    bbc_machine_t *m = fresh(&s);

    /* An open clock wire reads high. */
    CHECK(rd(m, ORB) == 0xFFu);
    s.pins = 0x5Au;
    wr(m, ORB, 0xF0);
    wr(m, DDRB, 0x0F);
    /* Low nibble from ORB (zeros), high nibble from the pins; PB1 is the
     * clock wire, which the VIA drives from ORB bit 1 as an output. */
    CHECK(rd(m, ORB) == 0x50u);
    CHECK(s.pb == 0xF0u);
    wr(m, ORB, 0xF3);
    CHECK(rd(m, ORB) == 0x53u);
    CHECK(s.clk == 1);
    /* PB1 as input follows the external clock. */
    wr(m, DDRB, 0x01);
    bbc_machine_via_pin(m, BBC_VIA_PIN_CB1, 0);
    CHECK((rd(m, ORB) & 0x02u) == 0);
    bbc_machine_via_pin(m, BBC_VIA_PIN_CB1, 1);
    CHECK((rd(m, ORB) & 0x02u) != 0);
    CHECK(s.pb == 0xFFu);
    /* The system VIA keeps returning its latch. */
    bbc_via_write(m, &m->sysvia, ORB, 0x00, 0);
    CHECK(bbc_via_read(m, &m->sysvia, ORB, 0) == 0x00u);
    bbc_machine_destroy(m);
}

/* A one-shot T1 loaded with N flags N + 1 VIA cycles after the write and raises
 * the interrupt then. T2 does the same. */
static void test_timer_latency(void)
{
    stub_t s;
    bbc_machine_t *m = fresh(&s);
    int n;

    wr(m, 0xE, 0xE0);                        /* enable T1 and T2 */
    wr(m, 0x4, 10);
    wr(m, 0x5, 0);
    for (n = 0; n < 100 && (rd(m, IFR) & 0x40u) == 0u; n++)
    {
        via_cycles(m, 1);
    }
    CHECK(n == 11);
    CHECK(via6522_irq(&m->uservia) == 1);

    wr(m, 0x8, 10);
    wr(m, 0x9, 0);
    for (n = 0; n < 100 && (rd(m, IFR) & 0x20u) == 0u; n++)
    {
        via_cycles(m, 1);
    }
    CHECK(n == 11);
}

int main(void)
{
    test_mode0();
    test_mode2();
    test_mode6_out();
    test_mode3_external();
    test_port_b();
    test_timer_latency();
    if (failures != 0)
    {
        printf("via test: %d failure(s)\n", failures);
        return 1;
    }
    printf("via test: ok\n");
    return 0;
}
