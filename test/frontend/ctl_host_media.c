#include "ctl_host_media.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "bbc_config.h"
#include "ctl_host_card.h"
#include "ctl_proto.h"
#include "ctl_session.h"

typedef struct
{
    uint8_t *data;
    size_t size;
    int sides;
    bbc_disc_layout_t layout;
    char path[CTL_PATH_MAX_TEXT + 1];
} drive_t;

static drive_t drives[2];

static int op_reset(void *user, ctl_reset_t kind)
{
    return ctl_session_reset(user, kind);
}

static int check(ctl_session_t *s, int drive, char *why, size_t cap)
{
    if (s->machine == NULL)
    {
        return CTL_E_NO_MACHINE;
    }
    if (drive < 0 || drive >= 2)
    {
        snprintf(why, cap, "no drive %d", drive);
        return CTL_E_ARG;
    }
    return 0;
}

static void empty(ctl_session_t *s, int drive)
{
    acorn_machine_eject_disc(s->machine, drive);
    free(drives[drive].data);
    memset(&drives[drive], 0, sizeof drives[drive]);
}

static int op_insert(void *user, int drive, const char *path, int protect,
                     char *why, size_t cap)
{
    ctl_session_t *s = user;
    drive_t d;
    ctl_dirent_t st;
    size_t full;
    int err = check(s, drive, why, cap);

    if (err != 0)
    {
        return err;
    }
    for (int other = 0; other < 2; other++)
    {
        if (other != drive && strcmp(drives[other].path, path) == 0)
        {
            snprintf(why, cap, "already in drive %d", other);
            return CTL_E_BUSY;
        }
    }
    memset(&d, 0, sizeof d);
    if (bbc_config_disc_kind(path, &d.layout, &d.sides) != 0)
    {
        snprintf(why, cap, "not a disc image");
        return CTL_E_ARG;
    }
    err = ctl_host_card.stat(NULL, path, &st);
    if (err != 0)
    {
        return err;
    }
    full = bbc_config_disc_size(d.layout, d.sides);
    d.size = st.size > full ? st.size : full;
    d.data = calloc(1, d.size);
    if (d.data == NULL ||
        ctl_host_card.read(NULL, path, 0, d.data, st.size) != (int)st.size)
    {
        free(d.data);
        return CTL_E_CARD;
    }
    empty(s, drive);
    if (acorn_machine_insert_disc(s->machine, drive, d.data, d.size, d.sides,
                                  d.layout, !protect) != 0)
    {
        free(d.data);
        snprintf(why, cap, "this machine cannot read that disc");
        return CTL_E_UNSUPPORTED;
    }
    snprintf(d.path, sizeof d.path, "%s", path);
    drives[drive] = d;
    return 0;
}

static int op_eject(void *user, int drive, char *why, size_t cap)
{
    int err = check(user, drive, why, cap);

    if (err == 0)
    {
        empty(user, drive);
    }
    return err;
}

static int op_protect(void *user, int drive, int on, char *why, size_t cap)
{
    drive_t *d;
    int err = check(user, drive, why, cap);

    if (err != 0)
    {
        return err;
    }
    d = &drives[drive];
    if (d->data == NULL)
    {
        snprintf(why, cap, "drive %d is empty", drive);
        return CTL_E_NOT_FOUND;
    }
    acorn_machine_eject_disc(((ctl_session_t *)user)->machine, drive);
    return acorn_machine_insert_disc(((ctl_session_t *)user)->machine, drive,
                                     d->data, d->size, d->sides, d->layout, !on) == 0
               ? 0
               : CTL_E_UNSUPPORTED;
}

const ctl_media_ops_t ctl_host_media = {op_reset, op_insert, op_eject,
                                        op_protect};
