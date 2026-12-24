#include "ctl_proto.h"

#include <stdarg.h>
#include <stdio.h>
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
        else
        {
            while (*in != '\0' && *in != ' ' && *in != '\t')
            {
                *out++ = *in++;
            }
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
    int n = vsnprintf(tmp, sizeof tmp, fmt, ap);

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
    return r;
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
                     "ok name=acorn-pi proto=%d fw=%s machine=%s cpu=%s "
                     "auth=%s caps=%s",
                     PROTO_VERSION, info.fw, info.machine, info.cpu,
                     p->password_required != 0 ? "required" : "open",
                     info.caps);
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
    p->events = ctl_streq(argv[1], "on");
    return ctl_reply_ok(p);
}

static const ctl_command_t session_commands[] = {
    {"hello", cmd_hello, 1}, {"version", cmd_hello, 0},
    {"ping", cmd_ping, 1},   {"quit", cmd_quit, 1},
    {"events", cmd_events, 0}, {NULL, NULL, 0}};

void ctl_proto_init(ctl_proto_t *p, const ctl_ops_t *ops, void *user,
                    int password_required, const char *nonce)
{
    memset(p, 0, sizeof *p);
    p->ops = ops;
    p->user = user;
    p->table = session_commands;
    p->password_required = password_required != 0;
    p->authed = !p->password_required;
    if (nonce != NULL)
    {
        strncpy(p->nonce, nonce, CTL_NONCE_HEX);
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
    for (const ctl_command_t *c = p->table; c->name != NULL; c++)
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
        if (ctl_out_space(&p->out) < CTL_REPLY_RESERVE)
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
