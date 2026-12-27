#include "../../../src/emulator/electron/elk_ap5.c"

#include "via_trace.h"

static const uint64_t golden[VIA_TRACE_CHECKS] = {
    0x5fdfac8c1e43d176ull,
    0x17e4a798d68c0923ull,
    0xfe241f0966b51c6bull,
    0x6bbd2d7c0edf665full,
    0x7543be1558c25a6eull,
    0x899e16c842e1b511ull,
    0xc4dc0390c1c14de9ull,
    0x45d1fc4a4f2196feull,
    0x3df1c3bca7d70084ull,
    0xaa2c88fdceed78bcull,
    0x0d6e33173a8d017dull,
    0x98c4bcf96851afe6ull,
    0x63dfc0d42c37f6bdull,
    0xdf72c1811ab451caull,
    0x2f7ada174d3710bcull,
    0x2473d042c49e0504ull,
    0xc2dffd1a4a51e20full,
    0xa246942fe1d12eeeull,
    0xb7af40c846df9307ull,
    0x9844ad952cd257ddull,
};

static elk_ap5_t g_a;
static uint64_t g_now;

static void a_write(void *ctx, unsigned reg, uint8_t v)
{
    (void)ctx;
    elk_ap5_write(&g_a, reg, v);
}

static uint8_t a_read(void *ctx, unsigned reg)
{
    (void)ctx;
    return elk_ap5_read(&g_a, reg, 1);
}

static void a_tick(void *ctx, int n)
{
    (void)ctx;
    g_now += 2u * (uint64_t)n;
    elk_ap5_run(&g_a, g_now);
}

static void a_pin(void *ctx, int which, int level)
{
    (void)ctx;
    (void)which;
    (void)level;
}

static void a_state(void *ctx, uint32_t out[8])
{
    (void)ctx;
    out[0] = g_a.via.ifr;
    out[1] = g_a.via.ier;
    out[2] = g_a.via.sr;
    out[3] = g_a.via.t1_counter;
    out[4] = g_a.via.t2_counter;
    out[5] = (uint32_t)via6522_cb1_level(&g_a.via);
    out[6] = (uint32_t)via6522_cb2_level(&g_a.via);
    out[7] = (uint32_t)elk_ap5_irq(&g_a);
}

int main(void)
{
    via_trace_t t = {NULL, a_write, a_read, a_tick, a_pin, a_state};

    elk_ap5_init(&g_a);
    if (via_trace_check("ap5 via", &t, golden) != 0)
    {
        return 1;
    }
    printf("via trace ap5: ok\n");
    return 0;
}
