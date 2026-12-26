#include "../../../src/emulator/electron/elk_ap5.c"

#include "via_trace.h"

static const uint64_t golden[VIA_TRACE_CHECKS] = {
    0x70e459561c86f212ull,
    0x764cb91918245151ull,
    0x00ef16caed45ea4eull,
    0x8f83d34e8e34f2b7ull,
    0x724051e8b5ee728eull,
    0x4bd4a2f98ae388fcull,
    0xfa5283be22982d39ull,
    0x7abce6c79722fab2ull,
    0x9d980dbf1b02be51ull,
    0x252244426e0a7ba3ull,
    0x5f11d0e2355b73c9ull,
    0x79cc5a4ca24985c8ull,
    0xe90041b9ffbe3f89ull,
    0xba37d46916cee130ull,
    0xc7a08ef537d31f35ull,
    0x7b8d6e43c20b2c0bull,
    0x22ec326124799c2aull,
    0xa143df5adedcbce4ull,
    0x1cecd96fd507f1ceull,
    0xa8ae6a6b3dfb0f0full,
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
