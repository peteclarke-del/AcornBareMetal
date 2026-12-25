#ifndef TUBE_CPU_H
#define TUBE_CPU_H

#include <stddef.h>
#include <stdint.h>

#include "tube_ula.h"

/* A parasite processor behind the Tube ULA. Each CPU is one file that
 * supplies a definition; the machine finds it by id and runs it for a
 * number of its own clock cycles at a time. */

#define TUBE_HOST_B        0x01u
#define TUBE_HOST_BPLUS    0x02u
#define TUBE_HOST_MASTER   0x04u
#define TUBE_HOST_ELECTRON 0x08u
#define TUBE_HOST_ALL      0x0fu

typedef struct tube_cpu tube_cpu_t;

typedef struct
{
    uint32_t clock_hz;         /* 0 for the part's own clock */
    uint32_t ram_kb;           /* 0 for the default */
    unsigned host;             /* TUBE_HOST_*, picks the ROM patch */
} tube_cpu_cfg_t;

typedef struct
{
    void (*reset)(tube_cpu_t *c);
    /* Run for 'budget' parasite clock cycles; returns the cycles used. */
    uint32_t (*run)(tube_cpu_t *c, uint32_t budget);
    int (*load_rom)(tube_cpu_t *c, const uint8_t *data, size_t size);
    uint8_t (*peek)(const tube_cpu_t *c, uint32_t addr);
    void (*poke)(tube_cpu_t *c, uint32_t addr, uint8_t value);
    void (*destroy)(tube_cpu_t *c);
} tube_cpu_ops_t;

struct tube_cpu
{
    const tube_cpu_ops_t *ops;
    uint32_t clock_hz;
};

typedef struct
{
    const char *id;            /* "65c02", "65c102", "z80", ... */
    const char *title;
    unsigned host_models;      /* TUBE_HOST_* the part may be fitted to */
    uint32_t default_clock;    /* Hz of the real part */
    uint32_t max_clock;        /* Hz, the most a faster setting may ask */
    uint32_t ram_kb;           /* default size; also the most */
    uint32_t cost_k;           /* thousands of host instructions per 20 ms field */
    tube_cpu_t *(*create)(tube_ula_t *ula, const tube_cpu_cfg_t *cfg);
} tube_cpu_def_t;

extern const tube_cpu_def_t tube_def_65c02;
extern const tube_cpu_def_t tube_def_65c102;
extern const tube_cpu_def_t tube_def_z80;
extern const tube_cpu_def_t tube_def_6809;
extern const tube_cpu_def_t tube_def_80186;
extern const tube_cpu_def_t tube_def_arm2;

const tube_cpu_def_t *tube_cpu_find(const char *id);
/* Rewrite a client ROM's host Tube address for the Electron, in place.
 * Returns 0 when the ROM needs no patch or was patched, -1 for a Z80 or 80186
 * ROM that is not one of the two known images (it is left as it was). */
int tube_cpu_patch_for_electron(const tube_cpu_def_t *def, uint8_t *rom,
                                size_t size);
unsigned tube_cpu_count(void);
const tube_cpu_def_t *tube_cpu_at(unsigned index);

#endif
