#include "bbc_logq.h"

#include <string.h>

static void acquire(bbc_logq_t *q)
{
    while (__atomic_test_and_set(&q->lock, __ATOMIC_ACQUIRE))
    {
    }
}

static void release(bbc_logq_t *q)
{
    __atomic_clear(&q->lock, __ATOMIC_RELEASE);
}

void bbc_logq_init(bbc_logq_t *q)
{
    memset(q, 0, sizeof(*q));
}

int bbc_logq_put(bbc_logq_t *q, const char *text, size_t len)
{
    int ok = 1;

    if (len == 0u)
    {
        return 1;
    }
    acquire(q);
    if (len > BBC_LOGQ_SIZE - q->used)
    {
        q->dropped++;
        ok = 0;
    }
    else
    {
        unsigned tail = (q->head + q->used) % BBC_LOGQ_SIZE;
        size_t first = BBC_LOGQ_SIZE - tail;

        if (first > len)
        {
            first = len;
        }
        memcpy(q->data + tail, text, first);
        memcpy(q->data, text + first, len - first);
        q->used += (unsigned)len;
    }
    release(q);
    return ok;
}

size_t bbc_logq_take(bbc_logq_t *q, char *out, size_t cap)
{
    size_t n;
    size_t first;
    size_t lead = 0;

    if (cap == 0u)
    {
        return 0;
    }
    acquire(q);
    if (q->dropped != 0u)
    {
        q->dropped = 0;
        *out++ = '\n';
        cap--;
        lead = 1u;
    }
    n = q->used < cap ? q->used : cap;
    first = BBC_LOGQ_SIZE - q->head;
    if (first > n)
    {
        first = n;
    }
    memcpy(out, q->data + q->head, first);
    memcpy(out + first, q->data, n - first);
    q->head = (q->head + (unsigned)n) % BBC_LOGQ_SIZE;
    q->used -= (unsigned)n;
    release(q);
    return n + lead;
}
