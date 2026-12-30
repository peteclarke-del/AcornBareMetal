/* BBC BASIC commands: basic info, get, put, new and run.
 *
 * put loads a tokenised program straight into the machine's memory, so the
 * machine must be stopped (or the client says force). The BASIC zero page
 * layout is the same in BASIC II and IV:
 *   &00 LOMEM   &02 VARTOP   &04 stack   &06 HIMEM   &12 TOP   &18 PAGE high
 * Variable list heads sit at &0480-&04F1. */

#include <stdlib.h>
#include <string.h>

#include "basic_tok.h"
#include "ctl_proto.h"
#include "format.h"

#define LISTING_MAX (96 * 1024)
#define PROGRAM_MAX (32 * 1024)
#define CHUNK 1024

#define ZP_LOMEM 0x00
#define ZP_VARTOP 0x02
#define ZP_STACK 0x04
#define ZP_HIMEM 0x06
#define ZP_TOP 0x12
#define ZP_PAGE 0x18
#define VARS_FIRST 0x0480
#define VARS_LAST 0x04F1

/* One listing and one program at a time, whichever connection holds them.
 * The buffers are made when a command first claims them and freed by
 * ctl_basic_free. */
static uint8_t *s_listing;
static uint8_t *s_program;
static const ctl_proto_t *s_owner;

void ctl_basic_free(void)
{
    if (s_owner == NULL)
    {
        free(s_listing);
        free(s_program);
        s_listing = NULL;
        s_program = NULL;
    }
}

typedef struct
{
    basic_version_t version;
    unsigned page;
    unsigned top;
    unsigned lomem;
    unsigned vartop;
    unsigned stack;
    unsigned himem;
} basic_state_t;

static int read_bytes(ctl_proto_t *p, uint32_t addr, uint8_t *out, size_t len)
{
    return p->ops->peek(p->user, ACORN_SPACE_CPU, 0, addr, out, len);
}

static int read_word(ctl_proto_t *p, uint32_t addr, unsigned *out)
{
    uint8_t b[2];
    int err = read_bytes(p, addr, b, 2);

    *out = (unsigned)b[0] | (unsigned)b[1] << 8;
    return err;
}

static basic_version_t default_version(ctl_proto_t *p)
{
    ctl_info_t info;

    memset(&info, 0, sizeof info);
    if (p->ops->info != NULL)
    {
        p->ops->info(p->user, &info);
    }
    return info.machine != NULL && ctl_streq(info.machine, "master128")
               ? BASIC_IV
               : BASIC_II;
}

static int read_state(ctl_proto_t *p, basic_state_t *s)
{
    uint8_t page_hi;
    int err;

    if (p->ops->peek == NULL)
    {
        return CTL_E_UNSUPPORTED;
    }
    err = read_bytes(p, ZP_PAGE, &page_hi, 1);
    if (err == 0)
        err = read_word(p, ZP_TOP, &s->top);
    if (err == 0)
        err = read_word(p, ZP_LOMEM, &s->lomem);
    if (err == 0)
        err = read_word(p, ZP_VARTOP, &s->vartop);
    if (err == 0)
        err = read_word(p, ZP_STACK, &s->stack);
    if (err == 0)
        err = read_word(p, ZP_HIMEM, &s->himem);
    s->page = (unsigned)page_hi << 8;
    return err;
}

static int paused(ctl_proto_t *p)
{
    ctl_info_t info;

    memset(&info, 0, sizeof info);
    if (p->ops->info != NULL)
    {
        p->ops->info(p->user, &info);
    }
    return info.paused != 0;
}

/* Options after the sub-command: ii, iv, raw (no {&NN} escapes), force, run. */
typedef struct
{
    basic_version_t version;
    unsigned escapes;
    int force;
    int run;
    unsigned first;
    unsigned last;
} basic_opts_t;

static int parse_opts(ctl_proto_t *p, int argc, char **argv, int from,
                      basic_opts_t *o)
{
    int i;

    o->version = default_version(p);
    o->escapes = 1;
    o->force = 0;
    o->run = 0;
    o->first = 0;
    o->last = 65535;
    for (i = from; i < argc; i++)
    {
        if (ctl_streq(argv[i], "ii"))
            o->version = BASIC_II;
        else if (ctl_streq(argv[i], "iv"))
            o->version = BASIC_IV;
        else if (ctl_streq(argv[i], "raw"))
            o->escapes = 0;
        else if (ctl_streq(argv[i], "force"))
            o->force = 1;
        else if (ctl_streq(argv[i], "run"))
            o->run = 1;
        else if (argv[i][0] >= '0' && argv[i][0] <= '9')
        {
            char *dash = strchr(argv[i], '-');
            uint32_t a;
            uint32_t b = 65535;

            if (dash != NULL)
                *dash = 0;
            if (ctl_parse_dec(argv[i], &a) != 0 ||
                (dash != NULL && dash[1] != 0 &&
                 ctl_parse_dec(dash + 1, &b) != 0) ||
                a > 65535 || b > 65535)
                return -1;
            o->first = a;
            o->last = dash == NULL ? a : b;
        }
        else
            return -1;
    }
    return 0;
}

static int claim(ctl_proto_t *p)
{
    if (s_owner != NULL && s_owner != p)
    {
        ctl_reply_err(p, CTL_E_BUSY, "BASIC buffers in use");
        return -1;
    }
    if (s_listing == NULL)
    {
        s_listing = malloc(LISTING_MAX + 1);
        s_program = malloc(PROGRAM_MAX);
        if (s_listing == NULL || s_program == NULL)
        {
            free(s_listing);
            free(s_program);
            s_listing = s_program = NULL;
            ctl_reply_err(p, CTL_E_BUSY, "no memory for BASIC buffers");
            return -1;
        }
    }
    s_owner = p;
    return 0;
}

static void release(ctl_proto_t *p)
{
    if (s_owner == p)
        s_owner = NULL;
}

static int cmd_info(ctl_proto_t *p, int argc, char **argv)
{
    basic_opts_t o;
    basic_state_t s;
    int err;

    if (parse_opts(p, argc, argv, 2, &o) != 0)
        return ctl_reply_err(p, CTL_E_ARG, "basic info [ii|iv]");
    err = read_state(p, &s);
    if (err != 0)
        return ctl_reply_err(p, err, NULL);
    return ctl_reply(p,
                     "ok basic=%d page=%04X top=%04X lomem=%04X vartop=%04X "
                     "himem=%04X",
                     o.version == BASIC_IV ? 4 : 2, s.page, s.top, s.lomem,
                     s.vartop, s.himem);
}

static int cmd_get(ctl_proto_t *p, int argc, char **argv)
{
    basic_opts_t o;
    basic_state_t s;
    size_t bad;
    long n;
    int err;
    unsigned size;

    if (parse_opts(p, argc, argv, 2, &o) != 0)
        return ctl_reply_err(p, CTL_E_ARG, "basic get [A-B] [ii|iv] [raw]");
    err = read_state(p, &s);
    if (err != 0)
        return ctl_reply_err(p, err, NULL);
    if (s.page < 0x0400 || s.top <= s.page || s.top > s.himem ||
        s.top - s.page > PROGRAM_MAX)
        return ctl_reply_err(p, CTL_E_ARG, "no valid program");
    if (claim(p) != 0)
        return 0;
    size = s.top - s.page;
    err = read_bytes(p, s.page, s_program, size);
    if (err != 0)
    {
        release(p);
        return ctl_reply_err(p, err, NULL);
    }
    n = basic_detokenise_program(o.version,
                                 o.escapes ? BASIC_DETOK_ESCAPES : 0,
                                 s_program, size, o.first, o.last,
                                 (char *)s_listing, LISTING_MAX, &bad);
    if (n < 0)
    {
        release(p);
        return ctl_reply_err(p, CTL_E_ARG, "no valid program");
    }
    memset(&p->xfer, 0, sizeof p->xfer);
    p->xfer.kind = CTL_XFER_BASIC_GET;
    p->xfer.total = (uint64_t)n;
    p->xfer.remaining = (uint64_t)n;
    return ctl_reply(p, "data %ld", n);
}

/* One chunk of a get, called each transport pass. */
void ctl_basic_pump(ctl_proto_t *p)
{
    size_t n;

    if (p->xfer.kind != CTL_XFER_BASIC_GET)
        return;
    if (p->xfer.remaining > 0)
    {
        if (ctl_out_space(&p->out) < CHUNK + 8)
            return;
        n = p->xfer.remaining < CHUNK ? (size_t)p->xfer.remaining : CHUNK;
        ctl_out_put(&p->out, s_listing + p->xfer.offset, n);
        p->xfer.offset += n;
        p->xfer.remaining -= n;
    }
    if (p->xfer.remaining == 0 && ctl_out_space(&p->out) >= 8)
    {
        ctl_out_put(&p->out, "\n", 1);
        p->xfer.kind = CTL_XFER_NONE;
        release(p);
    }
}

static void finish_put(ctl_proto_t *p);

static int cmd_put(ctl_proto_t *p, int argc, char **argv)
{
    uint32_t size;
    basic_opts_t o;

    if (argc < 3 || ctl_parse_dec(argv[2], &size) != 0 ||
        parse_opts(p, argc, argv, 3, &o) != 0)
        return ctl_reply_err(p, CTL_E_ARG,
                             "basic put SIZE [force] [run] [ii|iv] [raw]");
    if (p->ops->poke == NULL || p->ops->peek == NULL)
        return ctl_reply_err(p, CTL_E_UNSUPPORTED, NULL);
    if (size > LISTING_MAX)
        return ctl_reply_err(p, CTL_E_LONG, "listing too large");
    if (!o.force && !paused(p))
        return ctl_reply_err(p, CTL_E_NOT_PAUSED,
                             "pause the machine first, or use force");
    if (claim(p) != 0)
        return 0;
    memset(&p->xfer, 0, sizeof p->xfer);
    p->xfer.kind = CTL_XFER_BASIC_PUT;
    p->xfer.remaining = size;
    p->xfer.total = size;
    p->xfer.options = (uint8_t)((unsigned)o.version | o.escapes << 4 |
                                (unsigned)o.run << 5);
    if (size == 0)
    {
        finish_put(p);
        return 0;
    }
    return ctl_reply(p, "ok go");
}

/* Tokenise and place the received listing. */
static void finish_put(ctl_proto_t *p)
{
    basic_version_t version = (basic_version_t)(p->xfer.options & 0x0F);
    unsigned options = (p->xfer.options & 0x10) ? BASIC_TOK_ESCAPES : 0;
    int run = (p->xfer.options & 0x20) != 0;
    size_t total = (size_t)p->xfer.total;
    basic_error_t berr;
    basic_state_t s;
    long len;
    int err;
    uint8_t zero[VARS_LAST - VARS_FIRST + 1];
    uint8_t word[2];
    char text[80];

    p->xfer.kind = CTL_XFER_NONE;
    len = basic_tokenise_program(version, options, (const char *)s_listing,
                                 total, 0, 0, s_program, PROGRAM_MAX, &berr);
    if (len < 0)
    {
        bbc_snprintf(text, sizeof text, "line %d: %s", berr.line,
                     basic_error_text(berr.error));
        release(p);
        ctl_reply_err(p, CTL_E_ARG, text);
        return;
    }
    err = read_state(p, &s);
    if (err == 0 && (s.page < 0x0400 || s.page >= s.himem))
        err = CTL_E_ARG;
    if (err != 0)
    {
        release(p);
        ctl_reply_err(p, err, "BASIC state not found");
        return;
    }
    if (s.page + (unsigned)len + 256u >= s.himem)
    {
        release(p);
        ctl_reply_err(p, CTL_E_LONG, "program too large");
        return;
    }
    s.top = s.page + (unsigned)len;
    memset(zero, 0, sizeof zero);
    err = p->ops->poke(p->user, ACORN_SPACE_CPU, 0, s.page, s_program,
                       (size_t)len);
    word[0] = (uint8_t)(s.top & 0xFF);
    word[1] = (uint8_t)(s.top >> 8);
    if (err == 0)
        err = p->ops->poke(p->user, ACORN_SPACE_CPU, 0, ZP_TOP, word, 2);
    if (err == 0)
        err = p->ops->poke(p->user, ACORN_SPACE_CPU, 0, ZP_LOMEM, word, 2);
    if (err == 0)
        err = p->ops->poke(p->user, ACORN_SPACE_CPU, 0, ZP_VARTOP, word, 2);
    word[0] = (uint8_t)(s.himem & 0xFF);
    word[1] = (uint8_t)(s.himem >> 8);
    if (err == 0)
        err = p->ops->poke(p->user, ACORN_SPACE_CPU, 0, ZP_STACK, word, 2);
    if (err == 0)
        err = p->ops->poke(p->user, ACORN_SPACE_CPU, 0, VARS_FIRST, zero,
                           sizeof zero);
    release(p);
    if (err != 0)
    {
        ctl_reply_err(p, err, NULL);
        return;
    }
    if (run && p->ops->type_text != NULL)
        (void)p->ops->type_text(p->user, "RUN\r");
    ctl_reply(p, "ok page=%04X top=%04X bytes=%ld", s.page, s.top, len);
}

size_t ctl_basic_put_data(ctl_proto_t *p, const uint8_t *data, size_t len)
{
    size_t n = len;

    if (n > p->xfer.remaining)
        n = (size_t)p->xfer.remaining;
    memcpy(s_listing + (p->xfer.total - p->xfer.remaining), data, n);
    p->xfer.remaining -= n;
    if (p->xfer.remaining == 0)
        finish_put(p);
    return n;
}

void ctl_basic_abort(ctl_proto_t *p)
{
    if (p->xfer.kind == CTL_XFER_BASIC_PUT || p->xfer.kind == CTL_XFER_BASIC_GET)
        p->xfer.kind = CTL_XFER_NONE;
    release(p);
}

static int type_line(ctl_proto_t *p, const char *text)
{
    int err;

    if (p->ops->type_text == NULL)
        return ctl_reply_err(p, CTL_E_UNSUPPORTED, NULL);
    err = p->ops->type_text(p->user, text);
    return err == 0 ? ctl_reply_ok(p) : ctl_reply_err(p, err, NULL);
}

/* Type the words after the sub-command as one line. With `gate` the line is
 * refused while earlier keys are queued, so a client can feed a listing. */
static int type_words(ctl_proto_t *p, int argc, char **argv, int gate)
{
    char text[CTL_LINE_MAX + 2];
    size_t n = 0;
    int i;

    if (gate && p->ops->keys_pending != NULL && p->ops->keys_pending(p->user))
        return ctl_reply_err(p, CTL_E_BUSY, "keys still queued");
    for (i = 2; i < argc; i++)
        n += (size_t)bbc_snprintf(text + n, sizeof text - n, "%s%s",
                                  i > 2 ? " " : "", argv[i]);
    if (n + 2 > sizeof text)
        return ctl_reply_err(p, CTL_E_LONG, NULL);
    text[n++] = '\r';
    text[n] = 0;
    return type_line(p, text);
}

static int cmd_basic(ctl_proto_t *p, int argc, char **argv)
{
    if (argc < 2)
        return ctl_reply_err(p, CTL_E_ARG, "basic info|get|put|type|line|new|run");
    if (ctl_streq(argv[1], "info"))
        return cmd_info(p, argc, argv);
    if (ctl_streq(argv[1], "get"))
        return cmd_get(p, argc, argv);
    if (ctl_streq(argv[1], "put"))
        return cmd_put(p, argc, argv);
    if (ctl_streq(argv[1], "type"))
        return type_words(p, argc, argv, 0);
    if (ctl_streq(argv[1], "line"))
        return type_words(p, argc, argv, 1);
    if (ctl_streq(argv[1], "new"))
        return type_line(p, "NEW\r");
    if (ctl_streq(argv[1], "run"))
        return type_line(p, "RUN\r");
    return ctl_reply_err(p, CTL_E_ARG, "basic info|get|put|type|line|new|run");
}

const ctl_command_t ctl_basic_commands[] = {{"basic", cmd_basic, 0},
                                            {NULL, NULL, 0}};
