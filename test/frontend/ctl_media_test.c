#include "ctl_talk.h"

#include "bbc_speed.h"

/* The reset, disc, tape, boot, speed, config, machine and problems commands
 * over mock ops. */

#define PREFIX(p, text, pre) (strncmp(ctl_talk((p), (text)), (pre), strlen(pre)) == 0)
#define EXACT(p, text, want) (strcmp(ctl_talk((p), (text)), (want)) == 0)

static ctl_reset_t reset_kind = (ctl_reset_t)-1;
static int reset_err;
static int disc_drive = -1, disc_protect_seen = -1, disc_prot_on = -1;
static char disc_path[64];
static int disc_err;
static const char *disc_why = "";
static int boots;
static int boot_err;
static ctl_tape_t tape_what = (ctl_tape_t)-1;
static char tape_path[64];
static int speed_err;
static ctl_speed_t speed_which = (ctl_speed_t)-1;
static int speed_value = -1;
static int problem_count = 2;
static char cfg_set_key[32], cfg_set_val[32];
static int cfg_apply_err;

static int m_reset(void *u, ctl_reset_t k)
{
    (void)u;
    reset_kind = k;
    return reset_err;
}

static void why_text(char *why, size_t cap, const char *text)
{
    snprintf(why, cap, "%s", text);
}

static int m_insert(void *u, int drive, const char *path, int protect,
                    char *why, size_t cap)
{
    (void)u;
    disc_drive = drive;
    disc_protect_seen = protect;
    snprintf(disc_path, sizeof disc_path, "%s", path);
    why_text(why, cap, disc_why);
    return disc_err;
}

static int m_eject(void *u, int drive, char *why, size_t cap)
{
    (void)u;
    disc_drive = drive;
    disc_path[0] = '\0';
    why_text(why, cap, disc_why);
    return disc_err;
}

static int m_protect(void *u, int drive, int on, char *why, size_t cap)
{
    (void)u;
    disc_drive = drive;
    disc_prot_on = on;
    why_text(why, cap, disc_why);
    return disc_err;
}

static int m_tape(void *u, ctl_tape_t what, const char *path, char *why,
                  size_t cap)
{
    (void)u;
    (void)why;
    (void)cap;
    tape_what = what;
    snprintf(tape_path, sizeof tape_path, "%s", path);
    return 0;
}

static int m_describe(void *u, ctl_describe_emit_t emit, void *ctx)
{
    (void)u;
    emit(ctx, "machine", "modelb");
    emit(ctx, "drive0", "a b.ssd");
    return 0;
}

static int m_speed_get(void *u, ctl_speed_info_t *out)
{
    (void)u;
    out->overclock = 2;
    out->fastfwd = BBC_FASTFWD_4X;
    out->pct = 100;
    return speed_err;
}

static int m_speed_set(void *u, ctl_speed_t what, int value, char *why,
                       size_t cap)
{
    (void)u;
    speed_which = what;
    speed_value = value;
    if (speed_err != 0)
    {
        why_text(why, cap, "cannot hold 8x");
    }
    return speed_err;
}

static int m_problems(void *u, ctl_problem_emit_t emit, void *ctx)
{
    (void)u;
    for (int i = 0; i < problem_count; i++)
    {
        emit(ctx, "warn\tsrc\tcode\tfile\t1\ttext");
    }
    return 0;
}

static int m_boot(void *u, char *why, size_t cap)
{
    (void)u;
    boots++;
    if (boot_err != 0)
    {
        why_text(why, cap, "no disc in drive 0");
    }
    return boot_err;
}

static const ctl_media_ops_t media = {
    .reset = m_reset,
    .disc_insert = m_insert,
    .disc_eject = m_eject,
    .disc_protect = m_protect,
    .tape = m_tape,
    .describe = m_describe,
    .speed_get = m_speed_get,
    .speed_set = m_speed_set,
    .problems = m_problems,
    .boot = m_boot,
};

static int c_get(void *u, const char *key, char *out, size_t cap)
{
    (void)u;
    if (strcmp(key, "machine") != 0)
    {
        return CTL_E_NOT_FOUND;
    }
    snprintf(out, cap, "modelb");
    return 0;
}

static int c_set(void *u, const char *key, const char *value, char *why,
                 size_t cap)
{
    (void)u;
    snprintf(cfg_set_key, sizeof cfg_set_key, "%s", key);
    snprintf(cfg_set_val, sizeof cfg_set_val, "%s", value);
    if (strcmp(value, "bad") == 0)
    {
        why_text(why, cap, "not a machine");
        return CTL_E_ARG;
    }
    return 0;
}

static int c_apply(void *u, char *why, size_t cap)
{
    (void)u;
    if (cfg_apply_err != 0)
    {
        why_text(why, cap, "ROM missing");
    }
    return cfg_apply_err;
}

static int c_list(void *u, ctl_describe_emit_t emit, void *ctx)
{
    (void)u;
    emit(ctx, "machine", "modelb");
    emit(ctx, "drive.0", "x.ssd");
    emit(ctx, "drive.1", "y.ssd");
    return 0;
}

static int cfg_saves, cfg_loads, cfg_defaults;

static int c_save(void *u, char *why, size_t cap)
{
    (void)u;
    (void)why;
    (void)cap;
    cfg_saves++;
    return 0;
}

static int c_load(void *u, char *why, size_t cap)
{
    (void)u;
    cfg_loads++;
    if (cfg_loads > 1)
    {
        why_text(why, cap, "no saved settings on the card");
        return CTL_E_REFUSED;
    }
    return 0;
}

static int c_defaults(void *u, char *why, size_t cap)
{
    (void)u;
    (void)why;
    (void)cap;
    cfg_defaults++;
    return 0;
}

static const ctl_config_ops_t cfg = {c_get, c_set, c_apply, c_list,
                                     c_save, c_load, c_defaults};
static const ctl_config_ops_t cfg_old = {.get = c_get, .set = c_set,
                                         .apply = c_apply, .list = c_list};

static ctl_ops_t ops = {.media = &media, .config = &cfg};
static ctl_ops_t bare;

static void test_reset(void)
{
    ctl_proto_t p;

    ctl_proto_init(&p, &ops, NULL, 0, NULL);
    CHECK(EXACT(&p, "reset power\n", "ok\n") && reset_kind == CTL_RESET_POWER);
    CHECK(EXACT(&p, "reset break\n", "ok\n") && reset_kind == CTL_RESET_BREAK);
    CHECK(EXACT(&p, "reset ctrl\n", "ok\n") && reset_kind == CTL_RESET_CTRL);
    CHECK(EXACT(&p, "reset shift\n", "ok\n") && reset_kind == CTL_RESET_SHIFT);
    CHECK(PREFIX(&p, "reset hard\n", "err 2 reset"));
    CHECK(PREFIX(&p, "reset\n", "err 2 reset"));
    reset_err = CTL_E_BUSY;
    CHECK(PREFIX(&p, "reset break\n", "err 6"));
    reset_err = 0;
    ctl_proto_init(&p, &bare, NULL, 0, NULL);
    CHECK(PREFIX(&p, "reset break\n", "err 13"));
}

static void test_disc(void)
{
    ctl_proto_t p;

    ctl_proto_init(&p, &ops, NULL, 0, NULL);
    CHECK(EXACT(&p, "disc insert 1 games.ssd\n", "ok\n"));
    CHECK(disc_drive == 1 && strcmp(disc_path, "games.ssd") == 0 &&
          disc_protect_seen == 0);
    CHECK(EXACT(&p, "disc insert 0 a.ssd ro\n", "ok\n") && disc_protect_seen == 1);
    CHECK(EXACT(&p, "disc insert 0 a.ssd rw\n", "ok\n") && disc_protect_seen == 0);
    boots = 0;
    CHECK(EXACT(&p, "disc insert 0 a.ssd boot\n", "ok\n") && boots == 1);
    CHECK(EXACT(&p, "disc insert 0 a.ssd ro boot\n", "ok\n") && boots == 2);
    CHECK(PREFIX(&p, "disc insert 1 a.ssd boot\n", "err 2 only drive 0 boots"));
    CHECK(PREFIX(&p, "disc insert 0 a.ssd maybe\n", "err 2 disc insert"));
    CHECK(PREFIX(&p, "disc insert 0 a.ssd ro rw boot\n", "err 2 disc insert"));
    CHECK(PREFIX(&p, "disc insert 4 a.ssd\n", "err 2 disc"));
    CHECK(PREFIX(&p, "disc insert x a.ssd\n", "err 2 disc"));
    CHECK(PREFIX(&p, "disc insert 0\n", "err 2 disc"));
    CHECK(PREFIX(&p, "disc insert 0 config\n", "err 10 path refused"));
    CHECK(PREFIX(&p, "disc insert 0 ../x.ssd\n", "err 10 path refused"));
    CHECK(PREFIX(&p, "disc spin 0\n", "err 2 disc"));
    disc_err = CTL_E_REFUSED;
    disc_why = "unreadable format";
    CHECK(PREFIX(&p, "disc insert 0 a.ssd boot\n", "err 10 unreadable format"));
    CHECK(PREFIX(&p, "disc eject 2\n", "err 10 unreadable format"));
    disc_err = CTL_E_NOT_FOUND;
    disc_why = "";
    CHECK(PREFIX(&p, "disc eject 2\n", "err 7"));
    disc_err = 0;
    CHECK(EXACT(&p, "disc eject 2\n", "ok\n") && disc_drive == 2);
    CHECK(PREFIX(&p, "disc eject 2 3\n", "err 2 disc"));
    CHECK(EXACT(&p, "disc protect 3 on\n", "ok\n") && disc_drive == 3 &&
          disc_prot_on == 1);
    CHECK(EXACT(&p, "disc protect 3 off\n", "ok\n") && disc_prot_on == 0);
    CHECK(PREFIX(&p, "disc protect 3 maybe\n", "err 2 disc"));
    boot_err = CTL_E_REFUSED;
    CHECK(PREFIX(&p, "disc insert 0 a.ssd boot\n", "err 10 no disc in drive 0"));
    boot_err = 0;
    ctl_proto_init(&p, &bare, NULL, 0, NULL);
    CHECK(PREFIX(&p, "disc eject 0\n", "err 13"));
}

static void test_boot_tape(void)
{
    ctl_proto_t p;

    ctl_proto_init(&p, &ops, NULL, 0, NULL);
    boots = 0;
    CHECK(EXACT(&p, "boot\n", "ok\n") && boots == 1);
    CHECK(PREFIX(&p, "boot now\n", "err 2 boot"));
    boot_err = CTL_E_REFUSED;
    CHECK(PREFIX(&p, "boot\n", "err 10 no disc in drive 0"));
    boot_err = 0;

    CHECK(EXACT(&p, "tape insert games.uef\n", "ok\n") &&
          tape_what == CTL_TAPE_INSERT && strcmp(tape_path, "games.uef") == 0);
    CHECK(EXACT(&p, "tape eject\n", "ok\n") && tape_what == CTL_TAPE_EJECT);
    CHECK(EXACT(&p, "tape rewind\n", "ok\n") && tape_what == CTL_TAPE_REWIND);
    CHECK(PREFIX(&p, "tape insert\n", "err 2 tape"));
    CHECK(PREFIX(&p, "tape play\n", "err 2 tape"));
    CHECK(PREFIX(&p, "tape insert config\n", "err 10 path refused"));
    ctl_proto_init(&p, &bare, NULL, 0, NULL);
    CHECK(PREFIX(&p, "tape eject\n", "err 13"));
    CHECK(PREFIX(&p, "boot\n", "err 13"));
}

static void test_speed(void)
{
    ctl_proto_t p;

    ctl_proto_init(&p, &ops, NULL, 0, NULL);
    CHECK(EXACT(&p, "speed\n", "data 30\noverclock=2 fastfwd=4x pct=100\n"));
    CHECK(EXACT(&p, "speed overclock 4x\n", "ok\n") &&
          speed_which == CTL_SPEED_OVERCLOCK &&
          speed_value == (int)BBC_OVERCLOCK_4X);
    CHECK(EXACT(&p, "speed fastfwd unlimited\n", "ok\n") &&
          speed_which == CTL_SPEED_FASTFWD &&
          speed_value == (int)BBC_FASTFWD_UNLIMITED);
    CHECK(PREFIX(&p, "speed overclock 3x\n", "err 2 speed overclock"));
    CHECK(PREFIX(&p, "speed fastfwd fast\n", "err 2 speed fastfwd"));
    CHECK(PREFIX(&p, "speed turbo\n", "err 2 speed"));
    speed_err = CTL_E_REFUSED;
    CHECK(PREFIX(&p, "speed overclock 8x\n", "err 10 cannot hold 8x"));
    CHECK(PREFIX(&p, "speed fastfwd 2x\n", "err 10 cannot hold 8x"));
    CHECK(PREFIX(&p, "speed\n", "err 10"));
    speed_err = 0;
    ctl_proto_init(&p, &bare, NULL, 0, NULL);
    CHECK(PREFIX(&p, "speed\n", "err 13"));
}

static void test_config_machine_problems(void)
{
    ctl_proto_t p;

    ctl_proto_init(&p, &ops, NULL, 0, NULL);
    CHECK(EXACT(&p, "config get machine\n", "data 6\nmodelb\n"));
    CHECK(PREFIX(&p, "config get nothing\n", "err 7 no such setting"));
    CHECK(EXACT(&p, "config set machine b+\n", "ok\n") &&
          strcmp(cfg_set_key, "machine") == 0 && strcmp(cfg_set_val, "b+") == 0);
    CHECK(PREFIX(&p, "config set machine bad\n", "err 2 not a machine"));
    CHECK(EXACT(&p, "config apply\n", "ok\n"));
    cfg_apply_err = CTL_E_REFUSED;
    CHECK(PREFIX(&p, "config apply\n", "err 10 ROM missing"));
    cfg_apply_err = 0;
    CHECK(EXACT(&p, "config list\n",
                "data 42\nmachine=modelb\ndrive.0=x.ssd\ndrive.1=y.ssd\n"));
    CHECK(EXACT(&p, "config list drive.\n",
                "data 27\ndrive.0=x.ssd\ndrive.1=y.ssd\n"));
    CHECK(EXACT(&p, "config list zzz\n", "data 0\n\n"));
    CHECK(EXACT(&p, "config save\n", "ok\n") && cfg_saves == 1);
    CHECK(EXACT(&p, "config load\n", "ok\n") && cfg_loads == 1);
    CHECK(PREFIX(&p, "config load\n", "err 10 no saved settings"));
    CHECK(EXACT(&p, "config defaults\n", "ok\n") && cfg_defaults == 1);
    CHECK(PREFIX(&p, "config save now\n", "err 2 config"));
    {
        ctl_ops_t old = {.media = &media, .config = &cfg_old};
        ctl_proto_t q;

        ctl_proto_init(&q, &old, NULL, 0, NULL);
        CHECK(PREFIX(&q, "config save\n", "err "));
        CHECK(cfg_saves == 1);
    }
    CHECK(PREFIX(&p, "config\n", "err 2 config"));
    CHECK(PREFIX(&p, "config get\n", "err 2 config"));
    CHECK(PREFIX(&p, "config set a\n", "err 2 config"));
    CHECK(PREFIX(&p, "config list a b\n", "err 2 config"));
    CHECK(PREFIX(&p, "config zap\n", "err 2 config"));

    CHECK(EXACT(&p, "machine info\n",
                "data 29\nmachine=modelb\ndrive0=a b.ssd\n"));
    CHECK(PREFIX(&p, "machine\n", "err 2 machine info"));
    CHECK(PREFIX(&p, "machine list\n", "err 2 machine info"));

    problem_count = 2;
    CHECK(strstr(ctl_talk(&p, "problems\n"), "warn\tsrc\tcode\tfile\t1\ttext\nwarn") != NULL);
    problem_count = 0;
    CHECK(EXACT(&p, "problems\n", "ok\n"));
    problem_count = 100;
    CHECK(strstr(ctl_talk(&p, "problems\n"), "more problems not listed") != NULL);
    problem_count = 2;
    CHECK(PREFIX(&p, "problems now\n", "err 2 problems"));

    ctl_proto_init(&p, &bare, NULL, 0, NULL);
    CHECK(PREFIX(&p, "config get machine\n", "err 13"));
    CHECK(PREFIX(&p, "config\n", "err 2"));
    CHECK(PREFIX(&p, "problems\n", "err 13"));
    CHECK(PREFIX(&p, "machine info\n", "err 13"));
}

int main(void)
{
    test_reset();
    test_disc();
    test_boot_tape();
    test_speed();
    test_config_machine_problems();
    if (failures != 0)
    {
        printf("%d failures\n", failures);
        return 1;
    }
    printf("ctl media tests passed\n");
    return 0;
}
