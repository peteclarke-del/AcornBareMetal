#include "tube_cpu.h"

#include <stdlib.h>
#include <string.h>

#include "../../cpu/cpu80186/cpu80186.h"
#include "../../cpu/cpu80186/cpu80186_host.h"
#include "../../cpu/cpu80186/iop80186.h"
#include "../../cpu/cpu80186/mem80186.h"

/* The 80186 second processor (Master 512): up to 1 MB of RAM with the 16 KB
 * client ROM repeated at the top, the Tube ULA on I/O ports &80 to &8E and a
 * one-channel DMA that the Tube's NMI steps by a byte.
 *
 * The simulator keeps its registers in static variables, so one 80186 Tube
 * exists at a time; nothing touches them outside run, so a second may be
 * built, loaded and destroyed while the first runs.
 * It counts instructions: the average cost is taken as 10
 * clocks. The Tube's IRQ is the 80186's interrupt 12, taken when interrupts
 * are enabled. */

#define CLIENT_ROM_SIZE 0x4000u
#define RAM_SIZE 0x100000u
#define CLOCKS_PER_INSTRUCTION 10

int cpu80186_left;

typedef struct
{
    tube_cpu_t base;
    tube_ula_t *ula;
    unsigned seen_gen;
    int held;
    int cold;
    unsigned ram_kb;
    int64_t credit;            /* clocks owed */
    uint8_t rom[CLIENT_ROM_SIZE];
    uint8_t ram[RAM_SIZE];
} para_t;

static para_t *current;

unsigned int copro_80186_tube_read(uint16_t addr)
{
    return tube_ula_para_read(current->ula, addr & 7u);
}

void copro_80186_tube_write(uint16_t addr, uint8_t data)
{
    tube_ula_para_write(current->ula, addr & 7u, data);
}

static void start(para_t *p)
{
    current = p;
    p->credit = 0;
    RomCopy(p->rom);
    reset();
    p->seen_gen = tube_ula_para_reset_gen(p->ula);
}

static void power_on(para_t *p)
{
    current = p;
    Cleari80186Ram(p->ram, p->ram_kb);
    start(p);
}

static void para_reset(tube_cpu_t *c)
{
    ((para_t *)c)->cold = 1;
}

static uint32_t para_run(tube_cpu_t *c, uint32_t budget)
{
    para_t *p = (para_t *)c;
    unsigned gen = tube_ula_para_reset_gen(p->ula);

    current = p;
    if (p->cold) {
        p->cold = 0;
        power_on(p);
    }
    if (tube_ula_para_reset(p->ula)) {
        p->held = 1;
        return budget;
    }
    if (p->held || gen != p->seen_gen) {
        p->held = 0;
        current = p;
        start(p);
    }
    p->credit += budget;
    while (p->credit > 0) {
        cpu80186_left = 1;
        exec86(1);
        p->credit -= CLOCKS_PER_INSTRUCTION;
        /* NMI is the DMA request; the IRQ is level sensitive. */
        if (tube_ula_para_nmi(p->ula))
            x86_dma();
        if (tube_ula_para_irq(p->ula) && ifl)
            intcall86(12);
    }
    return budget;
}

static int para_load_rom(tube_cpu_t *c, const uint8_t *data, size_t size)
{
    if (size != CLIENT_ROM_SIZE)
        return -1;
    memcpy(((para_t *)c)->rom, data, CLIENT_ROM_SIZE);
    return 0;
}

static uint8_t para_peek(const tube_cpu_t *c, uint32_t a)
{
    return ((const para_t *)c)->ram[a & (RAM_SIZE - 1u)];
}

static void para_poke(tube_cpu_t *c, uint32_t a, uint8_t v)
{
    ((para_t *)c)->ram[a & (RAM_SIZE - 1u)] = v;
}

static void para_destroy(tube_cpu_t *c)
{
    if (current == (para_t *)c)
        current = NULL;
    free(c);
}

static const tube_cpu_ops_t ops = {
    para_reset, para_run, para_load_rom, para_peek, para_poke, para_destroy,
};

static tube_cpu_t *create_80186(tube_ula_t *ula, const tube_cpu_cfg_t *cfg)
{
    para_t *p = (para_t *)calloc(1, sizeof *p);

    if (p == NULL)
        return NULL;
    p->base.ops = &ops;
    p->base.clock_hz = (cfg != NULL && cfg->clock_hz) ? cfg->clock_hz : 10000000u;
    p->ram_kb = (cfg != NULL && cfg->ram_kb) ? cfg->ram_kb : 512u;
    p->ula = ula;
    p->cold = 1;
    return &p->base;
}

const tube_cpu_def_t tube_def_80186 = {
    "80186", "80186 10 MHz (Master 512)",
    TUBE_HOST_MASTER,
    10000000u, 10000000u, 512, 2700, create_80186,
};
