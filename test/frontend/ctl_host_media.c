#include "ctl_host_media.h"
#include "bbc_idle.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "bbc_case.h"
#include "bbc_config.h"
#include "ctl_host_card.h"
#include "ctl_proto.h"
#include "ctl_session.h"
#include "inflate.h"
#include "tape_csw.h"
#include "tape_uef.h"
#include "tape_wav.h"

typedef struct
{
    uint8_t *data;
    size_t size;
    int sides;
    int protect;
    bbc_disc_layout_t layout;
    char path[CTL_PATH_MAX_TEXT + 1];
} drive_t;

static drive_t drives[2];
static char tape_path[CTL_PATH_MAX_TEXT + 1];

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
    d.protect = protect;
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
    d->protect = on;
    acorn_machine_eject_disc(((ctl_session_t *)user)->machine, drive);
    return acorn_machine_insert_disc(((ctl_session_t *)user)->machine, drive,
                                     d->data, d->size, d->sides, d->layout, !on) == 0
               ? 0
               : CTL_E_UNSUPPORTED;
}

static int tape_known(const uint8_t *data, size_t size)
{
    return inflate_is_gzip(data, size) || tape_uef_check(data, size) ||
           tape_csw_check(data, size) || tape_wav_check(data, size) ||
           (size >= 20 && memcmp(data, "BBC-CASSETTE-CAPTURE", 20) == 0);
}

static int op_tape(void *user, ctl_tape_t what, const char *path, char *why,
                   size_t cap)
{
    static const uint8_t none[1] = {0};
    ctl_session_t *s = user;
    ctl_dirent_t st;
    uint8_t *file = NULL;
    int err = 0;

    if (s->machine == NULL)
    {
        return CTL_E_NO_MACHINE;
    }
    if (what == CTL_TAPE_REWIND)
    {
        path = tape_path;
    }
    if (what == CTL_TAPE_EJECT || path[0] == '\0')
    {
        acorn_machine_load_tape(s->machine, none, 0, NULL, 0);
        tape_path[0] = '\0';
        return 0;
    }
    err = ctl_host_card.stat(NULL, path, &st);
    if (err != 0)
    {
        return err;
    }
    file = malloc(st.size ? st.size : 1);
    if (file == NULL ||
        ctl_host_card.read(NULL, path, 0, file, st.size) != (int)st.size ||
        !tape_known(file, st.size) ||
        acorn_machine_load_tape(s->machine, file, st.size, why, cap) != 0)
    {
        if (why[0] == '\0')
        {
            snprintf(why, cap, "not a tape");
        }
        err = CTL_E_ARG;
    }
    else if (path != tape_path)
    {
        snprintf(tape_path, sizeof tape_path, "%s", path);
    }
    free(file);
    return err;
}

static int case_shutdown;

static int op_describe(void *user, ctl_describe_emit_t emit, void *ctx)
{
    ctl_session_t *s = user;
    char key[16];

    if (s->machine == NULL)
    {
        return CTL_E_NO_MACHINE;
    }
    emit(ctx, "machine", s->machine_name);
    emit(ctx, "drives", "2");
    for (int i = 0; i < 2; i++)
    {
        snprintf(key, sizeof key, "disc%d", i);
        emit(ctx, key, drives[i].path);
        snprintf(key, sizeof key, "protect%d", i);
        emit(ctx, key, drives[i].data != NULL && drives[i].protect ? "1" : "0");
    }
    emit(ctx, "tape", tape_path);
    emit(ctx, "case", "retroflag");
    emit(ctx, "case_shutdown", case_shutdown ? "1" : "0");
    emit(ctx, "clock_source", bbc_clock_source_name(bbc_clock_source(s->clock)));
    return 0;
}

/* The host has no cores or sensors: the figures are synthetic, the histories
 * 12 samples long. */
static int op_health(void *user, ctl_describe_emit_t emit, void *ctx)
{
    bbc_history_t temp;
    bbc_history_t clock;
    bbc_history_t idle;
    char text[BBC_HISTORY_SLOTS * 6];

    (void)user;
    bbc_history_init(&temp);
    bbc_history_init(&clock);
    bbc_history_init(&idle);
    for (unsigned i = 0; i < 12; i++)
    {
        bbc_history_push(&temp, 60 + i);
        bbc_history_push(&clock, i % 2 ? 600 : 1500);
        bbc_history_push(&idle, 70);
    }
    emit(ctx, "core_idle", "0,0,0,0");
    emit(ctx, "core_wakes", "0,0,0,0");
    bbc_history_format(&temp, text, sizeof text);
    emit(ctx, "temp_history", text);
    bbc_history_format(&clock, text, sizeof text);
    emit(ctx, "clock_history", text);
    bbc_history_format(&idle, text, sizeof text);
    emit(ctx, "idle_history", text);
    return 0;
}

static int op_boot(void *user, char *why, size_t cap)
{
    ctl_session_t *s = user;
    int code;

    if (s->machine == NULL)
    {
        return CTL_E_NO_MACHINE;
    }
    code = acorn_machine_boot(s->machine);
    if (code != 0)
    {
        snprintf(why, cap, "%s", acorn_boot_reason(code));
        return CTL_E_REFUSED;
    }
    return 0;
}

/* The host has no pins: a RetroFlag case is simulated, with the clock moving
 * only as the command says. */
static bbc_case_settings_t case_settings;
static bbc_case_sim_t case_sim;
static int case_ready;

static int op_case_input(void *user, unsigned input, int down, unsigned ms)
{
    bbc_case_action_t acts[4];
    int n;

    if (!case_ready)
    {
        bbc_case_preset_fill(BBC_CASE_RETROFLAG, &case_settings);
        bbc_case_sim_init(&case_sim, &case_settings);
        case_ready = 1;
    }
    n = bbc_case_sim_input(&case_sim, &case_settings, input, down, ms, acts, 4);
    for (int i = 0; i < n; i++)
    {
        if (acts[i] == BBC_CASE_ACT_BREAK_UP)
        {
            (void)ctl_session_reset(user, CTL_RESET_BREAK);
        }
        else if (acts[i] == BBC_CASE_ACT_POWER_ON_RESET)
        {
            (void)ctl_session_reset(user, CTL_RESET_POWER);
        }
        else if (acts[i] == BBC_CASE_ACT_SHUTDOWN)
        {
            case_shutdown = 1;
        }
    }
    return 0;
}

const ctl_media_ops_t ctl_host_media = {.reset = op_reset,
                                        .disc_insert = op_insert,
                                        .disc_eject = op_eject,
                                        .disc_protect = op_protect,
                                        .tape = op_tape,
                                        .describe = op_describe,
                                        .health = op_health,
                                        .boot = op_boot,
                                        .case_input = op_case_input};
