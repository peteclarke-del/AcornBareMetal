#ifndef FORGE_CRC_H
#define FORGE_CRC_H

#include "inflate.h"

#include <stddef.h>
#include <stdint.h>

/* Set the last four bytes of buf so that its CRC-32 equals target. */
static inline void forge_crc(uint8_t *buf, size_t n, uint32_t target)
{
    uint32_t reg = ~inflate_crc32(0, buf, n - 4u);
    uint32_t want = ~target;

    for (int i = 0; i < 32; i++)
    {
        want = (want & 0x80000000u) != 0u ? ((want ^ 0xEDB88320u) << 1) | 1u
                                          : want << 1;
    }
    want ^= reg;
    for (int i = 0; i < 4; i++)
    {
        buf[n - 4u + (size_t)i] = (uint8_t)(want >> (8 * i));
    }
}

#endif
