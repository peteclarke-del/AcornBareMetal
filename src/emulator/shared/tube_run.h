#ifndef TUBE_RUN_H
#define TUBE_RUN_H

#include "tube_cpu.h"

/* The Tube a machine owns: the ULA, one parasite and the clock that ties
 * the parasite to the host's 2 MHz cycle count.
 *
 * Same-core mode runs the parasite from the host's own calls, so a run is
 * exact and repeatable. The machine calls tube_run_to before every host
 * access to the Tube and before it samples the interrupt line, and every
 * few host cycles in between. */

#define TUBE_HOST_HZ 2000000u

enum { TUBE_RUN_SAME = 0, TUBE_RUN_OWN = 1 };

typedef struct
{
    tube_ula_t ula;
    tube_cpu_t *cpu;
    const tube_cpu_def_t *def;
    uint64_t host_cycles;      /* host cycles accounted so far */
    uint64_t frac;             /* parasite cycles times host Hz not yet run */
    uint64_t para_cycles;      /* parasite cycles run, for statistics */
    int mode;
} tube_t;

tube_t *tube_create(const tube_cpu_def_t *def, const tube_cpu_cfg_t *cfg, int mode);
void tube_destroy(tube_t *t);

/* BREAK on the host: the ULA and the parasite restart. */
void tube_reset(tube_t *t);
/* Make 'now' the accounted time without running the parasite. */
void tube_rebase(tube_t *t, uint64_t now);
int tube_load_rom(tube_t *t, const uint8_t *data, size_t size);

/* Host side, at host cycle 'now'. */
uint8_t tube_host_read(tube_t *t, unsigned reg, uint64_t now, int effects);
void tube_host_write(tube_t *t, unsigned reg, uint8_t value, uint64_t now);
int tube_irq(tube_t *t, uint64_t now);

/* Bring the parasite up to host cycle 'now'. */
void tube_run_to(tube_t *t, uint64_t now);

#endif
