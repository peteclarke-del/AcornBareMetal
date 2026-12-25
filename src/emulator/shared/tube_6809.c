#include "tube_cpu.h"

#include <stdlib.h>
#include <string.h>

#include "../../cpu/mc6809nc/mc6809.h"

/* The 6809 second processor: 64 KB of RAM, the Tube ULA at &FEE0 to &FEEF
 * (registers on the low three address bits) and a 2 KB boot ROM that answers
 * every read until the first ULA access.
 *
 * The simulator keeps its registers in static variables, so one 6809 Tube
 * exists at a time; nothing touches them outside run, so a second may be
 * built, loaded and destroyed while the first runs.
 * It reports the cycles each slice used. */

#define ROM_SIZE 0x800u
#define SLICE 8
/* More cycles than SLICE instructions can use; the simulator needs a budget. */
#define NOMINAL 512
/* A halted CPU waiting for an interrupt (SYNC) uses a nominal 4 clocks. */
#define SYNC_CYCLES (4 * SLICE)

int mc6809_left;

typedef struct
{
    tube_cpu_t base;
    tube_ula_t *ula;
    unsigned seen_gen;
    int held;
    int rom_mapped;
    int64_t credit;            /* clocks owed; a slice may overrun it */
    uint8_t rom[ROM_SIZE];
    uint8_t ram[0x10000];
} para_t;

static para_t *current;

uint8_t copro_mc6809nc_read(uint16_t addr)
{
    para_t *p = current;

    if ((addr & 0xfff0u) == 0xfee0u) {
        p->rom_mapped = 0;
        return tube_ula_para_read(p->ula, addr & 7u);
    }
    return p->rom_mapped ? p->rom[addr & (ROM_SIZE - 1u)] : p->ram[addr];
}

void copro_mc6809nc_write(uint16_t addr, uint8_t data)
{
    para_t *p = current;

    if ((addr & 0xfff0u) == 0xfee0u) {
        p->rom_mapped = 0;
        tube_ula_para_write(p->ula, addr & 7u, data);
        return;
    }
    p->ram[addr] = data;
}

static void start(para_t *p)
{
    current = p;
    p->rom_mapped = 1;
    p->credit = 0;
    mc6809nc_reset();
    p->seen_gen = tube_ula_para_reset_gen(p->ula);
}

static void para_reset(tube_cpu_t *c)
{
    ((para_t *)c)->held = 1;
}

static uint32_t para_run(tube_cpu_t *c, uint32_t budget)
{
    para_t *p = (para_t *)c;
    unsigned gen = tube_ula_para_reset_gen(p->ula);

    current = p;
    if (tube_ula_para_reset(p->ula)) {
        p->held = 1;
        return budget;
    }
    if (p->held || gen != p->seen_gen) {
        p->held = 0;
        start(p);
    }
    p->credit += budget;
    while (p->credit > 0) {
        int used;

        mc6809_left = SLICE;
        used = mc6809nc_execute(NOMINAL);
        if (used >= NOMINAL)
            used = SYNC_CYCLES;
        p->credit -= used;
        /* The Tube's NMI is the 6809's IRQ and its IRQ the fast one. */
        if (tube_ula_para_nmi(p->ula))
            mc6809nc_request_irq(1);
        if (tube_ula_para_irq(p->ula))
            mc6809nc_request_firq(1);
    }
    return budget;
}

static int para_load_rom(tube_cpu_t *c, const uint8_t *data, size_t size)
{
    if (size != ROM_SIZE)
        return -1;
    memcpy(((para_t *)c)->rom, data, ROM_SIZE);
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
    if (current == (para_t *)c)
        current = NULL;
    free(c);
}

static const tube_cpu_ops_t ops = {
    para_reset, para_run, para_load_rom, para_peek, para_poke, para_destroy,
};

static tube_cpu_t *create_6809(tube_ula_t *ula, const tube_cpu_cfg_t *cfg)
{
    para_t *p = (para_t *)calloc(1, sizeof *p);

    if (p == NULL)
        return NULL;
    p->base.ops = &ops;
    p->base.clock_hz = (cfg != NULL && cfg->clock_hz) ? cfg->clock_hz : 2000000u;
    p->ula = ula;
    p->held = 1;
    return &p->base;
}

const tube_cpu_def_t tube_def_6809 = {
    "6809", "6809 2 MHz",
    TUBE_HOST_B | TUBE_HOST_BPLUS | TUBE_HOST_MASTER | TUBE_HOST_ELECTRON,
    2000000u, 2000000u, 64, 1100, create_6809,
};
