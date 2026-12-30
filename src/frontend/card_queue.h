/* Ordered queue of SD card writes.
 *
 * Core 0 hands over a copy of the data and carries on; a worker on another
 * core runs the writes one at a time in the order they were queued, and core 0
 * collects the results from card_queue_poll(), so completion callbacks never
 * run on the worker core.  With no worker the write runs inline in put. */
#ifndef CARD_QUEUE_H
#define CARD_QUEUE_H

#include <stddef.h>
#include <stdint.h>

#define CARD_QUEUE_DEPTH 8
#define CARD_PATH_MAX 256
#define CARD_WHY_MAX 96

/* Result passed to a completion callback besides 0 (failed) and 1 (written). */
#define CARD_SUPERSEDED 2

typedef struct card_io {
    int (*replace)(void *ctx, const char *path, const void *data, size_t len);
    int (*make_dir)(void *ctx, const char *path);
    /* Text for the last failure; copied out straight after a failed call. */
    const char *(*error)(void *ctx);
    void (*wake)(void *ctx);                 /* optional: kick the worker */
    uint64_t (*now_us)(void *ctx);           /* optional: bounds drain */
    void (*yield)(void *ctx);                /* optional: called while waiting */
    void *ctx;
} card_io_t;

/* Runs on core 0 from poll (or inside put when the write runs inline). */
typedef void (*card_done_fn)(void *user, int ok, const char *why);

/* A job that runs on the worker in place of a replace. It owns ctx. Return 0
 * for success, else put the reason in why (CARD_WHY_MAX bytes). */
typedef int (*card_job_fn)(void *ctx, char *why);

typedef struct card_entry {
    int state;
    card_job_fn job;
    void *ctx;
    char path[CARD_PATH_MAX];
    void *data;
    size_t len;
    int mkdir_first;
    card_done_fn done;
    void *user;
    int ok;
    char why[CARD_WHY_MAX];
} card_entry_t;

typedef struct card_queue {
    card_io_t io;
    int async;
    card_entry_t e[CARD_QUEUE_DEPTH];
    uint32_t put_idx;  /* core 0: next entry to fill */
    uint32_t run_idx;  /* worker: next entry to run */
    uint32_t done_idx; /* core 0: next entry to complete */
    int closed;        /* no new work is taken */
} card_queue_t;

/* async 0 runs every write inline.  Returns 0, or -1 on bad arguments. */
int card_queue_init(card_queue_t *q, const card_io_t *io, int async);

/* Queue a replace of path with a copy of data.  mkdir_first creates the
 * parent directory path (the text before the last '/') first.  A queued,
 * not yet started write of the same path is replaced and its callback is
 * called with CARD_SUPERSEDED.  When the ring is full or the copy cannot be
 * allocated the write runs inline once earlier writes of the path are done.
 * Returns 0, or -1 on bad arguments. */
int card_queue_put(card_queue_t *q, const char *path, const void *data, size_t len,
                   int mkdir_first, card_done_fn done, void *user);

/* Queue a job behind the writes already queued. name stands for the file the
 * job works on, as the path of a write does, for card_queue_busy and for the
 * wait when the ring is full. The job runs exactly once: on the worker, or
 * inline when there is none or the ring is full. Never coalesced. */
int card_queue_put_job(card_queue_t *q, const char *name, card_job_fn job, void *ctx,
                       card_done_fn done, void *user);

/* Refuse all later writes and jobs: their callbacks get "card closed" and
 * nothing is queued. Call before the final drain and unmount, so no write
 * can start after the card has gone. */
void card_queue_close(card_queue_t *q);

/* Writes of path not yet completed (path NULL: any). */
int card_queue_busy(const card_queue_t *q, const char *path);

/* Core 0: deliver finished writes' callbacks.  Returns how many. */
int card_queue_poll(card_queue_t *q);

/* Core 0: poll until empty or timeout_us (0: no limit).  Returns 0, or minus
 * the number of writes still pending. */
int card_queue_drain(card_queue_t *q, uint64_t timeout_us);

/* Worker: run the next queued write.  Returns 1 if one ran. */
int card_queue_worker(card_queue_t *q);

#endif
