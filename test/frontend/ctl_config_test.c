#include "ctl_config.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Reading, writing and listing settings by key. */

static int failures;

#define CHECK(cond)                                                     \
    do                                                                  \
    {                                                                   \
        if (!(cond))                                                    \
        {                                                               \
            printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);      \
            failures++;                                                 \
        }                                                               \
    } while (0)

static bbc_config_t cfg;
static char why[96];
static bbc_menu_action_t action;
static int drive;

static int set(const char *key, const char *value)
{
    action = BBC_MENU_RESUME;
    drive = -1;
    return ctl_config_set(&cfg, key, value, &action, &drive, why, sizeof why);
}

static const char *get(const char *key)
{
    static char out[BBC_CONFIG_PATH_MAX];

    memset(out, 'x', sizeof out);
    return ctl_config_get(&cfg, key, out, sizeof out) == 0 ? out : NULL;
}

/* A key outside the offered set is refused whatever its value, and the
 * configuration stays as it was. */
static void test_keys_not_offered(void)
{
    static const char *const bad[] = {
        "control_password", "wifi_ssid", "hostname", "cpu_clock", "nosuch", "",
        ".tube", "modelb.", "nosuch.tube", "notice.", "modelb",
        "averyveryverylongmodelname.tube"};
    char out[16];

    bbc_config_defaults(&cfg);
    for (size_t i = 0; i < sizeof bad / sizeof bad[0]; i++)
    {
        CHECK(set(bad[i], "on") == -1);
        CHECK(ctl_config_get(&cfg, bad[i], out, sizeof out) == -1);
    }
}

static void test_globals(void)
{
    bbc_config_defaults(&cfg);

    CHECK(set("fps", "on") == 0 && action == BBC_MENU_FPS);
    CHECK(strcmp(get("fps"), "on") == 0);
    CHECK(set("fps", "off") == 0);
    CHECK(strcmp(get("fps"), "off") == 0);

    CHECK(set("picture", "whole") == 0 && action == BBC_MENU_PICTURE);
    CHECK(strcmp(get("picture"), "whole") == 0);
    CHECK(set("picture", "4:3") == 0);
    CHECK(strcmp(get("picture"), "4:3") == 0);

    /* The board override: empty while the board is detected. */
    CHECK(strcmp(get("host"), "") == 0);
    CHECK(set("host", "pi4") == 0 && action == BBC_MENU_PICTURE);
    CHECK(cfg.host == BBC_HOST_PI4 && strcmp(get("host"), "pi4") == 0);
    CHECK(set("host", "pi9") == -2 && cfg.host == BBC_HOST_PI4);
    CHECK(set("host", "detected") == 0 && cfg.host == BBC_HOST_UNKNOWN);
    CHECK(strcmp(get("host"), "") == 0);

    CHECK(set("display_type", "rgb_strong") == 0 && action == BBC_MENU_DISPLAY);
    CHECK(strcmp(get("display_type"), "rgb_strong") == 0);
    CHECK(set("statusbar", "activity") == 0 && action == BBC_MENU_STATUSBAR);
    CHECK(strcmp(get("statusbar"), "activity") == 0);

    CHECK(set("tape", "tapes/game.uef") == 0 && action == BBC_MENU_TAPE);
    CHECK(strcmp(get("tape"), "tapes/game.uef") == 0);

    /* Drives report which one changed; the other settings that wait for
     * Apply report no action. */
    CHECK(set("drive0", "discs/a.ssd") == 0 && action == BBC_MENU_DRIVE &&
          drive == 0);
    CHECK(set("drive1", "discs/b.ssd") == 0 && action == BBC_MENU_DRIVE &&
          drive == 1);
    CHECK(set("drive1_protect", "yes") == 0 && action == BBC_MENU_DRIVE &&
          drive == 1);
    CHECK(strcmp(get("drive0"), "discs/a.ssd") == 0);
    CHECK(set("mmb", "cards/beeb.mmb") == 0 && action == BBC_MENU_NONE &&
          drive == 0);
    CHECK(set("autoboot", "1") == 0 && action == BBC_MENU_NONE);
    CHECK(set("autoboot", "maybe") == -2);
    CHECK(set("rom_folder", "roms2") == 0 && action == BBC_MENU_NONE);
    CHECK(strcmp(get("rom_folder"), "roms2") == 0);
    CHECK(set("machine", "master128") == 0 && action == BBC_MENU_NONE);
    CHECK(strcmp(get("machine"), "master128") == 0);

    /* A value the parser refuses changes nothing. */
    CHECK(set("picture", "round") == -2);
    CHECK(strcmp(get("picture"), "4:3") == 0);
    CHECK(set("machine", "zx81") == -2);
    CHECK(strcmp(get("machine"), "master128") == 0);
}

static void test_value_limits(void)
{
    char big[BBC_CONFIG_PATH_MAX + 8];

    bbc_config_defaults(&cfg);
    CHECK(set("tape", "a\nb") == -2);
    CHECK(set("tape", "a\tb") == -2);
    memset(big, 'a', sizeof big - 1);
    big[sizeof big - 1] = '\0';
    CHECK(set("tape", big) == -2);
    CHECK(strcmp(get("tape"), "") == 0);
    /* ctl_config_get cuts a long value to the buffer. */
    CHECK(set("tape", "abcdefgh") == 0);
    {
        char small[4];

        CHECK(ctl_config_get(&cfg, "tape", small, sizeof small) == 0);
        CHECK(strcmp(small, "abc") == 0);
    }
}

/* Paths are held to the rules of a disc insert. */
static void test_paths(void)
{
    bbc_config_defaults(&cfg);
    CHECK(set("drive0", "/etc/passwd") == -2);
    CHECK(set("drive0", "../x.ssd") == -2);
    CHECK(set("drive0", "config/wpa_supplicant.conf") == -2);
    CHECK(set("mmb", "config/acorn.ini") == -2);
    CHECK(set("rom_folder", "config") == -2);
    CHECK(strcmp(get("drive0"), "") == 0);
    CHECK(set("drive0", "") == 0);
}

static void test_model_sections(void)
{
    bbc_config_defaults(&cfg);

    CHECK(set("electron.plus1", "on") == 0 && action == BBC_MENU_NONE &&
          drive == 0);
    CHECK(strcmp(get("electron.plus1"), "on") == 0);
    /* A cartridge needs the Plus 1, and the reason comes back in words. */
    CHECK(set("electron.plus1", "off") == 0);
    CHECK(set("electron.cart1", "abr") == -2);
    CHECK(strcmp(why, "needs the Plus 1") == 0);
    CHECK(set("electron.plus1", "on") == 0);
    CHECK(why[0] == '\0');
    CHECK(set("electron.cart1", "abr") == 0);
    CHECK(set("electron.plus1", "off") == -2 && why[0] != '\0');
    CHECK(strcmp(get("electron.plus1"), "on") == 0);

    /* A global key is not read as a key of a machine's section. */
    CHECK(set("modelb.control_password", "x") == -2);
    CHECK(set("modelb.nosuchkey", "x") == -2);
    CHECK(set("modelb.system_rom", "../os.rom") == -2);
    CHECK(set("modelb.system_rom", "roms/os12.rom") == 0);
    CHECK(strcmp(get("modelb.system_rom"), "roms/os12.rom") == 0);
    CHECK(set("modelb.slot4", "config/acorn.ini") == -2);
    CHECK(set("modelb.slot3", "ram") == 0);
}

static void test_notices(void)
{
    bbc_config_defaults(&cfg);
    CHECK(set("notice.viewer", "quiet") == 0 && action == BBC_MENU_NOTICES);
    CHECK(strcmp(get("notice.viewer"), "quiet") == 0);
    CHECK(set("notice.viewer", "loud") == -2);
    CHECK(set("notice.gizmo", "show") == -2);
    CHECK(strcmp(get("notice.viewer"), "quiet") == 0);
}

typedef struct
{
    int n;
    int saw_machine;
    int saw_fps;
    int bad_key;
    char first_model[40];
} seen_t;

static void on_key(void *ctx, const char *key, const char *value)
{
    seen_t *s = ctx;
    char again[BBC_CONFIG_PATH_MAX];

    s->n++;
    s->saw_machine |= strcmp(key, "machine") == 0;
    s->saw_fps |= strcmp(key, "fps") == 0;
    /* Every key listed is one that get and set accept, with the same value. */
    if (ctl_config_get(&cfg, key, again, sizeof again) != 0 ||
        strcmp(again, value) != 0)
    {
        s->bad_key++;
        printf("list/get differ on %s\n", key);
    }
    if (s->first_model[0] == '\0' && strchr(key, '.') != NULL)
    {
        snprintf(s->first_model, sizeof s->first_model, "%s", key);
    }
}

static void test_list(void)
{
    seen_t s;

    bbc_config_defaults(&cfg);
    set("tape", "t.uef");
    set("electron.plus1", "on");
    memset(&s, 0, sizeof s);
    ctl_config_list(&cfg, on_key, &s);
    CHECK(s.n > 10);
    CHECK(s.saw_machine && s.saw_fps);
    CHECK(s.bad_key == 0);
    CHECK(s.first_model[0] != '\0');
}

static void test_scrub(void)
{
    bbc_config_defaults(&cfg);
    snprintf(cfg.tape, sizeof cfg.tape, "config/acorn.ini");
    snprintf(cfg.drive[1].path, sizeof cfg.drive[1].path, "discs/ok.ssd");
    CHECK(bbc_config_scrub_protected(&cfg, ctl_path_protected) == 1);
    CHECK(cfg.tape[0] == '\0');
    CHECK(strcmp(cfg.drive[1].path, "discs/ok.ssd") == 0);
}

int main(void)
{
    test_keys_not_offered();
    test_globals();
    test_value_limits();
    test_paths();
    test_model_sections();
    test_notices();
    test_list();
    test_scrub();
    if (failures != 0)
    {
        printf("%d failures\n", failures);
        return 1;
    }
    printf("ctl config tests passed\n");
    return 0;
}
