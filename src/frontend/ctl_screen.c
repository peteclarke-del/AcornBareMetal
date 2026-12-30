#include <string.h>

#include "ctl_img.h"
#include "ctl_proto.h"
#include "format.h"

/* Screen capture: `screen shot [frame|display] [ppm|png]` and
 * `screen burst N [frame|display] [ppm|png]`. A burst takes its N copies at N
 * consecutive fields first and only then streams them, so the fields in the
 * images are the fields the machine ran. The reply is `data N w=W h=H fmt=F`
 * and the image follows a slice per pump, so the output buffer never holds
 * more than a few KB and the machine is never waited for. One capture is held
 * at a time. */

#define SLICE 4096
#define BURST_MAX CTL_SCREEN_SLOTS

static ctl_img_t s_img;
static const ctl_proto_t *s_owner;
static const ctl_screen_ops_t *s_ops;
static void *s_user;
static ctl_screen_t s_which;
static ctl_img_fmt_t s_fmt;
static int s_burst;               /* headers name the field */
static unsigned s_total;          /* copies asked for */
static unsigned s_taken;          /* copies held or already sent */
static unsigned s_next;           /* first copy not yet released */
static int s_active;              /* the copy at s_next is streaming */
static unsigned s_width[BURST_MAX];
static unsigned s_height[BURST_MAX];
static unsigned s_stamp[BURST_MAX];

static void source_row(void *ctx, unsigned y, uint8_t *rgb)
{
    (void)ctx;
    s_ops->row(s_user, s_next, y, rgb);
}

static void release(void)
{
    if (s_owner != NULL)
    {
        for (unsigned i = s_next; i < s_taken; i++)
        {
            s_ops->end(s_user, i);
        }
    }
    s_active = 0;
    s_owner = NULL;
    s_total = s_taken = s_next = 0;
}

static int capture(ctl_proto_t *p, unsigned slot)
{
    int err = s_ops->begin(s_user, s_which, slot, &s_width[slot],
                           &s_height[slot]);

    s_stamp[slot] = s_ops->field != NULL ? s_ops->field(s_user) : 0;
    (void)p;
    return err;
}

/* Header of the copy at s_next, and the start of its image. */
static int stream_start(ctl_proto_t *p)
{
    unsigned i = s_next;

    if (ctl_img_start(&s_img, s_fmt, s_width[i], s_height[i], source_row,
                      NULL) != 0)
    {
        release();
        p->xfer.kind = CTL_XFER_NONE;
        return ctl_reply_err(p, CTL_E_UNSUPPORTED, NULL);
    }
    s_active = 1;
    if (s_burst)
    {
        return ctl_reply(p, "data %zu w=%u h=%u fmt=%s field=%u",
                         ctl_img_size(&s_img), s_width[i], s_height[i],
                         ctl_img_name(s_fmt), s_stamp[i]);
    }
    return ctl_reply(p, "data %zu w=%u h=%u fmt=%s", ctl_img_size(&s_img),
                     s_width[i], s_height[i], ctl_img_name(s_fmt));
}

/* Takes the first copy at once, so a refusal is the reply. A burst goes on
 * taking one copy per field from the pump and replies when it has them all. */
static int start(ctl_proto_t *p, ctl_screen_t which, ctl_img_fmt_t fmt,
                 unsigned count, int burst)
{
    int err;

    if (p->ops->screen == NULL || p->ops->screen->begin == NULL)
    {
        return ctl_reply_err(p, CTL_E_UNSUPPORTED, NULL);
    }
    if (s_owner != NULL)
    {
        return ctl_reply_err(p, CTL_E_BUSY, NULL);
    }
    s_ops = p->ops->screen;
    s_user = p->user;
    s_which = which;
    s_fmt = fmt;
    s_burst = burst;
    s_total = count;
    s_taken = s_next = 0;
    err = capture(p, 0);
    if (err != 0)
    {
        s_total = 0;
        return ctl_reply_err(p, err, NULL);
    }
    s_taken = 1;
    s_owner = p;
    memset(&p->xfer, 0, sizeof p->xfer);
    p->xfer.kind = CTL_XFER_SHOT;
    return count == 1 ? stream_start(p) : 0;
}

/* The format and source words of a shot or burst, in any order. */
static int parse_options(int argc, char **argv, int first, ctl_screen_t *which,
                         ctl_img_fmt_t *fmt)
{
    for (int i = first; i < argc; i++)
    {
        if (ctl_streq(argv[i], "frame") || ctl_streq(argv[i], "display"))
        {
            *which = argv[i][0] == 'f' ? CTL_SCREEN_FRAME : CTL_SCREEN_DISPLAY;
        }
        else if (ctl_streq(argv[i], "ppm") || ctl_streq(argv[i], "png"))
        {
            *fmt = argv[i][1] == 'p' ? CTL_IMG_PPM : CTL_IMG_PNG;
        }
        else
        {
            return -1;
        }
    }
    return 0;
}

static int cmd_burst(ctl_proto_t *p, int argc, char **argv)
{
    ctl_screen_t which = CTL_SCREEN_FRAME;
    ctl_img_fmt_t fmt = CTL_IMG_PPM;
    uint32_t n = 0;

    if (argc < 3 || ctl_parse_dec(argv[2], &n) != 0 || n < 1 || n > BURST_MAX ||
        parse_options(argc, argv, 3, &which, &fmt) != 0)
    {
        return ctl_reply_err(p, CTL_E_ARG,
                             "screen burst N(1-16) [frame|display] [ppm|png]");
    }
    return start(p, which, fmt, n, 1);
}

static int cmd_shot(ctl_proto_t *p, int argc, char **argv)
{
    ctl_screen_t which = CTL_SCREEN_FRAME;
    ctl_img_fmt_t fmt = CTL_IMG_PPM;

    if (parse_options(argc, argv, 2, &which, &fmt) != 0)
    {
        return ctl_reply_err(p, CTL_E_ARG,
                             "screen shot [frame|display] [ppm|png]");
    }
    return start(p, which, fmt, 1, 0);
}

/* A screen of text: 80 columns by 32 rows at most. */
#define TEXT_MAX 3072

/* Drop the trailing spaces of every line; returns the new length. */
static size_t trim_lines(char *text)
{
    size_t out = 0;

    for (size_t in = 0; text[in] != '\0'; in++)
    {
        if (text[in] == '\n')
        {
            while (out > 0 && text[out - 1] == ' ')
            {
                out--;
            }
        }
        text[out++] = text[in];
    }
    while (out > 0 && text[out - 1] == ' ')
    {
        out--;
    }
    text[out] = '\0';
    return out;
}

static int cmd_text(ctl_proto_t *p)
{
    char text[TEXT_MAX];
    int err;

    if (p->ops->screen_text == NULL)
    {
        return ctl_reply_err(p, CTL_E_UNSUPPORTED, NULL);
    }
    text[0] = '\0';
    err = p->ops->screen_text(p->user, text, sizeof text);
    if (err != 0)
    {
        return ctl_reply_err(p, err, NULL);
    }
    return ctl_reply_data(p, text, trim_lines(text));
}

/* menu state | open | close | key NAME...
 * The state reply stays inside the reserve every reply may use: the title and
 * as many rows as fit, from a window round the cursor. */

#define MENU_ROWS 30
#define MENU_KEYS 8
#define MENU_TEXT 3600

static struct
{
    char text[MENU_TEXT];
    size_t len;
    int shown;
} s_menu_text;

/* Copy at most cap - 1 characters; a control character becomes a space so a
 * tab or newline cannot break the line format. */
static void clean(char *dst, size_t cap, const char *src)
{
    size_t i = 0;

    for (; src[i] != '\0' && i + 1 < cap; i++)
    {
        dst[i] = (unsigned char)src[i] < 32 ? ' ' : src[i];
    }
    dst[i] = '\0';
}

static void menu_row(void *ctx, int index, const char *flags, const char *label,
                     const char *value)
{
    char l[81];
    char v[101];
    int n;

    (void)ctx;
    clean(l, sizeof l, label);
    clean(v, sizeof v, value);
    n = bbc_snprintf(s_menu_text.text + s_menu_text.len,
                     sizeof s_menu_text.text - s_menu_text.len,
                     "%d\t%s\t%s\t%s\n", index, flags, l, v);
    if (n > 0 && s_menu_text.len + (size_t)n < sizeof s_menu_text.text)
    {
        s_menu_text.len += (size_t)n;
        s_menu_text.shown++;
    }
}

static int menu_state(ctl_proto_t *p, const ctl_menu_ops_t *m)
{
    ctl_menu_info_t info;
    int err;

    memset(&info, 0, sizeof info);
    err = m->state(p->user, &info, -1, 0, menu_row, NULL);
    if (err != 0)
    {
        return ctl_reply_err(p, err, NULL);
    }
    if (info.open == 0)
    {
        ctl_reply(p, "data 0 open=0");
        return ctl_out_put(&p->out, "\n", 1);
    }
    clean(s_menu_text.text, 49, info.title);
    s_menu_text.len = strlen(s_menu_text.text);
    s_menu_text.text[s_menu_text.len++] = '\n';
    s_menu_text.shown = 0;
    err = m->state(p->user, &info, -1, MENU_ROWS, menu_row, NULL);
    if (err != 0)
    {
        return ctl_reply_err(p, err, NULL);
    }
    ctl_reply(p, "data %zu open=1 cursor=%d rows=%d first=%d shown=%d",
              s_menu_text.len, info.cursor, info.rows, info.first,
              s_menu_text.shown);
    ctl_out_put(&p->out, s_menu_text.text, s_menu_text.len);
    return ctl_out_put(&p->out, "\n", 1);
}

static int cmd_menu(ctl_proto_t *p, int argc, char **argv)
{
    const ctl_menu_ops_t *m = p->ops->menu;
    int err = 0;

    if (m == NULL)
    {
        return ctl_reply_err(p, CTL_E_UNSUPPORTED, NULL);
    }
    if (argc == 2 && ctl_streq(argv[1], "state"))
    {
        return menu_state(p, m);
    }
    if (argc == 2 && ctl_streq(argv[1], "open"))
    {
        err = m->open(p->user);
    }
    else if (argc == 2 && ctl_streq(argv[1], "close"))
    {
        err = m->close(p->user);
    }
    else if (argc >= 3 && argc <= 2 + MENU_KEYS && ctl_streq(argv[1], "key"))
    {
        for (int i = 2; i < argc && err == 0; i++)
        {
            err = m->key(p->user, argv[i]);
        }
    }
    else
    {
        return ctl_reply_err(p, CTL_E_ARG,
                             "menu state|open|close|key NAME (up to 8)");
    }
    return err == 0 ? ctl_reply_ok(p) : ctl_reply_err(p, err, NULL);
}

static int cmd_screen(ctl_proto_t *p, int argc, char **argv)
{
    if (argc >= 2 && ctl_streq(argv[1], "shot"))
    {
        return cmd_shot(p, argc, argv);
    }
    if (argc >= 2 && ctl_streq(argv[1], "burst"))
    {
        return cmd_burst(p, argc, argv);
    }
    if (argc == 2 && ctl_streq(argv[1], "text"))
    {
        return cmd_text(p);
    }
    return ctl_reply_err(p, CTL_E_ARG, "screen shot|burst|text");
}

void ctl_screen_pump(ctl_proto_t *p)
{
    uint8_t buf[SLICE];
    size_t room = ctl_out_space(&p->out);
    size_t n;

    if (p->xfer.kind != CTL_XFER_SHOT || s_owner != p)
    {
        return;
    }
    if (s_taken < s_total)
    {
        /* One copy per field: wait out the field the last one came from. */
        if (s_ops->field != NULL && s_ops->field(s_user) == s_stamp[s_taken - 1])
        {
            return;
        }
        int err = capture(p, s_taken);

        if (err != 0)
        {
            release();
            p->xfer.kind = CTL_XFER_NONE;
            ctl_reply_err(p, err, NULL);
            return;
        }
        s_taken++;
        return;
    }
    if (room < SLICE + 8)
    {
        return;
    }
    if (!s_active)
    {
        stream_start(p);
        return;
    }
    n = ctl_img_next(&s_img, buf, SLICE);
    if (n > 0)
    {
        ctl_out_put(&p->out, buf, n);
        return;
    }
    ctl_out_put(&p->out, "\n", 1);
    s_ops->end(s_user, s_next++);
    s_active = 0;
    if (s_next == s_total)
    {
        p->xfer.kind = CTL_XFER_NONE;
        release();
    }
}

void ctl_screen_abort(ctl_proto_t *p)
{
    if (s_owner == p)
    {
        p->xfer.kind = CTL_XFER_NONE;
        release();
    }
}

const ctl_command_t ctl_screen_commands[] = {{"screen", cmd_screen, 0},
                                             {"menu", cmd_menu, 0},
                                             {NULL, NULL, 0}};
