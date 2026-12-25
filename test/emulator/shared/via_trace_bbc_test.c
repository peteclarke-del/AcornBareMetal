#include "../../../src/emulator/bbc/bbc_machine.c"

#include "via_trace.h"

static const uint64_t golden[VIA_TRACE_CHECKS] = {
    0x4530e867978bb509ull,
    0xe9eb540f47750197ull,
    0xdbc14176ad1dceeeull,
    0x58bcb04d64e6e2d5ull,
    0x4310243a42eb6ef4ull,
    0xfbac553de4f69614ull,
    0xc30a6d045334c838ull,
    0x5b7a608eca4d9adaull,
    0x6b555840d5ba3704ull,
    0xa4319aa51d3a3cadull,
    0xd7995a571cc748f5ull,
    0xb82dd4c9b6c28459ull,
    0xadbf1171cc2def4aull,
    0x717e18da1dbea4dbull,
    0x0ad703aecad2a1fdull,
    0x7b1cf94d1519c67eull,
    0xb72e1c45b18b13c1ull,
    0xc6e4a01d53feb8fdull,
    0xdbcfed0963a5bb5bull,
    0xf7845619b0abf123ull,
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
