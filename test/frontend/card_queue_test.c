/* Unit tests for the card write queue, with a fake card.  Built plain for
 * the single-thread cases and with -DCARD_THREADS under the thread sanitiser
 * for a producer and a consumer on separate threads. */
#include "card_queue.h"

#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int failures;

#define CHECK(cond)                                                \
    do {                                                           \
        if (!(cond)) {                                             \
            printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            failures++;                                            \
        }                                                          \
    } while (0)

typedef struct fake {
    char log[64][CARD_PATH_MAX + 32];
    int n;
    int fail_next;
    int dirs;
    uint64_t clock;
} fake_t;

static int f_replace(void *c, const char *path, const void *data, size_t len)
{
    fake_t *f = c;
    if (f->fail_next) {
        f->fail_next = 0;
        return -1;
    }
    snprintf(f->log[f->n++], sizeof f->log[0], "%s=%.*s", path, (int)len, (const char *)data);
    return 0;
}

static int f_mkdir(void *c, const char *path)
{
    (void)path;
    ((fake_t *)c)->dirs++;
    return 0;
}

static const char *f_error(void *c)
{
    (void)c;
    return "disk full";
}

static uint64_t f_now(void *c)
{
    return (((fake_t *)c)->clock += 1000);
}

static card_io_t io_for(fake_t *f)
{
    card_io_t io = {f_replace, f_mkdir, f_error, NULL, f_now, NULL, f};
    return io;
}

typedef struct result {
    int calls, ok;
    char why[CARD_WHY_MAX];
} result_t;

static void done(void *user, int ok, const char *why)
{
    result_t *r = user;
    r->calls++;
    r->ok = ok;
    snprintf(r->why, sizeof r->why, "%s", why);
}

static void test_order_and_poll(void)
{
    static card_queue_t q;
    fake_t f = {0};
    card_io_t io = io_for(&f);
    result_t a = {0}, b = {0};

    card_queue_init(&q, &io, 1);
    card_queue_put(&q, "A", "1", 1, 0, done, &a);
    card_queue_put(&q, "B", "2", 1, 0, done, &b);
    CHECK(f.n == 0 && card_queue_busy(&q, NULL) && card_queue_busy(&q, "B"));
    CHECK(!card_queue_busy(&q, "C"));
    CHECK(card_queue_worker(&q) == 1 && card_queue_worker(&q) == 1);
    CHECK(card_queue_worker(&q) == 0);
    CHECK(f.n == 2 && strcmp(f.log[0], "A=1") == 0 && strcmp(f.log[1], "B=2") == 0);
    CHECK(a.calls == 0);
    CHECK(card_queue_poll(&q) == 2);
    CHECK(a.calls == 1 && a.ok == 1 && b.calls == 1 && !card_queue_busy(&q, NULL));
}

static void test_coalesce(void)
{
    static card_queue_t q;
    fake_t f = {0};
    card_io_t io = io_for(&f);
    result_t a = {0}, b = {0}, c = {0};

    card_queue_init(&q, &io, 1);
    card_queue_put(&q, "L", "old", 3, 0, done, &a);
    card_queue_put(&q, "M", "m", 1, 0, done, &c);
    card_queue_put(&q, "L", "new", 3, 0, done, &b);
    CHECK(a.calls == 1 && a.ok == CARD_SUPERSEDED);
    while (card_queue_worker(&q)) {
    }
    card_queue_poll(&q);
    CHECK(f.n == 2 && strcmp(f.log[0], "L=new") == 0 && strcmp(f.log[1], "M=m") == 0);
    CHECK(b.calls == 1 && b.ok == 1);

    /* A write that has started is not replaced: the next one follows it. */
    memset(&a, 0, sizeof a);
    f.n = 0;
    card_queue_put(&q, "L", "one", 3, 0, done, &a);
    card_queue_worker(&q);
    card_queue_put(&q, "L", "two", 3, 0, done, &b);
    while (card_queue_worker(&q)) {
    }
    card_queue_poll(&q);
    CHECK(f.n == 2 && strcmp(f.log[0], "L=one") == 0 && strcmp(f.log[1], "L=two") == 0);
}

static void test_failure(void)
{
    static card_queue_t q;
    fake_t f = {0};
    card_io_t io = io_for(&f);
    result_t a = {0}, b = {0};

    card_queue_init(&q, &io, 1);
    f.fail_next = 1;
    card_queue_put(&q, "A", "x", 1, 0, done, &a);
    card_queue_put(&q, "A2", "y", 1, 0, done, &b);
    while (card_queue_worker(&q)) {
    }
    card_queue_poll(&q);
    CHECK(a.calls == 1 && a.ok == 0 && strcmp(a.why, "disk full") == 0);
    CHECK(b.calls == 1 && b.ok == 1);
}

static void test_mkdir(void)
{
    static card_queue_t q;
    fake_t f = {0};
    card_io_t io = io_for(&f);

    card_queue_init(&q, &io, 1);
    card_queue_put(&q, "NV/a.nv", "z", 1, 1, NULL, NULL);
    card_queue_put(&q, "b", "z", 1, 1, NULL, NULL);
    while (card_queue_worker(&q)) {
    }
    CHECK(f.dirs == 1 && f.n == 2);
}

static void test_inline(void)
{
    static card_queue_t q;
    fake_t f = {0};
    card_io_t io = io_for(&f);
    result_t a = {0};

    card_queue_init(&q, &io, 0);
    card_queue_put(&q, "A", "1", 1, 0, done, &a);
    CHECK(f.n == 1 && a.calls == 1 && a.ok == 1 && !card_queue_busy(&q, NULL));
    f.fail_next = 1;
    card_queue_put(&q, "A", "2", 1, 0, done, &a);
    CHECK(a.ok == 0 && strcmp(a.why, "disk full") == 0);
    CHECK(card_queue_put(&q, "", "1", 1, 0, NULL, NULL) == -1);
}

static void test_closed(void)
{
    static card_queue_t q;
    fake_t f = {0};
    card_io_t io = io_for(&f);
    result_t a = {0}, b = {0};

    card_queue_init(&q, &io, 1);
    card_queue_put(&q, "A", "1", 1, 0, done, &a);
    card_queue_close(&q);
    CHECK(card_queue_put(&q, "B", "2", 1, 0, done, &b) == 0);
    CHECK(b.calls == 1 && b.ok == 0 && strcmp(b.why, "card closed") == 0);
    CHECK(card_queue_put_job(&q, "C", NULL, NULL, done, &b) == -1);
    CHECK(card_queue_worker(&q) == 1 && card_queue_worker(&q) == 0);
    CHECK(card_queue_drain(&q, 0) == 0 && a.calls == 1 && a.ok == 1);
    CHECK(f.n == 1 && strcmp(f.log[0], "A=1") == 0);
}

static void test_full_and_drain(void)
{
    static card_queue_t q;
    fake_t f = {0};
    card_io_t io = io_for(&f);
    result_t r[CARD_QUEUE_DEPTH + 2] = {{0}};
    char name[16];

    card_queue_init(&q, &io, 1);
    for (int i = 0; i < CARD_QUEUE_DEPTH; i++) {
        snprintf(name, sizeof name, "F%d", i);
        card_queue_put(&q, name, "d", 1, 0, done, &r[i]);
    }
    CHECK(f.n == 0);
    /* Drain with nobody running the worker times out and reports the count. */
    CHECK(card_queue_drain(&q, 50000) == -CARD_QUEUE_DEPTH);
    card_queue_worker(&q);
    CHECK(f.n == 1);
    while (card_queue_worker(&q)) {
    }
    CHECK(card_queue_drain(&q, 50000) == 0);
    CHECK(f.n == CARD_QUEUE_DEPTH && r[CARD_QUEUE_DEPTH - 1].calls == 1);
    for (int i = 0; i < CARD_QUEUE_DEPTH + 1; i++) {
        snprintf(name, sizeof name, "G%d", i);
        card_queue_put(&q, name, "d", 1, 0, done, &r[i < CARD_QUEUE_DEPTH + 2 ? i : 0]);
    }
    /* With the ring full the ninth write runs inline. */
    CHECK(f.n == CARD_QUEUE_DEPTH + 1 && strcmp(f.log[f.n - 1], "G8=d") == 0);
}

static int job_run(void *ctx, char *why);

/* A stalled worker must not hold the caller: a write of a file with an
 * earlier write pending (a job of that name), with the ring full, is refused after a bounded wait. */
static void test_stalled_worker(void)
{
    static card_queue_t q;
    fake_t f = {0};
    card_io_t io = io_for(&f);
    result_t r[CARD_QUEUE_DEPTH] = {{0}}, late = {0};
    char name[16];

    card_queue_init(&q, &io, 1);
    for (int i = 0; i < CARD_QUEUE_DEPTH; i++) {
        snprintf(name, sizeof name, "S%d", i);
        card_queue_put(&q, name, "d", 1, 0, done, &r[i]);
    }
    card_queue_put_job(&q, "S3", job_run, &f, done, &late);
    CHECK(late.calls == 1 && late.ok == 0 && strcmp(late.why, "card queue busy") == 0);
    CHECK(f.n == 0);
}

static int job_run(void *ctx, char *why)
{
    fake_t *f = ctx;

    if (f->fail_next) {
        snprintf(why, CARD_WHY_MAX, "job failed");
        return -1;
    }
    snprintf(f->log[f->n++], sizeof f->log[0], "job");
    return 0;
}

static void test_job(void)
{
    static card_queue_t q;
    fake_t f = {0};
    card_io_t io = io_for(&f);
    result_t a = {0}, b = {0}, c = {0};

    card_queue_init(&q, &io, 1);
    card_queue_put(&q, "T", "1", 1, 0, done, &a);
    card_queue_put_job(&q, "T", job_run, &f, done, &b);
    card_queue_put(&q, "T", "2", 1, 0, done, &c);
    /* A job is not replaced by, and does not replace, a write of its name. */
    CHECK(a.calls == 0 && card_queue_busy(&q, "T"));
    while (card_queue_worker(&q)) {
    }
    card_queue_poll(&q);
    CHECK(f.n == 3 && strcmp(f.log[0], "T=1") == 0 && strcmp(f.log[1], "job") == 0 &&
          strcmp(f.log[2], "T=2") == 0);
    CHECK(b.calls == 1 && b.ok == 1);

    f.fail_next = 1;
    card_queue_put_job(&q, "T", job_run, &f, done, &b);
    while (card_queue_worker(&q)) {
    }
    card_queue_poll(&q);
    CHECK(b.ok == 0 && strcmp(b.why, "job failed") == 0);

    card_queue_init(&q, &io, 0);
    f.fail_next = 0;
    f.n = 0;
    card_queue_put_job(&q, "T", job_run, &f, done, &b);
    CHECK(f.n == 1 && b.ok == 1);
    CHECK(card_queue_put_job(&q, "T", NULL, &f, done, &b) == -1);
}

#ifdef CARD_THREADS
typedef struct shared {
    card_queue_t *q;
    int stop;
} shared_t;

static void *consumer(void *p)
{
    shared_t *s = p;
    while (!__atomic_load_n(&s->stop, __ATOMIC_ACQUIRE) || card_queue_busy(s->q, NULL)) {
        card_queue_worker(s->q);
    }
    return NULL;
}

typedef struct tfake {
    int last[4];
    int bad;
} tfake_t;

static int t_replace(void *c, const char *path, const void *data, size_t len)
{
    tfake_t *t = c;
    int file = path[0] - 'a', v = atoi(data);
    (void)len;
    if (v < t->last[file]) {
        t->bad++;
    }
    t->last[file] = v;
    return 0;
}

static void test_threads(void)
{
    static card_queue_t q;
    tfake_t t = {{0}};
    card_io_t io = {t_replace, NULL, NULL, NULL, NULL, NULL, &t};
    shared_t s = {&q, 0};
    pthread_t th;
    char name[2] = "a", val[16];

    card_queue_init(&q, &io, 1);
    pthread_create(&th, NULL, consumer, &s);
    for (int i = 1; i <= 20000; i++) {
        name[0] = (char)('a' + i % 4);
        snprintf(val, sizeof val, "%d", i);
        card_queue_put(&q, name, val, strlen(val) + 1, 0, NULL, NULL);
        card_queue_poll(&q);
    }
    CHECK(card_queue_drain(&q, 0) == 0);
    __atomic_store_n(&s.stop, 1, __ATOMIC_RELEASE);
    pthread_join(th, NULL);
    CHECK(t.bad == 0 && t.last[0] == 20000);
}
#endif

int main(void)
{
    test_order_and_poll();
    test_coalesce();
    test_failure();
    test_mkdir();
    test_inline();
    test_closed();
    test_full_and_drain();
    test_stalled_worker();
    test_job();
#ifdef CARD_THREADS
    test_threads();
#endif
    if (failures) {
        printf("%d failure(s)\n", failures);
        return 1;
    }
    printf("card_queue tests passed\n");
    return 0;
}
