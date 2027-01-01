#include "bus1m.h"

#include <pthread.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

static int failures;

#define CHECK(c) do { if (!(c)) { fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #c); failures++; } } while (0)

typedef struct
{
    uint8_t reg[16];
    unsigned last_addr;
    int runs, resets, cold_resets, irq;
} dev_t;

static uint8_t dev_read(void *ctx, unsigned addr, uint64_t now, int effects)
{
    dev_t *d = (dev_t *)ctx;

    (void)now;
    (void)effects;
    d->last_addr = addr;
    return d->reg[addr & 15u];
}

static void dev_write(void *ctx, unsigned addr, uint8_t v, uint64_t now)
{
    dev_t *d = (dev_t *)ctx;

    (void)now;
    d->last_addr = addr;
    d->reg[addr & 15u] = v;
}

static void dev_run(void *ctx, uint64_t now)
{
    (void)now;
    ((dev_t *)ctx)->runs++;
}

static int dev_irq(void *ctx, uint64_t now)
{
    (void)now;
    return ((dev_t *)ctx)->irq;
}

static uint64_t due_at;

static uint64_t dev_due(void *ctx, uint64_t now)
{
    (void)ctx;
    (void)now;
    return due_at;
}

static void dev_reset(void *ctx, int cold)
{
    ((dev_t *)ctx)->resets++;
    ((dev_t *)ctx)->cold_resets += cold;
}

static bus1m_device_t fred(dev_t *d, unsigned lo, unsigned hi)
{
    bus1m_device_t v;

    memset(&v, 0, sizeof v);
    v.id = "test";
    v.fred_lo = lo;
    v.fred_hi = hi;
    v.read = dev_read;
    v.write = dev_write;
    v.run = dev_run;
    v.irq = dev_irq;
    v.reset = dev_reset;
    v.ctx = d;
    return v;
}

static bus1m_device_t jim(dev_t *d, unsigned lo, unsigned hi)
{
    bus1m_device_t v = fred(d, 0, 0);

    v.jim = 1;
    v.jim_lo = lo;
    v.jim_hi = hi;
    return v;
}

static void tone(void *ctx, int32_t *lr, unsigned frames)
{
    (void)ctx;
    for (unsigned i = 0; i < frames; i++) {
        lr[2 * i] += 100;
        lr[2 * i + 1] -= 50;
    }
}

static int hold;

static void slow_tone(void *ctx, int32_t *lr, unsigned frames)
{
    while (__atomic_load_n(&hold, __ATOMIC_ACQUIRE)) {
    }
    tone(ctx, lr, frames);
}

static void *audio_thread(void *arg)
{
    bus1m_audio_step((bus1m_t *)arg);
    return NULL;
}

/* A render that never finishes costs the fields one wait, then silence; the
 * sound returns when the worker does. */
static void test_stalled_worker(void)
{
    bus1m_t *b = bus1m_create(BUS1M_WIDE);
    bus1m_device_t t = {0};
    int16_t mono[8] = {0}, lr[16];
    pthread_t th;

    t.id = "slow";
    t.fred_lo = t.fred_hi = 0xFC50u;
    t.audio = slow_tone;
    CHECK(bus1m_add(b, &t) == 0);
    bus1m_audio_async(b, NULL, NULL);
    __atomic_store_n(&hold, 1, __ATOMIC_RELEASE);
    CHECK(bus1m_audio_mix(b, mono, 8, lr, 16) == 8);   /* posts a job */
    pthread_create(&th, NULL, audio_thread, b);
    nanosleep(&(struct timespec){0, 50000000}, NULL);   /* the worker is inside */
    memset(lr, 1, sizeof lr);
    CHECK(bus1m_audio_mix(b, mono, 8, lr, 16) == 8);   /* waits, gives up */
    CHECK(lr[0] == 0 && lr[15] == 0);
    CHECK(bus1m_audio_mix(b, mono, 8, lr, 16) == 8);   /* no wait this time */
    __atomic_store_n(&hold, 0, __ATOMIC_RELEASE);
    pthread_join(th, NULL);
    CHECK(bus1m_audio_mix(b, mono, 8, lr, 16) == 8);
    CHECK(lr[0] == 100 && lr[1] == -50);
    bus1m_audio_sync(b);
    bus1m_destroy(b);
}

int main(void)
{
    bus1m_t *b = bus1m_create(BUS1M_WIDE);
    dev_t a, c, j;
    bus1m_device_t da, dc, dj;
    uint8_t v = 0;

    memset(&a, 0, sizeof a);
    memset(&c, 0, sizeof c);
    memset(&j, 0, sizeof j);
    da = fred(&a, 0xFC40u, 0xFC44u);
    dc = fred(&c, 0xFC44u, 0xFC48u);
    CHECK(bus1m_add(b, &da) == 0);
    CHECK(bus1m_add(b, &dc) == -1);          /* overlaps */
    dc = fred(&c, 0xFC20u, 0xFC3Fu);
    CHECK(bus1m_add(b, &dc) == 1);
    dj = jim(&j, 0x0000u, 0x0FFFu);
    CHECK(bus1m_add(b, &dj) == 2);
    dj = jim(&j, 0x0800u, 0x1000u);
    CHECK(bus1m_add(b, &dj) == -1);          /* page overlap */

    /* A device with run or irq and no due hook is due on the next cycle. */
    CHECK(bus1m_due(b, 10) == 11);
    /* One that says it is idle lets the bus sleep; one with neither hook is
     * not asked. */
    {
        bus1m_t *q = bus1m_create(BUS1M_WIDE);
        bus1m_device_t dd = fred(&a, 0xFC40u, 0xFC44u);

        dd.due = dev_due;
        CHECK(bus1m_add(q, &dd) == 0);
        due_at = UINT64_MAX;
        CHECK(bus1m_due(q, 10) == UINT64_MAX);
        due_at = 500;
        CHECK(bus1m_due(q, 10) == 500);
        bus1m_destroy(q);
        q = bus1m_create(BUS1M_WIDE);
        dd.run = NULL;
        dd.irq = NULL;
        CHECK(bus1m_add(q, &dd) == 0);
        due_at = 500;
        CHECK(bus1m_due(q, 10) == UINT64_MAX);
        bus1m_destroy(q);
    }

    /* FRED reads and writes reach the device with the full address. */
    a.reg[1] = 0x5a;
    CHECK(bus1m_read(b, 0xFC41u, 0, 1, &v) == 1 && v == 0x5a);
    CHECK(bus1m_write(b, 0xFC42u, 0x77, 0) == 1 && a.reg[2] == 0x77);
    CHECK(a.last_addr == 0xFC42u);
    CHECK(bus1m_read(b, 0xFC10u, 0, 1, &v) == 0);   /* nobody there */
    CHECK(bus1m_read(b, 0xFB00u, 0, 1, &v) == 0);

    /* The paging registers hold what is written and select the JIM page. */
    CHECK(bus1m_write(b, 0xFCFEu, 0x01, 0) == 1);
    CHECK(bus1m_write(b, 0xFCFFu, 0x23, 0) == 1);
    CHECK(bus1m_jim_page(b) == 0x0123u);
    CHECK(bus1m_read(b, 0xFCFFu, 0, 1, &v) == 1 && v == 0x23);
    CHECK(bus1m_write(b, 0xFCFDu, 0xd1, 0) == 1 && bus1m_device_select(b) == 0xd1);
    CHECK(bus1m_write(b, 0xFD05u, 9, 0) == 1);
    CHECK(j.last_addr == (BUS1M_JIM | (0x0123u << 8) | 5u));
    CHECK(bus1m_read(b, 0xFD05u, 0, 1, &v) == 1 && v == 9);

    /* A page nobody holds is not claimed. */
    bus1m_write(b, 0xFCFEu, 0x40, 0);
    CHECK(bus1m_read(b, 0xFD00u, 0, 1, &v) == 0);
    CHECK(bus1m_write(b, 0xFD00u, 1, 0) == 0);

    /* Run, interrupt and reset reach every device. */
    bus1m_run(b, 100);
    CHECK(a.runs == 1 && c.runs == 1 && j.runs == 1);
    CHECK(bus1m_irq(b, 0) == 0);
    c.irq = 1;
    CHECK(bus1m_irq(b, 0) == 1);
    bus1m_reset(b, 1);
    CHECK(a.cold_resets == 1 && bus1m_jim_page(b) == 0);
    bus1m_reset(b, 0);
    CHECK(a.resets == 2 && a.cold_resets == 1);
    bus1m_destroy(b);

    /* The narrow window passes only the recalled addresses. */
    b = bus1m_create(BUS1M_AP5_NARROW);
    da = fred(&a, 0xFC40u, 0xFC44u);
    CHECK(bus1m_add(b, &da) == -1);
    da = fred(&a, 0xFC80u, 0xFC8Fu);
    CHECK(bus1m_add(b, &da) == 0);
    dj = jim(&j, 0, 0xff);
    CHECK(bus1m_add(b, &dj) == -1);          /* needs &FCFD and &FCFE */
    bus1m_destroy(b);

    /* Devices that make sound add into the mix; the others are skipped. */
    b = bus1m_create(BUS1M_WIDE);
    {
        bus1m_device_t t = {0};
        int32_t lr[6] = {1, 2, 3, 4, 5, 6};

        CHECK(!bus1m_has_audio(b));
        t.id = "tone";
        t.fred_lo = 0xFC50u;
        t.fred_hi = 0xFC50u;
        t.audio = tone;
        CHECK(bus1m_add(b, &t) == 0 && bus1m_has_audio(b));
        bus1m_audio(b, lr, 3);
        CHECK(lr[0] == 101 && lr[1] == -48 && lr[4] == 105 && lr[5] == -44);
    }
    bus1m_destroy(b);

    /* A shadow device answers its pages over another device's range, in
     * either order of adding. */
    for (int order = 0; order < 2; order++) {
        dev_t ram, sh;
        bus1m_device_t dr, ds;
        memset(&ram, 0, sizeof ram);
        memset(&sh, 0, sizeof sh);
        uint8_t v = 0;

        b = bus1m_create(BUS1M_WIDE);
        dr = jim(&ram, 0, 0xff);
        ds = jim(&sh, 0x30, 0x3f);
        ds.jim_shadow = 1;
        if (order == 0) {
            CHECK(bus1m_add(b, &dr) == 0 && bus1m_add(b, &ds) == 1);
        } else {
            CHECK(bus1m_add(b, &ds) == 0 && bus1m_add(b, &dr) == 1);
        }
        bus1m_write(b, 0xFCFEu, 0, 0);
        bus1m_write(b, 0xFCFFu, 0x35, 0);
        bus1m_write(b, 0xFD02u, 0x77, 0);
        CHECK(sh.reg[2] == 0x77 && ram.reg[2] == 0);
        bus1m_write(b, 0xFCFFu, 0x40, 0);
        bus1m_write(b, 0xFD02u, 0x66, 0);
        CHECK(ram.reg[2] == 0x66 && sh.reg[2] == 0x77);
        CHECK(bus1m_read(b, 0xFD02u, 0, 1, &v) == 1 && v == 0x66);
        bus1m_destroy(b);
    }

    test_stalled_worker();
    if (failures) {
        fprintf(stderr, "%d failures\n", failures);
        return 1;
    }
    puts("bus1m: ok");
    return 0;
}
