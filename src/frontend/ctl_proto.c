#include "ctl_proto.h"

#include "ctl_auth.h"

#include <stdarg.h>
#include "format.h"
#include <string.h>

#define PROTO_VERSION 1

static int lower(int c)
{
    return c >= 'A' && c <= 'Z' ? c + ('a' - 'A') : c;
}

int ctl_streq(const char *a, const char *b)
{
    while (*a != '\0' && lower((unsigned char)*a) == lower((unsigned char)*b))
    {
        a++;
        b++;
    }
    return *a == '\0' && *b == '\0';
}

const char *ctl_error_text(int number)
{
    switch (number)
    {
    case CTL_E_UNKNOWN: return "unknown command";
    case CTL_E_ARG: return "bad argument";
    case CTL_E_ADDR: return "bad address or space";
    case CTL_E_LONG: return "too long";
    case CTL_E_NOT_PAUSED: return "not paused";
    case CTL_E_BUSY: return "busy";
    case CTL_E_NOT_FOUND: return "not found";
    case CTL_E_BANK: return "no such bank";
    case CTL_E_CARD: return "card error";
    case CTL_E_REFUSED: return "refused";
    case CTL_E_AUTH: return "auth required";
    case CTL_E_NO_MACHINE: return "no machine";
    case CTL_E_UNSUPPORTED: return "not supported on this model";
    case CTL_E_TIMEOUT: return "timeout";
    default: return "error";
    }
}

int ctl_tokenize(char *line, char **argv, int max)
{
    char *in = line;
    char *out = line;
    int argc = 0;

    for (;;)
    {
        while (*in == ' ' || *in == '\t')
        {
            in++;
        }
        if (*in == '\0')
        {
            return argc;
        }
        if (argc == max)
        {
            return -1;
        }
        argv[argc++] = out;
        if (*in == '"')
        {
            in++;
            while (*in != '"')
            {
                if (*in == '\0')
                {
                    return -1;
                }
                if (*in == '\\' && in[1] != '\0')
                {
                    in++;
                }
                *out++ = *in++;
            }
            in++;
        }
        /* Bytes straight after a closing quote belong to the same word. */
        while (*in != '\0' && *in != ' ' && *in != '\t')
        {
            *out++ = *in++;
        }
        if (*in != '\0')
        {
            in++;
        }
        *out++ = '\0';
    }
}

size_t ctl_out_space(const ctl_out_t *o)
{
    return sizeof o->buf - o->tail + o->head;
}

static void out_compact(ctl_out_t *o)
{
    if (o->head == o->tail)
    {
        o->head = o->tail = 0;
    }
    else if (o->head >= sizeof o->buf / 2)
    {
        memmove(o->buf, o->buf + o->head, o->tail - o->head);
        o->tail -= o->head;
        o->head = 0;
    }
}

int ctl_out_put(ctl_out_t *o, const void *data, size_t len)
{
    if (len > ctl_out_space(o))
    {
        return -1;
    }
    if (len > sizeof o->buf - o->tail)
    {
        memmove(o->buf, o->buf + o->head, o->tail - o->head);
        o->tail -= o->head;
        o->head = 0;
    }
    memcpy(o->buf + o->tail, data, len);
    o->tail += len;
    return 0;
}

static int out_vprintf(ctl_out_t *o, const char *fmt, va_list ap)
{
    char tmp[CTL_REPLY_RESERVE];
    int n = bbc_vsnprintf(tmp, sizeof tmp, fmt, ap);

    if (n < 0 || (size_t)n >= sizeof tmp)
    {
        return -1;
    }
    return ctl_out_put(o, tmp, (size_t)n);
}

int ctl_out_printf(ctl_out_t *o, const char *fmt, ...)
{
    va_list ap;
    int r;

    va_start(ap, fmt);
    r = out_vprintf(o, fmt, ap);
    va_end(ap);
    return r;
}

int ctl_reply(ctl_proto_t *p, const char *fmt, ...)
{
    va_list ap;
    int r;

    va_start(ap, fmt);
    r = out_vprintf(&p->out, fmt, ap);
    va_end(ap);
    if (r == 0)
    {
        r = ctl_out_put(&p->out, "\n", 1);
    }
    if (r != 0)
    {
        p->closing = 1; /* a lost reply would desynchronise the client */
    }
    return r;
}

int ctl_reply_data(ctl_proto_t *p, const void *data, size_t len)
{
    char head[32];
    int n = bbc_snprintf(head, sizeof head, "data %zu\n", len);

    if (len + (size_t)n + 1 > ctl_out_space(&p->out))
    {
        p->closing = 1;
        return -1;
    }
    ctl_out_put(&p->out, head, (size_t)n);
    ctl_out_put(&p->out, data, len);
    return ctl_out_put(&p->out, "\n", 1);
}

int ctl_reply_ok(ctl_proto_t *p)
{
    return ctl_reply(p, "ok");
}

int ctl_reply_err(ctl_proto_t *p, int number, const char *text)
{
    return ctl_reply(p, "err %d %s", number,
                     text != NULL ? text : ctl_error_text(number));
}

/* Session commands -------------------------------------------------------*/

static void write_info(ctl_proto_t *p, ctl_info_t *info)
{
    memset(info, 0, sizeof *info);
    info->machine = "none";
    info->cpu = "6502";
    info->fw = "unknown";
    info->build = "unknown";
    info->caps = "";
    if (p->ops != NULL && p->ops->info != NULL)
    {
        p->ops->info(p->user, info);
    }
}

static int cmd_hello(ctl_proto_t *p, int argc, char **argv)
{
    ctl_info_t info;

    (void)argc;
    (void)argv;
    write_info(p, &info);
    if (p->password_required != 0 && p->authed == 0)
    {
        return ctl_reply(p, "ok name=acorn-pi proto=%d fw=%s auth=required nonce=%s",
                         PROTO_VERSION, info.fw, p->nonce);
    }
    return ctl_reply(p,
                     "ok name=acorn-pi proto=%d fw=%s build=%s machine=%s "
                     "cpu=%s auth=%s caps=%s firmware=%d",
                     PROTO_VERSION, info.fw, info.build, info.machine, info.cpu,
                     p->password_required != 0 ? "required" : "open",
                     info.caps,
                     p->ops->card != NULL && p->ops->card->firmware_ok != 0);
}

static int cmd_ping(ctl_proto_t *p, int argc, char **argv)
{
    (void)argc;
    (void)argv;
    return ctl_reply_ok(p);
}

static int cmd_quit(ctl_proto_t *p, int argc, char **argv)
{
    (void)argc;
    (void)argv;
    p->closing = 1;
    return ctl_reply_ok(p);
}

static int cmd_events(ctl_proto_t *p, int argc, char **argv)
{
    if (argc != 2 || (!ctl_streq(argv[1], "on") && !ctl_streq(argv[1], "off")))
    {
        return ctl_reply_err(p, CTL_E_ARG, "events on|off");
    }
    p->events = (uint8_t)ctl_streq(argv[1], "on");
    return ctl_reply_ok(p);
}

static int cmd_auth(ctl_proto_t *p, int argc, char **argv)
{
    if (p->password_required == 0 || p->authed != 0)
    {
        return ctl_reply_ok(p);
    }
    if (argc == 2 && p->password != NULL &&
        ctl_auth_verify(p->password, p->nonce, argv[1]))
    {
        p->authed = 1;
        return ctl_reply_ok(p);
    }
    p->auth_failures++;
    if (p->auth_failures >= CTL_AUTH_FAIL_LIMIT)
    {
        p->closing = 1;
    }
    return ctl_reply_err(p, CTL_E_AUTH, "login failed");
}

void ctl_proto_set_password(ctl_proto_t *p, const char *password)
{
    p->password = password;
}

static const ctl_command_t session_commands[] = {
    {"auth", cmd_auth, 1},
    {"hello", cmd_hello, 1}, {"version", cmd_hello, 0},
    {"ping", cmd_ping, 1},   {"quit", cmd_quit, 1},
    {"events", cmd_events, 0}, {NULL, NULL, 0}};

void ctl_proto_init(ctl_proto_t *p, const ctl_ops_t *ops, void *user,
                    int password_required, const char *nonce)
{
    memset(p, 0, sizeof *p);
    p->ops = ops;
    p->user = user;
    p->password_required = password_required != 0;
    p->authed = !p->password_required;
    if (nonce != NULL)
    {
        strncpy(p->nonce, nonce, CTL_NONCE_HEX);
    }
}

static const ctl_command_t *const tables[] = {session_commands,
                                              ctl_machine_commands, ctl_run_commands,
                                              ctl_debug_commands, ctl_files_commands,
                                              ctl_basic_commands,
                                              ctl_media_commands,
                                              ctl_screen_commands,
                                              NULL};

/* Arguments --------------------------------------------------------------*/

static int digit_value(char c)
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

int ctl_parse_hex(const char *text, uint32_t *out)
{
    uint32_t v = 0;
    int digits = 0;

    if (text[0] == '&' || text[0] == '$')
    {
        text++;
    }
    else if (text[0] == '0' && (text[1] == 'x' || text[1] == 'X'))
    {
        text += 2;
    }
    for (; *text != '\0'; text++, digits++)
    {
        int d = digit_value(*text);

        if (d < 0 || v > 0x0FFFFFFFu)
        {
            return -1;
        }
        v = (v << 4) | (uint32_t)d;
    }
    *out = v;
    return digits > 0 ? 0 : -1;
}

int ctl_parse_dec(const char *text, uint32_t *out)
{
    uint32_t v = 0;
    int digits = 0;

    for (; *text != '\0'; text++, digits++)
    {
        if (*text < '0' || *text > '9' || v > 429496728u)
        {
            return -1;
        }
        v = v * 10u + (uint32_t)(*text - '0');
    }
    *out = v;
    return digits > 0 ? 0 : -1;
}

int ctl_parse_address(const char *text, acorn_space_t *space, int *bank,
                      uint32_t *addr)
{
    static const struct
    {
        const char *name;
        acorn_space_t space;
    } names[] = {{"ram", ACORN_SPACE_RAM},     {"shadow", ACORN_SPACE_SHADOW},
                 {"andy", ACORN_SPACE_ANDY},   {"hazel", ACORN_SPACE_HAZEL},
                 {"mos", ACORN_SPACE_MOS},     {"io", ACORN_SPACE_IO}};
    const char *colon = strchr(text, ':');
    char prefix[16];
    size_t n;

    *space = ACORN_SPACE_CPU;
    *bank = 0;
    if (colon == NULL)
    {
        return ctl_parse_hex(text, addr) == 0 ? 0 : CTL_E_ADDR;
    }
    n = (size_t)(colon - text);
    if (n == 0 || n >= sizeof prefix)
    {
        return CTL_E_ADDR;
    }
    memcpy(prefix, text, n);
    prefix[n] = '\0';
    if (ctl_parse_hex(colon + 1, addr) != 0)
    {
        return CTL_E_ADDR;
    }
    if (prefix[0] == '@' ||
        ((prefix[0] | 0x20) == 'r' && (prefix[1] | 0x20) == 'o' &&
         (prefix[2] | 0x20) == 'm' && prefix[3] != '\0'))
    {
        uint32_t slot;
        int is_cpu = prefix[0] == '@';

        if (ctl_parse_dec(prefix + (is_cpu ? 1 : 3), &slot) != 0 || slot > 15u)
        {
            return CTL_E_BANK;
        }
        *bank = (int)slot;
        *space = ACORN_SPACE_ROM;
        if (is_cpu)
        {
            /* The CPU view with slot N paged in: only &8000-&BFFF differs. */
            if (*addr >= 0x8000u && *addr < 0xC000u)
            {
                *addr -= 0x8000u;
            }
            else
            {
                *space = ACORN_SPACE_CPU;
                *bank = 0;
            }
        }
        return 0;
    }
    for (size_t i = 0; i < sizeof names / sizeof names[0]; i++)
    {
        if (ctl_streq(prefix, names[i].name))
        {
            *space = names[i].space;
            *bank = 0;
            return 0;
        }
    }
    return CTL_E_ADDR;
}

/* Events and waits -------------------------------------------------------*/

static const char *reason_name(acorn_stop_reason_t r)
{
    switch (r)
    {
    case ACORN_STOP_PAUSE: return "pause";
    case ACORN_STOP_STEP: return "step";
    case ACORN_STOP_BP: return "bp";
    case ACORN_STOP_WATCH: return "watch";
    case ACORN_STOP_JAM: return "jam";
    default: return "none";
    }
}

/* "reason=R pc=PPPP [id=N] [addr=.. wpc=.. val=..]" */
int ctl_stop_text(const acorn_stop_t *stop, char *out, size_t cap)
{
    int n = bbc_snprintf(out, cap, "reason=%s pc=%04X", reason_name(stop->reason),
                     stop->pc);

    if (n > 0 && stop->id != 0)
    {
        n += bbc_snprintf(out + n, cap - (size_t)n, " id=%d", stop->id);
    }
    if (n > 0 && stop->reason == ACORN_STOP_WATCH)
    {
        n += bbc_snprintf(out + n, cap - (size_t)n, " addr=%04X wpc=%04X val=%02X",
                      stop->addr, stop->wpc, stop->value);
    }
    return n;
}

int ctl_hub_add(ctl_hub_t *hub, ctl_proto_t *p)
{
    for (int i = 0; i < CTL_MAX_CLIENTS; i++)
    {
        if (hub->client[i] == NULL)
        {
            hub->client[i] = p;
            p->hub = hub;
            return 0;
        }
    }
    return -1;
}

void ctl_hub_remove(ctl_hub_t *hub, ctl_proto_t *p)
{
    for (int i = 0; i < CTL_MAX_CLIENTS; i++)
    {
        if (hub->client[i] == p)
        {
            hub->client[i] = NULL;
        }
    }
    p->hub = NULL;
}

int ctl_hub_count(const ctl_hub_t *hub)
{
    int n = 0;

    for (int i = 0; i < CTL_MAX_CLIENTS; i++)
    {
        n += hub->client[i] != NULL;
    }
    return n;
}

/* Write a line now, or queue it. The queue keeps order; when it is full the
 * oldest event goes, never a wait reply. */
static void emit_line(ctl_proto_t *p, const char *line)
{
    size_t n = strlen(line);

    if (p->owed_n == 0 && p->xfer.kind == CTL_XFER_NONE &&
        n + 1 <= ctl_out_space(&p->out))
    {
        ctl_out_put(&p->out, line, n);
        ctl_out_put(&p->out, "\n", 1);
        return;
    }
    if (p->owed_n == CTL_OWED_MAX)
    {
        int drop = -1;

        for (int i = 0; i < CTL_OWED_MAX && drop < 0; i++)
        {
            if (p->owed[i][0] == '!')
            {
                drop = i;
            }
        }
        if (drop < 0)
        {
            return;
        }
        memmove(p->owed[drop], p->owed[drop + 1],
                (size_t)(CTL_OWED_MAX - 1 - drop) * CTL_OWED_LINE);
        p->owed_n--;
    }
    bbc_snprintf(p->owed[p->owed_n++], CTL_OWED_LINE, "%s", line);
}

void ctl_proto_flush_owed(ctl_proto_t *p)
{
    while (p->owed_n > 0 && p->xfer.kind == CTL_XFER_NONE)
    {
        size_t n = strlen(p->owed[0]);

        if (n + 1 > ctl_out_space(&p->out))
        {
            return;
        }
        ctl_out_put(&p->out, p->owed[0], n);
        ctl_out_put(&p->out, "\n", 1);
        memmove(p->owed[0], p->owed[1],
                (size_t)(CTL_OWED_MAX - 1) * CTL_OWED_LINE);
        p->owed_n--;
    }
}

void ctl_hub_stopped(ctl_hub_t *hub, const acorn_stop_t *stop,
                     const ctl_regs_t *regs)
{
    char text[96];
    char line[CTL_OWED_LINE];

    ctl_stop_text(stop, text, sizeof text);
    for (int i = 0; i < CTL_MAX_CLIENTS; i++)
    {
        ctl_proto_t *p = hub->client[i];

        if (p == NULL)
        {
            continue;
        }
        if (p->waiting != 0 && p->cond == CTL_COND_NONE)
        {
            p->waiting = 0;
            bbc_snprintf(line, sizeof line, "ok state=paused %s", text);
            emit_line(p, line);
        }
        if (p->events != 0)
        {
            bbc_snprintf(line, sizeof line,
                         "! stopped %s a=%02X x=%02X y=%02X s=%02X p=%02X", text,
                         regs->a, regs->x, regs->y, regs->s, regs->p);
            emit_line(p, line);
        }
    }
}

void ctl_hub_resumed(ctl_hub_t *hub)
{
    for (int i = 0; i < CTL_MAX_CLIENTS; i++)
    {
        if (hub->client[i] != NULL && hub->client[i]->events != 0)
        {
            emit_line(hub->client[i], "! resumed");
        }
    }
}

void ctl_hub_poll(ctl_hub_t *hub, uint32_t now_ms)
{
    for (int i = 0; i < CTL_MAX_CLIENTS; i++)
    {
        ctl_proto_t *p = hub->client[i];

        if (p == NULL || p->waiting == 0)
        {
            continue;
        }
        if (p->cond != CTL_COND_NONE && ctl_cond_met(p))
        {
            p->waiting = 0;
            p->cond = CTL_COND_NONE;
            emit_line(p, "ok");
        }
        else if ((int32_t)(now_ms - p->wait_until) >= 0)
        {
            char line[CTL_OWED_LINE];

            p->waiting = 0;
            if (p->cond != CTL_COND_NONE)
            {
                p->cond = CTL_COND_NONE;
                bbc_snprintf(line, sizeof line, "err %d %s", CTL_E_TIMEOUT,
                             ctl_error_text(CTL_E_TIMEOUT));
                emit_line(p, line);
            }
            else
            {
                emit_line(p, "ok state=running");
            }
        }
    }
}

/* Framing ----------------------------------------------------------------*/

static void run_line(ctl_proto_t *p)
{
    char *argv[CTL_ARGV_MAX];
    int argc;

    p->line[p->line_len] = '\0';
    argc = ctl_tokenize(p->line, argv, CTL_ARGV_MAX);
    if (argc < 0)
    {
        ctl_reply_err(p, CTL_E_ARG, "bad quoting or too many words");
        return;
    }
    if (argc == 0)
    {
        return;
    }
    for (int t = 0; tables[t] != NULL; t++)
    {
        for (const ctl_command_t *c = tables[t]; c->name != NULL; c++)
        {
            if (ctl_streq(argv[0], c->name))
            {
                if (c->open == 0 && p->authed == 0)
                {
                    ctl_reply_err(p, CTL_E_AUTH, NULL);
                    return;
                }
                c->fn(p, argc, argv);
                return;
            }
        }
    }
    ctl_reply_err(p, CTL_E_UNKNOWN, NULL);
}

size_t ctl_proto_receive(ctl_proto_t *p, const uint8_t *data, size_t len)
{
    size_t i;

    for (i = 0; i < len; i++)
    {
        uint8_t c = data[i];

        if (p->closing != 0)
        {
            return len;
        }
        if (p->xfer.kind == CTL_XFER_PUT)
        {
            i += ctl_files_put_data(p, data + i, len - i) - 1u;
            continue;
        }
        if (p->xfer.kind == CTL_XFER_BASIC_PUT)
        {
            i += ctl_basic_put_data(p, data + i, len - i) - 1u;
            continue;
        }
        if (p->xfer.kind != CTL_XFER_NONE)
        {
            return i;
        }
        if (c != '\n')
        {
            if (p->overflow == 0)
            {
                if (p->line_len < CTL_LINE_MAX)
                {
                    p->line[p->line_len++] = (char)c;
                }
                else
                {
                    p->overflow = 1;
                }
            }
            continue;
        }
        if (p->waiting != 0 || ctl_out_space(&p->out) < CTL_REPLY_RESERVE)
        {
            return i;
        }
        if (p->overflow != 0)
        {
            ctl_reply_err(p, CTL_E_LONG, "line too long");
        }
        else
        {
            if (p->line_len > 0 && p->line[p->line_len - 1] == '\r')
            {
                p->line_len--;
            }
            run_line(p);
        }
        p->line_len = 0;
        p->overflow = 0;
    }
    return len;
}

int ctl_proto_transferring(const ctl_proto_t *p)
{
    return p->xfer.kind != CTL_XFER_NONE;
}

int ctl_proto_evictable(const ctl_proto_t *p, uint32_t quiet_ms,
                        unsigned evict_seconds)
{
    return !ctl_proto_transferring(p) &&
           quiet_ms >= (uint32_t)evict_seconds * 1000u;
}

int ctl_proto_stalled(const ctl_proto_t *p, uint32_t age_ms, uint32_t line_ms,
                      uint32_t quiet_ms)
{
    if (p->password_required != 0 && p->authed == 0)
        return age_ms > CTL_STALL_LOGIN_MS;
    if (p->xfer.kind == CTL_XFER_PUT || p->xfer.kind == CTL_XFER_BASIC_PUT)
        return quiet_ms > CTL_STALL_PUT_MS;
    if (p->xfer.kind != CTL_XFER_NONE)
        return 0;
    if (p->line_len != 0 || p->overflow != 0)
        return line_ms > CTL_STALL_LINE_MS;
    if (p->events != 0 || p->waiting != 0)
        return 0;
    return quiet_ms > CTL_STALL_IDLE_MS;
}

const uint8_t *ctl_proto_pending(const ctl_proto_t *p, size_t *len)
{
    *len = p->out.tail - p->out.head;
    return p->out.buf + p->out.head;
}

void ctl_proto_sent(ctl_proto_t *p, size_t len)
{
    p->out.head += len;
    out_compact(&p->out);
}

int ctl_proto_done(const ctl_proto_t *p)
{
    return p->closing != 0 && p->out.head == p->out.tail;
}
