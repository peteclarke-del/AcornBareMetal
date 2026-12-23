#include "../../src/emulator/bbc_machine.c"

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

/* Level the test puts on CB2 after each falling clock edge. */
typedef struct
{
    uint8_t bits;
    int bit_pos;
    int drive;
    int rises;
} feed_t;

static uint8_t rd(bbc_machine_t *m, uint8_t reg)
{
    return via_read(m, &m->uservia, reg, 1);
}

static void wr(bbc_machine_t *m, uint8_t reg, uint8_t v)
{
    via_write(m, &m->uservia, reg, v, 1);
}

static int clock_wire(bbc_machine_t *m)
{
    return via_cb1_level(m, &m->uservia);
}

/* Run n VIA cycles, counting the rising edges of the clock wire. */
static void via_cycles(bbc_machine_t *m, int n, feed_t *f)
{
    int clk = clock_wire(m);
    int i;

    for (i = 0; i < n * 2; i++)
    {
        int now;

        machine_tick(m);
        now = clock_wire(m);
        f->rises += clk == 0 && now != 0;
        if (clk != 0 && now == 0 && f->drive != 0)
        {
            bbc_machine_via_pin(m, BBC_VIA_PIN_CB2,
                                (f->bits >> (7 - (f->bit_pos++ & 7))) & 1);
        }
        clk = now;
    }
}

static void test_mode0(void)
{
    bbc_machine_t *m = bbc_machine_create();
    int i;

    wr(m, DDRB, 0x03);
    wr(m, ORB, 3);
    for (i = 0; i < 8; i++)
    {
        bbc_machine_via_pin(m, BBC_VIA_PIN_CB2, (0xA5u >> (7 - i)) & 1);
        wr(m, ORB, 1);
        wr(m, ORB, 3);
    }
    CHECK(rd(m, SR) == 0xA5u);
    CHECK((rd(m, IFR) & 0x04u) == 0);
    /* One more bit shifts the register left with the new CB2 bit in. */
    bbc_machine_via_pin(m, BBC_VIA_PIN_CB2, 1);
    wr(m, ORB, 1);
    wr(m, ORB, 3);
    CHECK(rd(m, SR) == 0x4Bu);
    CHECK((rd(m, IFR) & 0x04u) == 0);
    bbc_machine_destroy(m);
}

static void test_mode2(void)
{
    bbc_machine_t *m = bbc_machine_create();
    feed_t f = {0x96u, 0, 1, 0};

    wr(m, DDRB, 0x01);
    wr(m, ACR, 0x08);
    CHECK(clock_wire(m) == 1);
    CHECK(rd(m, SR) == 0);
    /* 8 bits at 2 VIA cycles each: not done at 15, done at 16. */
    via_cycles(m, 15, &f);
    CHECK((rd(m, IFR) & 0x04u) == 0);
    via_cycles(m, 1, &f);
    CHECK((rd(m, IFR) & 0x04u) != 0);
    CHECK(f.rises == 8);
    CHECK(clock_wire(m) == 1);
    CHECK(rd(m, SR) == 0x96u);
    CHECK((rd(m, IFR) & 0x04u) == 0);
    /* The SR read started another group; a write restarts it. */
    via_cycles(m, 8, &f);
    wr(m, SR, 0xFF);
    CHECK((rd(m, IFR) & 0x04u) == 0);
    via_cycles(m, 16, &f);
    CHECK((rd(m, IFR) & 0x04u) != 0);
    /* Back to mode 0 before reading: no further shifting. */
    (void)rd(m, SR);
    wr(m, ACR, 0x00);
    via_cycles(m, 40, &f);
    CHECK((rd(m, IFR) & 0x04u) == 0);
    bbc_machine_destroy(m);
}

static void test_mode6_out(void)
{
    bbc_machine_t *m = bbc_machine_create();
    feed_t f = {0, 0, 0, 0};
    int seen = 0;
    int i;

    wr(m, ACR, 0x18);
    wr(m, SR, 0xB4);
    for (i = 0; i < 8; i++)
    {
        int prev = f.rises;

        while (f.rises == prev)
        {
            via_cycles(m, 1, &f);
        }
        seen = (int)((seen << 1) | via_cb2_level(&m->uservia));
    }
    CHECK(seen == 0xB4);
    CHECK((rd(m, IFR) & 0x04u) != 0);
    bbc_machine_destroy(m);
}

static void test_mode3_external(void)
{
    bbc_machine_t *m = bbc_machine_create();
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

int main(void)
{
    test_mode0();
    test_mode2();
    test_mode6_out();
    test_mode3_external();
    if (failures != 0)
    {
        printf("via test: %d failure(s)\n", failures);
        return 1;
    }
    printf("via test: ok\n");
    return 0;
}
