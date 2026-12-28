#include "bbc_machine_internal.h"

#include <stdint.h>
#include <string.h>

/* The Master 128's MC146818 real time clock and its battery-backed RAM. */

/* Bring the clock up to the present cycle; keep the IRQ line in step. */
void bbc_rtc_run(bbc_machine_t *m)
{
    bbc_rtc_clock_advance(&m->rtc_clock, m->rtc, m->cycles);
    m->rtc_irq = (uint8_t)bbc_rtc_clock_irq(m->rtc);
}

uint8_t bbc_rtc_read(bbc_machine_t *m)
{
    uint8_t addr = (uint8_t)(m->rtc_address & 0x3Fu);
    uint8_t value;

    if (addr > 0x0Du)
    {
        return m->rtc[addr];
    }
    bbc_rtc_run(m);
    switch (addr)
    {
    case 0x0Au:
        return bbc_rtc_clock_reg_a(&m->rtc_clock, m->rtc, m->cycles);
    case 0x0Cu:
        value = bbc_rtc_clock_read_c(m->rtc);
        m->rtc_irq = 0;
        return value;
    case 0x0Du:
        return (uint8_t)(m->rtc[0x0Du] | 0x80u);
    default:
        return m->rtc[addr];
    }
}

void bbc_rtc_write(bbc_machine_t *m, uint8_t value)
{
    uint8_t addr = (uint8_t)(m->rtc_address & 0x3Fu);

    if (addr == 0x0Cu || addr == 0x0Du)
    {
        return;
    }
    if (addr <= 0x0Bu)
    {
        bbc_rtc_run(m);
    }
    if (addr == 0x0Au)
    {
        value &= 0x7Fu; /* UIP is read only */
    }
    m->rtc[addr] = value;
    if (addr == 0x0Bu)
    {
        bbc_rtc_clock_update_irq(m->rtc);
        m->rtc_irq = (uint8_t)bbc_rtc_clock_irq(m->rtc);
    }
}

void bbc_rtc_set_time(bbc_machine_t *m, unsigned year, unsigned month,
                      unsigned day, unsigned hour, unsigned minute,
                      unsigned second)
{
    static const uint8_t mdays[12] = {31, 28, 31, 30, 31, 30,
                                       31, 31, 30, 31, 30, 31};
    unsigned limit;

    bbc_rtc_run(m);
    month = month < 1u ? 1u : month > 12u ? 12u : month;
    limit = mdays[month - 1u];
    if (month == 2u && year % 4u == 0u)
    {
        limit = 29u;
    }
    bbc_rtc_clock_set(m->rtc, year % 100u, month,
                      day < 1u ? 1u : day > limit ? limit : day, hour % 24u,
                      minute % 60u, second % 60u);
    bbc_rtc_clock_start(&m->rtc_clock, m->cycles);
}

int bbc_machine_rtc_get(bbc_machine_t *m, unsigned f[6])
{
    if (m == NULL || m->model != BBC_MODEL_MASTER128)
    {
        return -1;
    }
    bbc_rtc_run(m);
    bbc_rtc_clock_get(m->rtc, &f[0], &f[1], &f[2], &f[3], &f[4], &f[5]);
    f[0] += 2000u;
    return 0;
}

int bbc_machine_rtc_set(bbc_machine_t *m, const unsigned f[6])
{
    if (m == NULL || m->model != BBC_MODEL_MASTER128 || f[0] < 2000u ||
        f[0] > 2099u || f[1] < 1u || f[1] > 12u || f[2] < 1u || f[2] > 31u ||
        f[3] > 23u || f[4] > 59u || f[5] > 59u)
    {
        return -1;
    }
    bbc_rtc_set_time(m, f[0] - 2000u, f[1], f[2], f[3], f[4], f[5]);
    return 0;
}

int bbc_machine_rtc_set_unix(bbc_machine_t *m, uint64_t seconds)
{
    unsigned long long days = seconds / 86400u;
    unsigned rem = (unsigned)(seconds % 86400u);
    unsigned long long z = days + 719468u, era = z / 146097u;
    unsigned doe = (unsigned)(z - era * 146097u);
    unsigned yoe = (doe - doe / 1460u + doe / 36524u - doe / 146096u) / 365u;
    unsigned doy = doe - (365u * yoe + yoe / 4u - yoe / 100u);
    unsigned mp = (5u * doy + 2u) / 153u;
    unsigned f[6];

    /* Civil date from days since 1970 (Hinnant's algorithm). */
    f[2] = doy - (153u * mp + 2u) / 5u + 1u;
    f[1] = mp < 10u ? mp + 3u : mp - 9u;
    f[0] = (unsigned)(yoe + era * 400u) + (f[1] <= 2u ? 1u : 0u);
    f[3] = rem / 3600u;
    f[4] = rem / 60u % 60u;
    f[5] = rem % 60u;
    return bbc_machine_rtc_set(m, f);
}

/* Battery-backed configuration bytes of a Master 128 with MOS 3.20. They
 * sit in the MC146818 RAM from register &0E and are read and written by
 * *CONFIGURE and OSBYTE &A1/&A2. MOS 3.20 has no default table: its R-reset
 * clears them and marks the ROM slots present, which leaves no language or
 * filing system. These are the settings of a configured machine:
 *   5      &C9  LANG 12 (BASIC), FILE 9 (DFS)
 *   6, 7   &FF  every ROM slot inserted
 *   10     &17  MODE 7, TV 0,1
 *   11     &0A  FDRIVE 2, SHCAPS
 *   12, 13      DELAY 30, REPEAT 5
 *   15     &35  TUBE, BAUD 5 (9600), PRINT 1 (parallel)
 *   16     &A6  LOUD, EXTUBE, SCROLL, NOBOOT, DATA 5 (8N1)
 * TUBE only makes the MOS look for a co-processor at reset. */
#define CMOS_USER_BASE 0x0Eu
static const uint8_t k_master128_cmos[BBC_MACHINE_CMOS_SIZE - CMOS_USER_BASE] = {
    0x00, 0x00, 0x00, 0x00, 0x00, 0xC9, 0xFF, 0xFF,
    0x12, 0x00, 0x17, 0x0A, 0x1E, 0x05, 0x00, 0x35,
    0xA6, 0x00
};

void bbc_rtc_defaults(bbc_machine_t *m)
{
    m->rtc[0x0Au] = 0x26u;
    m->rtc[0x0Bu] = 0x02u; /* 24-hour, BCD: what MOS 3.20 reads and writes */
    m->rtc[0x0Du] = 0x80u;
    bbc_rtc_clock_set(m->rtc, 0u, 1u, 1u, 0u, 0u, 0u);
    bbc_rtc_clock_start(&m->rtc_clock, 0u);
    memcpy(&m->rtc[CMOS_USER_BASE], k_master128_cmos,
           sizeof(k_master128_cmos));
}
