#include "bbc_machine_internal.h"

#include <string.h>

/* The Master 128's MC146818 real time clock and its battery-backed RAM. */

uint8_t bbc_rtc_read(bbc_machine_t *m)
{
    uint8_t addr = (uint8_t)(m->rtc_address & 0x3Fu);

    if (addr == 0x0Cu)
    {
        uint8_t value = m->rtc[0x0Cu];
        m->rtc[0x0Cu] = 0;
        return value;
    }
    if (addr == 0x0Du)
    {
        return (uint8_t)(m->rtc[0x0Du] | 0x80u);
    }
    if (addr == 0x0Au)
    {
        return (uint8_t)(m->rtc[0x0Au] & (uint8_t)~0x80u);
    }
    return m->rtc[addr];
}

void bbc_rtc_write(bbc_machine_t *m, uint8_t value)
{
    uint8_t addr = (uint8_t)(m->rtc_address & 0x3Fu);

    if (addr == 0x0Cu || addr == 0x0Du)
    {
        return;
    }
    m->rtc[addr] = value;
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
    m->rtc[0x0Bu] = 0x06u;
    m->rtc[0x0Du] = 0x80u;
    memcpy(&m->rtc[CMOS_USER_BASE], k_master128_cmos,
           sizeof(k_master128_cmos));
}
