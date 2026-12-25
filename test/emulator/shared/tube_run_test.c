#include "tube_run.h"

#include <stdio.h>
#include <stdlib.h>

static int failures;

#define CHECK(c) do { if (!(c)) { fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #c); failures++; } } while (0)

/* A parasite that counts its cycles and sends &5A on its 100th. */
typedef struct
{
    tube_cpu_t base;
    tube_ula_t *ula;
    uint64_t cycles;
    unsigned resets;
} fake_t;

static void f_reset(tube_cpu_t *c) { ((fake_t *)c)->cycles = 0; ((fake_t *)c)->resets++; }

static uint32_t f_run(tube_cpu_t *c, uint32_t budget)
{
    fake_t *f = (fake_t *)c;

    for (uint32_t i = 0; i < budget; i++)
        if (++f->cycles == 100)
            tube_ula_para_write(f->ula, 1, 0x5a);
    return budget;
}

static int f_load(tube_cpu_t *c, const uint8_t *d, size_t n) { (void)c; (void)d; return n == 4 ? 0 : -1; }
static uint8_t f_peek(const tube_cpu_t *c, uint32_t a) { (void)c; (void)a; return 0; }
static void f_poke(tube_cpu_t *c, uint32_t a, uint8_t v) { (void)c; (void)a; (void)v; }
static void f_destroy(tube_cpu_t *c) { free(c); }

static const tube_cpu_ops_t fake_ops = { f_reset, f_run, f_load, f_peek, f_poke, f_destroy };

static tube_cpu_t *f_create(tube_ula_t *u, const tube_cpu_cfg_t *cfg)
{
    fake_t *f = (fake_t *)calloc(1, sizeof *f);

    f->base.ops = &fake_ops;
    f->base.clock_hz = cfg && cfg->clock_hz ? cfg->clock_hz : 3000000u;
    f->ula = u;
    return &f->base;
}

static const tube_cpu_def_t fake_def = { "fake", "fake", TUBE_HOST_ALL, 3000000u, 3000000u, 64, 0, f_create };

static void test_clock(void)
{
    tube_cpu_cfg_t cfg = { 3000000u, 0, 0 };
    tube_t *t = tube_create(&fake_def, &cfg, TUBE_RUN_SAME);
    fake_t *f = (fake_t *)t->cpu;

    /* 3 MHz against 2 MHz: three parasite cycles for every two host cycles. */
    tube_run_to(t, 2000000);
    CHECK(f->cycles == 3000000);
    /* Odd steps lose nothing: the remainder carries. */
    for (uint64_t now = 2000001; now <= 2002000; now++)
        tube_run_to(t, now);
    CHECK(f->cycles == 3000000 + 3000);
    tube_run_to(t, 1000);                /* time never runs backwards */
    CHECK(f->cycles == 3003000);
    tube_destroy(t);

    cfg.clock_hz = 7000001u;
    t = tube_create(&fake_def, &cfg, TUBE_RUN_SAME);
    f = (fake_t *)t->cpu;
    for (uint64_t now = 1; now <= 4000000; now += 7)
        tube_run_to(t, now);
    tube_run_to(t, 4000000);
    CHECK(f->cycles == 4000000ull * 7000001ull / 2000000ull);
    tube_destroy(t);
}

static void test_catch_up(void)
{
    tube_t *t = tube_create(&fake_def, NULL, TUBE_RUN_SAME);

    /* 100 parasite cycles are 67 host cycles: before that the host sees
     * nothing, after it the byte. The read itself brings the parasite up. */
    CHECK(!(tube_host_read(t, 0, 60, 0) & 0x80));
    CHECK(tube_host_read(t, 0, 70, 0) & 0x80);
    CHECK(tube_host_read(t, 1, 70, 1) == 0x5a);
    tube_destroy(t);
}

static void test_reset_and_irq(void)
{
    tube_t *t = tube_create(&fake_def, NULL, TUBE_RUN_SAME);
    fake_t *f = (fake_t *)t->cpu;
    unsigned before = f->resets;

    tube_host_write(t, 0, 0x80 | TUBE_CTRL_Q, 0);
    tube_ula_para_write(&t->ula, 7, 1);
    CHECK(tube_irq(t, 10));
    tube_reset(t);
    CHECK(f->resets == before + 1);
    CHECK(!tube_irq(t, 10));
    CHECK(tube_load_rom(t, (const uint8_t *)"abcd", 4) == 0);
    CHECK(tube_load_rom(t, (const uint8_t *)"abc", 3) != 0);
    tube_rebase(t, 5000);
    tube_run_to(t, 5000);
    CHECK(f->cycles == 0);
    tube_destroy(t);
}

int main(void)
{
    test_clock();
    test_catch_up();
    test_reset_and_irq();
    if (failures) {
        fprintf(stderr, "%d failures\n", failures);
        return 1;
    }
    puts("tube_run: ok");
    return 0;
}
