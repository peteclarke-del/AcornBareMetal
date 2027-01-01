#include "tube_run.h"

#include <pthread.h>
#include <sched.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>

static int failures;

#define CHECK(c) do { if (!(c)) { fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #c); failures++; } } while (0)

/* A parasite that adds one to each byte the host sends. */
typedef struct
{
    tube_cpu_t base;
    tube_ula_t *ula;
    unsigned resets;
} echo_t;

static void e_reset(tube_cpu_t *c) { ((echo_t *)c)->resets++; }

static uint32_t e_run(tube_cpu_t *c, uint32_t budget)
{
    echo_t *e = (echo_t *)c;

    if (tube_ula_para_read(e->ula, 0) & 0x80)
        tube_ula_para_write(e->ula, 1, (uint8_t)(tube_ula_para_read(e->ula, 1) + 1));
    return budget;
}

static int e_load(tube_cpu_t *c, const uint8_t *d, size_t n) { (void)c; (void)d; return n == 4 ? 0 : -1; }
static uint8_t e_peek(const tube_cpu_t *c, uint32_t a) { (void)c; (void)a; return 0; }
static void e_poke(tube_cpu_t *c, uint32_t a, uint8_t v) { (void)c; (void)a; (void)v; }
static void e_destroy(tube_cpu_t *c) { free(c); }

static const tube_cpu_ops_t echo_ops = { e_reset, e_run, e_load, e_peek, e_poke, e_destroy };

static tube_cpu_t *e_create(tube_ula_t *u, const tube_cpu_cfg_t *cfg)
{
    echo_t *e = (echo_t *)calloc(1, sizeof *e);

    e->base.ops = &echo_ops;
    e->base.clock_hz = cfg && cfg->clock_hz ? cfg->clock_hz : 4000000u;
    e->ula = u;
    return &e->base;
}

static const tube_cpu_def_t echo_def = { "echo", "echo", TUBE_HOST_ALL, 4000000u, 4000000u, 64, 0, e_create };

static volatile int stop;
static volatile unsigned wakes;

static void *worker(void *arg)
{
    tube_t *t = (tube_t *)arg;

    while (!__atomic_load_n(&stop, __ATOMIC_ACQUIRE)) {
        if (!tube_worker_step(t))
            sched_yield();
    }
    return NULL;
}

static void on_wake(void *ctx) { (void)ctx; __atomic_add_fetch(&wakes, 1u, __ATOMIC_RELAXED); }

static uint64_t wall_us(void)
{
    struct timespec ts;

    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000000u + (uint64_t)ts.tv_nsec / 1000u;
}

static int handshake(tube_t *t, uint64_t *now, uint8_t value, uint8_t *out)
{
    tube_host_write(t, 1, value, *now);
    for (unsigned spin = 0; spin < 20000000u; spin++) {
        *now += 4;
        if (tube_host_read(t, 0, *now, 0) & 0x80) {
            *out = tube_host_read(t, 1, *now, 1);
            return 0;
        }
    }
    return -1;
}

static void test_handshakes(void)
{
    tube_t *t = tube_create(&echo_def, NULL, TUBE_RUN_OWN);
    pthread_t th;
    uint64_t now = 0;
    uint8_t got;

    CHECK(t != NULL);
    tube_own_attach(t, on_wake, NULL, wall_us);
    __atomic_store_n(&stop, 0, __ATOMIC_RELEASE);
    pthread_create(&th, NULL, worker, t);
    for (unsigned i = 0; i < 3000; i++) {
        if (handshake(t, &now, (uint8_t)i, &got) != 0) {
            CHECK(!"handshake timed out");
            break;
        }
        if (got != (uint8_t)(i + 1)) {
            CHECK(got == (uint8_t)(i + 1));
            break;
        }
    }
    CHECK(__atomic_load_n(&t->own_cycles, __ATOMIC_RELAXED) > 0);
    /* The worker never runs ahead of the host's time by more than the lead. */
    CHECK(__atomic_load_n(&t->own_cycles, __ATOMIC_RELAXED) <= now * 2u + 64u);

    /* Park, change the parasite, resume; reset and ROM load do the same. */
    CHECK(tube_park(t) == 0);
    CHECK(__atomic_load_n(&t->state, __ATOMIC_ACQUIRE) == TUBE_WORKER_PARKED);
    tube_unpark(t);
    tube_reset(t);
    CHECK(((echo_t *)t->cpu)->resets >= 1);
    CHECK(tube_load_rom(t, (const uint8_t *)"abcd", 4) == 0);
    CHECK(tube_load_rom(t, (const uint8_t *)"abc", 3) != 0);
    tube_rebase(t, 0);
    now = 0;
    CHECK(handshake(t, &now, 0x10, &got) == 0 && got == 0x11);

    /* With the host's time stopped the worker goes to sleep and the next
     * publish wakes it. */
    for (unsigned i = 0; i < 5000 && __atomic_load_n(&t->sleeping, __ATOMIC_ACQUIRE) == 0; i++)
        nanosleep(&(struct timespec){ 0, 1000000 }, NULL);
    CHECK(__atomic_load_n(&t->sleeping, __ATOMIC_ACQUIRE) == 1);
    __atomic_store_n(&wakes, 0u, __ATOMIC_RELAXED);
    tube_run_to(t, now + 8);
    CHECK(__atomic_load_n(&wakes, __ATOMIC_RELAXED) >= 1);

    __atomic_store_n(&stop, 1, __ATOMIC_RELEASE);
    pthread_join(th, NULL);
    tube_own_detach(t);
    tube_destroy(t);
}

/* Clearing the registers while the parasite runs leaves every FIFO in range. */
static void test_register_reset(void)
{
    tube_t *t = tube_create(&echo_def, NULL, TUBE_RUN_OWN);
    pthread_t th;
    uint64_t now = 0;

    tube_own_attach(t, on_wake, NULL, wall_us);
    __atomic_store_n(&stop, 0, __ATOMIC_RELEASE);
    pthread_create(&th, NULL, worker, t);
    for (unsigned i = 0; i < 3000; i++) {
        tube_host_write(t, 1, (uint8_t)i, now);
        now += 40;
        tube_host_write(t, 0, 0xc0, now);
        now += 40;
        for (unsigned r = 0; r < 4; r++) {
            CHECK(t->ula.h2p[r].tail - t->ula.h2p[r].head <= t->ula.h2p[r].cap);
            CHECK(t->ula.p2h[r].tail - t->ula.p2h[r].head <= t->ula.p2h[r].cap);
        }
    }
    __atomic_store_n(&stop, 1, __ATOMIC_RELEASE);
    pthread_join(th, NULL);
    tube_own_detach(t);
    tube_destroy(t);
}

/* A parasite that takes a byte from register 3 no sooner than 40 cycles
 * after the last, as an NMI handler would. */
typedef struct
{
    tube_cpu_t base;
    tube_ula_t *ula;
    unsigned since;
    unsigned count;
    uint8_t got[256];
} sink_t;

static void s_reset(tube_cpu_t *c) { (void)c; }

static uint32_t s_run(tube_cpu_t *c, uint32_t budget)
{
    sink_t *k = (sink_t *)c;

    k->since += budget;
    if (k->since >= 40u && (tube_ula_para_read(k->ula, 4) & 0x80)) {
        uint8_t value = tube_ula_para_read(k->ula, 5);

        if (k->count < sizeof k->got)
            k->got[k->count] = value;
        __atomic_store_n(&k->count, k->count + 1u, __ATOMIC_RELEASE);
        k->since = 0;
    }
    return budget;
}

static const tube_cpu_ops_t sink_ops = { s_reset, s_run, e_load, e_peek, e_poke, e_destroy };

static tube_cpu_t *s_create(tube_ula_t *u, const tube_cpu_cfg_t *cfg)
{
    sink_t *k = (sink_t *)calloc(1, sizeof *k);

    (void)cfg;
    k->base.ops = &sink_ops;
    k->base.clock_hz = 4000000u;
    k->ula = u;
    return &k->base;
}

static const tube_cpu_def_t sink_def = { "sink", "sink", TUBE_HOST_ALL, 4000000u, 4000000u, 64, 0, s_create };

/* A transfer through register 3 is paced in host cycles with no handshake.
 * The host here sends as fast as the PC runs, far ahead of the worker: each
 * write must still find the parasite run up to it. */
static void test_unpaced_transfer(void)
{
    tube_t *t = tube_create(&sink_def, NULL, TUBE_RUN_OWN);
    sink_t *k = (sink_t *)t->cpu;
    pthread_t th;
    uint64_t now = 0;

    tube_own_attach(t, on_wake, NULL, wall_us);
    __atomic_store_n(&stop, 0, __ATOMIC_RELEASE);
    pthread_create(&th, NULL, worker, t);
    for (unsigned i = 0; i < 200; i++) {
        now += 48;
        tube_host_write(t, 5, (uint8_t)(i * 7u), now);
    }
    for (unsigned i = 0; i < 5000 && __atomic_load_n(&k->count, __ATOMIC_ACQUIRE) < 200u; i++) {
        now += 48;
        tube_run_to(t, now);
        nanosleep(&(struct timespec){ 0, 100000 }, NULL);
    }
    __atomic_store_n(&stop, 1, __ATOMIC_RELEASE);
    pthread_join(th, NULL);
    CHECK(k->count == 200u);
    for (unsigned i = 0; i < 200 && i < k->count; i++) {
        if (k->got[i] != (uint8_t)(i * 7u)) {
            CHECK(k->got[i] == (uint8_t)(i * 7u));
            break;
        }
    }
    CHECK(t->sync_misses == 0u);
    tube_own_detach(t);
    tube_destroy(t);
}

/* A worker that has stopped calling in does not hold the host, with or
 * without a clock to bound the wait. */
static void test_stalled_worker(void)
{
    for (int clocked = 0; clocked < 2; clocked++) {
        tube_t *t = tube_create(&echo_def, NULL, TUBE_RUN_OWN);
        uint64_t start;
        uint64_t took;

        tube_own_attach(t, on_wake, NULL, clocked ? wall_us : NULL);
        start = wall_us();
        tube_host_write(t, 1, 0x55, 400);
        took = wall_us() - start;
        CHECK(t->sync_misses == 1u);
        if (clocked)
            CHECK(took < 50000u);
        /* Later accesses go straight through until it moves again. */
        tube_host_write(t, 3, 0x56, 440);
        (void)tube_host_read(t, 5, 480, 1);
        CHECK(t->sync_misses == 1u);
        tube_own_detach(t);
        tube_destroy(t);
    }
}

/* After the host's count moves back, a marker from before the move does not
 * let a data access through: it waits for the worker to run the new count. */
static void test_rebase_backwards(void)
{
    tube_t *t = tube_create(&echo_def, NULL, TUBE_RUN_OWN);

    tube_own_attach(t, on_wake, NULL, wall_us);
    tube_run_to(t, 4000);
    for (unsigned i = 0; i < 1000 && !(t->own_done & ((UINT64_C(1) << 48) - 1u)); i++)
        (void)tube_worker_step(t);
    CHECK((t->own_done & ((UINT64_C(1) << 48) - 1u)) == 4000u);
    tube_host_write(t, 1, 1, 4000);
    CHECK(t->sync_misses == 0u);
    tube_rebase(t, 0);
    tube_host_write(t, 1, 2, 40);
    CHECK(t->sync_misses == 1u);
    /* Once the worker has seen the new count the wait is met at once. */
    t->sync_stalled = 0;
    for (unsigned i = 0; i < 1000; i++)
        (void)tube_worker_step(t);
    tube_run_to(t, 40);
    for (unsigned i = 0; i < 1000; i++)
        (void)tube_worker_step(t);
    tube_host_write(t, 1, 3, 40);
    CHECK(t->sync_misses == 1u);
    tube_own_detach(t);
    tube_destroy(t);
}

static void test_without_worker(void)
{
    tube_t *t = tube_create(&echo_def, NULL, TUBE_RUN_OWN);

    /* Nothing attached: park returns at once, publish only stores. */
    CHECK(tube_park(t) == 0);
    tube_run_to(t, 1000);
    CHECK(t->pub_now == 1000);
    tube_reset(t);
    tube_destroy(t);
}

int main(void)
{
    test_handshakes();
    test_register_reset();
    test_unpaced_transfer();
    test_stalled_worker();
    test_rebase_backwards();
    test_without_worker();
    if (failures) {
        fprintf(stderr, "%d failures\n", failures);
        return 1;
    }
    puts("tube_own: ok");
    return 0;
}
