#include "tube_run.h"

#include <stdlib.h>

tube_t *tube_create(const tube_cpu_def_t *def, const tube_cpu_cfg_t *cfg, int mode)
{
    tube_t *t;

    if (def == NULL)
        return NULL;
    t = (tube_t *)calloc(1, sizeof *t);
    if (t == NULL)
        return NULL;
    tube_ula_init(&t->ula);
    t->def = def;
    t->mode = mode;
    t->cpu = def->create(&t->ula, cfg);
    if (t->cpu == NULL) {
        free(t);
        return NULL;
    }
    return t;
}

#define PARK_SPINS 20000000u
/* Parasite cycles per call of tube_worker_step, in slices of at most 32. */
#define STEP_CYCLES 256u
#define SLICE_CYCLES 32u
/* The worker may run this many host cycles ahead of the published time. */
#define LEAD_HOST_CYCLES 16u
#define IDLE_SPINS 4000u
/* A host access stops waiting when the worker has made no progress for this
 * long, so a lost worker costs a fraction of a field once. */
#define SYNC_STALL_US 4000u
/* Without a clock the bound is a count of checks. */
#define SYNC_SPINS 1000000u
/* Checks between reads of the clock. */
#define SYNC_CLOCK_SPINS 256u

static int own(const tube_t *t)
{
    return t->mode == TUBE_RUN_OWN && __atomic_load_n(&t->attached, __ATOMIC_ACQUIRE);
}

int tube_park(tube_t *t)
{
    unsigned spins;

    if (!own(t))
        return 0;
    __atomic_store_n(&t->state, TUBE_WORKER_PARK_REQ, __ATOMIC_SEQ_CST);
    for (spins = 0; spins < PARK_SPINS; spins++) {
        if (__atomic_load_n(&t->state, __ATOMIC_ACQUIRE) == TUBE_WORKER_PARKED)
            return 0;
        if (t->wake != NULL && (spins & 0xffu) == 0)
            t->wake(t->wake_ctx);
    }
    __atomic_store_n(&t->state, TUBE_WORKER_RUN, __ATOMIC_SEQ_CST);
    return -1;
}

void tube_unpark(tube_t *t)
{
    if (t->mode == TUBE_RUN_OWN)
        __atomic_store_n(&t->state, TUBE_WORKER_RUN, __ATOMIC_SEQ_CST);
    if (own(t) && t->wake != NULL)
        t->wake(t->wake_ctx);
}

void tube_own_attach(tube_t *t, void (*wake)(void *), void *ctx, uint64_t (*clock_us)(void))
{
    t->wake = wake;
    t->clock_us = clock_us;
    t->wake_ctx = ctx;
    __atomic_store_n(&t->attached, 1, __ATOMIC_RELEASE);
}

void tube_own_detach(tube_t *t)
{
    tube_park(t);
    __atomic_store_n(&t->attached, 0, __ATOMIC_RELEASE);
    __atomic_store_n(&t->state, TUBE_WORKER_RUN, __ATOMIC_SEQ_CST);
}

void tube_use_same_core(tube_t *t)
{
    if (!own(t))
        t->mode = TUBE_RUN_SAME;
}

static void publish(tube_t *t, uint64_t now)
{
    /* Sequentially consistent, as the worker's sleep is: either it sees this
     * time before it sleeps or this sees the sleeping flag. */
    __atomic_store_n(&t->pub_now, now, __ATOMIC_SEQ_CST);
    if (__atomic_load_n(&t->sleeping, __ATOMIC_SEQ_CST)) {
        __atomic_store_n(&t->sleeping, 0, __ATOMIC_SEQ_CST);
        if (t->wake != NULL)
            t->wake(t->wake_ctx);
    }
}

/* The marker own_done holds: the generation of the host's count in the top
 * 16 bits, the host cycle the parasite has been run through below. */
#define DONE_GEN_SHIFT 48u
#define DONE_CYCLES_MASK ((UINT64_C(1) << DONE_GEN_SHIFT) - 1u)

static uint64_t done_word(unsigned gen, uint64_t host)
{
    return ((uint64_t)(gen & 0xffffu) << DONE_GEN_SHIFT) | (host & DONE_CYCLES_MASK);
}

/* Has the worker run the parasite through host cycle 'now' of the current
 * count? A marker from before a rebase never satisfies this. */
static int own_reached(const tube_t *t, uint64_t now)
{
    uint64_t done = __atomic_load_n(&t->own_done, __ATOMIC_ACQUIRE);

    return (done >> DONE_GEN_SHIFT) == (t->pub_gen & 0xffffu) && (done & DONE_CYCLES_MASK) >= now;
}

/* Hold a host access to a data register until the worker has run the
 * parasite to it. A parked worker is not waited for. One that stops making
 * progress costs a single wait of SYNC_STALL_US, and no more until it moves
 * again. */
static void own_wait(tube_t *t, uint64_t now)
{
    uint64_t seen;
    uint64_t since = 0;
    unsigned spins = 0;

    if (!own(t))
        return;
    seen = __atomic_load_n(&t->own_cycles, __ATOMIC_RELAXED);
    if (t->sync_stalled) {
        if (seen == t->sync_seen)
            return;
        t->sync_stalled = 0;
    }
    while (!own_reached(t, now) && __atomic_load_n(&t->state, __ATOMIC_ACQUIRE) == TUBE_WORKER_RUN) {
        uint64_t cycles = __atomic_load_n(&t->own_cycles, __ATOMIC_RELAXED);
        int lost;

        if (cycles != seen) {
            seen = cycles;
            spins = 0;
            since = 0;
            continue;
        }
        spins++;
        if (t->clock_us == NULL) {
            lost = spins >= SYNC_SPINS;
        } else if ((spins & (SYNC_CLOCK_SPINS - 1u)) != 0u) {
            continue;
        } else if (since == 0) {
            since = t->clock_us();
            continue;
        } else {
            lost = t->clock_us() - since >= SYNC_STALL_US;
        }
        if (lost) {
            t->sync_stalled = 1;
            t->sync_seen = seen;
            t->sync_misses++;
            return;
        }
    }
}

/* The parasite has run all the host's time allows: say how far that is. */
static void own_mark(tube_t *t)
{
    if (t->own_cycles >= t->own_target)
        __atomic_store_n(&t->own_done, done_word(t->own_gen, t->own_host), __ATOMIC_RELEASE);
}

int tube_worker_step(tube_t *t)
{
    uint64_t now;
    unsigned gen;
    uint64_t lag;
    uint64_t allowed;
    uint64_t done = 0;

    switch (__atomic_load_n(&t->state, __ATOMIC_ACQUIRE)) {
    case TUBE_WORKER_PARK_REQ:
        __atomic_store_n(&t->state, TUBE_WORKER_PARKED, __ATOMIC_RELEASE);
        return 1;
    case TUBE_WORKER_PARKED:
        return 0;
    default:
        break;
    }
    gen = __atomic_load_n(&t->pub_gen, __ATOMIC_ACQUIRE);
    now = __atomic_load_n(&t->pub_now, __ATOMIC_ACQUIRE);
    if (gen != t->own_gen || now < t->own_host) {
        t->own_gen = gen;
        t->own_host = now;
        t->own_frac = 0;
        t->own_target = t->own_cycles;
    }
    if (now > t->own_host) {
        uint64_t n;

        t->own_frac += (now - t->own_host) * t->cpu->clock_hz;
        t->own_host = now;
        n = t->own_frac / TUBE_HOST_HZ;
        t->own_frac -= n * TUBE_HOST_HZ;
        t->own_target += n;
        t->idle_spins = 0;
    }
    allowed = t->own_target + (uint64_t)LEAD_HOST_CYCLES * t->cpu->clock_hz / TUBE_HOST_HZ;
    own_mark(t);
    if (t->own_cycles >= allowed) {
        if (++t->idle_spins < IDLE_SPINS)
            return 1;
        __atomic_store_n(&t->sleeping, 1, __ATOMIC_SEQ_CST);
        /* Time may have been published between the check and the flag. */
        if (__atomic_load_n(&t->pub_now, __ATOMIC_SEQ_CST) != t->own_host) {
            __atomic_store_n(&t->sleeping, 0, __ATOMIC_SEQ_CST);
            return 1;
        }
        return 0;
    }
    lag = t->own_target > t->own_cycles ? t->own_target - t->own_cycles : 0;
    if (lag > t->cpu->clock_hz / 1000u) {
        if (!t->was_behind)
            __atomic_store_n(&t->behind_events, t->behind_events + 1u, __ATOMIC_RELAXED);
        t->was_behind = 1;
    } else {
        t->was_behind = 0;
    }
    while (done < STEP_CYCLES && t->own_cycles < allowed) {
        uint64_t room = allowed - t->own_cycles;
        uint32_t slice = room > SLICE_CYCLES ? SLICE_CYCLES : (uint32_t)room;
        uint32_t ran = t->cpu->ops->run(t->cpu, slice);

        __atomic_store_n(&t->own_cycles, t->own_cycles + ran, __ATOMIC_RELAXED);
        done += ran;
    }
    own_mark(t);
    return 1;
}

void tube_destroy(tube_t *t)
{
    if (t == NULL)
        return;
    tube_park(t);
    t->cpu->ops->destroy(t->cpu);
    free(t);
}

void tube_reset(tube_t *t)
{
    tube_park(t);
    tube_ula_reset(&t->ula);
    t->cpu->ops->reset(t->cpu);
    t->frac = 0;
    tube_unpark(t);
}

void tube_rebase(tube_t *t, uint64_t now)
{
    t->host_cycles = now;
    t->frac = 0;
    if (t->mode == TUBE_RUN_OWN) {
        __atomic_store_n(&t->pub_now, now, __ATOMIC_RELEASE);
        __atomic_add_fetch(&t->pub_gen, 1u, __ATOMIC_RELEASE);
    }
}

int tube_load_rom(tube_t *t, const uint8_t *data, size_t size)
{
    int rc;

    tube_park(t);
    rc = t->cpu->ops->load_rom(t->cpu, data, size);
    tube_unpark(t);
    return rc;
}

void tube_run_to(tube_t *t, uint64_t now)
{
    uint64_t n;

    if (t->mode == TUBE_RUN_OWN) {
        t->host_cycles = now;
        publish(t, now);
        return;
    }
    if (now <= t->host_cycles)
        return;
    t->frac += (now - t->host_cycles) * t->cpu->clock_hz;
    t->host_cycles = now;
    n = t->frac / TUBE_HOST_HZ;
    t->frac -= n * TUBE_HOST_HZ;
    while (n) {
        uint32_t slice = n > 0x10000u ? 0x10000u : (uint32_t)n;

        t->para_cycles += t->cpu->ops->run(t->cpu, slice);
        n -= slice;
    }
}

uint8_t tube_host_read(tube_t *t, unsigned reg, uint64_t now, int effects)
{
    tube_run_to(t, now);
    if ((reg & 1u) != 0u && effects != 0)
        own_wait(t, now);
    return tube_ula_host_read(&t->ula, reg, effects);
}

void tube_host_write(tube_t *t, unsigned reg, uint8_t value, uint64_t now)
{
    tube_run_to(t, now);
    /* Clearing the FIFOs writes indexes the parasite owns: stop it first. */
    if (reg == 0 && (value & 0xc0) == 0xc0) {
        tube_park(t);
        tube_ula_host_write(&t->ula, reg, value);
        tube_unpark(t);
        return;
    }
    if ((reg & 1u) != 0u)
        own_wait(t, now);
    tube_ula_host_write(&t->ula, reg, value);
}

int tube_irq(tube_t *t, uint64_t now)
{
    tube_run_to(t, now);
    return tube_ula_host_irq(&t->ula);
}
