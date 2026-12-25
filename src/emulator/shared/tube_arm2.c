#include "tube_cpu.h"

#include <stdlib.h>
#include <string.h>

#include "../../cpu/mame_arm/arm.h"
#include "../../cpu/mame_arm/arm_host.h"

/* The ARM2 second processor: 4 MB of RAM at 0, the Tube ULA at &01000000 on
 * word addresses (register in bits 2 to 4) and the 16 KB client ROM at
 * &03000000. On reset the ROM's first word is copied to address 0 for the
 * reset vector.
 *
 * The simulator keeps its registers in static variables, so one ARM2 Tube
 * exists at a time; nothing touches them outside run, so a second may be
 * built, loaded and destroyed while the first runs.
 * It counts instructions: the average cost is taken as 2
 * clocks. The Tube's NMI is the FIQ and its IRQ the IRQ. */

#define ROM_BYTES 0x4000u
#define RAM_BYTES (4u * 1024u * 1024u)
#define RAM_MASK8 0x003fffffu
#define RAM_MASK32 0x003ffffcu
#define ROM_MASK8 0x00003fffu
#define ROM_MASK32 0x00003ffcu
#define SLICE 8
#define CLOCKS_PER_INSTRUCTION 2

int arm_left;

typedef struct
{
    tube_cpu_t base;
    tube_ula_t *ula;
    unsigned seen_gen;
    int held;
    int cold;
    int64_t credit;            /* clocks owed */
    uint8_t rom[ROM_BYTES];
    uint8_t ram[RAM_BYTES];
} para_t;

static para_t *current;

static uint32_t load32(const uint8_t *p)
{
    uint32_t v;

    memcpy(&v, p, sizeof v);
    return v;
}

UINT8 copro_arm2_read8(unsigned int addr)
{
    para_t *p = current;

    switch ((addr >> 24) & 3u) {
    case 0:
        return p->ram[addr & RAM_MASK8];
    case 1:
        return tube_ula_para_read(p->ula, (addr >> 2) & 7u);
    case 3:
        return p->rom[addr & ROM_MASK8];
    default:
        return 0;
    }
}

UINT32 copro_arm2_read32(unsigned int addr)
{
    para_t *p = current;
    UINT32 result;

    switch ((addr >> 24) & 3u) {
    case 0:
        result = load32(p->ram + (addr & RAM_MASK32));
        break;
    case 1:
        result = tube_ula_para_read(p->ula, (addr >> 2) & 7u);
        break;
    case 3:
        result = load32(p->rom + (addr & ROM_MASK32));
        break;
    default:
        result = 0;
        break;
    }
    /* An unaligned read rotates the word. */
    switch (addr & 3u) {
    case 1:
        return (result << 24) | (result >> 8);
    case 2:
        return (result << 16) | (result >> 16);
    case 3:
        return (result << 8) | (result >> 24);
    default:
        return result;
    }
}

void copro_arm2_write8(unsigned int addr, UINT8 data)
{
    para_t *p = current;

    switch ((addr >> 24) & 3u) {
    case 0:
        p->ram[addr & RAM_MASK8] = data;
        break;
    case 1:
        tube_ula_para_write(p->ula, (addr >> 2) & 7u, data);
        break;
    default:
        break;
    }
}

void copro_arm2_write32(unsigned int addr, UINT32 data)
{
    para_t *p = current;

    switch ((addr >> 24) & 3u) {
    case 0:
        memcpy(p->ram + (addr & RAM_MASK32), &data, sizeof data);
        break;
    case 1:
        tube_ula_para_write(p->ula, (addr >> 2) & 7u, (uint8_t)data);
        break;
    default:
        break;
    }
}

static void start(para_t *p)
{
    current = p;
    p->credit = 0;
    memcpy(p->ram, p->rom, 4);
    arm2_device_reset();
    p->seen_gen = tube_ula_para_reset_gen(p->ula);
}

static void power_on(para_t *p)
{
    current = p;
    memset(p->ram, 0, RAM_BYTES);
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
        start(p);
    }
    p->credit += budget;
    while (p->credit > 0) {
        arm_left = SLICE;
        arm2_execute_run(SLICE);
        p->credit -= (int64_t)CLOCKS_PER_INSTRUCTION * SLICE;
        if (tube_ula_para_nmi(p->ula))
            arm2_execute_set_input(ARM_FIRQ_LINE, 1);
        arm2_execute_set_input(ARM_IRQ_LINE, tube_ula_para_irq(p->ula));
    }
    return budget;
}

static int para_load_rom(tube_cpu_t *c, const uint8_t *data, size_t size)
{
    if (size != ROM_BYTES)
        return -1;
    memcpy(((para_t *)c)->rom, data, ROM_BYTES);
    return 0;
}

static uint8_t para_peek(const tube_cpu_t *c, uint32_t a)
{
    return ((const para_t *)c)->ram[a & RAM_MASK8];
}

static void para_poke(tube_cpu_t *c, uint32_t a, uint8_t v)
{
    ((para_t *)c)->ram[a & RAM_MASK8] = v;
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

static tube_cpu_t *create_arm2(tube_ula_t *ula, const tube_cpu_cfg_t *cfg)
{
    para_t *p = (para_t *)calloc(1, sizeof *p);

    if (p == NULL)
        return NULL;
    p->base.ops = &ops;
    p->base.clock_hz = (cfg != NULL && cfg->clock_hz) ? cfg->clock_hz : 8000000u;
    p->ula = ula;
    p->cold = 1;
    return &p->base;
}

const tube_cpu_def_t tube_def_arm2 = {
    "arm2", "ARM2 8 MHz",
    TUBE_HOST_B | TUBE_HOST_BPLUS | TUBE_HOST_MASTER | TUBE_HOST_ELECTRON,
    8000000u, 8000000u, 4096, 18000, create_arm2,
};
