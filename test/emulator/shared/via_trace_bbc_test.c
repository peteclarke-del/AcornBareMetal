#include "../../../src/emulator/bbc/bbc_machine.c"

#include "via_trace.h"

static const uint64_t golden[VIA_TRACE_CHECKS] = {
    0x8e4cb61b50651b73ull,
    0xed2e306ef392fb8aull,
    0x1c473cd563fa1004ull,
    0x201d30f83bec37c9ull,
    0x0d2eba7cb6808500ull,
    0x6a8450df58aa68a2ull,
    0xa0d683993e5e5645ull,
    0x56aa39b468d3b9d1ull,
    0xf10ac4895598c12eull,
    0x5bf4de3117d1c5eaull,
    0x527c358bd9baa207ull,
    0x18d940428430bbf4ull,
    0x3504147bdaf3ae86ull,
    0x98c039b4dbf4b16dull,
    0x1074aa3ecfb8a91full,
    0xb7d087c815bd4410ull,
    0x90c96a3ca7145720ull,
    0x3e50b9e8a9cff85bull,
    0x51e752bca499a283ull,
    0xbeff39ad67060dc3ull,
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
    bbc_via_sync(g_m, &g_m->uservia);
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
