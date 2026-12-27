/* Single-step test records and the loader for the vendored vector files in
 * test/cpu/vectors/. The format is described in tools/cpu/mkvectors.py. */
#ifndef CPU_VECTORS_H
#define CPU_VECTORS_H

#include <stdint.h>
#include <stdlib.h>

enum { MAX_CYCLES = 16, MAX_RAM = 64 };

typedef struct {
    uint16_t addr;
    uint8_t value;
    uint8_t write;
    uint8_t any;
} cycle_t;

typedef struct {
    uint16_t pc;
    uint8_t s, a, x, y, p;
    int nram;
    struct { uint16_t addr; uint8_t value; } ram[MAX_RAM];
} cpu_state_t;

typedef struct {
    cpu_state_t init, fin;
    cycle_t cycles[MAX_CYCLES];
    int ncycles;
} step_test_t;

static unsigned long vec_num(const char **p)
{
    char *end;
    unsigned long v = strtoul(*p, &end, 16);

    *p = end;
    return v;
}

static void vec_skip(const char **p)
{
    while (**p == ' ') {
        (*p)++;
    }
}

static int vec_state(const char **p, cpu_state_t *st)
{
    st->pc = (uint16_t)vec_num(p);
    st->s = (uint8_t)vec_num(p);
    st->a = (uint8_t)vec_num(p);
    st->x = (uint8_t)vec_num(p);
    st->y = (uint8_t)vec_num(p);
    st->p = (uint8_t)vec_num(p);
    vec_skip(p);
    if (*(*p)++ != ';') {
        return -1;
    }
    st->nram = 0;
    for (vec_skip(p); **p != ';'; vec_skip(p)) {
        if (**p == 0 || st->nram >= MAX_RAM) {
            return -1;
        }
        st->ram[st->nram].addr = (uint16_t)vec_num(p);
        if (*(*p)++ != ':') {
            return -1;
        }
        st->ram[st->nram].value = (uint8_t)vec_num(p);
        st->nram++;
    }
    (*p)++;
    return 0;
}

/* Parse one test line into t and its opcode into op; -1 on bad input. */
static int vec_parse(const char *s, step_test_t *t, unsigned *op)
{
    const char *p = s;

    *op = (unsigned)vec_num(&p);
    if (vec_state(&p, &t->init) != 0 || vec_state(&p, &t->fin) != 0) {
        return -1;
    }
    t->ncycles = 0;
    for (vec_skip(&p); *p != 0 && *p != '\n'; vec_skip(&p)) {
        cycle_t *c;

        if (t->ncycles >= MAX_CYCLES) {
            return -1;
        }
        c = &t->cycles[t->ncycles++];
        c->addr = (uint16_t)vec_num(&p);
        if (*p++ != ':') {
            return -1;
        }
        c->any = *p == '-';
        if (c->any) {
            p++;
            c->value = 0;
        } else {
            c->value = (uint8_t)vec_num(&p);
        }
        if (*p++ != ':' || (*p != 'r' && *p != 'w')) {
            return -1;
        }
        c->write = *p++ == 'w';
    }
    return t->ncycles > 0 ? 0 : -1;
}

#endif
