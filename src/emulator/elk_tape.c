#include "elk_tape.h"

#include "tape.h"

#include <stdlib.h>
#include <string.h>

/* 16 MHz units in a tick, a 1200 baud bit cell and a 2400 Hz half cycle. */
#define UNITS_PER_TICK 8u
#define CELL 13333u
#define HIGH_HALF_MAX 5000u
#define CELL_GUARD 1000u
#define TONE_HALVES 40u

void elk_tape_init(elk_tape_t *t)
{
    memset(t, 0, sizeof(*t));
}

void elk_tape_free(elk_tape_t *t)
{
    free(t->edges);
    free(t->out);
    memset(t, 0, sizeof(*t));
}

int elk_tape_load(elk_tape_t *t, const uint8_t *data, size_t size)
{
    uint64_t *edges = NULL;
    size_t count = 0;

    if (tape_parse_edges(data, size, &edges, &count) != 0)
    {
        return -1;
    }
    free(t->edges);
    t->edges = edges;
    t->count = count;
    t->next = 0;
    t->time = 0;
    t->prev_edge = 0;
    t->last_edge = 0;
    elk_tape_idle(t);
    return 0;
}

int elk_tape_loaded(const elk_tape_t *t)
{
    return t->edges != NULL;
}

void elk_tape_idle(elk_tape_t *t)
{
    t->high_run = 0;
    t->tone_flagged = 0;
    t->in_frame = 0;
    t->tx_bits = 0;
    t->tx_halves = 0;
}

void elk_tape_record_start(elk_tape_t *t)
{
    t->out_level0 = t->out_level;
    t->out_count = 0;
    t->out_time = 0;
    t->out_next = 0;
    t->out_recorded = 1;
}

/* Receive ------------------------------------------------------------------*/

static unsigned finish_cell(elk_tape_t *t)
{
    unsigned ev = 0;

    t->bits |= (t->cell_edges >= 3u ? 1u : 0u) << t->cell;
    t->cell_edges = 0;
    if (++t->cell == 10u)
    {
        t->in_frame = 0;
        if ((t->bits & 1u) == 0u && (t->bits & 0x200u) != 0u)
        {
            t->rx_byte = (uint8_t)(t->bits >> 1);
            ev |= ELK_TAPE_EV_RX_BYTE;
        }
        /* The stop bit was high tone. */
        t->high_run = 2u;
    }
    return ev;
}

static unsigned rx_edge(elk_tape_t *t, uint64_t edge)
{
    unsigned ev = 0;
    uint64_t half = edge - t->last_edge;

    t->prev_edge = t->last_edge;
    t->last_edge = edge;
    while (t->in_frame != 0 &&
           edge >= t->frame_start + (uint64_t)(t->cell + 1u) * CELL)
    {
        ev |= finish_cell(t);
    }
    if (t->in_frame != 0)
    {
        uint64_t into = edge - (t->frame_start + (uint64_t)t->cell * CELL);

        if (into > CELL_GUARD && into < CELL - CELL_GUARD)
        {
            t->cell_edges++;
        }
        return ev;
    }
    if (half < HIGH_HALF_MAX)
    {
        if (++t->high_run == TONE_HALVES && t->tone_flagged == 0)
        {
            t->tone_flagged = 1;
            ev |= ELK_TAPE_EV_HIGH_TONE;
        }
    }
    else
    {
        if (t->high_run >= 2u)
        {
            t->in_frame = 1;
            t->frame_start = t->prev_edge;
            t->cell = 0;
            t->cell_edges = 1;
            t->bits = 0;
            t->tone_flagged = 0;
        }
        t->high_run = 0;
    }
    return ev;
}

unsigned elk_tape_rx_tick(elk_tape_t *t)
{
    unsigned ev = 0;

    t->time += UNITS_PER_TICK;
    while (t->next < t->count && t->edges[t->next] <= t->time)
    {
        ev |= rx_edge(t, t->edges[t->next++]);
    }
    while (t->in_frame != 0 &&
           t->time >= t->frame_start + (uint64_t)(t->cell + 1u) * CELL)
    {
        ev |= finish_cell(t);
    }
    return ev;
}

/* Transmit -----------------------------------------------------------------*/

static void out_edge(elk_tape_t *t, uint64_t at)
{
    if (t->out_count == t->out_cap)
    {
        size_t cap = t->out_cap != 0 ? t->out_cap * 2u : 8192u;
        uint64_t *grown = (uint64_t *)realloc(t->out, cap * sizeof(*grown));

        if (grown == NULL)
        {
            return;
        }
        t->out = grown;
        t->out_cap = cap;
    }
    t->out[t->out_count++] = at;
}

void elk_tape_tx_write(elk_tape_t *t, uint8_t value)
{
    t->tx_hold = value;
    t->tx_hold_full = 1;
}

/* Next bit to send: the frame being shifted, else the holding register as a
 * new frame, else idle high tone. */
static int next_bit(elk_tape_t *t, unsigned *ev)
{
    if (t->tx_bits == 0u && t->tx_hold_full != 0)
    {
        t->tx_frame = ((unsigned)t->tx_hold << 1) | 0x200u;
        t->tx_bits = 10u;
        t->tx_hold_full = 0;
        *ev |= ELK_TAPE_EV_TX_EMPTY;
    }
    if (t->tx_bits != 0u)
    {
        int bit = (int)(t->tx_frame & 1u);

        t->tx_frame >>= 1;
        t->tx_bits--;
        return bit;
    }
    return 1;
}

unsigned elk_tape_tx_tick(elk_tape_t *t, int motor)
{
    unsigned ev = 0;

    t->out_time += UNITS_PER_TICK;
    while (t->out_time >= t->out_next)
    {
        if (t->out_next != 0u)
        {
            t->out_level ^= 1;
            if (motor != 0)
            {
                out_edge(t, t->out_next);
            }
        }
        if (t->tx_halves == 0u)
        {
            t->tx_bit = next_bit(t, &ev);
            t->tx_halves = t->tx_bit != 0 ? 4u : 2u;
        }
        t->tx_halves--;
        t->out_next += t->tx_bit != 0 ? CELL / 4u : CELL / 2u;
    }
    return ev;
}

const uint64_t *elk_tape_output(const elk_tape_t *t, size_t *count,
                                int *initial_level, uint64_t *duration)
{
    if (t->out_recorded == 0)
    {
        *count = 0;
        *initial_level = 0;
        *duration = 0;
        return NULL;
    }
    *count = t->out_count;
    *initial_level = t->out_level0;
    *duration = t->out_time;
    return t->out;
}
