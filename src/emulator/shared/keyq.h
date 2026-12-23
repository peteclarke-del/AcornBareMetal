#ifndef KEYQ_H
#define KEYQ_H

#include <stdint.h>

/* A ring of timed key press and release events, drained as the machine's
 * cycle counter passes each due time. Each machine decides when an event
 * falls due; the ring only keeps them in order. */

#define KEYQ_SIZE 4096u

typedef struct
{
    uint64_t due;
    uint8_t key;
    uint8_t down;
} keyq_event_t;

typedef struct
{
    keyq_event_t ev[KEYQ_SIZE];
    unsigned head;
    unsigned tail;
    unsigned limit;
} keyq_t;

/* Empty the ring and cap it at limit events (at most KEYQ_SIZE). */
void keyq_init(keyq_t *q, unsigned limit);

/* Append an event; returns 0 when the ring already holds limit events. */
int keyq_push(keyq_t *q, uint64_t due, int key, int down);

/* Pop the oldest event if it is due at now; returns 1 and fills out. */
int keyq_pop_due(keyq_t *q, uint64_t now, keyq_event_t *out);

static inline int keyq_full(const keyq_t *q)
{
    return q->tail - q->head >= q->limit;
}

static inline int keyq_pending(const keyq_t *q)
{
    return q->head != q->tail;
}

#endif
