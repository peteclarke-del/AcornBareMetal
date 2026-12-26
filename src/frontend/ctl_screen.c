#include <string.h>

#include "ctl_img.h"
#include "ctl_proto.h"

/* Screen capture: `screen shot [frame|display] [ppm|png]`. The reply is
 * `data N w=W h=H fmt=F` and the image follows a slice per pump, so the
 * output buffer never holds more than a few KB and the machine is never
 * waited for. One capture is held at a time. */

#define SLICE 4096

static ctl_img_t s_img;
static const ctl_proto_t *s_owner;
static const ctl_screen_ops_t *s_ops;
static void *s_user;

static void source_row(void *ctx, unsigned y, uint8_t *rgb)
{
    (void)ctx;
    s_ops->row(s_user, y, rgb);
}

static void release(void)
{
    if (s_owner != NULL)
    {
        s_ops->end(s_user);
        s_owner = NULL;
    }
}

static int cmd_shot(ctl_proto_t *p, int argc, char **argv)
{
    ctl_screen_t which = CTL_SCREEN_FRAME;
    ctl_img_fmt_t fmt = CTL_IMG_PPM;
    unsigned w;
    unsigned h;
    int err;

    for (int i = 2; i < argc; i++)
    {
        if (ctl_streq(argv[i], "frame") || ctl_streq(argv[i], "display"))
        {
            which = argv[i][0] == 'f' ? CTL_SCREEN_FRAME : CTL_SCREEN_DISPLAY;
        }
        else if (ctl_streq(argv[i], "ppm") || ctl_streq(argv[i], "png"))
        {
            fmt = argv[i][1] == 'p' ? CTL_IMG_PPM : CTL_IMG_PNG;
        }
        else
        {
            return ctl_reply_err(p, CTL_E_ARG,
                                 "screen shot [frame|display] [ppm|png]");
        }
    }
    if (p->ops->screen == NULL || p->ops->screen->begin == NULL)
    {
        return ctl_reply_err(p, CTL_E_UNSUPPORTED, NULL);
    }
    if (s_owner != NULL)
    {
        return ctl_reply_err(p, CTL_E_BUSY, NULL);
    }
    err = p->ops->screen->begin(p->user, which, &w, &h);
    if (err != 0)
    {
        return ctl_reply_err(p, err, NULL);
    }
    s_ops = p->ops->screen;
    s_user = p->user;
    if (ctl_img_start(&s_img, fmt, w, h, source_row, NULL) != 0)
    {
        s_ops->end(s_user);
        return ctl_reply_err(p, CTL_E_UNSUPPORTED, NULL);
    }
    s_owner = p;
    memset(&p->xfer, 0, sizeof p->xfer);
    p->xfer.kind = CTL_XFER_SHOT;
    return ctl_reply(p, "data %zu w=%u h=%u fmt=%s", ctl_img_size(&s_img), w, h,
                     ctl_img_name(fmt));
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

static int cmd_screen(ctl_proto_t *p, int argc, char **argv)
{
    if (argc >= 2 && ctl_streq(argv[1], "shot"))
    {
        return cmd_shot(p, argc, argv);
    }
    if (argc == 2 && ctl_streq(argv[1], "text"))
    {
        return cmd_text(p);
    }
    return ctl_reply_err(p, CTL_E_ARG, "screen shot|text");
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
    if (room < SLICE + 8)
    {
        return;
    }
    n = ctl_img_next(&s_img, buf, SLICE);
    if (n > 0)
    {
        ctl_out_put(&p->out, buf, n);
        return;
    }
    ctl_out_put(&p->out, "\n", 1);
    p->xfer.kind = CTL_XFER_NONE;
    release();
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
                                             {NULL, NULL, 0}};
