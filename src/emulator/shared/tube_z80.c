#include "tube_cpu.h"

#include <stdlib.h>
#include <string.h>

#include "../../cpu/yaze/simz80.h"

/* The Z80 second processor: 64 KB of RAM, the Tube ULA on I/O ports 0 to 7
 * (any port with the low three bits as the register) and a 4 KB boot ROM
 * overlaid at 0 until the first fetch from &8000 or above.
 *
 * The simulator keeps its registers in static variables, so one Z80 Tube
 * exists at a time; nothing touches them outside run, so a second may be
 * built, loaded and destroyed while the first runs.
 * It counts instructions, not cycles: the average cost is
 * taken as 4.6 clocks, the figure PiTubeDirect's timing measurements give. */

#define ROM_SIZE 0x1000u
#define SLICE 8
#define TENTHS_PER_INSTRUCTION 46

int yaze_left;

typedef struct
{
    tube_cpu_t base;
    tube_ula_t *ula;
    unsigned seen_gen;
    int held;
    int rom_mapped;
    uint64_t credit;           /* tenths of a clock not yet run */
    uint8_t rom[ROM_SIZE];
    uint8_t ram[0x10000];
} para_t;

/* The simulator's memory and I/O hooks reach the machine through this. */
static para_t *current;

unsigned char copro_z80_read_mem(unsigned int addr)
{
    para_t *p = current;

    addr &= 0xffffu;
    if (addr >= 0x8000u)
        p->rom_mapped = 0;
    if (p->rom_mapped)
        return p->rom[addr & (ROM_SIZE - 1u)];
    return p->ram[addr];
}

void copro_z80_write_mem(unsigned int addr, unsigned char data)
{
    current->ram[addr & 0xffffu] = data;
}

unsigned char copro_z80_read_io(unsigned int addr)
{
    return tube_ula_para_read(current->ula, addr & 7u);
}

void copro_z80_write_io(unsigned int addr, unsigned char data)
{
    tube_ula_para_write(current->ula, addr & 7u, data);
}

static void start(para_t *p)
{
    current = p;
    p->rom_mapped = 1;
    p->credit = 0;
    simz80_reset();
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
    p->credit += (uint64_t)budget * 10u;
    while (p->credit >= (uint64_t)TENTHS_PER_INSTRUCTION * SLICE) {
        yaze_left = SLICE;
        simz80_execute(SLICE);
        p->credit -= (uint64_t)TENTHS_PER_INSTRUCTION * SLICE;
        if (tube_ula_para_nmi(p->ula)) {
            p->rom_mapped = 1;
            simz80_NMI();
        }
        if (tube_ula_para_irq(p->ula) && simz80_is_IRQ_enabled())
            simz80_IRQ();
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

static tube_cpu_t *create_z80(tube_ula_t *ula, const tube_cpu_cfg_t *cfg)
{
    para_t *p = (para_t *)calloc(1, sizeof *p);

    if (p == NULL)
        return NULL;
    p->base.ops = &ops;
    p->base.clock_hz = (cfg != NULL && cfg->clock_hz) ? cfg->clock_hz : 6000000u;
    p->ula = ula;
    p->held = 1;
    return &p->base;
}

const tube_cpu_def_t tube_def_z80 = {
    "z80", "Z80 6 MHz",
    TUBE_HOST_B | TUBE_HOST_BPLUS | TUBE_HOST_MASTER | TUBE_HOST_ELECTRON,
    6000000u, 6000000u, 64, 2800, create_z80,
};
