#include "bbc_clock.h"

static int leap(unsigned y)
{
    return (y % 4 == 0 && y % 100 != 0) || y % 400 == 0;
}

static unsigned month_days(unsigned y, unsigned m)
{
    static const unsigned d[12] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    return m == 2 && leap(y) ? 29 : d[m - 1];
}

/* Days from 1970-01-01 to the given date (proleptic Gregorian). */
static int64_t days_from_civil(int64_t y, unsigned m, unsigned d)
{
    y -= m <= 2;
    int64_t era = (y >= 0 ? y : y - 399) / 400;
    unsigned yoe = (unsigned)(y - era * 400);
    unsigned doy = (153 * (m > 2 ? m - 3 : m + 9) + 2) / 5 + d - 1;
    unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return era * 146097 + (int64_t)doe - 719468;
}

void bbc_clock_unix_to_civil(uint64_t unix_s, unsigned f[6])
{
    uint64_t days = unix_s / 86400;
    unsigned rem = (unsigned)(unix_s % 86400);
    int64_t z = (int64_t)days + 719468;
    int64_t era = z / 146097;
    unsigned doe = (unsigned)(z - era * 146097);
    unsigned yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    int64_t y = (int64_t)yoe + era * 400;
    unsigned doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    unsigned mp = (5 * doy + 2) / 153;
    unsigned d = doy - (153 * mp + 2) / 5 + 1;
    unsigned m = mp < 10 ? mp + 3 : mp - 9;
    f[0] = (unsigned)(y + (m <= 2));
    f[1] = m;
    f[2] = d;
    f[3] = rem / 3600;
    f[4] = rem / 60 % 60;
    f[5] = rem % 60;
}

int bbc_clock_civil_to_unix(const unsigned f[6], uint64_t *unix_s)
{
    if (f[0] < BBC_CLOCK_MIN_YEAR || f[0] > BBC_CLOCK_MAX_YEAR || f[1] < 1 || f[1] > 12 || f[2] < 1 ||
        f[2] > month_days(f[0], f[1]) || f[3] > 23 || f[4] > 59 || f[5] > 59)
        return -1;
    int64_t days = days_from_civil(f[0], f[1], f[2]);
    *unix_s = (uint64_t)days * 86400u + f[3] * 3600u + f[4] * 60u + f[5];
    return 0;
}

/* 01:00 UTC on the last Sunday of the month (March or October). */
static uint64_t last_sunday_01utc(unsigned year, unsigned month)
{
    unsigned last = month_days(year, month);
    int64_t days = days_from_civil(year, month, last);
    /* 1970-01-01 was a Thursday: weekday 0 = Sunday */
    unsigned wd = (unsigned)((days + 4) % 7);
    days -= wd;
    return (uint64_t)days * 86400u + 3600u;
}

int bbc_clock_offset_minutes(const bbc_clock_tz_t *tz, uint64_t utc)
{
    if (!tz->uk)
        return tz->minutes;
    unsigned f[6];
    bbc_clock_unix_to_civil(utc, f);
    return utc >= last_sunday_01utc(f[0], 3) && utc < last_sunday_01utc(f[0], 10) ? 60 : 0;
}

uint64_t bbc_clock_local(uint64_t utc, const bbc_clock_tz_t *tz)
{
    int64_t t = (int64_t)utc + (int64_t)bbc_clock_offset_minutes(tz, utc) * 60;
    return t < 0 ? 0 : (uint64_t)t;
}

uint64_t bbc_clock_utc(uint64_t local, const bbc_clock_tz_t *tz)
{
    int64_t guess = (int64_t)local - (int64_t)bbc_clock_offset_minutes(tz, local) * 60;
    int64_t t;

    if (guess < 0)
        guess = 0;
    t = (int64_t)local - (int64_t)bbc_clock_offset_minutes(tz, (uint64_t)guess) * 60;
    return t < 0 ? 0 : (uint64_t)t;
}
