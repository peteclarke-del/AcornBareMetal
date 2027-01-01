#include "tube_cpu.h"

#include <stdlib.h>
#include <string.h>

#include <qe6502/qe6502.h>

/* The 6502 second processor: 64 KB of RAM, the Tube ULA at &FEF8 and a
 * 2 KB boot ROM overlaid at &F800 until the first access to the ULA.
 * The board carries a CMOS 65SC02 at 3 MHz, which has the 65C02 additions
 * without the Rockwell bit instructions: the 65SC12 opcode set. A faster
 * clock stands for an accelerated board with a full 65C02. The Master
 * Turbo's 65SC102 is the same machine at 4 MHz (docs/cpu-accuracy.md). */

#define ROM_SIZE 0x800u

typedef struct
{
    tube_cpu_t base;
    tube_ula_t *ula;
    qe6502_t cpu;
    qe6502_tick_t tick;
    uint8_t model;
    unsigned seen_gen;
    int held;
    int rom_mapped;
    uint8_t rom[ROM_SIZE];
    uint8_t ram[0x10000];
} para_t;

static uint8_t mem_read(para_t *p, uint16_t a)
{
    if ((a & 0xfff8u) == 0xfef8u) {
        p->rom_mapped = 0;
        return tube_ula_para_read(p->ula, a & 7u);
    }
    if (p->rom_mapped && a >= 0xf000u)
        return p->rom[a & (ROM_SIZE - 1u)];
    return p->ram[a];
}

static void mem_write(para_t *p, uint16_t a, uint8_t v)
{
    if ((a & 0xfff8u) == 0xfef8u) {
        p->rom_mapped = 0;
        tube_ula_para_write(p->ula, a & 7u, v);
        return;
    }
    p->ram[a] = v;
}

static void start(para_t *p)
{
    p->cpu = qe6502_setup(p->model);
    p->rom_mapped = 1;
    p->tick = qe6502_restart(&p->cpu);
    p->seen_gen = tube_ula_para_reset_gen(p->ula);
}

static void para_reset(tube_cpu_t *c)
{
    start((para_t *)c);
}

static uint32_t para_run(tube_cpu_t *c, uint32_t budget)
{
    para_t *p = (para_t *)c;
    unsigned gen = tube_ula_para_reset_gen(p->ula);

    if (tube_ula_para_reset(p->ula)) {
        p->held = 1;
        return budget;
    }
    if (p->held || gen != p->seen_gen) {
        p->held = 0;
        start(p);
    }
    /* The levels are asked for again only when the ULA says something they
     * depend on has moved; the core still gets them every cycle. */
    unsigned lines_gen = tube_ula_line_gen(p->ula) - 1u;
    uint8_t irq = 0, nmi = 0;

    for (uint32_t i = 0; i < budget; i++) {
        qe6502_tick_t t = p->tick;
        uint8_t data;
        unsigned g;

        if (qe6502_is_write(t)) {
            data = t.bus;
            mem_write(p, t.address, data);
        } else {
            data = mem_read(p, t.address);
        }
        g = tube_ula_line_gen(p->ula);
        if (g != lines_gen) {
            __atomic_thread_fence(__ATOMIC_ACQUIRE);
            irq = (uint8_t)tube_ula_para_irq(p->ula);
            nmi = (uint8_t)tube_ula_para_nmi_level(p->ula);
            lines_gen = g;
        }
        qe6502_irq_assert(&p->cpu, irq);
        qe6502_nmi_assert(&p->cpu, nmi);
        p->tick = qe6502_tick(&p->cpu, data);
    }
    return budget;
}

/* A 4 KB image carries the 2 KB boot code in its upper half. */
static int para_load_rom(tube_cpu_t *c, const uint8_t *data, size_t size)
{
    para_t *p = (para_t *)c;

    if (size != ROM_SIZE && size != 2 * ROM_SIZE)
        return -1;
    memcpy(p->rom, data + (size - ROM_SIZE), ROM_SIZE);
    return 0;
}

static uint8_t para_peek(const tube_cpu_t *c, uint32_t a)
{
    return ((const para_t *)c)->ram[a & 0xffffu];
}

static void para_poke(tube_cpu_t *c, uint32_t a, uint8_t v)
{
    ((para_t *)c)->ram[a & 0xffffu] = v;
}

static void para_destroy(tube_cpu_t *c)
{
    free(c);
}

static const tube_cpu_ops_t ops = {
    para_reset, para_run, para_load_rom, para_peek, para_poke, para_destroy,
};

static tube_cpu_t *create(tube_ula_t *ula, const tube_cpu_cfg_t *cfg,
                          uint32_t clock, uint8_t model)
{
    para_t *p = (para_t *)calloc(1, sizeof *p);

    if (p == NULL)
        return NULL;
    p->base.ops = &ops;
    p->base.clock_hz = (cfg != NULL && cfg->clock_hz) ? cfg->clock_hz : clock;
    p->ula = ula;
    p->model = model;
    start(p);
    return &p->base;
}

static tube_cpu_t *create_65c02(tube_ula_t *ula, const tube_cpu_cfg_t *cfg)
{
    int fast = cfg != NULL && cfg->clock_hz > 3000000u;

    return create(ula, cfg, 3000000u,
                  fast ? qe6502_model_wdc : qe6502_model_65c12);
}

static tube_cpu_t *create_65c102(tube_ula_t *ula, const tube_cpu_cfg_t *cfg)
{
    return create(ula, cfg, 4000000u, qe6502_model_65c12);
}

const tube_cpu_def_t tube_def_65c02 = {
    "65c02", "6502 second processor, 3 MHz",
    TUBE_HOST_B | TUBE_HOST_BPLUS | TUBE_HOST_MASTER | TUBE_HOST_ELECTRON,
    3000000u, 8000000u, 64, 5500, create_65c02,
};

const tube_cpu_def_t tube_def_65c102 = {
    "65c102", "65C102 co-processor, 4 MHz",
    TUBE_HOST_MASTER,
    4000000u, 8000000u, 64, 7300, create_65c102,
};
