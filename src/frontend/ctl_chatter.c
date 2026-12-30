#include "ctl_chatter.h"

#include <string.h>

void ctl_chatter_init(ctl_chatter_t *t)
{
    memset(t, 0, sizeof(*t));
}

static ctl_chatter_entry_t *find(ctl_chatter_t *t, uint32_t addr)
{
    for (unsigned i = 0; i < CTL_CHATTER_TABLE; i++) {
        if (t->e[i].used && t->e[i].addr == addr) {
            return &t->e[i];
        }
    }
    return 0;
}

/* A free slot, else the one idle longest. A slot with clients in it is
 * taken only when every slot has one. */
static ctl_chatter_entry_t *take(ctl_chatter_t *t, uint32_t now_ms)
{
    ctl_chatter_entry_t *best = 0;
    uint32_t best_age = 0;

    for (unsigned i = 0; i < CTL_CHATTER_TABLE; i++) {
        ctl_chatter_entry_t *e = &t->e[i];
        uint32_t age = now_ms - e->last_ms;

        if (!e->used) {
            return e;
        }
        if (e->active != 0) {
            age = 0;
        }
        if (best == 0 || age >= best_age) {
            best = e;
            best_age = age;
        }
    }
    if (best->sessions > 1u && t->spill_sessions == 0u) {
        t->spill_addr = best->addr;
        t->spill_sessions = best->sessions;
    }
    return best;
}

int ctl_chatter_in(ctl_chatter_t *t, uint32_t addr, uint32_t now_ms)
{
    ctl_chatter_entry_t *e = find(t, addr);
    int fresh = 0;

    if (e == 0) {
        e = take(t, now_ms);
        memset(e, 0, sizeof(*e));
        e->used = 1;
        e->addr = addr;
        fresh = 1;
    }
    e->sessions++;
    if (e->active != 0xFFFFu) {
        e->active++;
    }
    e->last_ms = now_ms;
    return fresh;
}

void ctl_chatter_out(ctl_chatter_t *t, uint32_t addr, uint32_t now_ms)
{
    ctl_chatter_entry_t *e = find(t, addr);

    if (e != 0) {
        if (e->active != 0) {
            e->active--;
        }
        e->last_ms = now_ms;
    }
}

int ctl_chatter_poll(ctl_chatter_t *t, uint32_t now_ms, uint32_t *addr,
                     uint32_t *sessions)
{
    if (t->spill_sessions != 0u) {
        *addr = t->spill_addr;
        *sessions = t->spill_sessions;
        t->spill_sessions = 0;
        return 1;
    }
    for (unsigned i = 0; i < CTL_CHATTER_TABLE; i++) {
        ctl_chatter_entry_t *e = &t->e[i];

        if (e->used && e->active == 0 &&
            now_ms - e->last_ms >= CTL_CHATTER_QUIET_MS) {
            *addr = e->addr;
            *sessions = e->sessions;
            e->used = 0;
            return 1;
        }
    }
    return 0;
}
