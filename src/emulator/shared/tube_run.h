#ifndef TUBE_RUN_H
#define TUBE_RUN_H

#include "tube_cpu.h"

/* The Tube a machine owns: the ULA, one parasite and the clock that ties
 * the parasite to the host's 2 MHz cycle count.
 *
 * Same-core mode runs the parasite from the host's own calls, so a run is
 * exact and repeatable. The machine calls tube_run_to before every host
 * access to the Tube and before it samples the interrupt line, and every
 * few host cycles in between.
 *
 * Own mode runs the parasite from a worker on another core. The machine only
 * publishes its cycle count (tube_run_to does that in this mode); the worker
 * calls tube_worker_step, which runs the parasite up to the published time
 * plus a short lead, so a handshake costs microseconds and not a field. A
 * host access to a data register waits for the worker to reach it: transfers
 * through register 3 are timed in host cycles with no handshake, and a host
 * that runs a field in a burst would outrun the parasite. The run is exact
 * in the long run and its phase against the host is not repeatable. */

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

    /* Own mode. */
    uint64_t pub_now;          /* host cycles, published by the host */
    unsigned pub_gen;          /* bumped when the host rebases its count */
    int state;                 /* TUBE_WORKER_* */
    int attached;              /* a worker is calling tube_worker_step */
    int sleeping;              /* the worker asked to be woken */
    void (*wake)(void *);
    void *wake_ctx;
    uint64_t (*clock_us)(void); /* wall time, to bound a wait for the worker */
    uint64_t own_host;         /* worker's copy of pub_now */
    unsigned own_gen;
    uint64_t own_frac;
    uint64_t own_target;       /* parasite cycles allowed by the host's time */
    uint64_t own_cycles;       /* parasite cycles run */
    uint64_t own_done;         /* generation and host cycle the parasite has been run through */
    unsigned idle_spins;
    int was_behind;
    unsigned behind_events;    /* times the worker fell over 1 ms behind */
    unsigned sync_misses;      /* data accesses that gave up waiting */
    int sync_stalled;          /* the worker made no progress through a wait */
    uint64_t sync_seen;        /* own_cycles at that wait */
} tube_t;

enum { TUBE_WORKER_RUN = 0, TUBE_WORKER_PARK_REQ = 1, TUBE_WORKER_PARKED = 2 };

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

/* Bring the parasite up to host cycle 'now' (own mode: publish it). */
void tube_run_to(tube_t *t, uint64_t now);

/* Own mode. tube_own_attach says a worker is calling tube_worker_step; wake
 * is called (with ctx) when the host publishes time to a worker that went to
 * sleep; clock_us (may be NULL) reads microseconds and bounds how long a
 * host access waits for a worker that makes no progress. tube_worker_step
 * runs a short pass and returns non-zero while the worker should be called
 * again at once, zero when it may sleep. tube_park
 * stops the worker inside a step so that the caller may change the parasite;
 * it is bounded and returns 0 on success. tube_reset, tube_load_rom and
 * tube_destroy park by themselves. */
void tube_own_attach(tube_t *t, void (*wake)(void *), void *ctx, uint64_t (*clock_us)(void));
void tube_own_detach(tube_t *t);
/* Switch a Tube with no worker attached to same-core mode. */
void tube_use_same_core(tube_t *t);
int tube_worker_step(tube_t *t);
int tube_park(tube_t *t);
void tube_unpark(tube_t *t);

#endif
