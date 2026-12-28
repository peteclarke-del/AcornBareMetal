#ifndef ACORN_BYTES_EQUAL_H
#define ACORN_BYTES_EQUAL_H

#include <stddef.h>
#include <stdint.h>

/* True when the n bytes at a and b are equal. Compares in 64-bit words: the
 * platform's memcmp is byte-wise and costs more than the render it guards.
 * The builtin is spelled out because the Pi build disables builtins, which
 * turns a plain memcpy into a call. */
static inline int acorn_bytes_equal(const void *a, const void *b, size_t n)
{
    const uint8_t *p = (const uint8_t *)a;
    const uint8_t *q = (const uint8_t *)b;
    uint64_t diff = 0;

    for (; n >= 8u; n -= 8u, p += 8, q += 8) {
        uint64_t x, y;

        __builtin_memcpy(&x, p, sizeof x);
        __builtin_memcpy(&y, q, sizeof y);
        diff |= x ^ y;
    }
    for (; n != 0u; n--, p++, q++) {
        diff |= (uint64_t)(*p ^ *q);
    }
    return diff == 0u;
}

#endif
