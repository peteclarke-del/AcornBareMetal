#include "bbc_rtc_clock.h"

/* MC146818 register indices. */
enum
{
    R_SEC, R_SEC_ALARM, R_MIN, R_MIN_ALARM, R_HOUR, R_HOUR_ALARM, R_DOW,
    R_DOM, R_MONTH, R_YEAR, R_A, R_B, R_C
};

#define B_SET 0x80u
#define B_BINARY 0x04u
#define B_24H 0x02u
#define C_UF 0x10u
#define C_AF 0x20u
#define C_PF 0x40u
#define C_IRQF 0x80u
#define TICKS_PER_SECOND 32768u
/* The oscillator is 32.768 kHz, the CPU clock 2 MHz: 4096 ticks per
 * 250000 cycles. */
#define TICK_NUM 4096u
#define TICK_DEN 250000u
/* UIP rises 244 us before the update. */
#define UIP_CYCLES 488u

static uint64_t ticks_at(const bbc_rtc_clock_t *c, uint64_t now)
{
    return now > c->origin ? (now - c->origin) * TICK_NUM / TICK_DEN : 0u;
}

static int running(const uint8_t *regs)
{
    return ((regs[R_A] >> 4) & 7u) == 2u;
}

static unsigned decode(const uint8_t *regs, unsigned v)
{
    return (regs[R_B] & B_BINARY) != 0u ? v : (v >> 4) * 10u + (v & 15u);
}

static uint8_t encode(const uint8_t *regs, unsigned v)
{
    return (uint8_t)((regs[R_B] & B_BINARY) != 0u ? v
                                                  : ((v / 10u) << 4) | (v % 10u));
}

static unsigned days_in_month(unsigned month, unsigned year)
{
    static const uint8_t days[12] = { 31, 28, 31, 30, 31, 30,
                                      31, 31, 30, 31, 30, 31 };

    if (month == 2u && (year & 3u) == 0u)
    {
        return 29u;
    }
    return month >= 1u && month <= 12u ? days[month - 1u] : 31u;
}

static void next_day(uint8_t *regs)
{
    unsigned dow = decode(regs, regs[R_DOW]) % 7u + 1u;
    unsigned dom = decode(regs, regs[R_DOM]) + 1u;
    unsigned month = decode(regs, regs[R_MONTH]);
    unsigned year = decode(regs, regs[R_YEAR]);

    regs[R_DOW] = encode(regs, dow);
    if (dom > days_in_month(month, year))
    {
        dom = 1u;
        if (++month > 12u)
        {
            month = 1u;
            year = (year + 1u) % 100u;
        }
    }
    regs[R_DOM] = encode(regs, dom);
    regs[R_MONTH] = encode(regs, month);
    regs[R_YEAR] = encode(regs, year);
}

static void next_hour(uint8_t *regs)
{
    if ((regs[R_B] & B_24H) != 0u)
    {
        unsigned h = decode(regs, regs[R_HOUR]) + 1u;

        if (h >= 24u)
        {
            h = 0;
            next_day(regs);
        }
        regs[R_HOUR] = encode(regs, h);
    }
    else
    {
        unsigned pm = regs[R_HOUR] & 0x80u;
        unsigned h = decode(regs, regs[R_HOUR] & 0x7Fu);

        if (h == 11u)
        {
            h = 12u;
            pm ^= 0x80u;
            if (pm == 0u)
            {
                next_day(regs);
            }
        }
        else
        {
            h = h >= 12u ? 1u : h + 1u;
        }
        regs[R_HOUR] = (uint8_t)(encode(regs, h) | pm);
    }
}

static int alarm_matches(const uint8_t *regs, unsigned time, unsigned alarm)
{
    return (regs[alarm] & 0xC0u) == 0xC0u || regs[alarm] == regs[time];
}

static void one_second(uint8_t *regs)
{
    unsigned s = decode(regs, regs[R_SEC]) + 1u;

    if (s >= 60u)
    {
        unsigned m = decode(regs, regs[R_MIN]) + 1u;

        s = 0;
        if (m >= 60u)
        {
            m = 0;
            next_hour(regs);
        }
        regs[R_MIN] = encode(regs, m);
    }
    regs[R_SEC] = encode(regs, s);
    regs[R_C] |= C_UF;
    if (alarm_matches(regs, R_SEC, R_SEC_ALARM) &&
        alarm_matches(regs, R_MIN, R_MIN_ALARM) &&
        alarm_matches(regs, R_HOUR, R_HOUR_ALARM))
    {
        regs[R_C] |= C_AF;
    }
}

void bbc_rtc_clock_update_irq(uint8_t *regs)
{
    regs[R_C] = (uint8_t)((regs[R_C] & 0x7Fu) |
                          ((regs[R_C] & regs[R_B] & 0x70u) != 0u ? C_IRQF : 0u));
}

void bbc_rtc_clock_start(bbc_rtc_clock_t *c, uint64_t now)
{
    c->origin = now;
    c->ticks = 0;
}

void bbc_rtc_clock_advance(bbc_rtc_clock_t *c, uint8_t *regs, uint64_t now)
{
    uint64_t t;
    uint64_t old = c->ticks;
    unsigned rs = regs[R_A] & 15u;

    if (!running(regs))
    {
        /* The divider is held: no ticks accrue. */
        c->origin = now - c->ticks * TICK_DEN / TICK_NUM;
        return;
    }
    t = ticks_at(c, now);
    if (t <= old)
    {
        return;
    }
    c->ticks = t;
    if (rs != 0u)
    {
        /* Rates 1 and 2 repeat 3.90625 ms and 7.8125 ms; from 3 up the
         * period doubles from 122 us. */
        uint64_t p = rs < 3u ? (128u << (rs - 1u)) : (1u << (rs - 1u));

        if (t / p != old / p)
        {
            regs[R_C] |= C_PF;
        }
    }
    if ((regs[R_B] & B_SET) == 0u)
    {
        uint64_t n = t / TICKS_PER_SECOND - old / TICKS_PER_SECOND;

        while (n-- > 0u)
        {
            one_second(regs);
        }
    }
    bbc_rtc_clock_update_irq(regs);
}

uint8_t bbc_rtc_clock_reg_a(const bbc_rtc_clock_t *c, const uint8_t *regs,
                            uint64_t now)
{
    uint8_t a = (uint8_t)(regs[R_A] & 0x7Fu);

    if (running(regs) && (regs[R_B] & B_SET) == 0u)
    {
        uint64_t next = c->origin +
                        (ticks_at(c, now) / TICKS_PER_SECOND + 1u) *
                            BBC_RTC_CYCLES_PER_SECOND;

        if (next - now <= UIP_CYCLES)
        {
            a |= 0x80u;
        }
    }
    return a;
}

uint8_t bbc_rtc_clock_read_c(uint8_t *regs)
{
    uint8_t value = regs[R_C];

    regs[R_C] = 0;
    return value;
}

int bbc_rtc_clock_irq(const uint8_t *regs)
{
    return (regs[R_C] & C_IRQF) != 0u;
}

void bbc_rtc_clock_set(uint8_t *regs, unsigned year, unsigned month,
                       unsigned day, unsigned hour, unsigned minute,
                       unsigned second)
{
    /* Day of the week, Sunday 1 (Sakamoto's method, 2000 to 2099). */
    static const uint8_t t[12] = { 0, 3, 2, 5, 0, 3, 5, 1, 4, 6, 2, 4 };
    unsigned y = 2000u + year - (month < 3u ? 1u : 0u);
    unsigned dow = (y + y / 4u - y / 100u + y / 400u + t[month - 1u] + day) % 7u + 1u;

    regs[R_SEC] = encode(regs, second);
    regs[R_MIN] = encode(regs, minute);
    if ((regs[R_B] & B_24H) != 0u)
    {
        regs[R_HOUR] = encode(regs, hour);
    }
    else
    {
        unsigned h12 = hour % 12u == 0u ? 12u : hour % 12u;

        regs[R_HOUR] = (uint8_t)(encode(regs, h12) | (hour >= 12u ? 0x80u : 0u));
    }
    regs[R_DOW] = encode(regs, dow);
    regs[R_DOM] = encode(regs, day);
    regs[R_MONTH] = encode(regs, month);
    regs[R_YEAR] = encode(regs, year);
}

void bbc_rtc_clock_get(const uint8_t *regs, unsigned *year, unsigned *month,
                       unsigned *day, unsigned *hour, unsigned *minute,
                       unsigned *second)
{
    unsigned h;

    *second = decode(regs, regs[R_SEC]);
    *minute = decode(regs, regs[R_MIN]);
    if ((regs[R_B] & B_24H) != 0u)
    {
        h = decode(regs, regs[R_HOUR]);
    }
    else
    {
        h = decode(regs, regs[R_HOUR] & 0x7Fu) % 12u +
            ((regs[R_HOUR] & 0x80u) != 0u ? 12u : 0u);
    }
    *hour = h;
    *day = decode(regs, regs[R_DOM]);
    *month = decode(regs, regs[R_MONTH]);
    *year = decode(regs, regs[R_YEAR]);
}
