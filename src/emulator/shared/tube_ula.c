#include "tube_ula.h"

#include <string.h>

#define DATA 0x80
#define SPACE 0x40
#define LOW 0x3f

static const uint8_t caps[4] = {1, 1, 2, 1};

static unsigned fifo_count(const tube_fifo_t *f)
{
    return atomic_load_explicit(&f->tail, memory_order_acquire) -
           atomic_load_explicit(&f->head, memory_order_acquire);
}

static void fifo_clear(tube_fifo_t *f, unsigned cap)
{
    memset(f->buf, 0, sizeof f->buf);
    f->cap = (uint8_t)cap;
    f->last = 0;
    f->drain = 0;
    atomic_store_explicit(&f->head, 0, memory_order_relaxed);
    atomic_store_explicit(&f->tail, 0, memory_order_release);
}

/* Bytes that make a register 3 transfer complete. */
static unsigned need3(const tube_ula_t *u)
{
    return (atomic_load_explicit(&u->ctrl, memory_order_relaxed) & TUBE_CTRL_V) ? 2u : 1u;
}

/* A full register 1 FIFO drops the byte; the small ones keep the newest. */
static void fifo_push(tube_fifo_t *f, uint8_t v)
{
    unsigned t = atomic_load_explicit(&f->tail, memory_order_relaxed);
    unsigned h = atomic_load_explicit(&f->head, memory_order_acquire);

    f->last = v;
    if (t - h >= f->cap) {
        if (f->cap <= 2)
            f->buf[(t - 1) % f->cap] = v;
        return;
    }
    f->buf[t % f->cap] = v;
    atomic_store_explicit(&f->tail, t + 1, memory_order_release);
}

static uint8_t fifo_pop(tube_fifo_t *f)
{
    unsigned h = atomic_load_explicit(&f->head, memory_order_relaxed);
    unsigned t = atomic_load_explicit(&f->tail, memory_order_acquire);
    uint8_t v;

    if (h == t)
        return f->last;
    v = f->buf[h % f->cap];
    atomic_store_explicit(&f->head, h + 1, memory_order_release);
    f->drain = (t - h - 1) != 0;
    return v;
}

static uint8_t fifo_peek(const tube_fifo_t *f)
{
    unsigned h = atomic_load_explicit(&f->head, memory_order_relaxed);
    return fifo_count(f) ? f->buf[h % f->cap] : f->last;
}

/* The consumer sees data when a transfer is complete or half taken. */
static int has_data(const tube_ula_t *u, const tube_fifo_t *f, int reg3)
{
    unsigned n = fifo_count(f);
    return reg3 ? (n >= need3(u) || (n && f->drain)) : n != 0;
}

/* The producer sees room until a transfer is complete, and none while the
 * consumer is part way through one. */
static int has_space(const tube_ula_t *u, const tube_fifo_t *f, int reg3)
{
    unsigned n = fifo_count(f);
    if (reg3)
        return n < need3(u) && !f->drain;
    return n < f->cap;
}

/* Register 3 NMI condition: a transfer waits for the parasite, or the
 * parasite's own register 3 has been emptied by the host. */
static int nmi_cond(const tube_ula_t *u)
{
    unsigned n = fifo_count(&u->h2p[2]);
    return n >= need3(u) || fifo_count(&u->p2h[2]) == 0;
}

static void reset_regs(tube_ula_t *u)
{
    for (unsigned i = 0; i < 4; i++) {
        fifo_clear(&u->h2p[i], caps[i]);
        fifo_clear(&u->p2h[i], i == 0 ? TUBE_R1_FIFO : caps[i]);
    }
    /* Register 3 holds one stale byte after a reset, which keeps the
     * parasite's NMI from firing the moment M is set. */
    atomic_store_explicit(&u->p2h[2].tail, 1, memory_order_release);
    u->nmi_prev = 0;
}

void tube_ula_reset(tube_ula_t *u)
{
    atomic_store_explicit(&u->ctrl, 0, memory_order_release);
    reset_regs(u);
}

void tube_ula_init(tube_ula_t *u)
{
    memset(u, 0, sizeof *u);
    tube_ula_reset(u);
}

static uint8_t ctrl_of(const tube_ula_t *u)
{
    return atomic_load_explicit(&u->ctrl, memory_order_acquire);
}

uint8_t tube_ula_host_read(tube_ula_t *u, unsigned reg, int effects)
{
    unsigned r = (reg >> 1) & 3;
    tube_fifo_t *f = &u->p2h[r];

    if (!(reg & 1)) {
        uint8_t v = has_data(u, f, r == 2) ? DATA : 0;
        if (has_space(u, &u->h2p[r], r == 2))
            v |= SPACE;
        return (uint8_t)(v | (r == 0 ? ctrl_of(u) & LOW : LOW));
    }
    return effects ? fifo_pop(f) : fifo_peek(f);
}

void tube_ula_host_write(tube_ula_t *u, unsigned reg, uint8_t v)
{
    unsigned r = (reg >> 1) & 3;
    uint8_t c = ctrl_of(u);

    if (reg == 6) {
        u->selected = v;
        return;
    }
    if (!(reg & 1)) {
        if (r != 0)
            return;
        if ((v & 0xc0) == 0xc0) {
            reset_regs(u);
            return;
        }
        c = (uint8_t)((v & 0x80) ? (c | (v & LOW)) : (c & ~(v & LOW)));
        if ((c & TUBE_CTRL_P) && !(ctrl_of(u) & TUBE_CTRL_P))
            atomic_fetch_add_explicit(&u->reset_gen, 1, memory_order_release);
        atomic_store_explicit(&u->ctrl, c, memory_order_release);
        return;
    }
    fifo_push(&u->h2p[r], v);
}

int tube_ula_host_irq(const tube_ula_t *u)
{
    return (ctrl_of(u) & TUBE_CTRL_Q) && fifo_count(&u->p2h[3]) != 0;
}

unsigned tube_ula_host_selected(const tube_ula_t *u)
{
    return u->selected;
}

uint8_t tube_ula_para_read(tube_ula_t *u, unsigned reg)
{
    unsigned r = (reg >> 1) & 3;
    tube_fifo_t *f = &u->h2p[r];
    uint8_t v;

    if (reg & 1)
        return fifo_pop(f);
    if (r == 2) {
        v = nmi_cond(u) ? DATA : 0;
        if (has_space(u, &u->p2h[2], 1))
            v |= SPACE;
        return (uint8_t)(v | LOW);
    }
    v = has_data(u, f, 0) ? DATA : 0;
    if (has_space(u, &u->p2h[r], 0))
        v |= SPACE;
    return (uint8_t)(v | (r == 0 ? ctrl_of(u) & LOW : LOW));
}

void tube_ula_para_write(tube_ula_t *u, unsigned reg, uint8_t v)
{
    if (reg & 1)
        fifo_push(&u->p2h[(reg >> 1) & 3], v);
}

int tube_ula_para_irq(const tube_ula_t *u)
{
    uint8_t c = ctrl_of(u);
    return ((c & TUBE_CTRL_I) && fifo_count(&u->h2p[0])) ||
           ((c & TUBE_CTRL_J) && fifo_count(&u->h2p[3]));
}

int tube_ula_para_nmi_level(const tube_ula_t *u)
{
    return (ctrl_of(u) & TUBE_CTRL_M) && nmi_cond(u);
}

int tube_ula_para_nmi(tube_ula_t *u)
{
    int now = tube_ula_para_nmi_level(u);
    int edge = now && !u->nmi_prev;

    u->nmi_prev = (uint8_t)now;
    return edge;
}

int tube_ula_para_reset(const tube_ula_t *u)
{
    return (ctrl_of(u) & TUBE_CTRL_P) != 0;
}

unsigned tube_ula_para_reset_gen(const tube_ula_t *u)
{
    return atomic_load_explicit(&u->reset_gen, memory_order_acquire);
}
