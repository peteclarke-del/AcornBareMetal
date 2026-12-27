#ifndef NEON_SHIM_H
#define NEON_SHIM_H

/* The few NEON intrinsics the presenter uses, in plain C, so the NEON path
 * builds and runs on a host without arm_neon.h. */

#include <stdint.h>
#include <string.h>

typedef struct { uint8_t v[16]; } uint8x16_t;
typedef struct { uint8x16_t val[2]; } uint8x16x2_t;
typedef struct { uint8x16_t val[4]; } uint8x16x4_t;

static inline uint8x16_t vdupq_n_u8(uint8_t n)
{
    uint8x16_t r;

    memset(r.v, n, 16);
    return r;
}

static inline uint8x16_t vld1q_u8(const uint8_t *p)
{
    uint8x16_t r;

    memcpy(r.v, p, 16);
    return r;
}

static inline uint8x16_t vandq_u8(uint8x16_t a, uint8x16_t b)
{
    for (int i = 0; i < 16; i++) {
        a.v[i] &= b.v[i];
    }
    return a;
}

/* Out of range indexes read as zero, as the hardware does. */
static inline uint8x16_t vqtbl1q_u8(uint8x16_t t, uint8x16_t idx)
{
    uint8x16_t r;

    for (int i = 0; i < 16; i++) {
        r.v[i] = idx.v[i] < 16 ? t.v[idx.v[i]] : 0;
    }
    return r;
}

static inline uint8x16_t vzip1q_u8(uint8x16_t a, uint8x16_t b)
{
    uint8x16_t r;

    for (int i = 0; i < 8; i++) {
        r.v[2 * i] = a.v[i];
        r.v[2 * i + 1] = b.v[i];
    }
    return r;
}

static inline uint8x16_t vzip2q_u8(uint8x16_t a, uint8x16_t b)
{
    uint8x16_t r;

    for (int i = 0; i < 8; i++) {
        r.v[2 * i] = a.v[8 + i];
        r.v[2 * i + 1] = b.v[8 + i];
    }
    return r;
}

static inline void vst2q_u8(uint8_t *p, uint8x16x2_t a)
{
    for (int i = 0; i < 16; i++) {
        for (int k = 0; k < 2; k++) {
            p[2 * i + k] = a.val[k].v[i];
        }
    }
}

static inline void vst4q_u8(uint8_t *p, uint8x16x4_t a)
{
    for (int i = 0; i < 16; i++) {
        for (int k = 0; k < 4; k++) {
            p[4 * i + k] = a.val[k].v[i];
        }
    }
}

#endif
