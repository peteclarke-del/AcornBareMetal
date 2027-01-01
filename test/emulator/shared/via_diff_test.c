/* Differential test: a VIA advanced to a time against the per-cycle model.
 *
 * A is driven by ref_tick, a copy of the one-cycle definition, so the shipping
 * header is free to change. B is driven by run_to. Both see the same random
 * register accesses, wire edges and spans; the whole state, the interrupt line
 * and every output level are compared after each step. */

#include "via6522.h"

#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void ref_tick(via6522_t *v)
{
    if (v->pulse != 0u)
    {
        via6522_pulse_end(v);
    }
    if (v->sr_run != 0u)
    {
        via6522_sr_tick(v);
    }
    if (v->t1_reload != 0u)
    {
        v->t1_counter = v->t1_latch;
        v->t1_reload = 0u;
    }
    else if (v->t1_counter-- == 0u && v->t1_running != 0)
    {
        v->ifr |= 0x40u;
        if ((v->acr & 0x40u) != 0u)
        {
            v->t1_reload = 1u;
            v->pb7_out ^= 1u;
        }
        else
        {
            v->t1_running = 0;
            v->pb7_out = 1u;
        }
    }
    if ((v->acr & 0x20u) == 0u)
    {
        v->t2_counter--;
        if (v->t2_counter == 0xFFFFu && v->t2_running != 0)
        {
            v->ifr |= 0x20u;
            v->t2_running = 0;
        }
    }
}

static uint64_t rng_state;
static unsigned rnd(unsigned n)
{
    rng_state ^= rng_state << 13;
    rng_state ^= rng_state >> 7;
    rng_state ^= rng_state << 17;
    return (unsigned)((rng_state >> 11) % n);
}

static unsigned wire_calls[2];
static void wires_count(void *ctx)
{
    (*(unsigned *)ctx)++;
}
static uint8_t pins_any(void *ctx, int port_b)
{
    (void)ctx;
    return (uint8_t)(port_b != 0 ? 0xA5u : 0x5Au);
}

static void fresh(via6522_t *v, unsigned *calls)
{
    memset(v, 0, sizeof(*v));
    via6522_reset(v);
    v->cb1_ext = 1;
    v->pins = pins_any;
    v->wires = wires_count;
    v->wires_ctx = calls;
}

static int failures;

static int same(const via6522_t *a, const via6522_t *b)
{
    return memcmp(a, b, offsetof(via6522_t, wires_ctx)) == 0 && wire_calls[0] == wire_calls[1] &&
           via6522_irq(a) == via6522_irq(b) &&
           via6522_cb1_level(a) == via6522_cb1_level(b) &&
           via6522_cb2_level(a) == via6522_cb2_level(b) &&
           via6522_ca2_level(a) == via6522_ca2_level(b);
}

/* Nothing but the counters may differ from 'snap' before the due cycle. */
static int quiet_since(const via6522_t *a, const via6522_t *snap)
{
    via6522_t t;

    memcpy(&t, a, sizeof(t));
    t.t1_counter = snap->t1_counter;
    t.t2_counter = snap->t2_counter;
    return memcmp(&t, snap, offsetof(via6522_t, wires_ctx)) == 0;
}

static void report(const char *what, unsigned seed, unsigned long op, const via6522_t *a,
                   const via6522_t *b)
{
    const unsigned char *pa = (const unsigned char *)a;
    const unsigned char *pb = (const unsigned char *)b;
    size_t i;

    for (i = 0; i < sizeof(*a); i++)
    {
        if (pa[i] != pb[i])
        {
            break;
        }
    }
    printf("FAIL seed %u op %lu (%s): byte %zu differs\n", seed, op, what, i);
    failures++;
}

static const uint8_t acr_pick[] = { 0x00, 0x40, 0x80, 0xC0, 0x20, 0x60, 0x04, 0x08, 0x0C, 0x10,
                                    0x14, 0x18, 0x1C, 0x44, 0x5C, 0x01, 0x02, 0x23 };

static unsigned pick_value(unsigned reg)
{
    switch (reg)
    {
    case 0x4: case 0x6: case 0x8: return rnd(3) == 0 ? rnd(256) : rnd(24);
    case 0x5: case 0x7: case 0x9: return rnd(4) == 0 ? rnd(256) : 0;
    case 0xB: return rnd(4) == 0 ? rnd(256) : acr_pick[rnd(sizeof(acr_pick))];
    case 0xE: return rnd(2) != 0 ? (0x80u | rnd(128)) : rnd(128);
    case 0xD: return rnd(2) != 0 ? 0x7Fu : rnd(128);
    default: return rnd(256);
    }
}

/* One access or edge, applied to both. */
static void op_both(via6522_t *a, via6522_t *b)
{
    unsigned kind = rnd(16);
    unsigned reg = 2 + rnd(13);
    unsigned val;
    int lvl = (int)rnd(2);
    via6522_t *v[2];
    int i;

    v[0] = a;
    v[1] = b;
    val = pick_value(reg);
    for (i = 0; i < 2; i++)
    {
        via6522_t *x = v[i];

        switch (kind)
        {
        case 0: via6522_set_ca1(x, lvl); break;
        case 1: via6522_set_ca2(x, lvl); break;
        case 2: via6522_set_cb1(x, lvl); break;
        case 3: via6522_set_cb2(x, lvl); break;
        case 4: via6522_set_pb6(x, lvl); break;
        case 5: via6522_port_a_access(x, lvl); break;
        case 6: via6522_port_b_access(x, lvl); break;
        case 7: via6522_wire_update(x); break;
        case 8: case 9: (void)via6522_read(x, reg, 1); break;
        default: via6522_write(x, reg, (uint8_t)val); break;
        }
    }
}

static uint64_t span_len(const via6522_t *a)
{
    unsigned r = rnd(100);

    if (r < 55)
    {
        return 1 + rnd(8);
    }
    if (r < 80)
    {
        return 1 + rnd(300);
    }
    if (r < 93)
    {
        /* End on, just before or just after a counter zero. */
        unsigned base = rnd(2) != 0 ? a->t1_counter : a->t2_counter;
        int d = (int)rnd(5) - 2;
        int64_t n = (int64_t)base + 1 + d;

        return n < 1 ? 1 : (uint64_t)n;
    }
    return 1 + rnd(140000);
}

static void run_seed(unsigned seed, unsigned long ops)
{
    via6522_t a, b, snap;
    uint64_t clock = 0, due;
    unsigned long op;

    rng_state = 0x9E3779B97F4A7C15ull ^ ((uint64_t)seed * 0x100000001B3ull);
    wire_calls[0] = wire_calls[1] = 0;
    fresh(&a, &wire_calls[0]);
    fresh(&b, &wire_calls[1]);
    for (op = 0; op < ops && failures == 0; op++)
    {
        uint64_t n = span_len(&a);
        uint64_t end = clock + n;

        op_both(&a, &b);
        if (!same(&a, &b))
        {
            report("access", seed, op, &a, &b);
            return;
        }
        snap = b;
        due = via6522_due(&b);
        /* B is brought to the end in random chunks, A ticks every cycle. */
        while (clock < end)
        {
            uint64_t chunk = rnd(3) == 0 ? end - clock : 1 + rnd(40);
            uint64_t stop = clock + chunk < end ? clock + chunk : end;

            while (clock < stop)
            {
                ref_tick(&a);
                clock++;
                if (clock < due && !quiet_since(&a, &snap))
                {
                    report("due too late", seed, op, &a, &snap);
                    return;
                }
            }
            via6522_run_to(&b, clock);
            if (!same(&a, &b))
            {
                report("span", seed, op, &a, &b);
                return;
            }
        }
    }
}

int main(void)
{
    unsigned seed;

    for (seed = 1; seed <= 24; seed++)
    {
        run_seed(seed, 6000);
    }
    if (failures != 0)
    {
        return 1;
    }
    printf("via_diff_test: ok\n");
    return 0;
}
