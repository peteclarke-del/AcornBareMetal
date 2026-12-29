#include "ctl_config.h"

#include <stdlib.h>
#include <string.h>

#include "ctl_path.h"
#include "format.h"

#define TEXT_MAX 16384

static const char *const k_global[] = {
    "machine",    "fps",       "picture",    "scanlines",   "statusbar",
    "tape",       "drive0",    "drive1",     "drive0_protect",
    "drive1_protect", "mmb",   "mmb_protect", "rom_folder", "autoboot",
    "key_ghosting", "host",
    NULL};

static int equal(const char *a, const char *b)
{
    return strcmp(a, b) == 0;
}

/* Split key into the section (a model id, or "" for the globals) and the name.
 * Returns 0 for a key that is offered. */
static int split(const char *key, char *section, size_t section_cap,
                 const char **name)
{
    const char *dot = strchr(key, '.');

    section[0] = '\0';
    *name = key;
    if (dot != NULL)
    {
        bbc_model_t model;
        size_t n = (size_t)(dot - key);

        if (strncmp(key, "notice.", 7) == 0)
        {
            return key[7] != '\0' ? 0 : -1;
        }
        if (n == 0 || n >= section_cap)
        {
            return -1;
        }
        memcpy(section, key, n);
        section[n] = '\0';
        *name = dot + 1;
        return bbc_config_model_from_id(section, &model) == 0 && **name != '\0'
                   ? 0
                   : -1;
    }
    for (int i = 0; k_global[i] != NULL; i++)
    {
        if (equal(key, k_global[i]))
        {
            return 0;
        }
    }
    return -1;
}

/* Every path field of a configuration, so no key that names a file can
 * escape the checks. Returns the count stored in list. */
#define PATH_FIELDS_MAX (8 + BBC_CONFIG_MODELS * (3 + BBC_MACHINE_SLOT_COUNT + \
                         BBC_CONFIG_HD_UNITS + BBC_CONFIG_CARTS))

static int path_fields(bbc_config_t *c, char *list[PATH_FIELDS_MAX])
{
    int n = 0;

    for (int d = 0; d < BBC_CONFIG_DRIVES; d++)
    {
        list[n++] = c->drive[d].path;
    }
    list[n++] = c->mmb.path;
    list[n++] = c->tape;
    list[n++] = c->rom_folder;
    for (int i = 0; i < BBC_CONFIG_MODELS; i++)
    {
        bbc_config_model_t *m = &c->model[i];

        list[n++] = m->system_rom;
        list[n++] = m->font_rom;
        list[n++] = m->tube_rom;
        for (int s = 0; s < BBC_MACHINE_SLOT_COUNT; s++)
        {
            list[n++] = m->slot[s].path;
        }
        for (int u = 0; u < BBC_CONFIG_HD_UNITS; u++)
        {
            list[n++] = m->hd_image[u];
        }
        for (int k = 0; k < BBC_CONFIG_CARTS; k++)
        {
            list[n++] = m->cart[k].rom;
        }
    }
    return n;
}

/* A path value takes the checks a disc insert takes: no ".." or absolute
 * path, and never the Wi-Fi key or the settings file. */
static int path_value_ok(const char *value)
{
    return value[0] == '\0' ||
           (ctl_path_check(value, 0) == 0 && !ctl_path_protected(value));
}

int ctl_config_scrub(bbc_config_t *config)
{
    char *list[PATH_FIELDS_MAX];
    int n = path_fields(config, list);
    int cleared = 0;

    for (int i = 0; i < n; i++)
    {
        if (list[i][0] != '\0' && ctl_path_protected(list[i]))
        {
            list[i][0] = '\0';
            cleared++;
        }
    }
    return cleared;
}

/* 0 when every path that differs from base passes the insert checks. */
static int paths_changed_ok(bbc_config_t *trial, bbc_config_t *base)
{
    char *a[PATH_FIELDS_MAX];
    char *b[PATH_FIELDS_MAX];
    int n = path_fields(trial, a);

    (void)path_fields(base, b);
    for (int i = 0; i < n; i++)
    {
        if (strcmp(a[i], b[i]) != 0 && !path_value_ok(a[i]))
        {
            return -1;
        }
    }
    return 0;
}

static int has_control(const char *s)
{
    for (; *s != '\0'; s++)
    {
        if ((unsigned char)*s < 32)
        {
            return 1;
        }
    }
    return 0;
}

int ctl_config_get(const bbc_config_t *config, const char *key, char *out,
                   size_t cap)
{
    char section[16];
    char current[16] = "";
    const char *name;
    char *text;
    const char *p;

    if (split(key, section, sizeof section, &name) != 0)
    {
        return -1;
    }
    text = malloc(TEXT_MAX);
    if (text == NULL || bbc_config_format(config, text, TEXT_MAX) < 0)
    {
        free(text);
        return -1;
    }
    p = text;
    out[0] = '\0';
    while (*p != '\0')
    {
        const char *eol = strchr(p, '\n');
        size_t len = eol != NULL ? (size_t)(eol - p) : strlen(p);

        if (*p == '[')
        {
            size_t n = len > 2 ? len - 2 : 0;

            if (n >= sizeof current)
            {
                n = sizeof current - 1;
            }
            memcpy(current, p + 1, n);
            current[n] = '\0';
        }
        else if (equal(current, section) && *p != '#')
        {
            size_t kn = strlen(name);

            if (len > kn + 2 && strncmp(p, name, kn) == 0 && p[kn] == ' ' &&
                p[kn + 1] == '=')
            {
                size_t vn = len - kn - 2;
                const char *v = p + kn + 2;

                if (*v == ' ')
                {
                    v++;
                    vn--;
                }
                if (vn >= cap)
                {
                    vn = cap - 1;
                }
                memcpy(out, v, vn);
                out[vn] = '\0';
                break;
            }
        }
        p += len + (eol != NULL ? 1 : 0);
    }
    free(text);
    return 0;
}

static bbc_menu_action_t action_for(const char *name, int *drive)
{
    *drive = 0;
    if (equal(name, "fps"))
        return BBC_MENU_FPS;
    if (equal(name, "key_ghosting"))
        return BBC_MENU_KEY_GHOSTING;
    if (equal(name, "picture") || equal(name, "host"))
        return BBC_MENU_PICTURE;
    if (equal(name, "scanlines"))
        return BBC_MENU_SCANLINES;
    if (equal(name, "statusbar"))
        return BBC_MENU_STATUSBAR;
    if (equal(name, "tape"))
        return BBC_MENU_TAPE;
    if (strncmp(name, "notice.", 7) == 0)
        return BBC_MENU_NOTICES;
    if (strncmp(name, "drive", 5) == 0 && name[5] >= '0' && name[5] <= '1' &&
        (name[6] == '\0' || equal(name + 6, "_protect")))
    {
        *drive = name[5] - '0';
        return BBC_MENU_DRIVE;
    }
    return BBC_MENU_NONE;
}

int ctl_config_set(bbc_config_t *config, const char *key, const char *value,
                   bbc_menu_action_t *action, int *drive, char *why,
                   size_t size)
{
    char text[BBC_CONFIG_PATH_MAX + 64];
    bbc_config_t *trial;
    char section[16];
    const char *name;
    int n;
    int bad;

    if (split(key, section, sizeof section, &name) != 0)
    {
        return -1;
    }
    if (why != NULL && size > 0u)
    {
        why[0] = '\0';
    }
    if (has_control(value) || strlen(value) >= BBC_CONFIG_PATH_MAX)
    {
        return -2;
    }
    trial = malloc(sizeof *trial);
    if (trial == NULL)
    {
        return -2;
    }
    *trial = *config;
    if (section[0] != '\0')
    {
        /* Not through the parser: a section header there empties the
         * machine's ROM slots, as a file lists every one. */
        bad = bbc_config_set_model(trial, section, name, value, why, size);
    }
    else
    {
        n = bbc_snprintf(text, sizeof text, "%s = %s\n", key, value);
        bad = n < 0 || (size_t)n >= sizeof text
                  ? -1
                  : bbc_config_parse(trial, text, (size_t)n);
    }
    if (bad == 0 && paths_changed_ok(trial, config) != 0)
    {
        bad = -1;
    }
    if (bad == 0)
    {
        *config = *trial;
    }
    free(trial);
    if (bad != 0)
    {
        return -2;
    }
    *action = section[0] != '\0' ? BBC_MENU_NONE : action_for(name, drive);
    if (section[0] != '\0')
    {
        *drive = 0;
    }
    return 0;
}

void ctl_config_list(const bbc_config_t *config, ctl_config_emit_fn emit,
                     void *context)
{
    char section[16] = "";
    char *text = malloc(TEXT_MAX);
    const char *p = text;

    if (text == NULL || bbc_config_format(config, text, TEXT_MAX) < 0)
    {
        free(text);
        return;
    }
    while (*p != '\0')
    {
        const char *eol = strchr(p, '\n');
        size_t len = eol != NULL ? (size_t)(eol - p) : strlen(p);
        const char *eq = p;

        while (eq < p + len && *eq != '=')
        {
            eq++;
        }
        if (eq == p + len)
        {
            eq = NULL;
        }
        if (*p == '[')
        {
            size_t n = len > 2 ? len - 2 : 0;

            if (n >= sizeof section)
            {
                n = sizeof section - 1;
            }
            memcpy(section, p + 1, n);
            section[n] = '\0';
        }
        else if (*p != '#' && eq != NULL && eq > p)
        {
            char name[32];
            size_t kn = (size_t)(eq - p);
            char full[48];
            char section_tmp[16];
            const char *unused;

            while (kn > 0 && p[kn - 1] == ' ')
            {
                kn--;
            }
            if (kn < sizeof name)
            {
                memcpy(name, p, kn);
                name[kn] = '\0';
                (void)bbc_snprintf(full, sizeof full, "%s%s%s", section,
                                   section[0] != '\0' ? "." : "", name);
                if (split(full, section_tmp, sizeof section_tmp, &unused) == 0)
                {
                    const char *v = eq + 1;
                    size_t vn = (size_t)(p + len - v);

                    if (*v == ' ')
                    {
                        v++;
                        vn--;
                    }
                    {
                        static char value[BBC_CONFIG_PATH_MAX];

                        if (vn >= sizeof value)
                        {
                            vn = sizeof value - 1;
                        }
                        memcpy(value, v, vn);
                        value[vn] = '\0';
                        emit(context, full, value);
                    }
                }
            }
        }
        p += len + (eol != NULL ? 1 : 0);
    }
    free(text);
}
