#ifndef VIA_TRACE_H
#define VIA_TRACE_H

/* Scripted register trace for a 6522 VIA. A seeded generator drives random
 * register writes, reads, clock ticks and external pin changes through an
 * adaptor, and folds the register state after every step into an FNV hash.
 * Checkpoints are compared with goldens taken from the implementation under
 * test, so any change to the VIA's behaviour shows up. */

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

#define VIA_TRACE_STEPS 6000
#define VIA_TRACE_EVERY 300
#define VIA_TRACE_CHECKS (VIA_TRACE_STEPS / VIA_TRACE_EVERY)

enum { VT_CB1, VT_CB2, VT_CA1, VT_CA2 };

typedef struct
{
    void *ctx;
    void (*write)(void *ctx, unsigned reg, uint8_t v);
    uint8_t (*read)(void *ctx, unsigned reg);
    void (*tick)(void *ctx, int cycles);
    void (*pin)(void *ctx, int which, int level);
    /* ifr, ier, sr, t1, t2, cb1, cb2, irq */
    void (*state)(void *ctx, uint32_t out[8]);
} via_trace_t;

static uint32_t vt_rng = 0x12345678u;

static uint32_t vt_next(void)
{
    vt_rng ^= vt_rng << 13;
    vt_rng ^= vt_rng >> 17;
    vt_rng ^= vt_rng << 5;
    return vt_rng;
}

static uint64_t vt_fold(uint64_t h, uint32_t v)
{
    return (h ^ v) * 1099511628211ull;
}

/* Fills out[] with VIA_TRACE_CHECKS hashes. */
static void via_trace_run(const via_trace_t *t, uint64_t *out)
{
    uint64_t h = 14695981039346656037ull;
    int i;

    vt_rng = 0x12345678u;
    for (i = 0; i < VIA_TRACE_STEPS; i++)
    {
        uint32_t r = vt_next();
        unsigned reg = (r >> 8) & 15u;
        uint8_t v = (uint8_t)(r >> 16);
        uint32_t st[8];
        int k;

        switch (r & 7u)
        {
        case 0:
        case 1:
            /* Keep ACR in the interesting modes about half the time. */
            if (reg == 11u && (r & 0x1000000u) != 0)
            {
                v = (uint8_t)((v & 0xDCu) | 0x00u);
            }
            t->write(t->ctx, reg, v);
            break;
        case 2:
            h = vt_fold(h, t->read(t->ctx, reg));
            break;
        case 3:
        case 4:
            t->tick(t->ctx, 1 + (int)((r >> 24) & 31u));
            break;
        case 5:
            t->tick(t->ctx, 1 + (int)((r >> 24) & 255u));
            break;
        case 6:
            t->pin(t->ctx, (int)((r >> 8) & 3u), (int)((r >> 12) & 1u));
            break;
        default:
            t->write(t->ctx, 13u, v);       /* IFR clear */
            h = vt_fold(h, t->read(t->ctx, 13u));
            break;
        }
        t->state(t->ctx, st);
        for (k = 0; k < 8; k++)
        {
            h = vt_fold(h, st[k]);
        }
        if ((i + 1) % VIA_TRACE_EVERY == 0)
        {
            out[i / VIA_TRACE_EVERY] = h;
        }
    }
}

/* Prints the hashes when VIA_TRACE_PRINT is set, else compares. */
static int via_trace_check(const char *name, const via_trace_t *t,
                           const uint64_t *golden)
{
    uint64_t got[VIA_TRACE_CHECKS];
    int i;
    int bad = 0;

    via_trace_run(t, got);
    if (getenv("VIA_TRACE_PRINT") != NULL)
    {
        for (i = 0; i < VIA_TRACE_CHECKS; i++)
        {
            printf("    0x%016llxull,\n", (unsigned long long)got[i]);
        }
        return 0;
    }
    for (i = 0; i < VIA_TRACE_CHECKS; i++)
    {
        if (got[i] != golden[i])
        {
            printf("FAIL %s: checkpoint %d differs\n", name, i);
            bad++;
        }
    }
    return bad;
}

#endif
