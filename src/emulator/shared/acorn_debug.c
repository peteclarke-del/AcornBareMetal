#include "acorn_debug.h"

#include <stdint.h>
#include <stdlib.h>
#include <string.h>

enum
{
    OP_NUM,
    OP_A,
    OP_X,
    OP_Y,
    OP_S,
    OP_PC,
    OP_P,
    OP_ROM,
    OP_VAL,
    OP_ADDR,
    OP_PEEK,
    OP_NOT,
    OP_COMPL,
    OP_NEG,
    OP_ADD,
    OP_SUB,
    OP_AND,
    OP_XOR,
    OP_OR,
    OP_EQ,
    OP_NE,
    OP_LT,
    OP_GT,
    OP_LE,
    OP_GE,
    OP_LAND,
    OP_LOR
};

typedef struct
{
    const char *p;
    const char *start;
    acorn_expr_t *e;
    int error; /* 1-based column, 0 while fine */
} parser_t;

static void fail(parser_t *ps)
{
    if (ps->error == 0)
    {
        ps->error = (int)(ps->p - ps->start) + 1;
    }
}

static void skip_space(parser_t *ps)
{
    while (*ps->p == ' ' || *ps->p == '\t')
    {
        ps->p++;
    }
}

static int add_node(parser_t *ps, int op, int left, int right, uint32_t value)
{
    acorn_expr_t *e = ps->e;

    if (e->count >= ACORN_DEBUG_EXPR_NODES)
    {
        fail(ps);
        return 0;
    }
    e->node[e->count].op = (uint8_t)op;
    e->node[e->count].left = (uint8_t)left;
    e->node[e->count].right = (uint8_t)right;
    e->node[e->count].value = value;
    return e->count++;
}

static int parse_or(parser_t *ps);

static int is_alpha(char c)
{
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
}

static int is_alnum(char c)
{
    return is_alpha(c) || (c >= '0' && c <= '9');
}

static int hex_value(char c)
{
    if (c >= '0' && c <= '9')
    {
        return c - '0';
    }
    if (c >= 'a' && c <= 'f')
    {
        return c - 'a' + 10;
    }
    if (c >= 'A' && c <= 'F')
    {
        return c - 'A' + 10;
    }
    return -1;
}

static int parse_number(parser_t *ps)
{
    uint32_t v = 0;
    unsigned base = 16;
    int digits = 0;

    if (*ps->p == '#')
    {
        base = 10;
        ps->p++;
    }
    else if (*ps->p == '&' || *ps->p == '$')
    {
        ps->p++;
    }
    else if (ps->p[0] == '0' && (ps->p[1] == 'x' || ps->p[1] == 'X'))
    {
        ps->p += 2;
    }
    for (;;)
    {
        int d = hex_value(*ps->p);

        if (d < 0 || (unsigned)d >= base)
        {
            break;
        }
        if (v > (0xFFFFFFFFu - (unsigned)d) / base)
        {
            fail(ps);
            return 0;
        }
        v = v * base + (unsigned)d;
        digits++;
        ps->p++;
    }
    if (digits == 0 || is_alnum(*ps->p))
    {
        fail(ps);
        return 0;
    }
    return add_node(ps, OP_NUM, 0, 0, v);
}

static int parse_register(parser_t *ps)
{
    static const struct
    {
        const char *name;
        int op;
    } regs[] = {{"PC", OP_PC}, {"A", OP_A}, {"X", OP_X},
                {"Y", OP_Y},   {"S", OP_S}, {"P", OP_P},
                {"ROM", OP_ROM}, {"V", OP_VAL}, {"ADDR", OP_ADDR}};

    for (size_t i = 0; i < sizeof regs / sizeof regs[0]; i++)
    {
        size_t n = strlen(regs[i].name);
        size_t k = 0;

        while (k < n && (ps->p[k] & (char)~0x20) == regs[i].name[k])
        {
            k++;
        }
        if (k == n && !is_alnum(ps->p[n]))
        {
            ps->p += n;
            return add_node(ps, regs[i].op, 0, 0, 0);
        }
    }
    fail(ps);
    return 0;
}

static int parse_unary(parser_t *ps)
{
    int inner;

    skip_space(ps);
    switch (*ps->p)
    {
    case '(':
        ps->p++;
        inner = parse_or(ps);
        skip_space(ps);
        if (*ps->p != ')')
        {
            fail(ps);
            return 0;
        }
        ps->p++;
        return inner;
    case '@':
        ps->p++;
        inner = parse_unary(ps);
        return add_node(ps, OP_PEEK, inner, 0, 0);
    case '!':
        ps->p++;
        inner = parse_unary(ps);
        return add_node(ps, OP_NOT, inner, 0, 0);
    case '~':
        ps->p++;
        inner = parse_unary(ps);
        return add_node(ps, OP_COMPL, inner, 0, 0);
    case '-':
        ps->p++;
        inner = parse_unary(ps);
        return add_node(ps, OP_NEG, inner, 0, 0);
    default:
        break;
    }
    if (is_alpha(*ps->p))
    {
        return parse_register(ps);
    }
    return parse_number(ps);
}

/* One left-associative binary level: the operators of the level, each as a
 * 1 or 2 character token with its opcode, and the next tighter level. */
typedef struct
{
    const char *token;
    int op;
} binop_t;

static int parse_level(parser_t *ps, const binop_t *ops, size_t n_ops,
                       int (*tighter)(parser_t *));
static int parse_additive(parser_t *ps);

static int parse_level(parser_t *ps, const binop_t *ops, size_t n_ops,
                       int (*tighter)(parser_t *))
{
    int left = tighter(ps);

    for (;;)
    {
        size_t i;

        skip_space(ps);
        for (i = 0; i < n_ops; i++)
        {
            size_t n = strlen(ops[i].token);

            if (strncmp(ps->p, ops[i].token, n) == 0)
            {
                /* A single & or | is not the start of && or ||. */
                if (n == 1 && (ops[i].token[0] == '&' || ops[i].token[0] == '|') &&
                    ps->p[1] == ps->p[0])
                {
                    continue;
                }
                ps->p += n;
                left = add_node(ps, ops[i].op, left, tighter(ps), 0);
                break;
            }
        }
        if (i == n_ops || ps->error != 0)
        {
            return left;
        }
    }
}

static int parse_additive(parser_t *ps)
{
    static const binop_t ops[] = {{"+", OP_ADD}, {"-", OP_SUB}};

    return parse_level(ps, ops, 2, parse_unary);
}

static int parse_and_bit(parser_t *ps)
{
    static const binop_t ops[] = {{"&", OP_AND}};

    return parse_level(ps, ops, 1, parse_additive);
}

static int parse_xor(parser_t *ps)
{
    static const binop_t ops[] = {{"^", OP_XOR}};

    return parse_level(ps, ops, 1, parse_and_bit);
}

static int parse_bitor(parser_t *ps)
{
    static const binop_t ops[] = {{"|", OP_OR}};

    return parse_level(ps, ops, 1, parse_xor);
}

static int parse_compare(parser_t *ps)
{
    static const binop_t ops[] = {{"==", OP_EQ}, {"!=", OP_NE}, {"<=", OP_LE},
                                  {">=", OP_GE}, {"<", OP_LT},  {">", OP_GT}};

    return parse_level(ps, ops, 6, parse_bitor);
}

static int parse_land(parser_t *ps)
{
    static const binop_t ops[] = {{"&&", OP_LAND}};

    return parse_level(ps, ops, 1, parse_compare);
}

static int parse_or(parser_t *ps)
{
    static const binop_t ops[] = {{"||", OP_LOR}};

    return parse_level(ps, ops, 1, parse_land);
}

int acorn_expr_parse(const char *text, acorn_expr_t *out)
{
    parser_t ps;

    memset(out, 0, sizeof *out);
    ps.p = text;
    ps.start = text;
    ps.e = out;
    ps.error = 0;
    out->root = (uint8_t)parse_or(&ps);
    skip_space(&ps);
    if (ps.error == 0 && *ps.p != '\0')
    {
        fail(&ps);
    }
    return ps.error;
}

static uint32_t eval_node(const acorn_expr_t *e, int i,
                          const acorn_debug_ctx_t *c)
{
    const acorn_expr_node_t *n = &e->node[i];
    uint32_t l = 0;
    uint32_t r = 0;

    switch (n->op)
    {
    case OP_NUM: return n->value;
    case OP_A: return c->a;
    case OP_X: return c->x;
    case OP_Y: return c->y;
    case OP_S: return c->s;
    case OP_PC: return c->pc;
    case OP_P: return c->p;
    case OP_ROM: return (uint32_t)c->rom_slot;
    case OP_VAL: return c->value;
    case OP_ADDR: return c->addr;
    case OP_LAND:
        return eval_node(e, n->left, c) != 0 && eval_node(e, n->right, c) != 0;
    case OP_LOR:
        return eval_node(e, n->left, c) != 0 || eval_node(e, n->right, c) != 0;
    default: break;
    }
    l = eval_node(e, n->left, c);
    if (n->op >= OP_ADD)
    {
        r = eval_node(e, n->right, c);
    }
    switch (n->op)
    {
    case OP_PEEK:
        return c->peek != NULL ? c->peek(c->user, (uint16_t)l) : 0u;
    case OP_NOT: return l == 0;
    case OP_COMPL: return ~l;
    case OP_NEG: return (uint32_t)0 - l;
    case OP_ADD: return l + r;
    case OP_SUB: return l - r;
    case OP_AND: return l & r;
    case OP_XOR: return l ^ r;
    case OP_OR: return l | r;
    case OP_EQ: return l == r;
    case OP_NE: return l != r;
    case OP_LT: return l < r;
    case OP_GT: return l > r;
    case OP_LE: return l <= r;
    default: return l >= r;
    }
}

uint32_t acorn_expr_eval(const acorn_expr_t *e, const acorn_debug_ctx_t *ctx)
{
    return eval_node(e, e->root, ctx);
}

void acorn_debug_init(acorn_debug_t *d)
{
    memset(d, 0, sizeof *d);
    d->next_id = 1;
}

static void set_bits(uint8_t *bits, uint16_t addr, uint32_t len)
{
    for (uint32_t i = 0; i < len; i++)
    {
        uint16_t a = (uint16_t)(addr + i);

        bits[a >> 3] = (uint8_t)(bits[a >> 3] | (1u << (a & 7u)));
    }
}

/* The loop is armed while an entry is enabled or a run request is open. */
static void recount(acorn_debug_t *d)
{
    int n = 0;

    for (int i = 0; i < ACORN_DEBUG_MAX_BREAKPOINTS; i++)
    {
        n += d->bp[i].id != 0 && d->bp[i].enabled != 0;
    }
    for (int i = 0; i < ACORN_DEBUG_MAX_WATCHPOINTS; i++)
    {
        n += d->watch[i].id != 0 && d->watch[i].enabled != 0;
    }
    d->run_requests = (d->skip_once != 0) + (d->stepping != 0) +
                      (d->pause_request != 0) + (d->watch_pending != 0) +
                      (d->until_kind != 0) + (d->trace_on != 0) +
                      (d->profile_on != 0) +
                      d->extra_requests;
    d->active = n + d->run_requests;
}

/* Rebuild the bitmaps and the armed count from the tables. */
static void rebuild(acorn_debug_t *d)
{
    memset(d->exec_bits, 0, sizeof d->exec_bits);
    memset(d->read_bits, 0, sizeof d->read_bits);
    memset(d->write_bits, 0, sizeof d->write_bits);
    d->watching = 0;
    for (int i = 0; i < ACORN_DEBUG_MAX_BREAKPOINTS; i++)
    {
        if (d->bp[i].id != 0 && d->bp[i].enabled != 0)
        {
            set_bits(d->exec_bits, d->bp[i].addr, 1);
        }
    }
    for (int i = 0; i < ACORN_DEBUG_MAX_WATCHPOINTS; i++)
    {
        const acorn_watchpoint_t *w = &d->watch[i];

        if (w->id == 0 || w->enabled == 0)
        {
            continue;
        }
        d->watching = 1;
        if ((w->kind & ACORN_WATCH_READ) != 0)
        {
            set_bits(d->read_bits, w->addr, w->len);
        }
        if ((w->kind & ACORN_WATCH_WRITE) != 0)
        {
            set_bits(d->write_bits, w->addr, w->len);
        }
    }
    recount(d);
}

void acorn_debug_set_run_requests(acorn_debug_t *d, int count)
{
    d->extra_requests = count;
    recount(d);
}

int acorn_debug_bp_add(acorn_debug_t *d, uint16_t addr, int bank,
                       const char *cond, int temp, uint32_t ignore)
{
    acorn_breakpoint_t *b = NULL;

    if (bank < -1 || bank > 15)
    {
        return ACORN_DEBUG_E_ARG;
    }
    for (int i = 0; i < ACORN_DEBUG_MAX_BREAKPOINTS && b == NULL; i++)
    {
        if (d->bp[i].id == 0)
        {
            b = &d->bp[i];
        }
    }
    if (b == NULL)
    {
        return ACORN_DEBUG_E_FULL;
    }
    memset(b, 0, sizeof *b);
    if (cond != NULL && cond[0] != '\0')
    {
        if (strlen(cond) >= ACORN_DEBUG_MAX_COND ||
            acorn_expr_parse(cond, &b->expr) != 0)
        {
            return ACORN_DEBUG_E_EXPR;
        }
        strcpy(b->cond, cond);
        b->has_cond = 1;
    }
    b->id = d->next_id++;
    b->addr = addr;
    b->bank = bank;
    b->enabled = 1;
    b->temp = temp != 0;
    b->ignore = ignore;
    rebuild(d);
    return b->id;
}

int acorn_debug_watch_add(acorn_debug_t *d, uint16_t addr, uint16_t len,
                          int kind, int rom_only, int bank, uint32_t ignore)
{
    return acorn_debug_watch_add_cond(d, addr, len, kind, rom_only, bank,
                                      ignore, NULL);
}

int acorn_debug_watch_add_cond(acorn_debug_t *d, uint16_t addr, uint16_t len,
                               int kind, int rom_only, int bank,
                               uint32_t ignore, const char *cond)
{
    acorn_watchpoint_t *w = NULL;

    if (len == 0 || (uint32_t)addr + len > 0x10000u ||
        (kind & ~(ACORN_WATCH_READ | ACORN_WATCH_WRITE)) != 0 || kind == 0 ||
        bank < -1 || bank > 15)
    {
        return ACORN_DEBUG_E_ARG;
    }
    for (int i = 0; i < ACORN_DEBUG_MAX_WATCHPOINTS && w == NULL; i++)
    {
        if (d->watch[i].id == 0)
        {
            w = &d->watch[i];
        }
    }
    if (w == NULL)
    {
        return ACORN_DEBUG_E_FULL;
    }
    memset(w, 0, sizeof *w);
    if (cond != NULL && cond[0] != '\0')
    {
        if (strlen(cond) >= ACORN_DEBUG_MAX_COND ||
            acorn_expr_parse(cond, &w->expr) != 0)
        {
            return ACORN_DEBUG_E_EXPR;
        }
        strcpy(w->cond, cond);
        w->has_cond = 1;
    }
    w->id = d->next_id++;
    w->addr = addr;
    w->len = len;
    w->kind = (uint8_t)kind;
    w->rom_only = rom_only != 0;
    w->bank = bank;
    w->enabled = 1;
    w->ignore = ignore;
    rebuild(d);
    return w->id;
}

int acorn_debug_watch_log(acorn_debug_t *d, uint16_t addr, uint16_t len,
                          int rom_only)
{
    int id;

    for (int i = 0; i < ACORN_DEBUG_MAX_WATCHPOINTS; i++)
    {
        if (d->watch[i].id != 0 && d->watch[i].log_only != 0)
        {
            acorn_debug_delete(d, d->watch[i].id);
        }
    }
    id = acorn_debug_watch_add(d, addr, len, ACORN_WATCH_WRITE, rom_only, -1,
                               0);
    if (id > 0)
    {
        for (int i = 0; i < ACORN_DEBUG_MAX_WATCHPOINTS; i++)
        {
            if (d->watch[i].id == id)
            {
                d->watch[i].log_only = 1;
            }
        }
    }
    d->ring_count = 0;
    return id;
}

/* A stop a removed watch was about to cause does not happen. */
static void drop_pending(acorn_debug_t *d, int id)
{
    if (d->watch_pending != 0 && d->pending.id == id)
    {
        d->watch_pending = 0;
    }
}

int acorn_debug_delete(acorn_debug_t *d, int id)
{
    for (int i = 0; id > 0 && i < ACORN_DEBUG_MAX_BREAKPOINTS; i++)
    {
        if (d->bp[i].id == id)
        {
            memset(&d->bp[i], 0, sizeof d->bp[i]);
            rebuild(d);
            return ACORN_DEBUG_OK;
        }
    }
    for (int i = 0; id > 0 && i < ACORN_DEBUG_MAX_WATCHPOINTS; i++)
    {
        if (d->watch[i].id == id)
        {
            drop_pending(d, id);
            memset(&d->watch[i], 0, sizeof d->watch[i]);
            rebuild(d);
            return ACORN_DEBUG_OK;
        }
    }
    return ACORN_DEBUG_E_NONE;
}

void acorn_debug_clear(acorn_debug_t *d)
{
    memset(d->bp, 0, sizeof d->bp);
    memset(d->watch, 0, sizeof d->watch);
    d->ring_count = 0;
    d->watch_pending = 0;
    d->trace_on = 0;
    d->trace_range_on = 0;
    d->profile_on = 0;
    acorn_debug_profile_clear(d);
    rebuild(d);
}

int acorn_debug_enable(acorn_debug_t *d, int id, int on)
{
    for (int i = 0; id > 0 && i < ACORN_DEBUG_MAX_BREAKPOINTS; i++)
    {
        if (d->bp[i].id == id)
        {
            d->bp[i].enabled = on != 0;
            rebuild(d);
            return ACORN_DEBUG_OK;
        }
    }
    for (int i = 0; id > 0 && i < ACORN_DEBUG_MAX_WATCHPOINTS; i++)
    {
        if (d->watch[i].id == id)
        {
            if (on == 0)
            {
                drop_pending(d, id);
            }
            d->watch[i].enabled = on != 0;
            rebuild(d);
            return ACORN_DEBUG_OK;
        }
    }
    return ACORN_DEBUG_E_NONE;
}

const acorn_breakpoint_t *acorn_debug_bp_at(const acorn_debug_t *d, int index)
{
    for (int i = 0; i < ACORN_DEBUG_MAX_BREAKPOINTS; i++)
    {
        if (d->bp[i].id != 0 && index-- == 0)
        {
            return &d->bp[i];
        }
    }
    return NULL;
}

const acorn_watchpoint_t *acorn_debug_watch_at(const acorn_debug_t *d,
                                               int index)
{
    for (int i = 0; i < ACORN_DEBUG_MAX_WATCHPOINTS; i++)
    {
        if (d->watch[i].id != 0 && index-- == 0)
        {
            return &d->watch[i];
        }
    }
    return NULL;
}

int acorn_debug_exec_hit(acorn_debug_t *d, const acorn_debug_ctx_t *ctx)
{
    int stop = 0;

    for (int i = 0; i < ACORN_DEBUG_MAX_BREAKPOINTS && stop == 0; i++)
    {
        acorn_breakpoint_t *b = &d->bp[i];

        if (b->id == 0 || b->enabled == 0 || b->addr != ctx->pc)
        {
            continue;
        }
        if (b->bank >= 0 && ctx->pc >= 0x8000u && ctx->pc < 0xC000u &&
            b->bank != ctx->rom_slot)
        {
            continue;
        }
        if (b->has_cond != 0)
        {
            acorn_debug_ctx_t c = *ctx;

            c.addr = 0;
            c.value = 0;
            c.write = 0;
            if (acorn_expr_eval(&b->expr, &c) == 0)
            {
                continue;
            }
        }
        b->hits++;
        if (b->ignore != 0)
        {
            b->ignore--;
            continue;
        }
        stop = b->id;
        if (b->temp != 0)
        {
            memset(b, 0, sizeof *b);
            rebuild(d);
        }
    }
    return stop;
}

static void run_state_changed(acorn_debug_t *d)
{
    recount(d);
}

void acorn_debug_resume(acorn_debug_t *d)
{
    d->skip_once = 1;
    d->stepping = 0;
    d->pause_request = 0;
    run_state_changed(d);
}

void acorn_debug_step(acorn_debug_t *d, uint32_t count)
{
    d->skip_once = 1;
    d->stepping = count != 0;
    d->step_left = count;
    d->pause_request = 0;
    run_state_changed(d);
}

void acorn_debug_step_over(acorn_debug_t *d, const acorn_debug_ctx_t *ctx)
{
    if (ctx->peek(ctx->user, ctx->pc) != 0x20u)
    {
        acorn_debug_step(d, 1);
        return;
    }
    acorn_debug_resume(d);
    d->until_kind = ACORN_UNTIL_OVER;
    d->until_pc = (uint16_t)(ctx->pc + 3u);
    d->until_s = ctx->s;
    run_state_changed(d);
}

void acorn_debug_step_out(acorn_debug_t *d, const acorn_debug_ctx_t *ctx)
{
    uint8_t op = ctx->peek(ctx->user, ctx->pc);

    if (op == 0x60u || op == 0x40u)
    {
        acorn_debug_step(d, 1);
        return;
    }
    acorn_debug_resume(d);
    d->until_kind = ACORN_UNTIL_OUT;
    d->until_s = ctx->s;
    run_state_changed(d);
}

void acorn_debug_request_pause(acorn_debug_t *d)
{
    d->pause_request = 1;
    run_state_changed(d);
}

void acorn_debug_on_reset(acorn_debug_t *d)
{
    d->skip_once = 0;
    d->stepping = 0;
    d->until_kind = 0;
    d->pause_request = 0;
    d->jam_reported = 0;
    d->watch_pending = 0;
    run_state_changed(d);
}

static int stop_at(acorn_debug_t *d, acorn_stop_reason_t reason, int id,
                   uint16_t pc)
{
    memset(&d->stop, 0, sizeof d->stop);
    d->stop.reason = reason;
    d->stop.id = id;
    d->stop.pc = pc;
    d->stepping = 0;
    d->until_kind = 0;
    d->pause_request = 0;
    d->skip_once = 0;
    run_state_changed(d);
    return 1;
}

static int fetch_check(acorn_debug_t *d, const acorn_debug_ctx_t *ctx)
{
    int id;

    d->last_fetch_pc = ctx->pc;
    if (d->skip_once != 0)
    {
        d->skip_once = 0;
        if (d->stepping != 0 && d->step_left != 0)
        {
            d->step_left--;
        }
        run_state_changed(d);
        return 0;
    }
    if (d->watch_pending != 0)
    {
        d->watch_pending = 0;
        stop_at(d, ACORN_STOP_WATCH, d->pending.id, ctx->pc);
        d->stop.addr = d->pending.addr;
        d->stop.wpc = d->pending.wpc;
        d->stop.value = d->pending.value;
        return 1;
    }
    if (d->pause_request != 0)
    {
        return stop_at(d, ACORN_STOP_PAUSE, 0, ctx->pc);
    }
    id = acorn_debug_exec_maybe(d, ctx->pc) != 0
             ? acorn_debug_exec_hit(d, ctx)
             : 0;
    if (id != 0)
    {
        return stop_at(d, ACORN_STOP_BP, id, ctx->pc);
    }
    if (d->until_kind == ACORN_UNTIL_OVER)
    {
        if (ctx->pc == d->until_pc && ctx->s >= d->until_s)
        {
            return stop_at(d, ACORN_STOP_STEP, 0, ctx->pc);
        }
    }
    else if (d->until_kind == ACORN_UNTIL_OUT && ctx->s >= d->until_s)
    {
        uint8_t op = ctx->peek(ctx->user, ctx->pc);

        if (op == 0x60u || op == 0x40u)
        {
            /* This fetch is the return; the next one is in the caller. */
            d->until_kind = 0;
            d->stepping = 1;
            d->step_left = 1;
            run_state_changed(d);
        }
    }
    if (d->stepping != 0)
    {
        if (d->step_left == 0)
        {
            return stop_at(d, ACORN_STOP_STEP, 0, ctx->pc);
        }
        d->step_left--;
    }
    return 0;
}

int acorn_debug_at_jam(acorn_debug_t *d, uint16_t pc)
{
    if (d->jam_reported != 0)
    {
        return 0;
    }
    d->jam_reported = 1;
    return stop_at(d, ACORN_STOP_JAM, 0, pc);
}

int acorn_debug_watch_hit(acorn_debug_t *d, const acorn_debug_ctx_t *ctx,
                          uint16_t addr, int write, uint8_t value)
{
    int stop = 0;
    unsigned want = write != 0 ? ACORN_WATCH_WRITE : ACORN_WATCH_READ;

    for (int i = 0; i < ACORN_DEBUG_MAX_WATCHPOINTS && stop == 0; i++)
    {
        acorn_watchpoint_t *w = &d->watch[i];

        if (w->id == 0 || w->enabled == 0 || (w->kind & want) == 0 ||
            addr < w->addr || (uint32_t)addr >= (uint32_t)w->addr + w->len)
        {
            continue;
        }
        if (w->rom_only != 0 && ctx->pc < 0x8000u)
        {
            continue;
        }
        if (w->bank >= 0 && w->bank != ctx->rom_slot)
        {
            continue;
        }
        if (w->has_cond != 0)
        {
            acorn_debug_ctx_t c = *ctx;

            c.addr = addr;
            c.value = value;
            c.write = (uint8_t)write;
            if (acorn_expr_eval(&w->expr, &c) == 0)
            {
                continue;
            }
        }
        w->hits++;
        if (w->ignore != 0)
        {
            w->ignore--;
            continue;
        }
        if (w->log_only == 0)
        {
            stop = w->id;
        }
        if (w->log_only == 0 && d->watch_pending == 0)
        {
            d->watch_pending = 1;
            recount(d);
            d->pending = (acorn_stop_t){ACORN_STOP_WATCH, w->id, 0, addr,
                                        ctx->pc, value};
        }
        d->ring[d->ring_count % ACORN_DEBUG_WATCH_RING] =
            (acorn_watch_hit_t){w->id, addr, ctx->pc, value, (uint8_t)write};
        d->ring_count++;
    }
    return stop;
}

int acorn_debug_watch_recent(const acorn_debug_t *d, acorn_watch_hit_t *out,
                             int cap)
{
    uint32_t have = d->ring_count < ACORN_DEBUG_WATCH_RING
                        ? d->ring_count
                        : ACORN_DEBUG_WATCH_RING;
    int n = 0;

    for (uint32_t i = 0; i < have && n < cap; i++)
    {
        out[n++] = d->ring[(d->ring_count - have + i) % ACORN_DEBUG_WATCH_RING];
    }
    return n;
}

static size_t prof_index(uint16_t pc, int rom_slot)
{
    if (pc >= 0x8000u && pc < 0xC000u && rom_slot >= 0 &&
        rom_slot < ACORN_DEBUG_PROF_BANKS)
    {
        return 65536u + (size_t)rom_slot * 16384u + (size_t)(pc - 0x8000u);
    }
    return pc;
}

void acorn_debug_record_fetch(acorn_debug_t *d, const acorn_debug_ctx_t *ctx)
{
    if (d->profile_on != 0 && d->prof != NULL)
    {
        size_t at = prof_index(ctx->pc, ctx->rom_slot);
        uint32_t *c = &d->prof[at];

        d->prof_page[at >> 8] = 1;
        if (*c != UINT32_MAX)
        {
            (*c)++;
            d->prof_total++;
        }
        else
        {
            d->prof_saturated = 1;
        }
    }
    if (d->trace_on != 0 && d->trace != NULL &&
        (d->trace_range_on == 0 ||
         (ctx->pc >= d->trace_lo && ctx->pc <= d->trace_hi)))
    {
        acorn_trace_entry_t *t = &d->trace[d->trace_count & (d->trace_cap - 1u)];

        t->pc = ctx->pc;
        t->a = ctx->a;
        t->x = ctx->x;
        t->y = ctx->y;
        t->s = ctx->s;
        t->p = ctx->p;
        t->rom = (uint8_t)ctx->rom_slot;
        d->trace_count++;
    }
}

int acorn_debug_at_fetch(acorn_debug_t *d, const acorn_debug_ctx_t *ctx)
{
    int stop = fetch_check(d, ctx);

    if (stop != 0)
    {
        return stop;
    }
    acorn_debug_record_fetch(d, ctx);
    return 0;
}

void acorn_debug_free(acorn_debug_t *d)
{
    if (d != NULL)
    {
        free(d->trace);
        free(d->prof);
        free(d);
    }
}

int acorn_debug_trace_size(acorn_debug_t *d, uint32_t entries)
{
    acorn_trace_entry_t *t;

    if (entries < ACORN_DEBUG_TRACE_MIN || entries > ACORN_DEBUG_TRACE_MAX ||
        (entries & (entries - 1u)) != 0)
    {
        return ACORN_DEBUG_E_ARG;
    }
    if (entries != d->trace_cap)
    {
        t = (acorn_trace_entry_t *)calloc(entries, sizeof *t);
        if (t == NULL)
        {
            return ACORN_DEBUG_E_FULL;
        }
        free(d->trace);
        d->trace = t;
        d->trace_cap = entries;
    }
    d->trace_count = 0;
    return 0;
}

int acorn_debug_trace(acorn_debug_t *d, int on)
{
    if (on != 0 && d->trace_on == 0)
    {
        int rc = d->trace == NULL
                     ? acorn_debug_trace_size(d, ACORN_DEBUG_TRACE)
                     : 0;

        if (rc != 0)
        {
            return rc;
        }
        d->trace_count = 0;
    }
    d->trace_on = on != 0;
    recount(d);
    return 0;
}

void acorn_debug_trace_range(acorn_debug_t *d, int on, uint16_t lo, uint16_t hi)
{
    d->trace_range_on = on != 0;
    d->trace_lo = lo;
    d->trace_hi = hi;
}

size_t acorn_debug_trace_get(const acorn_debug_t *d, acorn_trace_entry_t *out,
                             size_t max)
{
    size_t have = d->trace_count < d->trace_cap ? d->trace_count : d->trace_cap;
    size_t n = have < max ? have : max;

    for (size_t i = 0; i < n; i++)
    {
        out[i] = d->trace[(d->trace_count - n + i) & (d->trace_cap - 1u)];
    }
    return n;
}

int acorn_debug_profile(acorn_debug_t *d, int on)
{
    if (on != 0 && d->prof == NULL)
    {
        d->prof = (uint32_t *)calloc(ACORN_DEBUG_PROF_SLOTS, sizeof *d->prof);
        if (d->prof == NULL)
        {
            return ACORN_DEBUG_E_FULL;
        }
    }
    d->profile_on = on != 0;
    recount(d);
    return 0;
}

void acorn_debug_profile_clear(acorn_debug_t *d)
{
    if (d->prof != NULL)
    {
        memset(d->prof, 0, ACORN_DEBUG_PROF_SLOTS * sizeof *d->prof);
    }
    memset(d->prof_page, 0, sizeof d->prof_page);
    d->prof_total = 0;
    d->prof_saturated = 0;
}

void acorn_debug_profile_free(acorn_debug_t *d)
{
    free(d->prof);
    d->prof = NULL;
    memset(d->prof_page, 0, sizeof d->prof_page);
    d->prof_total = 0;
    d->prof_saturated = 0;
    d->profile_on = 0;
    recount(d);
}

size_t acorn_debug_profile_top(const acorn_debug_t *d, acorn_profile_entry_t *out,
                               size_t max, int bank)
{
    size_t n = 0;

    if (d->prof == NULL)
    {
        return 0;
    }
    for (size_t i = 0; i < ACORN_DEBUG_PROF_SLOTS; i++)
    {
        uint32_t c;
        size_t at;

        if ((i & 255u) == 0 && d->prof_page[i >> 8] == 0)
        {
            i += 255u;
            continue;
        }
        c = d->prof[i];

        if (c == 0 || (bank >= 0 && (i < 65536u || (i - 65536u) / 16384u != (size_t)bank)))
        {
            continue;
        }
        if (n == max && c <= out[n - 1].count)
        {
            continue;
        }
        at = n < max ? n++ : n - 1;
        while (at > 0 && out[at - 1].count < c)
        {
            out[at] = out[at - 1];
            at--;
        }
        out[at].count = c;
        if (i < 65536u)
        {
            out[at].addr = (uint16_t)i;
            out[at].bank = -1;
        }
        else
        {
            out[at].addr = (uint16_t)(0x8000u + (i - 65536u) % 16384u);
            out[at].bank = (int8_t)((i - 65536u) / 16384u);
        }
    }
    return n;
}

uint64_t acorn_debug_profile_total(const acorn_debug_t *d)
{
    return d->prof_total;
}

int acorn_debug_profile_saturated(const acorn_debug_t *d)
{
    return d->prof_saturated != 0;
}

/* ---- Device event trace ---- */

#define DEVTRACE_RING 1024u

devtrace_t *g_devtrace;
static devtrace_t s_devtrace;

__attribute__((noinline)) void devtrace_add(devtrace_t *t, unsigned source, unsigned code, unsigned a,
                  unsigned b)
{
    devtrace_entry_t *e;

    if ((t->mask & source) == 0u)
    {
        return;
    }
    e = &t->ring[t->count & (t->cap - 1u)];
    e->cycle = t->now != NULL ? t->now(t->ctx) : 0u;
    e->source = (uint8_t)source;
    e->code = (uint8_t)code;
    e->a = (uint16_t)a;
    e->b = (uint16_t)b;
    t->count++;
}

int devtrace_arm(unsigned sources, uint64_t (*now)(void *ctx), void *ctx)
{
    if (s_devtrace.ring == NULL)
    {
        s_devtrace.ring = malloc(DEVTRACE_RING * sizeof *s_devtrace.ring);
        if (s_devtrace.ring == NULL)
        {
            return -1;
        }
        s_devtrace.cap = DEVTRACE_RING;
        s_devtrace.count = 0;
    }
    s_devtrace.now = now;
    s_devtrace.ctx = ctx;
    s_devtrace.mask |= sources & DEVTRACE_ALL;
    g_devtrace = &s_devtrace;
    return 0;
}

void devtrace_disarm(unsigned sources)
{
    s_devtrace.mask &= ~sources;
    if (s_devtrace.mask == 0u)
    {
        g_devtrace = NULL;
        free(s_devtrace.ring);
        memset(&s_devtrace, 0, sizeof s_devtrace);
    }
}

size_t devtrace_get(devtrace_entry_t *out, size_t max)
{
    size_t have;

    if (s_devtrace.ring == NULL)
    {
        return 0;
    }
    have = s_devtrace.count < s_devtrace.cap ? s_devtrace.count : s_devtrace.cap;
    if (max > have)
    {
        max = have;
    }
    for (size_t i = 0; i < max; i++)
    {
        out[i] = s_devtrace.ring[(s_devtrace.count - max + i) & (s_devtrace.cap - 1u)];
    }
    return max;
}

const char *devtrace_source_name(unsigned source)
{
    switch (source)
    {
    case DEVTRACE_FDC: return "fdc";
    case DEVTRACE_VIA: return "via";
    case DEVTRACE_TAPE: return "tape";
    case DEVTRACE_ACIA: return "acia";
    default: return "?";
    }
}

const char *devtrace_code_name(unsigned code)
{
    static const char *const names[] = {"?",     "cmd",   "done",  "change", "write",
                                        "irq",   "motor", "block", "control", "tx",
                                        "rx"};

    return code < sizeof names / sizeof names[0] ? names[code] : "?";
}
