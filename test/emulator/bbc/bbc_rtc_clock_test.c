#include "bbc_rtc_clock.h"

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

#define SEC BBC_RTC_CYCLES_PER_SECOND

/* The Master's own settings: divider 010, RS 6, binary, 24 hour. */
static void fresh(bbc_rtc_clock_t *c, uint8_t *regs, uint8_t b)
{
    memset(regs, 0, 14);
    regs[10] = 0x26;
    regs[11] = b;
    bbc_rtc_clock_start(c, 0);
}

/* MC146818 datasheet, update cycle: seconds carry into minutes, hours, the
 * day of the week and date, month and year, with leap years. */
static void test_carry(void)
{
    static const struct
    {
        uint8_t b;
        unsigned y, mo, d, h, mi, s;
        unsigned ey, emo, ed, eh, emi, es;
    } rows[] = {
        /* binary, 24 hour */
        { 0x06, 99, 12, 31, 23, 59, 59, 0, 1, 1, 0, 0, 0 },
        { 0x06, 24, 2, 28, 23, 59, 59, 24, 2, 29, 0, 0, 0 },
        { 0x06, 24, 2, 29, 23, 59, 59, 24, 3, 1, 0, 0, 0 },
        { 0x06, 23, 2, 28, 23, 59, 59, 23, 3, 1, 0, 0, 0 },
        { 0x06, 24, 4, 30, 23, 59, 59, 24, 5, 1, 0, 0, 0 },
        { 0x06, 24, 6, 10, 10, 30, 59, 24, 6, 10, 10, 31, 0 },
        /* BCD, 24 hour */
        { 0x02, 99, 12, 31, 23, 59, 59, 0, 1, 1, 0, 0, 0 },
        { 0x02, 24, 2, 29, 23, 59, 59, 24, 3, 1, 0, 0, 0 },
        /* BCD, 12 hour */
        { 0x00, 24, 6, 10, 11, 59, 59, 24, 6, 10, 12, 0, 0 },
        { 0x00, 24, 6, 10, 12, 59, 59, 24, 6, 10, 13, 0, 0 },
        { 0x00, 24, 6, 10, 23, 59, 59, 24, 6, 11, 0, 0, 0 },
    };
    size_t i;

    for (i = 0; i < sizeof(rows) / sizeof(rows[0]); i++)
    {
        bbc_rtc_clock_t c;
        uint8_t r[14];
        uint8_t expect[14];
        unsigned dow0;

        fresh(&c, r, rows[i].b);
        bbc_rtc_clock_set(r, rows[i].y, rows[i].mo, rows[i].d, rows[i].h,
                          rows[i].mi, rows[i].s);
        memcpy(expect, r, sizeof(expect));
        dow0 = r[6];
        bbc_rtc_clock_advance(&c, r, SEC - 1u);
        CHECK(memcmp(expect, r, 10) == 0); /* not yet */
        bbc_rtc_clock_advance(&c, r, SEC);
        bbc_rtc_clock_set(expect, rows[i].ey, rows[i].emo, rows[i].ed,
                          rows[i].eh, rows[i].emi, rows[i].es);
        /* The weekday advances with the date whatever the century. */
        if (rows[i].ed != rows[i].d)
        {
            expect[6] = (uint8_t)(dow0 % 7u + 1u);
        }
        CHECK(memcmp(expect, r, 10) == 0);
        CHECK((r[12] & 0x10u) != 0); /* update flag */
    }
}

/* Day of the week, Sunday 1: 2000-01-01 was a Saturday, 2024-02-29 a
 * Thursday. */
static void test_dow(void)
{
    bbc_rtc_clock_t c;
    uint8_t r[14];

    fresh(&c, r, 0x06);
    bbc_rtc_clock_set(r, 0, 1, 1, 0, 0, 0);
    CHECK(r[6] == 7);
    bbc_rtc_clock_set(r, 24, 2, 29, 12, 0, 0);
    CHECK(r[6] == 5);
}

static void test_12h_encoding(void)
{
    bbc_rtc_clock_t c;
    uint8_t r[14];

    fresh(&c, r, 0x00); /* BCD, 12 hour */
    bbc_rtc_clock_set(r, 24, 6, 10, 0, 5, 0);
    CHECK(r[4] == 0x12);
    bbc_rtc_clock_set(r, 24, 6, 10, 12, 5, 0);
    CHECK(r[4] == 0x92);
    bbc_rtc_clock_set(r, 24, 6, 10, 15, 5, 0);
    CHECK(r[4] == 0x83);
}

/* Datasheet, register A: UIP is set for the 244 us before an update and
 * clear when SET holds updates off. */
static void test_uip(void)
{
    bbc_rtc_clock_t c;
    uint8_t r[14];

    fresh(&c, r, 0x06);
    CHECK((bbc_rtc_clock_reg_a(&c, r, SEC - 489u) & 0x80u) == 0);
    CHECK((bbc_rtc_clock_reg_a(&c, r, SEC - 488u) & 0x80u) != 0);
    CHECK((bbc_rtc_clock_reg_a(&c, r, SEC - 1u) & 0x80u) != 0);
    CHECK((bbc_rtc_clock_reg_a(&c, r, SEC) & 0x80u) == 0);
    CHECK((bbc_rtc_clock_reg_a(&c, r, SEC - 1u) & 0x7Fu) == 0x26);
    r[11] |= 0x80;
    CHECK((bbc_rtc_clock_reg_a(&c, r, SEC - 1u) & 0x80u) == 0);
}

/* Datasheet, alarms: a byte with both top bits set is a don't care. UF, AF
 * and PF are set whatever the enables; IRQF needs the matching enable; a
 * read of register C clears the lot. */
static void test_alarm_and_irq(void)
{
    bbc_rtc_clock_t c;
    uint8_t r[14];

    fresh(&c, r, 0x06);
    bbc_rtc_clock_set(r, 24, 1, 1, 10, 20, 29);
    r[1] = 0xC0;           /* any second */
    r[3] = 20;
    r[5] = 10;
    bbc_rtc_clock_advance(&c, r, SEC);
    CHECK((r[12] & 0x30u) == 0x30u); /* UF and AF */
    CHECK(!bbc_rtc_clock_irq(r));    /* nothing enabled */
    r[11] |= 0x20;                   /* AIE */
    bbc_rtc_clock_update_irq(r);
    CHECK(bbc_rtc_clock_irq(r));
    CHECK(bbc_rtc_clock_read_c(r) == 0xF0u); /* plus PF */
    CHECK(r[12] == 0 && !bbc_rtc_clock_irq(r));
    bbc_rtc_clock_advance(&c, r, 2u * SEC); /* 10:20:31, minute 20 still */
    CHECK((r[12] & 0x20u) != 0);
    bbc_rtc_clock_read_c(r);
    r[3] = 21;
    bbc_rtc_clock_advance(&c, r, 3u * SEC);
    CHECK((r[12] & 0x20u) == 0);
    CHECK((r[12] & 0x10u) != 0);
}

/* Datasheet, register A RS bits: RS 6 is 976.5625 us (32 ticks), RS 15 is
 * 500 ms. PF is set once a period elapsed. */
static void test_periodic(void)
{
    bbc_rtc_clock_t c;
    uint8_t r[14];

    fresh(&c, r, 0x06 | 0x40); /* PIE */
    bbc_rtc_clock_advance(&c, r, 1900u);   /* 31.1 ticks */
    CHECK((r[12] & 0x40u) == 0);
    bbc_rtc_clock_advance(&c, r, 1960u);   /* 32.01 ticks */
    CHECK((r[12] & 0xC0u) == 0xC0u && bbc_rtc_clock_irq(r));
    bbc_rtc_clock_read_c(r);

    fresh(&c, r, 0x06);
    r[10] = 0x2F;
    bbc_rtc_clock_advance(&c, r, SEC / 2u - 1u);
    CHECK((r[12] & 0x40u) == 0);
    bbc_rtc_clock_advance(&c, r, SEC / 2u + 100u);
    CHECK((r[12] & 0x40u) != 0);

    fresh(&c, r, 0x06);
    r[10] = 0x20; /* RS 0: no periodic interrupt */
    bbc_rtc_clock_advance(&c, r, SEC / 2u);
    CHECK((r[12] & 0x40u) == 0);
}

/* Datasheet: a divider other than 010 holds the count, and SET stops the
 * update. */
static void test_hold(void)
{
    bbc_rtc_clock_t c;
    uint8_t r[14];

    fresh(&c, r, 0x06);
    bbc_rtc_clock_set(r, 24, 1, 1, 0, 0, 0);
    r[10] = 0x76; /* divider reset */
    bbc_rtc_clock_advance(&c, r, 5u * SEC);
    CHECK(r[0] == 0);
    r[10] = 0x26;
    bbc_rtc_clock_advance(&c, r, 5u * SEC);
    bbc_rtc_clock_advance(&c, r, 6u * SEC - 1u);
    CHECK(r[0] == 0);
    bbc_rtc_clock_advance(&c, r, 6u * SEC);
    CHECK(r[0] == 1);
    r[11] |= 0x80;
    bbc_rtc_clock_advance(&c, r, 9u * SEC);
    CHECK(r[0] == 1);
}

int main(void)
{
    test_carry();
    test_dow();
    test_12h_encoding();
    test_uip();
    test_alarm_and_irq();
    test_periodic();
    test_hold();
    if (failures != 0)
    {
        printf("bbc rtc clock test: %d failure(s)\n", failures);
        return 1;
    }
    printf("bbc rtc clock test: ok\n");
    return 0;
}
