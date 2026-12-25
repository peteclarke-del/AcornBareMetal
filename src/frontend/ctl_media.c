#include "ctl_proto.h"

/* Machine control: reset. */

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

const ctl_command_t ctl_media_commands[] = {{"reset", cmd_reset, 0},
                                            {NULL, NULL, 0}};
