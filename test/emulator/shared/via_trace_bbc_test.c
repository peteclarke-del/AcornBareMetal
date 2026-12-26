#include "../../../src/emulator/bbc/bbc_machine.c"

#include "via_trace.h"

static const uint64_t golden[VIA_TRACE_CHECKS] = {
    0xde7d8980294becf3ull,
    0x2ada23e85ab142f7ull,
    0xf5b9adcb77ad82efull,
    0x39d74f23d8649a4dull,
    0xdfa06ad4218de43full,
    0x65242215709dcc31ull,
    0xc2ed4120211e66bcull,
    0xbdebf8ff1c25dccbull,
    0x2a2b91889dff12b8ull,
    0x9f779de0fa366e01ull,
    0xb4e78b49d402f473ull,
    0xf8df3d89941d10c4ull,
    0x18f09e0970567285ull,
    0x1ec2e01892c0602full,
    0xad7e178ab8d2d018ull,
    0xe45f0b4a6254defdull,
    0xf8896eb0b57b98e8ull,
    0xd478adc08450013dull,
    0xe204bee2c74b26fdull,
    0x360a2f33dfb4547bull,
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
