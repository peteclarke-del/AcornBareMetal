#include "../../../src/emulator/electron/elk_ap5.c"

#include "via_trace.h"

static const uint64_t golden[VIA_TRACE_CHECKS] = {
    0x66fc66924b794176ull,
    0x9cea066e6b10b923ull,
    0xdfa6c23826b4522dull,
    0x7945dee14638cf65ull,
    0x8ffc7429eee742f7ull,
    0xf1b6d88aa2d90c3bull,
    0xc92f02032cc451abull,
    0x4220b1be7a680d09ull,
    0x4177cb73d9039d1bull,
    0x31b65016599da949ull,
    0x0620659ca1d00d61ull,
    0xbf5305462f12b403ull,
    0xa92687a610748320ull,
    0x5fff978df4a8474aull,
    0x034ee9a2634aea5eull,
    0xe327b34bbdb61beeull,
    0xa4f7a77f3f99a789ull,
    0x53ad9aabeac3c11eull,
    0x734b2a25ac7c590aull,
    0xd93885a1fe5a5247ull,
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
