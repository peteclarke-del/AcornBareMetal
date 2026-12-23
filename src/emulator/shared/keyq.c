#include "keyq.h"

void keyq_init(keyq_t *q, unsigned limit)
{
    q->head = 0;
    q->tail = 0;
    q->limit = limit < KEYQ_SIZE ? limit : KEYQ_SIZE;
}

int keyq_push(keyq_t *q, uint64_t due, int key, int down)
{
    keyq_event_t *e;

    if (q->tail - q->head >= q->limit)
    {
        return 0;
    }
    e = &q->ev[q->tail & (KEYQ_SIZE - 1u)];
    e->due = due;
    e->key = (uint8_t)key;
    e->down = (uint8_t)(down != 0);
    q->tail++;
    return 1;
}

int keyq_pop_due(keyq_t *q, uint64_t now, keyq_event_t *out)
{
    const keyq_event_t *e;

    if (q->head == q->tail)
    {
        return 0;
    }
    e = &q->ev[q->head & (KEYQ_SIZE - 1u)];
    if (e->due > now)
    {
        return 0;
    }
    *out = *e;
    q->head++;
    return 1;
}
