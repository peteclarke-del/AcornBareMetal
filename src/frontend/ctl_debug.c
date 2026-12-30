#include "format.h"
#include <stdlib.h>
#include <string.h>

#include "ctl_proto.h"
#include "dis6502.h"

/* Debugger commands: eval, reg, dis, bp and the extended watch. */

#define DIS_DEFAULT 16
#define DIS_MAX 64
#define LIST_MAX 3072

static uint8_t eval_peek(void *user, uint16_t addr)
{
    ctl_proto_t *p = (ctl_proto_t *)user;
    uint8_t v = 0;

    if (p->ops->peek != NULL)
    {
        (void)p->ops->peek(p->user, ACORN_SPACE_CPU, 0, addr, &v, 1);
    }
    return v;
}

static int eval_context(ctl_proto_t *p, acorn_debug_ctx_t *c)
{
    ctl_regs_t r;

    memset(c, 0, sizeof *c);
    if (p->ops->regs == NULL || p->ops->regs(p->user, &r) != 0)
    {
        return CTL_E_NO_MACHINE;
    }
    c->pc = r.pc;
    c->a = r.a;
    c->x = r.x;
    c->y = r.y;
    c->s = r.s;
    c->p = r.p;
    c->rom_slot = r.rom;
    c->user = p;
    c->peek = eval_peek;
    return 0;
}

static int join(char **argv, int from, int argc, char *out, size_t cap)
{
    size_t n = 0;

    out[0] = '\0';
    for (int i = from; i < argc; i++)
    {
        size_t len = strlen(argv[i]);

        if (n + len + 2 > cap)
        {
            return -1;
        }
        if (i > from)
        {
            out[n++] = ' ';
        }
        memcpy(out + n, argv[i], len + 1);
        n += len;
    }
    return 0;
}

static int cmd_eval(ctl_proto_t *p, int argc, char **argv)
{
    char text[ACORN_DEBUG_MAX_COND + 1];
    acorn_expr_t e;
    acorn_debug_ctx_t c;
    int err;

    if (argc < 2 || join(argv, 1, argc, text, sizeof text) != 0)
    {
        return ctl_reply_err(p, CTL_E_ARG, "eval EXPR");
    }
    if (acorn_expr_parse(text, &e) != 0)
    {
        return ctl_reply_err(p, CTL_E_ARG, "bad expression");
    }
    err = eval_context(p, &c);
    if (err != 0)
    {
        return ctl_reply_err(p, err, NULL);
    }
    return ctl_reply(p, "ok value=%X", (unsigned)acorn_expr_eval(&e, &c));
}

static int cmd_reg(ctl_proto_t *p, int argc, char **argv)
{
    static const struct
    {
        const char *name;
        int reg;
    } regs[] = {{"a", ACORN_REG_A}, {"x", ACORN_REG_X}, {"y", ACORN_REG_Y},
                {"s", ACORN_REG_S}, {"p", ACORN_REG_P}, {"pc", ACORN_REG_PC}};
    uint32_t value;
    ctl_info_t info;
    int err;

    if (argc != 3 || ctl_parse_hex(argv[2], &value) != 0 || value > 0xFFFFu)
    {
        return ctl_reply_err(p, CTL_E_ARG, "reg A|X|Y|S|P|PC VALUE");
    }
    memset(&info, 0, sizeof info);
    if (p->ops->info != NULL)
    {
        p->ops->info(p->user, &info);
    }
    if (info.paused == 0)
    {
        return ctl_reply_err(p, CTL_E_NOT_PAUSED, NULL);
    }
    for (size_t i = 0; i < sizeof regs / sizeof regs[0]; i++)
    {
        if (ctl_streq(argv[1], regs[i].name))
        {
            if (regs[i].reg != ACORN_REG_PC && value > 0xFFu)
            {
                return ctl_reply_err(p, CTL_E_ARG, "value too big");
            }
            err = p->ops->set_reg == NULL
                      ? CTL_E_NO_MACHINE
                      : p->ops->set_reg(p->user, regs[i].reg, (uint16_t)value);
            return err != 0 ? ctl_reply_err(p, err, NULL) : ctl_reply_ok(p);
        }
    }
    return ctl_reply_err(p, CTL_E_ARG, "unknown register");
}

static int cmd_dis(ctl_proto_t *p, int argc, char **argv)
{
    acorn_space_t space;
    int bank;
    uint32_t addr;
    uint32_t count = DIS_DEFAULT;
    uint32_t base = 0;
    char out[DIS_MAX * 48];
    size_t used = 0;
    ctl_info_t info;
    int err;

    if (argc < 2 || argc > 3 ||
        (argc == 3 && (ctl_parse_dec(argv[2], &count) != 0 || count == 0 ||
                       count > DIS_MAX)))
    {
        return ctl_reply_err(p, CTL_E_ARG, "dis [SPACE:]ADDR [N]");
    }
    err = ctl_parse_address(argv[1], &space, &bank, &addr);
    if (err != 0 || p->ops->peek == NULL)
    {
        return ctl_reply_err(p, err != 0 ? err : CTL_E_NO_MACHINE, NULL);
    }
    memset(&info, 0, sizeof info);
    info.cpu = "6502";
    if (p->ops->info != NULL)
    {
        p->ops->info(p->user, &info);
    }
    base = space == ACORN_SPACE_ROM ? 0x8000u : space == ACORN_SPACE_MOS ? 0xC000u : 0;
    for (uint32_t i = 0; i < count; i++)
    {
        uint8_t bytes[3] = {0, 0, 0};
        char text[40];
        int len;
        int got = 0;

        for (int want = 3; want > 0 && got == 0; want--)
        {
            if (p->ops->peek(p->user, space, bank, addr, bytes, (size_t)want) == 0)
            {
                got = want;
            }
        }
        if (got == 0)
        {
            break;
        }
        len = dis6502(info.cpu != NULL && ctl_streq(info.cpu, "65c02")
                          ? DIS_65C12
                          : DIS_NMOS,
                      (uint16_t)(base + addr), bytes, text, sizeof text, NULL);
        if (len > got)
        {
            len = got;
        }
        used += (size_t)bbc_snprintf(out + used, sizeof out - used, "%04X\t",
                                 (unsigned)(base + addr) & 0xFFFFu);
        for (int k = 0; k < len; k++)
        {
            used += (size_t)bbc_snprintf(out + used, sizeof out - used, "%s%02X",
                                     k > 0 ? " " : "", bytes[k]);
        }
        used += (size_t)bbc_snprintf(out + used, sizeof out - used, "\t%s\n", text);
        addr += (uint32_t)len;
    }
    if (used > 0)
    {
        used--; /* the payload's own trailing newline ends the last line */
    }
    return ctl_reply_data(p, out, used);
}

/* Breakpoints and watches -------------------------------------------------*/

static int debug_error(ctl_proto_t *p, int code)
{
    switch (code)
    {
    case ACORN_DEBUG_E_FULL: return ctl_reply_err(p, CTL_E_BUSY, "table full");
    case ACORN_DEBUG_E_EXPR: return ctl_reply_err(p, CTL_E_ARG, "bad condition");
    case ACORN_DEBUG_E_NONE: return ctl_reply_err(p, CTL_E_NOT_FOUND, "no such id");
    default: return ctl_reply_err(p, CTL_E_ARG, NULL);
    }
}

static acorn_debug_t *table(ctl_proto_t *p)
{
    return p->ops->debug != NULL ? p->ops->debug(p->user) : NULL;
}

/* key=N options: returns 1 and the number when arg starts with key=. */
static int option(const char *arg, const char *key, uint32_t *out)
{
    size_t n = strlen(key);

    return strncmp(arg, key, n) == 0 && arg[n] == '=' &&
           ctl_parse_dec(arg + n + 1, out) == 0;
}

static int bp_add(ctl_proto_t *p, acorn_debug_t *d, int argc, char **argv)
{
    uint32_t addr;
    uint32_t n;
    uint32_t bank = (uint32_t)-1;
    uint32_t ignore = 0;
    int temp = 0;
    char cond[ACORN_DEBUG_MAX_COND + 1] = "";
    int id;

    if (argc < 3 || ctl_parse_hex(argv[2], &addr) != 0 || addr > 0xFFFFu)
    {
        return ctl_reply_err(p, CTL_E_ARG, "bp add ADDR [bank=N] [temp] [ignore=N] [if EXPR]");
    }
    for (int i = 3; i < argc; i++)
    {
        if (ctl_streq(argv[i], "if"))
        {
            if (join(argv, i + 1, argc, cond, sizeof cond) != 0)
            {
                return ctl_reply_err(p, CTL_E_LONG, "condition too long");
            }
            break;
        }
        if (ctl_streq(argv[i], "temp"))
        {
            temp = 1;
        }
        else if (option(argv[i], "bank", &n) && n < 16u)
        {
            bank = n;
        }
        else if (option(argv[i], "ignore", &ignore))
        {
        }
        else
        {
            return ctl_reply_err(p, CTL_E_ARG, "bad option");
        }
    }
    id = acorn_debug_bp_add(d, (uint16_t)addr, (int)bank, cond, temp, ignore);
    return id > 0 ? ctl_reply(p, "ok id=%d", id) : debug_error(p, id);
}

/* Longest list entry: fixed fields plus a full condition. */
#define BP_ENTRY_MAX (ACORN_DEBUG_MAX_COND + 96)

static int bp_list(ctl_proto_t *p, acorn_debug_t *d)
{
    char out[LIST_MAX];
    size_t used = 0;

    for (int i = 0;; i++)
    {
        const acorn_breakpoint_t *b = acorn_debug_bp_at(d, i);

        if (b == NULL || used + BP_ENTRY_MAX > sizeof out)
        {
            break;
        }
        used += (size_t)bbc_snprintf(out + used, sizeof out - used, "id=%d addr=%04X", b->id, b->addr);
        if (b->bank >= 0)
        {
            used += (size_t)bbc_snprintf(out + used, sizeof out - used, " bank=%d", b->bank);
        }
        if (b->has_cond != 0)
        {
            used += (size_t)bbc_snprintf(out + used, sizeof out - used, " cond=%s", b->cond);
        }
        used += (size_t)bbc_snprintf(out + used, sizeof out - used, " hits=%u on=%d\n",
                                 (unsigned)b->hits, b->enabled != 0);
    }
    return ctl_reply_data(p, out, used > 0 ? used - 1 : 0);
}

static int delete_all(acorn_debug_t *d, int watches)
{
    for (;;)
    {
        const acorn_breakpoint_t *b = watches ? NULL : acorn_debug_bp_at(d, 0);
        const acorn_watchpoint_t *w = watches ? acorn_debug_watch_at(d, 0) : NULL;

        if (b == NULL && w == NULL)
        {
            return 0;
        }
        acorn_debug_delete(d, b != NULL ? b->id : w->id);
    }
}

static int enable_or_delete(ctl_proto_t *p, acorn_debug_t *d, int argc,
                            char **argv, int watches)
{
    uint32_t id;
    int r;

    if (argc != 3)
    {
        return ctl_reply_err(p, CTL_E_ARG, "ID");
    }
    if (ctl_streq(argv[1], "del") && ctl_streq(argv[2], "all"))
    {
        delete_all(d, watches);
        return ctl_reply_ok(p);
    }
    if (ctl_parse_dec(argv[2], &id) != 0 || id == 0)
    {
        return ctl_reply_err(p, CTL_E_ARG, "bad id");
    }
    r = ctl_streq(argv[1], "del") ? acorn_debug_delete(d, (int)id)
                                  : acorn_debug_enable(d, (int)id, ctl_streq(argv[1], "enable"));
    return r == 0 ? ctl_reply_ok(p) : debug_error(p, r);
}

static int cmd_bp(ctl_proto_t *p, int argc, char **argv)
{
    acorn_debug_t *d = table(p);

    if (d == NULL)
    {
        return ctl_reply_err(p, CTL_E_NO_MACHINE, NULL);
    }
    if (argc >= 2 && ctl_streq(argv[1], "add"))
    {
        return bp_add(p, d, argc, argv);
    }
    if (argc == 2 && ctl_streq(argv[1], "list"))
    {
        return bp_list(p, d);
    }
    if (argc >= 2 && (ctl_streq(argv[1], "del") || ctl_streq(argv[1], "enable") ||
                      ctl_streq(argv[1], "disable")))
    {
        return enable_or_delete(p, d, argc, argv, 0);
    }
    return ctl_reply_err(p, CTL_E_ARG, "bp add|del|list|enable|disable");
}

int ctl_watch_extended(ctl_proto_t *p, int argc, char **argv)
{
    acorn_debug_t *d = table(p);
    uint32_t addr;
    uint32_t len = 1;
    uint32_t n;
    uint32_t bank = (uint32_t)-1;
    uint32_t ignore = 0;
    int kind = 0;
    int rom = 0;
    int id;
    char cond[ACORN_DEBUG_MAX_COND + 1] = "";

    if (d == NULL)
    {
        return ctl_reply_err(p, CTL_E_NO_MACHINE, NULL);
    }
    if (ctl_streq(argv[1], "clear"))
    {
        delete_all(d, 1);
        return ctl_reply_ok(p);
    }
    if (ctl_streq(argv[1], "del"))
    {
        return enable_or_delete(p, d, argc, argv, 1);
    }
    if (ctl_streq(argv[1], "list"))
    {
        char out[LIST_MAX];
        size_t used = 0;

        for (int i = 0;; i++)
        {
            const acorn_watchpoint_t *w = acorn_debug_watch_at(d, i);

            if (w == NULL || used + BP_ENTRY_MAX > sizeof out)
            {
                break;
            }
            used += (size_t)bbc_snprintf(
                out + used, sizeof out - used,
                "id=%d addr=%04X len=%u kind=%s%s%s%s%s hits=%u on=%d\n", w->id,
                w->addr, w->len,
                w->kind == (ACORN_WATCH_READ | ACORN_WATCH_WRITE) ? "rw"
                : w->kind == ACORN_WATCH_READ                     ? "r"
                                                                  : "w",
                w->rom_only != 0 ? " rom=1" : "", w->log_only != 0 ? " log=1" : "",
                w->has_cond != 0 ? " cond=" : "", w->has_cond != 0 ? w->cond : "",
                (unsigned)w->hits, w->enabled != 0);
        }
        return ctl_reply_data(p, out, used > 0 ? used - 1 : 0);
    }
    if (argc < 4 || ctl_parse_hex(argv[2], &addr) != 0 || addr > 0xFFFFu)
    {
        return ctl_reply_err(p, CTL_E_ARG, "watch add ADDR [LEN] r|w|rw [rom] [bank=N] [ignore=N] [if EXPR]");
    }
    for (int i = 3; i < argc; i++)
    {
        if (ctl_streq(argv[i], "if"))
        {
            if (join(argv, i + 1, argc, cond, sizeof cond) != 0)
            {
                return ctl_reply_err(p, CTL_E_LONG, "condition too long");
            }
            break;
        }
        if (ctl_streq(argv[i], "r"))
        {
            kind = ACORN_WATCH_READ;
        }
        else if (ctl_streq(argv[i], "w"))
        {
            kind = ACORN_WATCH_WRITE;
        }
        else if (ctl_streq(argv[i], "rw"))
        {
            kind = ACORN_WATCH_READ | ACORN_WATCH_WRITE;
        }
        else if (ctl_streq(argv[i], "rom"))
        {
            rom = 1;
        }
        else if (option(argv[i], "bank", &n) && n < 16u)
        {
            bank = n;
        }
        else if (option(argv[i], "ignore", &ignore))
        {
        }
        else if (ctl_parse_dec(argv[i], &len) != 0)
        {
            return ctl_reply_err(p, CTL_E_ARG, "bad option");
        }
    }
    if (kind == 0)
    {
        return ctl_reply_err(p, CTL_E_ARG, "say r, w or rw");
    }
    id = acorn_debug_watch_add_cond(d, (uint16_t)addr, (uint16_t)len, kind, rom, (int)bank,
                                    ignore, cond);
    return id > 0 ? ctl_reply(p, "ok id=%d", id) : debug_error(p, id);
}

#define TRACE_GET_MAX 256

/* trace on|off|get [N]|size N|range LO HI|range off: the last N executed
 * instructions, oldest first, one `PC A X Y S P ROM` line each, in hex. The
 * ring holds 1024 unless sized; a range keeps only fetches inside it. */
#define DEVTRACE_GET_MAX 256

/* trace dev fdc|via|tape|acia|all on|off, trace dev get [N] */
static int trace_dev_run(ctl_proto_t *p, int argc, char **argv,
                         devtrace_entry_t *e, char *out, size_t out_cap)
{
    static const struct
    {
        const char *name;
        unsigned sources;
    } names[] = {{"fdc", DEVTRACE_FDC},   {"via", DEVTRACE_VIA},
                 {"tape", DEVTRACE_TAPE}, {"acia", DEVTRACE_ACIA},
                 {"all", DEVTRACE_ALL}};
    uint32_t count = 64;

    if (argc == 4 && (ctl_streq(argv[3], "on") || ctl_streq(argv[3], "off")))
    {
        for (size_t i = 0; i < sizeof names / sizeof names[0]; i++)
        {
            if (ctl_streq(argv[2], names[i].name))
            {
                int rc = p->ops->devtrace == NULL
                             ? CTL_E_UNSUPPORTED
                             : p->ops->devtrace(p->user, names[i].sources,
                                                ctl_streq(argv[3], "on"));

                return rc == 0 ? ctl_reply_ok(p) : ctl_reply_err(p, rc, NULL);
            }
        }
    }
    else if (argc >= 3 && argc <= 4 && ctl_streq(argv[2], "get") &&
             (argc == 3 || (ctl_parse_dec(argv[3], &count) == 0 && count > 0 &&
                            count <= DEVTRACE_GET_MAX)))
    {
        size_t n = devtrace_get(e, count);
        size_t used = 0;

        for (size_t i = 0; i < n; i++)
        {
            used += (size_t)bbc_snprintf(
                out + used, out_cap - used, "%llu %s %s %04X %04X\n",
                (unsigned long long)e[i].cycle, devtrace_source_name(e[i].source),
                devtrace_code_name(e[i].code), e[i].a, e[i].b);
        }
        return ctl_reply_data(p, out, used > 0 ? used - 1 : 0);
    }
    return ctl_reply_err(p, CTL_E_ARG,
                         "trace dev fdc|via|tape|acia|all on|off|get [N]");
}

/* The reply buffers are made for the command and given back, so a card with
 * the control port off, or a client that never reads a trace, holds none. */
static int trace_dev(ctl_proto_t *p, int argc, char **argv)
{
    devtrace_entry_t *e = malloc(sizeof *e * DEVTRACE_GET_MAX);
    char *out = calloc(1, DEVTRACE_GET_MAX * 40);
    int rc = CTL_E_BUSY;

    if (e != NULL && out != NULL)
    {
        rc = trace_dev_run(p, argc, argv, e, out, DEVTRACE_GET_MAX * 40);
    }
    else
    {
        rc = ctl_reply_err(p, CTL_E_BUSY, NULL);
    }
    free(e);
    free(out);
    return rc;
}

static int trace_run(ctl_proto_t *p, int argc, char **argv,
                     acorn_trace_entry_t *t, char *out, size_t out_cap)
{
    acorn_debug_t *d = table(p);
    uint32_t count = 64;
    uint32_t lo;
    uint32_t hi;
    size_t used = 0;
    size_t n;
    int rc;

    if (d == NULL)
    {
        return ctl_reply_err(p, CTL_E_NO_MACHINE, NULL);
    }
    if (argc == 2 && (ctl_streq(argv[1], "on") || ctl_streq(argv[1], "off")))
    {
        rc = acorn_debug_trace(d, ctl_streq(argv[1], "on"));
        return rc == 0 ? ctl_reply_ok(p) : debug_error(p, rc);
    }
    if (argc == 3 && ctl_streq(argv[1], "size") &&
        ctl_parse_dec(argv[2], &count) == 0)
    {
        rc = acorn_debug_trace_size(d, count);
        return rc == 0 ? ctl_reply_ok(p) : debug_error(p, rc);
    }
    if (argc == 3 && ctl_streq(argv[1], "range") && ctl_streq(argv[2], "off"))
    {
        acorn_debug_trace_range(d, 0, 0, 0);
        return ctl_reply_ok(p);
    }
    if (argc == 4 && ctl_streq(argv[1], "range"))
    {
        if (ctl_parse_hex(argv[2], &lo) != 0 || ctl_parse_hex(argv[3], &hi) != 0 ||
            lo > hi || hi > 0xFFFFu)
        {
            return ctl_reply_err(p, CTL_E_ARG, "trace range LO HI|off");
        }
        acorn_debug_trace_range(d, 1, (uint16_t)lo, (uint16_t)hi);
        return ctl_reply_ok(p);
    }
    if (argc < 2 || argc > 3 || !ctl_streq(argv[1], "get") ||
        (argc == 3 && (ctl_parse_dec(argv[2], &count) != 0 || count == 0 ||
                       count > TRACE_GET_MAX)))
    {
        return ctl_reply_err(p, CTL_E_ARG,
                             "trace on|off|get [N]|size N|range LO HI|off");
    }
    n = d->trace != NULL ? acorn_debug_trace_get(d, t, count) : 0;
    for (size_t i = 0; i < n; i++)
    {
        used += (size_t)bbc_snprintf(out + used, out_cap - used,
                                     "%04X %02X %02X %02X %02X %02X %02X\n",
                                     t[i].pc, t[i].a, t[i].x, t[i].y, t[i].s,
                                     t[i].p, t[i].rom);
    }
    return ctl_reply_data(p, out, used > 0 ? used - 1 : 0);
}

static int cmd_trace(ctl_proto_t *p, int argc, char **argv)
{
    acorn_trace_entry_t *t;
    char *out;
    int rc;

    if (argc >= 2 && ctl_streq(argv[1], "dev"))
    {
        return trace_dev(p, argc, argv);
    }
    t = malloc(sizeof *t * TRACE_GET_MAX);
    out = calloc(1, TRACE_GET_MAX * 24);
    if (t == NULL || out == NULL)
    {
        rc = ctl_reply_err(p, CTL_E_BUSY, NULL);
    }
    else
    {
        rc = trace_run(p, argc, argv, t, out, TRACE_GET_MAX * 24);
    }
    free(t);
    free(out);
    return rc;
}

#define PROFILE_GET_MAX 256

/* profile on|off|clear|free|get [N] [bank=B]: executed-address counts. get
 * lists `total=COUNT` (with ` saturated` when a counter stopped at 2^32 - 1),
 * then the top N (default 32) as `ADDR BANK COUNT`, BANK `-` for the flat map
 * and the slot number for &8000..&BFFF. While on the machine runs the debug
 * loop; off, it costs nothing. get scans every counter once; free releases
 * them. */
static int profile_run(ctl_proto_t *p, int argc, char **argv,
                       acorn_profile_entry_t *top, char *out, size_t out_cap)
{
    acorn_debug_t *d = table(p);
    uint32_t count = 32;
    uint32_t bank = 0;
    int slot = -1;
    size_t used = 0;
    size_t n;
    uint64_t total;
    int rc;

    if (d == NULL)
    {
        return ctl_reply_err(p, CTL_E_NO_MACHINE, NULL);
    }
    if (argc == 2 && (ctl_streq(argv[1], "on") || ctl_streq(argv[1], "off")))
    {
        rc = acorn_debug_profile(d, ctl_streq(argv[1], "on"));
        return rc == 0 ? ctl_reply_ok(p) : debug_error(p, rc);
    }
    if (argc == 2 && ctl_streq(argv[1], "clear"))
    {
        acorn_debug_profile_clear(d);
        return ctl_reply_ok(p);
    }
    if (argc == 2 && ctl_streq(argv[1], "free"))
    {
        acorn_debug_profile_free(d);
        return ctl_reply_ok(p);
    }
    for (int i = 2; argc >= 2 && ctl_streq(argv[1], "get") && i < argc; i++)
    {
        if (option(argv[i], "bank", &bank) && bank < ACORN_DEBUG_PROF_BANKS)
        {
            slot = (int)bank;
        }
        else if (i != 2 || ctl_parse_dec(argv[i], &count) != 0 || count == 0 ||
                 count > PROFILE_GET_MAX)
        {
            argc = 0;
        }
    }
    if (argc < 2 || !ctl_streq(argv[1], "get"))
    {
        return ctl_reply_err(p, CTL_E_ARG, "profile on|off|clear|free|get [N] [bank=B]");
    }
    n = acorn_debug_profile_top(d, top, count, slot);
    total = acorn_debug_profile_total(d);
    used = (size_t)(total < 1000000000u
                        ? bbc_snprintf(out, out_cap, "total=%u%s\n", (unsigned)total,
                                       acorn_debug_profile_saturated(d) ? " saturated" : "")
                        : bbc_snprintf(out, out_cap, "total=%u%09u%s\n",
                                       (unsigned)(total / 1000000000u),
                                       (unsigned)(total % 1000000000u),
                                       acorn_debug_profile_saturated(d) ? " saturated" : ""));
    for (size_t i = 0; i < n; i++)
    {
        if (top[i].bank < 0)
        {
            used += (size_t)bbc_snprintf(out + used, out_cap - used,
                                         "%04X - %u\n", top[i].addr, top[i].count);
        }
        else
        {
            used += (size_t)bbc_snprintf(out + used, out_cap - used,
                                         "%04X %d %u\n", top[i].addr, top[i].bank,
                                         top[i].count);
        }
    }
    return ctl_reply_data(p, out, used > 0 ? used - 1 : 0);
}

static int cmd_profile(ctl_proto_t *p, int argc, char **argv)
{
    const size_t cap = PROFILE_GET_MAX * 24 + 32;
    acorn_profile_entry_t *top = malloc(sizeof *top * PROFILE_GET_MAX);
    char *out = calloc(1, cap);
    int rc;

    if (top == NULL || out == NULL)
    {
        rc = ctl_reply_err(p, CTL_E_BUSY, NULL);
    }
    else
    {
        rc = profile_run(p, argc, argv, top, out, cap);
    }
    free(top);
    free(out);
    return rc;
}

const ctl_command_t ctl_debug_commands[] = {
    {"eval", cmd_eval, 0}, {"reg", cmd_reg, 0}, {"dis", cmd_dis, 0},
    {"bp", cmd_bp, 0},     {"trace", cmd_trace, 0}, {"profile", cmd_profile, 0},
    {NULL, NULL, 0}};
