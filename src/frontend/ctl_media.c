#include "format.h"
#include <string.h>

#include "ctl_path.h"
#include "ctl_proto.h"

/* Machine control: reset and discs. */

#define WHY_MAX 64

static int cmd_reset(ctl_proto_t *p, int argc, char **argv)
{
    static const struct
    {
        const char *name;
        ctl_reset_t kind;
    } kinds[] = {{"break", CTL_RESET_BREAK},
                 {"power", CTL_RESET_POWER},
                 {"ctrl", CTL_RESET_CTRL},
                 {"shift", CTL_RESET_SHIFT}};
    int err;

    if (argc != 2)
    {
        return ctl_reply_err(p, CTL_E_ARG, "reset break|power|ctrl|shift");
    }
    if (p->ops->media == NULL || p->ops->media->reset == NULL)
    {
        return ctl_reply_err(p, CTL_E_UNSUPPORTED, NULL);
    }
    for (size_t i = 0; i < sizeof kinds / sizeof kinds[0]; i++)
    {
        if (ctl_streq(argv[1], kinds[i].name))
        {
            err = p->ops->media->reset(p->user, kinds[i].kind);
            return err != 0 ? ctl_reply_err(p, err, NULL) : ctl_reply_ok(p);
        }
    }
    return ctl_reply_err(p, CTL_E_ARG, "reset break|power|ctrl|shift");
}

static const ctl_media_ops_t *media(ctl_proto_t *p)
{
    return p->ops->media;
}

static int media_done(ctl_proto_t *p, int err, const char *why)
{
    if (err == 0)
    {
        return ctl_reply_ok(p);
    }
    return ctl_reply_err(p, err, why[0] != '\0' ? why : NULL);
}

static int drive_arg(const char *text, int *drive)
{
    uint32_t n;

    if (ctl_parse_dec(text, &n) != 0 || n > 3u)
    {
        return -1;
    }
    *drive = (int)n;
    return 0;
}

static int cmd_disc(ctl_proto_t *p, int argc, char **argv)
{
    char why[WHY_MAX] = "";
    int drive;

    if (argc < 3 || drive_arg(argv[2], &drive) != 0)
    {
        return ctl_reply_err(p, CTL_E_ARG,
                             "disc insert|eject|protect DRIVE ...");
    }
    if (media(p) == NULL || media(p)->disc_insert == NULL)
    {
        return ctl_reply_err(p, CTL_E_UNSUPPORTED, NULL);
    }
    if (ctl_streq(argv[1], "eject") && argc == 3)
    {
        return media_done(p, media(p)->disc_eject(p->user, drive, why, WHY_MAX),
                          why);
    }
    if (ctl_streq(argv[1], "protect") && argc == 4 &&
        (ctl_streq(argv[3], "on") || ctl_streq(argv[3], "off")))
    {
        return media_done(p,
                          media(p)->disc_protect(p->user, drive,
                                                 ctl_streq(argv[3], "on"), why,
                                                 WHY_MAX),
                          why);
    }
    if (ctl_streq(argv[1], "insert") && (argc == 4 || argc == 5))
    {
        int protect = 0;

        if (argc == 5 && !ctl_streq(argv[4], "ro") && !ctl_streq(argv[4], "rw"))
        {
            return ctl_reply_err(p, CTL_E_ARG, "disc insert DRIVE PATH [ro|rw]");
        }
        protect = argc == 5 && ctl_streq(argv[4], "ro");
        if (ctl_path_check(argv[3], 0) != 0 || ctl_path_protected(argv[3]))
        {
            return ctl_reply_err(p, CTL_E_REFUSED, "path refused");
        }
        return media_done(p,
                          media(p)->disc_insert(p->user, drive, argv[3], protect,
                                                why, WHY_MAX),
                          why);
    }
    return ctl_reply_err(p, CTL_E_ARG, "disc insert|eject|protect DRIVE ...");
}

static int cmd_tape(ctl_proto_t *p, int argc, char **argv)
{
    char why[WHY_MAX] = "";
    ctl_tape_t what;
    const char *path = "";

    if (argc >= 2 && ctl_streq(argv[1], "insert") && argc == 3)
    {
        what = CTL_TAPE_INSERT;
        path = argv[2];
        if (ctl_path_check(path, 0) != 0 || ctl_path_protected(path))
        {
            return ctl_reply_err(p, CTL_E_REFUSED, "path refused");
        }
    }
    else if (argc == 2 && ctl_streq(argv[1], "eject"))
    {
        what = CTL_TAPE_EJECT;
    }
    else if (argc == 2 && ctl_streq(argv[1], "rewind"))
    {
        what = CTL_TAPE_REWIND;
    }
    else
    {
        return ctl_reply_err(p, CTL_E_ARG, "tape insert PATH|eject|rewind");
    }
    if (media(p) == NULL || media(p)->tape == NULL)
    {
        return ctl_reply_err(p, CTL_E_UNSUPPORTED, NULL);
    }
    return media_done(p, media(p)->tape(p->user, what, path, why, WHY_MAX), why);
}

typedef struct
{
    char text[1024];
    size_t len;
} describe_t;

static void describe_emit(void *ctx, const char *key, const char *value)
{
    describe_t *d = ctx;
    int n = bbc_snprintf(d->text + d->len, sizeof d->text - d->len, "%s=%s\n", key,
                     value);

    if (n > 0 && d->len + (size_t)n < sizeof d->text)
    {
        d->len += (size_t)n;
    }
}

/* machine info: one KEY=VALUE per line. Paths may hold spaces. */
static int cmd_machine(ctl_proto_t *p, int argc, char **argv)
{
    describe_t d;
    int err;

    if (argc != 2 || !ctl_streq(argv[1], "info"))
    {
        return ctl_reply_err(p, CTL_E_ARG, "machine info");
    }
    if (media(p) == NULL || media(p)->describe == NULL)
    {
        return ctl_reply_err(p, CTL_E_UNSUPPORTED, NULL);
    }
    d.len = 0;
    d.text[0] = '\0';
    err = media(p)->describe(p->user, describe_emit, &d);
    if (err != 0)
    {
        return ctl_reply_err(p, err, NULL);
    }
    if (d.len > 0)
    {
        d.len--; /* ctl_reply_data adds the newline */
    }
    return ctl_reply_data(p, d.text, d.len);
}

const ctl_command_t ctl_media_commands[] = {{"reset", cmd_reset, 0},
                                            {"disc", cmd_disc, 0},
                                            {"tape", cmd_tape, 0},
                                            {"machine", cmd_machine, 0},
                                            {NULL, NULL, 0}};
