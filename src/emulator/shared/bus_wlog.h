#ifndef BUS_WLOG_H
#define BUS_WLOG_H

/* A bounded queue of timed register writes, shared by the sound devices. The
 * host side pushes writes as they happen; the synth side applies them as its
 * output time passes them. */

#include <stdint.h>

#define BUS_WLOG_MAX 2048u

typedef struct
{
    uint64_t at;
    uint16_t reg;
    uint8_t value;
} bus_wlog_entry_t;

typedef struct
{
    unsigned head, count;
    bus_wlog_entry_t e[BUS_WLOG_MAX];
} bus_wlog_t;

static inline int bus_wlog_full(const bus_wlog_t *q)
{
    return q->count == BUS_WLOG_MAX;
}

static inline const bus_wlog_entry_t *bus_wlog_front(const bus_wlog_t *q)
{
    return q->count != 0u ? &q->e[q->head] : 0;
}

static inline void bus_wlog_pop(bus_wlog_t *q)
{
    q->head = (q->head + 1u) % BUS_WLOG_MAX;
    q->count--;
}

/* The caller makes room first with bus_wlog_full and bus_wlog_pop. */
static inline void bus_wlog_push(bus_wlog_t *q, uint64_t at, unsigned reg,
                                 uint8_t value)
{
    bus_wlog_entry_t *w = &q->e[(q->head + q->count) % BUS_WLOG_MAX];

    w->at = at;
    w->reg = (uint16_t)reg;
    w->value = value;
    q->count++;
}

static inline void bus_wlog_clear(bus_wlog_t *q)
{
    q->head = q->count = 0;
}

#endif
