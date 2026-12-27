#include "../../../src/emulator/bbc/bbc_machine.c"

#include "via_trace.h"

static const uint64_t golden[VIA_TRACE_CHECKS] = {
    0xff3583c108659a73ull,
    0xb61b22a2812a09f7ull,
    0xb9ee2b4344d6666full,
    0x384e0a2b95d9c4cdull,
    0x08791bff2647b1bfull,
    0x3e0b76014f61c631ull,
    0xb8f770d0f4ed6fbcull,
    0x769eea626625324bull,
    0xc6f5f1aa19ddde38ull,
    0x447f30214b583881ull,
    0x14c75ff6e18550f3ull,
    0xc7e7d06856da4e44ull,
    0xf622a224fc7a6a05ull,
    0xd3e69b0eb0dc3c2full,
    0x7223eeb9c0066418ull,
    0xb9e88b70a089d47dull,
    0xe26c5074664f95e8ull,
    0xa9eaa5733a5df3bdull,
    0xe9055380eaddb47dull,
    0x570ca4cb2f802d3bull,
};

static bbc_machine_t *g_m;

static void a_write(void *ctx, unsigned reg, uint8_t v)
{
    (void)ctx;
    bbc_via_write(g_m, &g_m->uservia, (uint8_t)reg, v, 1);
}

static uint8_t a_read(void *ctx, unsigned reg)
{
    (void)ctx;
    return bbc_via_read(g_m, &g_m->uservia, (uint8_t)reg, 1);
}

static void a_tick(void *ctx, int n)
{
    int i;

    (void)ctx;
    for (i = 0; i < n * 2; i++)
    {
        machine_tick(g_m, 1);
    }
}

static void a_pin(void *ctx, int which, int level)
{
    static const int pins[4] = {BBC_VIA_PIN_CB1, BBC_VIA_PIN_CB2,
                                BBC_VIA_PIN_CA1, BBC_VIA_PIN_CA2};

    (void)ctx;
    bbc_machine_via_pin(g_m, pins[which], level);
}

static void a_state(void *ctx, uint32_t out[8])
{
    const via6522_t *v = &g_m->uservia;

    (void)ctx;
    out[0] = v->ifr;
    out[1] = v->ier;
    out[2] = v->sr;
    out[3] = v->t1_counter;
    out[4] = v->t2_counter;
    out[5] = (uint32_t)via6522_cb1_level(v);
    out[6] = (uint32_t)via6522_cb2_level(v);
    out[7] = (uint32_t)((v->ifr & v->ier & 0x7Fu) != 0);
}

int main(void)
{
    via_trace_t t = {NULL, a_write, a_read, a_tick, a_pin, a_state};
    int bad;

    g_m = bbc_machine_create();
    bad = via_trace_check("bbc user via", &t, golden);
    bbc_machine_destroy(g_m);
    if (bad != 0)
    {
        return 1;
    }
    printf("via trace bbc: ok\n");
    return 0;
}
