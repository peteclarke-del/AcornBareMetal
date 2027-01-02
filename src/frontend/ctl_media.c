#include "bbc_case.h"
#include "bbc_speed.h"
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
    if (ctl_streq(argv[1], "insert") && argc >= 4 && argc <= 6)
    {
        int protect = 0;
        int boot = argc >= 5 && ctl_streq(argv[argc - 1], "boot");
        int words = argc - 4 - boot; /* ro or rw, when given */
        int err;

        if (boot && drive != 0)
        {
            return ctl_reply_err(p, CTL_E_ARG, "only drive 0 boots");
        }
        if (words > 1 || (words == 1 && !ctl_streq(argv[4], "ro") &&
                          !ctl_streq(argv[4], "rw")))
        {
            return ctl_reply_err(p, CTL_E_ARG,
                                 "disc insert DRIVE PATH [ro|rw] [boot]");
        }
        protect = words == 1 && ctl_streq(argv[4], "ro");
        if (ctl_path_check(argv[3], 0) != 0 || ctl_path_protected(argv[3]))
        {
            return ctl_reply_err(p, CTL_E_REFUSED, "path refused");
        }
        err = media(p)->disc_insert(p->user, drive, argv[3], protect, why,
                                    WHY_MAX);
        if (err == 0 && boot && drive == 0 && media(p)->boot != NULL)
        {
            err = media(p)->boot(p->user, why, WHY_MAX);
        }
        return media_done(p, err, why);
    }
    return ctl_reply_err(p, CTL_E_ARG, "disc insert|eject|protect DRIVE ...");
}

static int cmd_boot(ctl_proto_t *p, int argc, char **argv)
{
    char why[WHY_MAX] = "";

    (void)argv;
    if (argc != 1)
    {
        return ctl_reply_err(p, CTL_E_ARG, "boot");
    }
    if (media(p) == NULL || media(p)->boot == NULL)
    {
        return ctl_reply_err(p, CTL_E_UNSUPPORTED, NULL);
    }
    return media_done(p, media(p)->boot(p->user, why, WHY_MAX), why);
}

static int cmd_case(ctl_proto_t *p, int argc, char **argv)
{
    uint32_t ms = 0;
    unsigned input;
    int down;
    int err;

    if (argc < 3 || argc > 4 ||
        (!ctl_streq(argv[1], "press") && !ctl_streq(argv[1], "release")) ||
        (!ctl_streq(argv[2], "power") && !ctl_streq(argv[2], "reset")) ||
        (argc == 4 && (ctl_parse_dec(argv[3], &ms) != 0 || ms > 60000u)))
    {
        return ctl_reply_err(p, CTL_E_ARG,
                             "case press|release power|reset [MS]");
    }
    if (media(p) == NULL || media(p)->case_input == NULL)
    {
        return ctl_reply_err(p, CTL_E_UNSUPPORTED, NULL);
    }
    down = ctl_streq(argv[1], "press");
    input = ctl_streq(argv[2], "power") ? BBC_CASE_IN_POWER : BBC_CASE_IN_RESET;
    err = media(p)->case_input(p->user, input, down, (unsigned)ms);
    return err != 0 ? ctl_reply_err(p, err, NULL) : ctl_reply_ok(p);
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
    char text[2048];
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

/* Runs one of the media ops that describes the machine and replies with its
 * KEY=VALUE lines. Paths may hold spaces. */
static int reply_description(ctl_proto_t *p,
                             int (*op)(void *, ctl_describe_emit_t, void *))
{
    describe_t d;
    int err;

    if (op == NULL)
    {
        return ctl_reply_err(p, CTL_E_UNSUPPORTED, NULL);
    }
    d.len = 0;
    d.text[0] = '\0';
    err = op(p->user, describe_emit, &d);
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

static int cmd_machine(ctl_proto_t *p, int argc, char **argv)
{
    if (argc != 2 || !ctl_streq(argv[1], "info"))
    {
        return ctl_reply_err(p, CTL_E_ARG, "machine info");
    }
    return reply_description(p, media(p) != NULL ? media(p)->describe : NULL);
}

/* config get KEY | set KEY VALUE | list [PREFIX] | apply */

#define CONFIG_VALUE_MAX 260
#define CONFIG_LIST_MAX 3600

typedef struct
{
    char text[CONFIG_LIST_MAX];
    size_t len;
    const char *prefix;
} config_list_t;

static void config_list_emit(void *ctx, const char *key, const char *value)
{
    config_list_t *l = ctx;
    size_t pl = strlen(l->prefix);
    int n;

    if (strncmp(key, l->prefix, pl) != 0)
    {
        return;
    }
    n = bbc_snprintf(l->text + l->len, sizeof l->text - l->len, "%s=%s\n", key,
                     value);
    if (n > 0 && l->len + (size_t)n < sizeof l->text)
    {
        l->len += (size_t)n;
    }
}

static int cmd_config(ctl_proto_t *p, int argc, char **argv)
{
    const ctl_config_ops_t *c = p->ops->config;
    char why[WHY_MAX] = "";
    int err;

    if (argc < 2)
    {
        return ctl_reply_err(p, CTL_E_ARG, "config get|set|list|apply|save|load|defaults");
    }
    if (c == NULL)
    {
        return ctl_reply_err(p, CTL_E_UNSUPPORTED, NULL);
    }
    if (ctl_streq(argv[1], "get") && argc == 3)
    {
        char value[CONFIG_VALUE_MAX];

        err = c->get(p->user, argv[2], value, sizeof value);
        if (err != 0)
        {
            return ctl_reply_err(p, err, "no such setting");
        }
        return ctl_reply_data(p, value, strlen(value));
    }
    if (ctl_streq(argv[1], "set") && argc == 4)
    {
        err = c->set(p->user, argv[2], argv[3], why, sizeof why);
        return err == 0 ? ctl_reply_ok(p)
                        : ctl_reply_err(p, err, why[0] != '\0' ? why : NULL);
    }
    if (ctl_streq(argv[1], "apply") && argc == 2)
    {
        err = c->apply(p->user, why, sizeof why);
        return err == 0 ? ctl_reply_ok(p)
                        : ctl_reply_err(p, err, why[0] != '\0' ? why : NULL);
    }
    if (argc == 2 && (ctl_streq(argv[1], "save") || ctl_streq(argv[1], "load") ||
                      ctl_streq(argv[1], "defaults")))
    {
        int (*act)(void *, char *, size_t) =
            ctl_streq(argv[1], "save")   ? c->save
            : ctl_streq(argv[1], "load") ? c->load
                                         : c->defaults;

        if (act == NULL)
        {
            return ctl_reply_err(p, CTL_E_UNSUPPORTED, NULL);
        }
        err = act(p->user, why, sizeof why);
        return err == 0 ? ctl_reply_ok(p)
                        : ctl_reply_err(p, err, why[0] != '\0' ? why : NULL);
    }
    if (ctl_streq(argv[1], "list") && argc <= 3)
    {
        static config_list_t l;

        l.len = 0;
        l.text[0] = '\0';
        l.prefix = argc == 3 ? argv[2] : "";
        err = c->list(p->user, config_list_emit, &l);
        if (err != 0)
        {
            return ctl_reply_err(p, err, NULL);
        }
        if (l.len > 0)
        {
            l.len--; /* ctl_reply_data adds the newline */
        }
        return ctl_reply_data(p, l.text, l.len);
    }
    return ctl_reply_err(p, CTL_E_ARG, "config get KEY|set KEY VALUE|list [PREFIX]|apply|save|load|defaults");
}

/* speed: the rates in force, or set the overclock or fast forward. */
static int cmd_speed(ctl_proto_t *p, int argc, char **argv)
{
    char why[WHY_MAX] = "";
    ctl_speed_info_t info;
    char text[96];
    int value;
    int err;

    if (media(p) == NULL || media(p)->speed_get == NULL ||
        media(p)->speed_set == NULL)
    {
        return ctl_reply_err(p, CTL_E_UNSUPPORTED, NULL);
    }
    if (argc == 1)
    {
        err = media(p)->speed_get(p->user, &info);
        if (err != 0)
        {
            return ctl_reply_err(p, err, NULL);
        }
        value = bbc_snprintf(text, sizeof text,
                             "overclock=%u fastfwd=%s pct=%u", info.overclock,
                             bbc_fastfwd_name((bbc_fastfwd_t)info.fastfwd),
                             info.pct);
        return ctl_reply_data(p, text, (size_t)value);
    }
    if (argc == 3 && ctl_streq(argv[1], "overclock"))
    {
        bbc_overclock_t rate;

        if (bbc_overclock_parse(argv[2], &rate) != 0)
        {
            return ctl_reply_err(p, CTL_E_ARG, "speed overclock off|2x|4x|8x|16x|32x|64x|max");
        }
        value = (int)rate;
        err = media(p)->speed_set(p->user, CTL_SPEED_OVERCLOCK, value, why, WHY_MAX);
        return media_done(p, err, why);
    }
    if (argc == 3 && ctl_streq(argv[1], "fastfwd"))
    {
        bbc_fastfwd_t mode;

        if (bbc_fastfwd_parse(argv[2], &mode) != 0)
        {
            return ctl_reply_err(p, CTL_E_ARG, "speed fastfwd off|2x|4x|unlimited");
        }
        value = (int)mode;
        err = media(p)->speed_set(p->user, CTL_SPEED_FASTFWD, value, why, WHY_MAX);
        return media_done(p, err, why);
    }
    return ctl_reply_err(p, CTL_E_ARG,
                         "speed [overclock RATE|fastfwd MODE]");
}

typedef struct
{
    char text[2048];
    size_t len;
    size_t lost; /* lines that did not fit */
} lines_t;

#define PROBLEM_MORE_ROOM 80u

static void problem_emit(void *ctx, const char *line)
{
    lines_t *d = ctx;
    size_t room = sizeof d->text - PROBLEM_MORE_ROOM;
    size_t n = strlen(line) + 1u;

    /* Once a line is lost, later ones are too, so the list stays in order. */
    if (d->lost > 0u || d->len + n >= room)
    {
        d->lost++;
        return;
    }
    memcpy(d->text + d->len, line, n - 1u);
    d->len += n;
    d->text[d->len - 1u] = '\n';
    d->text[d->len] = '\0';
}

/* problems: one line per start-up problem, tab-separated fields. */
static int cmd_problems(ctl_proto_t *p, int argc, char **argv)
{
    lines_t d;
    int err;

    (void)argv;
    if (argc != 1)
    {
        return ctl_reply_err(p, CTL_E_ARG, "problems");
    }
    if (media(p) == NULL || media(p)->problems == NULL)
    {
        return ctl_reply_err(p, CTL_E_UNSUPPORTED, NULL);
    }
    d.len = 0;
    d.lost = 0;
    d.text[0] = '\0';
    err = media(p)->problems(p->user, problem_emit, &d);
    if (err != 0)
    {
        return ctl_reply_err(p, err, NULL);
    }
    if (d.lost > 0)
    {
        d.len += (size_t)bbc_snprintf(d.text + d.len, sizeof d.text - d.len,
                                      "warn\t\tmore\t\t0\t%u more problems not listed\n",
                                      (unsigned)d.lost);
    }
    if (d.len == 0)
    {
        return ctl_reply_ok(p);
    }
    d.len--; /* ctl_reply_data adds the newline */
    return ctl_reply_data(p, d.text, d.len);
}

const ctl_command_t ctl_media_commands[] = {{"config", cmd_config, 0},
                                            {"problems", cmd_problems, 0},
                                            {"reset", cmd_reset, 0},
                                            {"disc", cmd_disc, 0},
                                            {"boot", cmd_boot, 0},
                                            {"case", cmd_case, 0},
                                            {"tape", cmd_tape, 0},
                                            {"machine", cmd_machine, 0},
                                            {"speed", cmd_speed, 0},
                                            {NULL, NULL, 0}};
