#include "../../../src/emulator/bbc/bbc_machine.c"

#include "via_trace.h"

static const uint64_t golden[VIA_TRACE_CHECKS] = {
    0x474289f618fbaaebull,
    0xd7afee38da4eda7dull,
    0x4edd9f30a4a4cf35ull,
    0x1bc4b95c35290a2cull,
    0xb422e739ed34e0c9ull,
    0x790b035d54094819ull,
    0x922f5cae23a2857bull,
    0xdd3b383b9b1adc7cull,
    0x3bb359bbf5039175ull,
    0xe7b1d3bbdb1337fcull,
    0x7e9af77ab294be9eull,
    0xbe23f63f6e3a7039ull,
    0xc827c6500c30c0efull,
    0xea384bdfa732a130ull,
    0x7a743756de6d3d62ull,
    0xa986a3cc3eeacadaull,
    0xab6b23d9b07ae86aull,
    0xd0435fa79ad2adb3ull,
    0xeb6c7b5d2c8b1f9cull,
    0x5e856d042f09320aull,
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
