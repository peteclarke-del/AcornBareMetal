/* Ordered queue of SD card writes; see card_queue.h. */
#include "card_queue.h"

#include <stdlib.h>
#include <string.h>

enum { E_FREE, E_EDIT, E_QUEUED, E_RUNNING, E_DONE };

#define LOAD(p) __atomic_load_n((p), __ATOMIC_ACQUIRE)
#define STORE(p, v) __atomic_store_n((p), (v), __ATOMIC_RELEASE)

static void run_job(card_queue_t *q, card_entry_t *e)
{
    int ok = 1;

    e->why[0] = 0;
    if (e->job) {
        if (e->job(e->ctx, e->why) != 0) {
            if (!e->why[0]) {
                strcpy(e->why, "card job failed");
            }
            e->ok = 0;
        } else {
            e->ok = 1;
        }
        return;
    }
    if (e->mkdir_first) {
        char dir[CARD_PATH_MAX];
        const char *slash = NULL;

        for (const char *p = e->path; *p; p++) {
            if (*p == '/') {
                slash = p;
            }
        }
        if (slash && slash > e->path && q->io.make_dir) {
            size_t n = (size_t)(slash - e->path);
            memcpy(dir, e->path, n);
            dir[n] = 0;
            if (q->io.make_dir(q->io.ctx, dir) != 0) {
                ok = 0;
            }
        }
    }
    if (ok && q->io.replace(q->io.ctx, e->path, e->data, e->len) != 0) {
        ok = 0;
    }
    if (!ok) {
        const char *why = q->io.error ? q->io.error(q->io.ctx) : NULL;
        strncpy(e->why, why && *why ? why : "card write failed", CARD_WHY_MAX - 1);
        e->why[CARD_WHY_MAX - 1] = 0;
    }
    e->ok = ok;
}

int card_queue_init(card_queue_t *q, const card_io_t *io, int async)
{
    if (!q || !io || !io->replace) {
        return -1;
    }
    memset(q, 0, sizeof *q);
    q->io = *io;
    q->async = async != 0;
    return 0;
}

static void finish(card_entry_t *e)
{
    free(e->data);
    e->data = NULL;
    e->len = 0;
}

static void write_inline(card_queue_t *q, const char *path, const void *data, size_t len,
                         int mkdir_first, card_done_fn done, void *user)
{
    card_entry_t e;

    memset(&e, 0, sizeof e);
    strncpy(e.path, path, CARD_PATH_MAX - 1);
    e.data = (void *)data;
    e.len = len;
    e.mkdir_first = mkdir_first;
    run_job(q, &e);
    if (done) {
        done(user, e.ok, e.why);
    }
}

/* Wait a bounded time for the queued work on path before running a write or
 * job on this core. Returns -1 if the path is still busy, so a stalled worker
 * cannot hold core 0 for long; the caller reports the failure. */
#define CARD_SETTLE_US 250000u

static int settle(card_queue_t *q, const char *path)
{
    if (!card_queue_busy(q, path)) {
        return 0;
    }
    (void)card_queue_drain(q, CARD_SETTLE_US);
    return card_queue_busy(q, path) ? -1 : 0;
}

void card_queue_close(card_queue_t *q)
{
    __atomic_store_n(&q->closed, 1, __ATOMIC_RELEASE);
}

static int is_closed(const card_queue_t *q)
{
    return __atomic_load_n(&q->closed, __ATOMIC_ACQUIRE);
}

static void refuse(card_done_fn done, void *user)
{
    if (done) {
        done(user, 0, "card queue busy");
    }
}

/* The newest write of path, if it has not started. A job of the same name
 * queued after it keeps a newer write from moving ahead of the job. */
static card_entry_t *find_queued(card_queue_t *q, const char *path)
{
    for (uint32_t i = q->put_idx; i != LOAD(&q->done_idx); i--) {
        card_entry_t *e = &q->e[(i - 1) % CARD_QUEUE_DEPTH];

        if (strcmp(e->path, path) != 0) {
            continue;
        }
        return !e->job && LOAD(&e->state) == E_QUEUED ? e : NULL;
    }
    return NULL;
}

int card_queue_put(card_queue_t *q, const char *path, const void *data, size_t len,
                   int mkdir_first, card_done_fn done, void *user)
{
    card_entry_t *e;
    void *copy;
    int want;

    if (!q || !path || !*path || strlen(path) >= CARD_PATH_MAX || (len && !data)) {
        return -1;
    }
    if (is_closed(q)) {
        if (done) {
            done(user, 0, "card closed");
        }
        return 0;
    }
    if (!q->async) {
        write_inline(q, path, data, len, mkdir_first, done, user);
        return 0;
    }
    card_queue_poll(q);
    copy = malloc(len ? len : 1);
    if (!copy) {
        if (settle(q, path) != 0) {
            refuse(done, user);
            return 0;
        }
        write_inline(q, path, data, len, mkdir_first, done, user);
        return 0;
    }
    memcpy(copy, data, len);

    /* Replace a write that has not started.  The edit state keeps the worker
     * off the entry while its data changes; if it started first the CAS fails
     * and the new write queues behind it. */
    e = find_queued(q, path);
    want = E_QUEUED;
    if (e && __atomic_compare_exchange_n(&e->state, &want, E_EDIT, 0, __ATOMIC_ACQ_REL,
                                         __ATOMIC_ACQUIRE)) {
        card_done_fn old_done = e->done;
        void *old_user = e->user;
        free(e->data);
        e->data = copy;
        e->len = len;
        e->mkdir_first = mkdir_first;
        e->done = done;
        e->user = user;
        STORE(&e->state, E_QUEUED);
        if (old_done) {
            old_done(old_user, CARD_SUPERSEDED, "");
        }
        return 0;
    }

    if (q->put_idx - LOAD(&q->done_idx) >= CARD_QUEUE_DEPTH) {
        /* Full: wait for this path's earlier writes, then write inline. */
        if (settle(q, path) != 0) {
            refuse(done, user);
        } else {
            write_inline(q, path, copy, len, mkdir_first, done, user);
        }
        free(copy);
        return 0;
    }
    e = &q->e[q->put_idx % CARD_QUEUE_DEPTH];
    strncpy(e->path, path, CARD_PATH_MAX - 1);
    e->path[CARD_PATH_MAX - 1] = 0;
    e->data = copy;
    e->len = len;
    e->mkdir_first = mkdir_first;
    e->job = NULL;
    e->ctx = NULL;
    e->done = done;
    e->user = user;
    e->ok = 0;
    STORE(&e->state, E_QUEUED);
    STORE(&q->put_idx, q->put_idx + 1);
    if (q->io.wake) {
        q->io.wake(q->io.ctx);
    }
    return 0;
}

int card_queue_busy(const card_queue_t *q, const char *path)
{
    for (uint32_t i = LOAD(&q->done_idx); i != LOAD(&q->put_idx); i++) {
        const card_entry_t *e = &q->e[i % CARD_QUEUE_DEPTH];
        if (!path || strcmp(e->path, path) == 0) {
            return 1;
        }
    }
    return 0;
}

int card_queue_poll(card_queue_t *q)
{
    int n = 0;

    while (q->done_idx != q->put_idx) {
        card_entry_t *e = &q->e[q->done_idx % CARD_QUEUE_DEPTH];
        card_done_fn done;
        void *user;
        int ok;
        char why[CARD_WHY_MAX];

        if (LOAD(&e->state) != E_DONE) {
            break;
        }
        done = e->done;
        user = e->user;
        ok = e->ok;
        memcpy(why, e->why, sizeof why);
        finish(e);
        STORE(&e->state, E_FREE);
        STORE(&q->done_idx, q->done_idx + 1);
        n++;
        if (done) {
            done(user, ok, why);
        }
    }
    return n;
}

int card_queue_drain(card_queue_t *q, uint64_t timeout_us)
{
    uint64_t start = q->io.now_us ? q->io.now_us(q->io.ctx) : 0;

    for (;;) {
        card_queue_poll(q);
        if (q->done_idx == q->put_idx) {
            return 0;
        }
        if (timeout_us && q->io.now_us && q->io.now_us(q->io.ctx) - start >= timeout_us) {
            return -(int)(q->put_idx - q->done_idx);
        }
        if (q->io.wake) {
            q->io.wake(q->io.ctx);
        }
        if (q->io.yield) {
            q->io.yield(q->io.ctx);
        }
    }
}

int card_queue_worker(card_queue_t *q)
{
    card_entry_t *e;
    int want = E_QUEUED;

    if (LOAD(&q->run_idx) == LOAD(&q->put_idx)) {
        return 0;
    }
    e = &q->e[q->run_idx % CARD_QUEUE_DEPTH];
    if (!__atomic_compare_exchange_n(&e->state, &want, E_RUNNING, 0, __ATOMIC_ACQ_REL,
                                     __ATOMIC_ACQUIRE)) {
        return 0;
    }
    run_job(q, e);
    STORE(&q->run_idx, q->run_idx + 1);
    STORE(&e->state, E_DONE);
    return 1;
}

int card_queue_put_job(card_queue_t *q, const char *name, card_job_fn job, void *ctx,
                       card_done_fn done, void *user)
{
    card_entry_t *e;

    if (!q || !name || !*name || strlen(name) >= CARD_PATH_MAX || !job) {
        return -1;
    }
    if (is_closed(q)) {
        if (done) {
            done(user, 0, "card closed");
        }
        return 0;
    }
    if (q->async) {
        card_queue_poll(q);
    }
    if (!q->async || q->put_idx - LOAD(&q->done_idx) >= CARD_QUEUE_DEPTH) {
        card_entry_t j;

        if (q->async && settle(q, name) != 0) {
            refuse(done, user);
            return 0;
        }
        memset(&j, 0, sizeof j);
        j.job = job;
        j.ctx = ctx;
        run_job(q, &j);
        if (done) {
            done(user, j.ok, j.why);
        }
        return 0;
    }
    e = &q->e[q->put_idx % CARD_QUEUE_DEPTH];
    memset(e->path, 0, sizeof e->path);
    strncpy(e->path, name, CARD_PATH_MAX - 1);
    e->data = NULL;
    e->len = 0;
    e->mkdir_first = 0;
    e->job = job;
    e->ctx = ctx;
    e->done = done;
    e->user = user;
    e->ok = 0;
    STORE(&e->state, E_QUEUED);
    STORE(&q->put_idx, q->put_idx + 1);
    if (q->io.wake) {
        q->io.wake(q->io.ctx);
    }
    return 0;
}
