#include "bbc_config.h"
#include "bbc_addon.h"
#include "bbc_cost.h"
#include "bbc_pins.h"
#include "elk_sd.h"
#include "bus_jim.h"
#include "bus_music5000.h"
#include "bus_beebsid.h"
#include "bbc_romscan.h"
#include "tube_cpu.h"
#include "tube_run.h"

#include "format.h"

#include <stddef.h>
#include <stdlib.h>
#include <string.h>

/* The whole buffer is written, so configurations compare equal with
 * memcmp when their paths do. */
static void set_path(char *dst, const char *src)
{
    size_t len = strlen(src);

    if (len >= BBC_CONFIG_PATH_MAX)
    {
        len = BBC_CONFIG_PATH_MAX - 1;
    }
    memset(dst, 0, BBC_CONFIG_PATH_MAX);
    memcpy(dst, src, len);
}

/* A ROM of the standard set, in the ROM folder. */
static void set_standard(char *to, const char *name)
{
    char path[BBC_CONFIG_PATH_MAX];

    (void)bbc_snprintf(path, sizeof(path), "%s/%s", BBC_CONFIG_ROM_FOLDER, name);
    set_path(to, path);
}

static void set_rom(bbc_config_model_t *m, int slot, const char *path)
{
    m->slot[slot].kind = BBC_SLOT_ROM;
    set_path(m->slot[slot].path, path);
}

static void set_standard_rom(bbc_config_model_t *m, int slot, const char *name)
{
    m->slot[slot].kind = BBC_SLOT_ROM;
    set_standard(m->slot[slot].path, name);
}

void bbc_config_defaults(bbc_config_t *config)
{
    bbc_config_model_t *b = &config->model[BBC_MODEL_B];
    bbc_config_model_t *p = &config->model[BBC_MODEL_BPLUS];
    bbc_config_model_t *m = &config->model[BBC_MODEL_MASTER128];

    memset(config, 0, sizeof(*config));
    config->machine = BBC_MODEL_B;
    config->statusbar = BBC_STATUSBAR_ON;
    config->net.remote = 1;
    bbc_fan_defaults(&config->fan);
    bbc_case_defaults(&config->case_);
    config->case_set = 0;
    config->net.wait_timeout = BBC_CONFIG_NET_WAIT_DEFAULT;
    config->control.evict_seconds = BBC_CONFIG_CONTROL_EVICT_DEFAULT;
    bbc_notice_defaults(&config->notice);
    bbc_joy_config_defaults(&config->joy.map);
    bbc_joy_keys_defaults(&config->joy.keys);
    memcpy(config->net.hostname, "acorn", sizeof("acorn")); /* a path setter would write past the field */
    memcpy(config->net.ntp_server, BBC_CONFIG_NTP_SERVER_DEFAULT, sizeof(BBC_CONFIG_NTP_SERVER_DEFAULT));
    set_path(config->rom_folder, BBC_CONFIG_ROM_FOLDER);
    set_standard(b->system_rom, "OS12.ROM");
    set_standard(b->font_rom, "SAA5050.ROM");
    set_standard_rom(b, 15, "BASIC2.ROM");
    set_standard_rom(b, 14, "DNFS.ROM");
    /* MOS 2.00 and BASIC in one 32 KB ROM; BASIC lands in slot 15. */
    set_standard(p->system_rom, "BPOS2.ROM");
    set_standard(p->font_rom, "SAA5050.ROM");
    set_standard_rom(p, 14, "DFS223.ROM");
    /* OS 1.00 and BASIC 2 in one 32 KB ROM. */
    set_standard(config->model[BBC_MODEL_ELECTRON].system_rom, "ELECTRON.ROM");
    set_standard(m->system_rom, "MOS320.ROM");
    set_standard(m->font_rom, "SAA5050.ROM");
    for (int slot = 4; slot <= 7; slot++)
    {
        m->slot[slot].kind = BBC_SLOT_RAM;
    }
}

void bbc_config_set_ram_kb(bbc_config_model_t *m, bbc_model_t model, int kb)
{
    /* The usual size is stored as 0 so that a round trip is exact. */
    m->ram_kb = kb == (model == BBC_MODEL_B ? 32 : 64) ? 0 : kb;
}

int bbc_config_parse_uint(const char *text, unsigned max, unsigned *out)
{
    unsigned long v = 0;
    const char *p = text;

    if (*p < '0' || *p > '9')
    {
        return -1;
    }
    for (; *p >= '0' && *p <= '9'; p++)
    {
        v = v * 10u + (unsigned long)(*p - '0');
        if (v > max)
        {
            return -1;
        }
    }
    while (*p == ' ' || *p == '\t')
    {
        p++;
    }
    if (*p != '\0')
    {
        return -1;
    }
    *out = (unsigned)v;
    return 0;
}

int bbc_config_ram_valid(bbc_model_t model, int kb)
{
    return kb == 0 || (model == BBC_MODEL_B && (kb == 16 || kb == 32)) ||
           (model == BBC_MODEL_BPLUS && (kb == 64 || kb == 128));
}

int bbc_config_ram_kb(const bbc_config_model_t *m, bbc_model_t model)
{
    return m->ram_kb != 0              ? m->ram_kb
           : model == BBC_MODEL_B      ? 32
           : model == BBC_MODEL_BPLUS ? 64
                                       : 0;
}

const char *bbc_config_model_id(bbc_model_t model)
{
    return model == BBC_MODEL_B          ? "modelb"
           : model == BBC_MODEL_BPLUS    ? "bplus"
           : model == BBC_MODEL_ELECTRON ? "electron"
                                         : "master128";
}

const char *bbc_config_model_title(bbc_model_t model)
{
    return model == BBC_MODEL_B          ? "BBC Model B"
           : model == BBC_MODEL_BPLUS    ? "BBC B+ 64K"
           : model == BBC_MODEL_ELECTRON ? "Acorn Electron"
                                         : "BBC Master 128";
}

const char *bbc_config_slot_builtin(bbc_model_t model, int slot)
{
    if (model != BBC_MODEL_MASTER128)
    {
        return NULL;
    }
    if (slot >= 4 && slot <= 7)
    {
        return "sideways RAM (built in)";
    }
    return slot >= 9 && slot <= 15 ? "(system ROM)" : NULL;
}

bbc_slot_rule_t bbc_config_slot_rule(bbc_model_t model, int slot)
{
    if (model == BBC_MODEL_ELECTRON)
    {
        return slot == 8 || slot == 9    ? BBC_SLOT_RULE_LOCKED
               : slot == 10 || slot == 11 ? BBC_SLOT_RULE_ROM_ONLY
                                          : BBC_SLOT_RULE_OK;
    }
    return bbc_config_slot_builtin(model, slot) != NULL &&
                   (slot < 4 || slot > 7)
               ? BBC_SLOT_RULE_BUILTIN
               : BBC_SLOT_RULE_OK;
}

const char *bbc_config_slot_label(bbc_model_t model, int slot)
{
    if (model != BBC_MODEL_ELECTRON)
    {
        return NULL;
    }
    return slot == 8 || slot == 9    ? "keyboard and ULA"
           : slot == 10 || slot == 11 ? "BASIC"
           : slot == 12               ? "Plus 1"
                                      : NULL;
}

static int equal_nocase(const char *a, const char *b)
{
    for (; *a != '\0' && *b != '\0'; a++, b++)
    {
        char ca = *a >= 'A' && *a <= 'Z' ? (char)(*a + 32) : *a;
        char cb = *b >= 'A' && *b <= 'Z' ? (char)(*b + 32) : *b;

        if (ca != cb)
        {
            return 0;
        }
    }
    return *a == *b;
}

int bbc_config_model_from_id(const char *id, bbc_model_t *model)
{
    if (equal_nocase(id, "modelb"))
    {
        *model = BBC_MODEL_B;
        return 0;
    }
    if (equal_nocase(id, "bplus"))
    {
        *model = BBC_MODEL_BPLUS;
        return 0;
    }
    if (equal_nocase(id, "electron"))
    {
        *model = BBC_MODEL_ELECTRON;
        return 0;
    }
    if (equal_nocase(id, "master128"))
    {
        *model = BBC_MODEL_MASTER128;
        return 0;
    }
    return -1;
}

/* Copy [start, end) with spaces trimmed. 0 if it fits. */
static int trimmed(const char *start, const char *end, char *out, size_t cap)
{
    while (start < end && (*start == ' ' || *start == '\t'))
    {
        start++;
    }
    while (end > start && (end[-1] == ' ' || end[-1] == '\t' ||
                           end[-1] == '\r'))
    {
        end--;
    }
    if ((size_t)(end - start) >= cap)
    {
        return -1;
    }
    memcpy(out, start, (size_t)(end - start));
    out[end - start] = '\0';
    return 0;
}

static int parse_flag(const char *value, int *out)
{
    if (strcmp(value, "1") == 0 || equal_nocase(value, "yes"))
    {
        *out = 1;
        return 0;
    }
    if (strcmp(value, "0") == 0 || equal_nocase(value, "no"))
    {
        *out = 0;
        return 0;
    }
    return -1;
}

/* drive0, drive1_protect and the like: the drive number, or -1. */
static int drive_key(const char *key, const char *suffix)
{
    if (strncmp(key, "drive", 5) != 0 || key[5] < '0' ||
        key[5] >= '0' + BBC_CONFIG_DRIVES || strcmp(key + 6, suffix) != 0)
    {
        return -1;
    }
    return key[5] - '0';
}

static int slot_key(const char *key)
{
    int n = 0;

    if (strncmp(key, "slot", 4) != 0 || key[4] == '\0')
    {
        return -1;
    }
    for (const char *p = key + 4; *p != '\0'; p++)
    {
        if (*p < '0' || *p > '9' || n > BBC_MACHINE_SLOT_COUNT)
        {
            return -1;
        }
        n = n * 10 + (*p - '0');
    }
    return n < BBC_MACHINE_SLOT_COUNT ? n : -1;
}

/* slot5_carrier: the slot number, or -1. */
static int carrier_key(const char *key)
{
    char base[16];
    size_t n = strlen(key);

    if (n < 13u || n > 14u ||
        strcmp(key + n - 8, "_carrier") != 0)
    {
        return -1;
    }
    memcpy(base, key, n - 8);
    base[n - 8] = '\0';
    return slot_key(base);
}

int bbc_config_parse_ip(const char *text, uint8_t out[4])
{
    uint8_t quad[4];

    for (int i = 0; i < 4; i++)
    {
        unsigned n = 0;
        int digits = 0;

        for (; *text >= '0' && *text <= '9'; text++)
        {
            n = n * 10u + (unsigned)(*text - '0');
            if (++digits > 3 || n > 255u)
            {
                return -1;
            }
        }
        if (digits == 0 || (i < 3 && *text++ != '.'))
        {
            return -1;
        }
        quad[i] = (uint8_t)n;
    }
    if (*text != '\0')
    {
        return -1;
    }
    memcpy(out, quad, sizeof(quad));
    return 0;
}

/* An address or nothing, stored as the canonical dotted quad. */
static int set_ip(char *dst, const char *value)
{
    uint8_t q[4];

    if (value[0] == '\0')
    {
        memset(dst, 0, 16);
        return 0;
    }
    if (bbc_config_parse_ip(value, q) != 0)
    {
        return -1;
    }
    memset(dst, 0, 16);
    (void)bbc_snprintf(dst, 16, "%u.%u.%u.%u", q[0], q[1], q[2], q[3]);
    return 0;
}

static int parse_remote(const char *value, int *out)
{
    if (equal_nocase(value, "on"))
    {
        *out = 1;
        return 0;
    }
    if (equal_nocase(value, "off"))
    {
        *out = 0;
        return 0;
    }
    return parse_flag(value, out);
}

static const char *const k_joy_ports[] = {"auto", "off", "pad1", "pad2", "keys",
                                           "remote"};
static const char *const k_joy_sources[] = {"stick", "dpad", "both"};

static int choose(const char *const *names, size_t n, const char *value)
{
    for (size_t i = 0; i < n; i++)
    {
        if (equal_nocase(value, names[i]))
        {
            return (int)i;
        }
    }
    return -1;
}

/* Six key names, comma separated: up, down, left, right, fire, fire 2. */
static int joy_keys_setting(bbc_joy_keys_t *k, const char *value)
{
    uint8_t usage[6];
    const char *p = value;

    for (int i = 0; i < 6; i++)
    {
        char name[BBC_JOY_NAME_MAX + 1];
        size_t n = 0;
        unsigned u;

        while (*p == ' ')
        {
            p++;
        }
        while (*p != '\0' && *p != ',' && *p != ' ')
        {
            if (n >= BBC_JOY_NAME_MAX)
            {
                return -1;
            }
            name[n++] = *p++;
        }
        name[n] = '\0';
        while (*p == ' ')
        {
            p++;
        }
        u = bbc_joy_usage_find(name);
        if (u == 0u || (i < 5 && *p != ',') || (i == 5 && *p != '\0'))
        {
            return -1;
        }
        usage[i] = (uint8_t)u;
        p += i < 5 ? 1 : 0;
    }
    k->up = usage[0];
    k->down = usage[1];
    k->left = usage[2];
    k->right = usage[3];
    k->fire = usage[4];
    k->fire2 = usage[5];
    return 0;
}

static int joy_setting(bbc_config_joy_t *j, const char *key, const char *value)
{
    int v;

    if (strcmp(key, "joy1") == 0 || strcmp(key, "joy2") == 0)
    {
        v = choose(k_joy_ports, sizeof(k_joy_ports) / sizeof(k_joy_ports[0]),
                   value);
        if (v < 0)
        {
            return -1;
        }
        j->port[key[3] - '1'] = (bbc_joy_port_src_t)v;
        return 0;
    }
    if (strcmp(key, "source") == 0)
    {
        v = choose(k_joy_sources,
                   sizeof(k_joy_sources) / sizeof(k_joy_sources[0]), value);
        if (v < 0)
        {
            return -1;
        }
        j->map.source = (bbc_joy_source_t)v;
        return 0;
    }
    if (strcmp(key, "deadzone") == 0)
    {
        unsigned n = 0;

        if (*value == '\0')
        {
            return -1;
        }
        for (const char *c = value; *c != '\0'; c++)
        {
            if (*c < '0' || *c > '9' || n > 50u)
            {
                return -1;
            }
            n = n * 10u + (unsigned)(*c - '0');
        }
        if (n > 50u)
        {
            return -1;
        }
        j->map.deadzone = n;
        return 0;
    }
    if (strncmp(key, "invert_", 7) == 0 && (key[7] == 'x' || key[7] == 'y') &&
        (key[8] == '1' || key[8] == '2') && key[9] == '\0')
    {
        return parse_remote(value, key[7] == 'x' ? &j->map.invert_x[key[8] - '1']
                                                 : &j->map.invert_y[key[8] - '1']);
    }
    if (strcmp(key, "fire1") == 0 || strcmp(key, "fire2") == 0)
    {
        int *button = key[4] == '1' ? &j->map.fire1 : &j->map.fire2;

        if (equal_nocase(value, "none"))
        {
            *button = -1;
            return 0;
        }
        v = bbc_joy_button_find(value);
        if (v < 0)
        {
            return -1;
        }
        *button = v;
        return 0;
    }
    if (strcmp(key, "keys") == 0)
    {
        return joy_keys_setting(&j->keys, value);
    }
    if (strcmp(key, "padkey") == 0)
    {
        /* "button key", or "button none" to take a button out. */
        char button[BBC_JOY_NAME_MAX + 1];
        size_t n = 0;
        const char *p = value;
        unsigned usage;

        while (*p != '\0' && *p != ' ' && n < BBC_JOY_NAME_MAX)
        {
            button[n++] = *p++;
        }
        button[n] = '\0';
        while (*p == ' ')
        {
            p++;
        }
        v = bbc_joy_button_find(button);
        usage = equal_nocase(p, "none") ? 0u : bbc_joy_usage_find(p);
        if (v < 0 || *p == '\0' || (usage == 0u && !equal_nocase(p, "none")))
        {
            return -1;
        }
        return bbc_joy_padkeys_set(&j->padkeys, v, usage);
    }
    return -2;
}

static int valid_hostname(const char *name)
{
    size_t n = strlen(name);

    if (n == 0 || n > BBC_CONFIG_HOSTNAME_MAX)
    {
        return 0;
    }
    for (; *name != '\0'; name++)
    {
        if (!((*name >= '0' && *name <= '9') ||
              (*name >= 'a' && *name <= 'z') ||
              (*name >= 'A' && *name <= 'Z') || *name == '-'))
        {
            return 0;
        }
    }
    return 1;
}

/* A host name or dotted quad, then an optional :port from 1 to 65535. Labels
 * are letters, digits and hyphens, none empty or starting with a hyphen. */
static int valid_ntp_server(const char *s)
{
    size_t n = strlen(s), label = 0;
    const char *colon = strchr(s, ':');

    if (n == 0 || n > BBC_CONFIG_NTP_SERVER_MAX)
    {
        return 0;
    }
    if (colon != NULL)
    {
        unsigned port = 0;

        n = (size_t)(colon - s);
        if (colon[1] == '\0' || strlen(colon + 1) > 5)
        {
            return 0;
        }
        for (const char *p = colon + 1; *p != '\0'; p++)
        {
            if (*p < '0' || *p > '9')
            {
                return 0;
            }
            port = port * 10 + (unsigned)(*p - '0');
        }
        if (port < 1 || port > 65535)
        {
            return 0;
        }
    }
    for (size_t i = 0; i < n; i++)
    {
        char ch = s[i];

        if (ch == '.')
        {
            if (label == 0 || i + 1 == n)
            {
                return 0;
            }
            label = 0;
            continue;
        }
        if (!((ch >= '0' && ch <= '9') || (ch >= 'a' && ch <= 'z') ||
              (ch >= 'A' && ch <= 'Z') || ch == '-') ||
            (label == 0 && ch == '-'))
        {
            return 0;
        }
        label++;
    }
    return n > 0;
}

/* Minutes east of UTC, or uk. The target changes only on success. */
static int parse_timezone(const char *value, bbc_clock_tz_t *tz)
{
    int neg = 0, v = 0;
    const char *p = value;

    if (equal_nocase(value, "uk"))
    {
        tz->uk = 1;
        tz->minutes = 0;
        return 0;
    }
    if (*p == '-' || *p == '+')
    {
        neg = *p++ == '-';
    }
    if (*p == '\0' || strlen(p) > 4)
    {
        return -1;
    }
    for (; *p != '\0'; p++)
    {
        if (*p < '0' || *p > '9')
        {
            return -1;
        }
        v = v * 10 + (*p - '0');
    }
    v = neg ? -v : v;
    if (v < BBC_TZ_MIN || v > BBC_TZ_MAX)
    {
        return -1;
    }
    tz->uk = 0;
    tz->minutes = v;
    return 0;
}

/* Whole seconds, min..max. The target changes only on success. */
static int parse_seconds(const char *value, unsigned min, unsigned max,
                         unsigned *out)
{
    unsigned seconds = 0;

    if (*value == '\0')
    {
        return -1;
    }
    for (const char *c = value; *c != '\0'; c++)
    {
        if (*c < '0' || *c > '9' || seconds > max)
        {
            return -1;
        }
        seconds = seconds * 10u + (unsigned)(*c - '0');
    }
    if (seconds < min || seconds > max)
    {
        return -1;
    }
    *out = seconds;
    return 0;
}

static int control_setting(bbc_config_control_t *c, const char *key,
                           const char *value)
{
    if (strcmp(key, "control") == 0)
    {
        return parse_remote(value, &c->on);
    }
    if (strcmp(key, "control_open") == 0)
    {
        return parse_remote(value, &c->open);
    }
    if (strcmp(key, "control_firmware") == 0)
    {
        return parse_remote(value, &c->firmware);
    }
    if (strcmp(key, "control_evict_seconds") == 0)
    {
        return parse_seconds(value, BBC_CONFIG_CONTROL_EVICT_MIN,
                             BBC_CONFIG_CONTROL_EVICT_MAX, &c->evict_seconds);
    }
    if (strcmp(key, "control_password") == 0)
    {
        size_t n = strlen(value);

        if (n > BBC_CONFIG_CONTROL_PASSWORD_MAX || (n > 0 && n < 8))
        {
            return -1;
        }
        memset(c->password, 0, sizeof(c->password));
        memcpy(c->password, value, n);
        return 0;
    }
    return 1;
}

static int parse_number(const char *value, unsigned max, unsigned *out)
{
    unsigned n = 0;

    if (*value == '\0')
    {
        return -1;
    }
    for (const char *c = value; *c != '\0'; c++)
    {
        if (*c < '0' || *c > '9' || n > max)
        {
            return -1;
        }
        n = n * 10u + (unsigned)(*c - '0');
    }
    if (n > max)
    {
        return -1;
    }
    *out = n;
    return 0;
}

/* The pin is checked for the board when the fan is started. */
static int fan_setting(bbc_fan_settings_t *f, const char *key,
                       const char *value)
{
    unsigned n;

    if (strcmp(key, "fan_pin") == 0)
    {
        if (equal_nocase(value, "off"))
        {
            f->pin = BBC_FAN_NO_PIN;
            return 0;
        }
        if (parse_number(value, 99, &n) != 0 ||
            (bbc_fan_pin_refusal((int)n, 0) != NULL &&
             bbc_fan_pin_refusal((int)n, 1) != NULL))
        {
            return -1;
        }
        f->pin = (int)n;
        return 0;
    }
    if (strcmp(key, "fan_on") == 0 || strcmp(key, "fan_off") == 0)
    {
        unsigned on = f->on_c;
        unsigned off = f->off_c;

        if (parse_number(value, 200, &n) != 0)
        {
            return -1;
        }
        if (strcmp(key, "fan_on") == 0)
        {
            on = n;
        }
        else
        {
            off = n;
        }
        /* One line at a time, so a pair may arrive in either order: only
         * the range is checked here and bbc_config_fan_fix settles the pair. */
        if (on > BBC_FAN_TEMP_MAX || off < BBC_FAN_TEMP_MIN)
        {
            return -1;
        }
        f->on_c = on;
        f->off_c = off;
        return 0;
    }
    if (strcmp(key, "fan_active") == 0)
    {
        if (equal_nocase(value, "high") || equal_nocase(value, "low"))
        {
            f->active_high = equal_nocase(value, "high");
            return 0;
        }
        return -1;
    }
    return 1;
}

/* One case key. Returns 1 when the key is not a case key, 0 on success,
 * -1 on a bad value. The value lands in the settings; bbc_config_case_fix
 * decides afterwards whether it or the preset wins. */
static int case_pin_value(const char *value, bbc_case_pin_t *pin)
{
    unsigned n;

    if (equal_nocase(value, "off"))
    {
        pin->pin = BBC_CASE_NO_PIN;
        return 0;
    }
    if (parse_number(value, BBC_PINS_HEADER_MAX, &n) != 0)
    {
        return -1;
    }
    pin->pin = (int)n;
    return 0;
}

static int case_active_value(const char *value, bbc_case_pin_t *pin)
{
    if (!equal_nocase(value, "high") && !equal_nocase(value, "low"))
    {
        return -1;
    }
    pin->active_high = equal_nocase(value, "high");
    return 0;
}

static int case_setting(bbc_config_t *config, const char *key,
                        const char *value)
{
    bbc_case_settings_t *c = &config->case_;
    static const struct
    {
        const char *key;
        unsigned bit;
        size_t pin;
        int is_active;
    } k_pins[] = {
        {"case_power_pin", BBC_CASE_SET_POWER_PIN, offsetof(bbc_case_settings_t, power), 0},
        {"case_power_active", BBC_CASE_SET_POWER_ACTIVE, offsetof(bbc_case_settings_t, power), 1},
        {"case_reset_pin", BBC_CASE_SET_RESET_PIN, offsetof(bbc_case_settings_t, reset), 0},
        {"case_reset_active", BBC_CASE_SET_RESET_ACTIVE, offsetof(bbc_case_settings_t, reset), 1},
        {"case_hold_pin", BBC_CASE_SET_HOLD_PIN, offsetof(bbc_case_settings_t, hold), 0},
        {"case_hold_active", BBC_CASE_SET_HOLD_ACTIVE, offsetof(bbc_case_settings_t, hold), 1},
        {"case_hold2_pin", BBC_CASE_SET_HOLD2_PIN, offsetof(bbc_case_settings_t, hold2), 0},
        {"case_hold2_active", BBC_CASE_SET_HOLD2_ACTIVE, offsetof(bbc_case_settings_t, hold2), 1},
        {"case_led_pin", BBC_CASE_SET_LED_PIN, offsetof(bbc_case_settings_t, led), 0},
        {"case_led_active", BBC_CASE_SET_LED_ACTIVE, offsetof(bbc_case_settings_t, led), 1},
    };

    if (strcmp(key, "case") == 0)
    {
        if (!bbc_case_preset_from_name(value, &c->preset))
        {
            return -1;
        }
        config->case_set |= BBC_CASE_SET_PRESET;
        return 0;
    }
    for (size_t i = 0; i < sizeof(k_pins) / sizeof(k_pins[0]); i++)
    {
        if (strcmp(key, k_pins[i].key) == 0)
        {
            bbc_case_pin_t *pin = (bbc_case_pin_t *)((char *)c + k_pins[i].pin);
            int r = k_pins[i].is_active ? case_active_value(value, pin)
                                        : case_pin_value(value, pin);

            if (r == 0)
            {
                config->case_set |= k_pins[i].bit;
            }
            return r;
        }
    }
    if (strcmp(key, "case_power_mode") == 0)
    {
        if (equal_nocase(value, "auto"))
            c->power_mode = BBC_CASE_POWER_AUTO;
        else if (equal_nocase(value, "momentary"))
            c->power_mode = BBC_CASE_POWER_MOMENTARY;
        else if (equal_nocase(value, "latching"))
            c->power_mode = BBC_CASE_POWER_LATCHING;
        else if (equal_nocase(value, "pulse"))
            c->power_mode = BBC_CASE_POWER_PULSE;
        else
            return -1;
        config->case_set |= BBC_CASE_SET_POWER_MODE;
        return 0;
    }
    if (strcmp(key, "case_reset_short") == 0)
    {
        if (!equal_nocase(value, "break") && !equal_nocase(value, "none"))
            return -1;
        c->reset_short = equal_nocase(value, "break") ? BBC_CASE_SHORT_BREAK
                                                      : BBC_CASE_SHORT_NONE;
        config->case_set |= BBC_CASE_SET_RESET_SHORT;
        return 0;
    }
    if (strcmp(key, "case_reset_long") == 0)
    {
        if (!equal_nocase(value, "reset") && !equal_nocase(value, "none"))
            return -1;
        c->reset_long = equal_nocase(value, "reset") ? BBC_CASE_LONG_RESET
                                                     : BBC_CASE_LONG_NONE;
        config->case_set |= BBC_CASE_SET_RESET_LONG;
        return 0;
    }
    return 1;
}

static int net_setting(bbc_config_net_t *net, const char *key,
                       const char *value)
{
    if (strcmp(key, "remote") == 0)
    {
        return parse_remote(value, &net->remote);
    }
    if (strcmp(key, "net_wait") == 0)
    {
        return parse_remote(value, &net->wait);
    }
    if (strcmp(key, "net_wait_timeout") == 0)
    {
        return parse_seconds(value, BBC_CONFIG_NET_WAIT_MIN,
                             BBC_CONFIG_NET_WAIT_MAX, &net->wait_timeout);
    }
    if (strcmp(key, "remote_password") == 0)
    {
        if (strlen(value) > BBC_CONFIG_PASSWORD_MAX)
        {
            return -1;
        }
        memset(net->password, 0, sizeof(net->password));
        memcpy(net->password, value, strlen(value));
        return 0;
    }
    if (strcmp(key, "hostname") == 0)
    {
        if (!valid_hostname(value))
        {
            return -1;
        }
        memset(net->hostname, 0, sizeof(net->hostname));
        memcpy(net->hostname, value, strlen(value));
        return 0;
    }
    if (strcmp(key, "ntp") == 0)
    {
        int on;

        if (parse_remote(value, &on) != 0)
        {
            return -1;
        }
        net->ntp = on ? BBC_NTP_ON : BBC_NTP_OFF;
        return 0;
    }
    if (strcmp(key, "ntp_server") == 0)
    {
        if (!valid_ntp_server(value))
        {
            return -1;
        }
        memset(net->ntp_server, 0, sizeof(net->ntp_server));
        memcpy(net->ntp_server, value, strlen(value));
        return 0;
    }
    if (strcmp(key, "timezone") == 0)
    {
        return parse_timezone(value, &net->tz);
    }
    if (strcmp(key, "link") == 0)
    {
        if (equal_nocase(value, "auto"))
        {
            net->link = BBC_LINK_AUTO;
        }
        else if (equal_nocase(value, "ethernet"))
        {
            net->link = BBC_LINK_ETHERNET;
        }
        else if (equal_nocase(value, "wifi"))
        {
            net->link = BBC_LINK_WIFI;
        }
        else
        {
            return -1;
        }
        return 0;
    }
    if (strcmp(key, "ip") == 0)
    {
        return set_ip(net->ip, value);
    }
    if (strcmp(key, "netmask") == 0)
    {
        return set_ip(net->netmask, value);
    }
    if (strcmp(key, "gateway") == 0)
    {
        return set_ip(net->gateway, value);
    }
    if (strcmp(key, "dns") == 0)
    {
        return set_ip(net->dns, value);
    }
    return -2;
}

static int global_setting(bbc_config_t *config, const char *key,
                          const char *value)
{
    int drive;

    if (strcmp(key, "machine") == 0)
    {
        return bbc_config_model_from_id(value, &config->machine);
    }
    if ((drive = drive_key(key, "")) >= 0)
    {
        set_path(config->drive[drive].path, value);
        return 0;
    }
    if ((drive = drive_key(key, "_protect")) >= 0)
    {
        return parse_flag(value, &config->drive[drive].write_protect);
    }
    if (strcmp(key, "mmb") == 0)
    {
        set_path(config->mmb.path, value);
        return 0;
    }
    if (strcmp(key, "mmb_protect") == 0)
    {
        return parse_flag(value, &config->mmb.write_protect);
    }
    if (strcmp(key, "rom_folder") == 0)
    {
        set_path(config->rom_folder, value);
        return 0;
    }
    if (strcmp(key, "fps") == 0)
    {
        return parse_remote(value, &config->show_fps);
    }
    if (strcmp(key, "cpu_clock") == 0)
    {
        if (equal_nocase(value, "maximum"))
        {
            config->cpu_auto = 0;
        }
        else if (equal_nocase(value, "automatic"))
        {
            config->cpu_auto = 1;
        }
        else
        {
            return -1;
        }
        return 0;
    }
    if (strncmp(key, "notice.", 7) == 0)
    {
        int kind = bbc_notice_kind_parse(key + 7);
        int level = bbc_notice_level_parse(value);

        if (kind < 0 || level < 0)
        {
            return -1;
        }
        return bbc_notice_set(&config->notice, (bbc_notice_kind_t)kind,
                              (bbc_notice_level_t)level);
    }
    if (strcmp(key, "tape") == 0)
    {
        set_path(config->tape, value);
        return 0;
    }
    if (strcmp(key, "keyboard") == 0)
    {
        /* Once a setting; the overlay is always available now. */
        int ignored;

        return parse_remote(value, &ignored);
    }
    if (strcmp(key, "key_ghosting") == 0)
    {
        return parse_remote(value, &config->key_ghosting);
    }
    if (strcmp(key, "autoboot") == 0)
    {
        return parse_remote(value, &config->autoboot);
    }
    if (strcmp(key, "host") == 0)
    {
        if (strcmp(value, "detected") == 0)
        {
            config->host = BBC_HOST_UNKNOWN;
            return 0;
        }
        return bbc_host_parse(value, &config->host);
    }
    if (strcmp(key, "fastfwd") == 0)
    {
        return bbc_fastfwd_parse(value, &config->fastfwd);
    }
    if (strcmp(key, "scanlines") == 0)
    {
        if (equal_nocase(value, "off"))
        {
            config->scanlines = BBC_SCANLINES_OFF;
        }
        else if (equal_nocase(value, "light"))
        {
            config->scanlines = BBC_SCANLINES_LIGHT;
        }
        else if (equal_nocase(value, "strong"))
        {
            config->scanlines = BBC_SCANLINES_STRONG;
        }
        else
        {
            return -1;
        }
        return 0;
    }
    if (strcmp(key, "statusbar") == 0)
    {
        if (equal_nocase(value, "off"))
        {
            config->statusbar = BBC_STATUSBAR_OFF;
        }
        else if (equal_nocase(value, "on"))
        {
            config->statusbar = BBC_STATUSBAR_ON;
        }
        else if (equal_nocase(value, "activity"))
        {
            config->statusbar = BBC_STATUSBAR_ACTIVITY;
        }
        else
        {
            return -1;
        }
        return 0;
    }
    if (strcmp(key, "picture") == 0)
    {
        if (equal_nocase(value, "4:3"))
        {
            config->picture = BBC_PICTURE_4_3;
        }
        else if (equal_nocase(value, "stretch"))
        {
            config->picture = BBC_PICTURE_STRETCH;
        }
        else if (equal_nocase(value, "whole"))
        {
            config->picture = BBC_PICTURE_WHOLE;
        }
        else
        {
            return -1;
        }
        return 0;
    }
    {
        int r = fan_setting(&config->fan, key, value);

        if (r == 0 && strcmp(key, "fan_pin") == 0)
        {
            config->case_set |= BBC_CASE_SET_FAN_PIN;
        }
        if (r <= 0)
        {
            return r;
        }
        r = case_setting(config, key, value);
        if (r <= 0)
        {
            return r;
        }
    }
    {
        int r = control_setting(&config->control, key, value);

        if (r <= 0)
        {
            return r;
        }
    }
    return net_setting(&config->net, key, value);
}

/* How a setting is checked against what the machine already has. A strict
 * guard also refuses taking away what another item needs, and writes the
 * reason in words to why. */
typedef struct
{
    int strict;
    char *why;
    size_t size;
} guard_t;

static int refuse(const guard_t *g, const bbc_compat_why_t *reason,
                  bbc_item_t item)
{
    if (g != NULL && g->why != NULL && g->size > 0u)
    {
        bbc_compat_text(reason, item, g->why, g->size);
    }
    return -1;
}

bbc_compat_result_t bbc_config_change_check(const bbc_config_model_t *m,
                                            bbc_model_t model,
                                            bbc_item_t item, int on,
                                            bbc_compat_why_t *why)
{
    bbc_compat_set_t have = bbc_config_compat_set(m, model);
    int present = (have.items & BBC_ITEM_BIT(item)) != 0u;

    if (on != 0 && present == 0)
    {
        return bbc_compat_check(model, &have, item, why);
    }
    if (on == 0 && present != 0)
    {
        return bbc_compat_check_remove(model, &have, item, why);
    }
    if (why != NULL)
    {
        why->result = BBC_COMPAT_OK;
        why->other = item;
    }
    return BBC_COMPAT_OK;
}

/* Whether a setting may add the item (on) or take it out (off). The loader
 * passes no guard: it reads every line and settles the set afterwards. Only a
 * strict guard refuses taking an item away. */
static int guard_change(const guard_t *g, bbc_model_t model,
                        const bbc_config_model_t *m, bbc_item_t item, int on)
{
    bbc_compat_why_t reason;

    if (g == NULL || (on == 0 && !g->strict))
    {
        return 0;
    }
    if (bbc_config_change_check(m, model, item, on, &reason) != BBC_COMPAT_OK)
    {
        return refuse(g, &reason, item);
    }
    return 0;
}

/* Expansion boards, as "plus1 = on" in the Electron's section. */
static const struct
{
    const char *key;
    unsigned flag;
} k_boards[] = {{"plus1", ELK_EXP_PLUS1}, {"plus3", ELK_EXP_PLUS3},
  {"ap5", ELK_EXP_AP5}, {"firstbyte", ELK_EXP_FIRSTBYTE}};

/* "id" or "id,wp": a board of the catalogue that suits the model, or for a
 * cartridge socket a cartridge. Empty or "none" clears it. Whether it fits
 * with the other boards is decided when the machine is built. */
static int board_setting(bbc_model_t model, bbc_config_model_t *m,
                         bbc_config_board_t *b, const char *value, int cart,
                         const guard_t *g)
{
    char id[BBC_CONFIG_PATH_MAX];
    const bbc_board_t *board;
    const char *comma = strchr(value, ',');
    size_t n = comma != NULL ? (size_t)(comma - value) : strlen(value);

    if (n >= sizeof(id))
    {
        return -1;
    }
    memcpy(id, value, n);
    id[n] = '\0';
    while (n > 0 && id[n - 1] == ' ')
    {
        id[--n] = '\0';
    }
    memset(b->id, 0, sizeof(b->id));
    b->wp = 0;
    if (id[0] == '\0' || equal_nocase(id, "none"))
    {
        return 0;
    }
    board = bbc_board_find(id);
    if (board == NULL || (board->kind == BBC_BOARD_CART) != (cart != 0) ||
        (board->models & bbc_board_model_bit(model)) == 0u ||
        n >= sizeof(b->id))
    {
        return -1;
    }
    if (bbc_item_find(id) != BBC_ITEM_COUNT &&
        guard_change(g, model, m, bbc_item_find(id), 1) != 0)
    {
        return -1;
    }
    memcpy(b->id, id, n + 1);
    if (comma != NULL)
    {
        const char *flag = comma + 1;

        while (*flag == ' ')
        {
            flag++;
        }
        if (!equal_nocase(flag, "wp") || !board->has_wp)
        {
            return -1;
        }
        b->wp = 1;
    }
    return 0;
}

static int model_setting(bbc_model_t model, bbc_config_model_t *m,
                         const char *key, const char *value, const guard_t *g)
{
    int slot;

    if (strcmp(key, "system_rom") == 0)
    {
        set_path(m->system_rom, value);
        return 0;
    }
    if (strcmp(key, "font_rom") == 0)
    {
        set_path(m->font_rom, value);
        return 0;
    }
    if (strcmp(key, "ram") == 0)
    {
        unsigned kb;

        if (bbc_config_parse_uint(value, 1024u, &kb) != 0 ||
            !bbc_config_ram_valid(model, (int)kb))
        {
            return -1;
        }
        bbc_config_set_ram_kb(m, model, (int)kb);
        return 0;
    }
    if (strncmp(key, "board", 5) == 0 && key[5] >= '1' &&
        key[5] <= '0' + BBC_BOARD_MAX && key[6] == '\0')
    {
        return board_setting(model, m, &m->fitted[key[5] - '1'], value, 0, g);
    }
    if (strncmp(key, "cart", 4) == 0 && key[4] >= '1' &&
        key[4] <= '0' + BBC_CONFIG_CARTS)
    {
        bbc_config_board_t *cart = &m->cart[key[4] - '1'];

        if (key[5] == '\0')
        {
            return board_setting(model, m, cart, value, 1, g);
        }
        if (strcmp(key + 5, "_rom") == 0)
        {
            set_path(cart->rom, value);
            return 0;
        }
    }
    if (strcmp(key, "board") == 0)
    {
        m->board = equal_nocase(value, "mrb")    ? ELK_BOARD_MRB
                   : equal_nocase(value, "ostc") ? ELK_BOARD_OSTC
                                                 : ELK_BOARD_NONE;
        return equal_nocase(value, "none") || m->board != ELK_BOARD_NONE ? 0
                                                                         : -1;
    }
    if (strcmp(key, "mrb_mode") == 0)
    {
        m->mrb_mode = equal_nocase(value, "turbo") ? 1
                      : equal_nocase(value, "64k") ? 2
                                                   : 0;
        return equal_nocase(value, "normal") || m->mrb_mode != 0 ? 0 : -1;
    }
    if (strcmp(key, "ostc_switch") == 0)
    {
        return parse_remote(value, &m->ostc_switch);
    }
    if (strcmp(key, "tube") == 0)
    {
        if (equal_nocase(value, "none"))
        {
            m->tube[0] = '\0';
            return 0;
        }
        if (!bbc_addon_tube_known(value) || strlen(value) >= sizeof(m->tube) ||
            guard_change(g, model, m, BBC_ITEM_TUBE, 1) != 0)
        {
            return -1;
        }
        (void)bbc_snprintf(m->tube, sizeof(m->tube), "%s", value);
        return 0;
    }
    if (strcmp(key, "tube_clock") == 0)
    {
        unsigned mhz;

        if (bbc_config_parse_uint(value, 64u, &mhz) != 0)
        {
            return -1;
        }
        m->tube_mhz = mhz;
        return 0;
    }
    if (strcmp(key, "tube_fit") == 0)
    {
        m->tube_external = equal_nocase(value, "external");
        return m->tube_external || equal_nocase(value, "internal") ? 0 : -1;
    }
    if (strcmp(key, "tube_rom") == 0)
    {
        set_path(m->tube_rom, value);
        return 0;
    }
    if (strcmp(key, "bus_jim_ram_mb") == 0)
    {
        unsigned mb;

        if (bbc_config_parse_uint(value, BUS_JIM_MAX_MB, &mb) != 0 ||
            (mb > 0 && guard_change(g, model, m, BBC_ITEM_JIM, 1) != 0))
        {
            return -1;
        }
        m->jim_ram_mb = mb;
        return 0;
    }
    if (strncmp(key, "bus_harddisc_image", 18) == 0 && key[18] >= '0' &&
        key[18] < '0' + BBC_CONFIG_HD_UNITS && key[19] == '\0')
    {
        if (value[0] != '\0' && guard_change(g, model, m, BBC_ITEM_HDISC, 1) != 0)
        {
            return -1;
        }
        set_path(m->hd_image[key[18] - '0'], value);
        return 0;
    }
    if (strcmp(key, "bus_music5000") == 0)
    {
        int on = 0;

        if (parse_remote(value, &on) != 0 ||
            (on != 0 && guard_change(g, model, m, BBC_ITEM_MUSIC5000, 1) != 0))
        {
            return -1;
        }
        m->music5000 = on;
        return 0;
    }
    if (strcmp(key, "user_port") == 0)
    {
        int on = equal_nocase(value, "amx_mouse");

        if (!on && !equal_nocase(value, "none"))
        {
            return -1;
        }
        if (on != 0 && guard_change(g, model, m, BBC_ITEM_AMX, 1) != 0)
        {
            return -1;
        }
        m->amx_mouse = on;
        return 0;
    }
    if (strcmp(key, "bus_beebsid") == 0)
    {
        int on = 0;

        if (parse_remote(value, &on) != 0 ||
            (on != 0 && guard_change(g, model, m, BBC_ITEM_BEEBSID, 1) != 0))
        {
            return -1;
        }
        m->beebsid = on;
        return 0;
    }
    if (strcmp(key, "music5000_gain") == 0)
    {
        unsigned gain;

        if (bbc_config_parse_uint(value, 256u, &gain) != 0 || gain < 1u)
        {
            return -1;
        }
        m->music5000_gain = gain;
        return 0;
    }
    if (strcmp(key, "ap5_bus") == 0)
    {
        m->ap5_narrow = equal_nocase(value, "narrow");
        return m->ap5_narrow || equal_nocase(value, "wide") ? 0 : -1;
    }
    if (strcmp(key, "overclock") == 0)
    {
        return bbc_overclock_parse(value, &m->overclock);
    }
    if (strcmp(key, "autoboot") == 0)
    {
        int on = 0;

        if (parse_remote(value, &on) != 0)
        {
            return -1;
        }
        m->autoboot = on ? 1 : 2;
        return 0;
    }
    if (strcmp(key, "unrestricted_2mhz") == 0)
    {
        return parse_remote(value, &m->unrestricted);
    }
    if (strcmp(key, "plus3_dfs") == 0)
    {
        return model == BBC_MODEL_ELECTRON ? parse_remote(value, &m->plus3_dfs)
                                           : -2;
    }
    for (size_t i = 0; i < sizeof(k_boards) / sizeof(k_boards[0]); i++)
    {
        if (strcmp(key, k_boards[i].key) == 0)
        {
            int on = 0;

            if (parse_remote(value, &on) != 0)
            {
                return -1;
            }
            if (model == BBC_MODEL_ELECTRON &&
                guard_change(g, model, m, bbc_item_find(k_boards[i].key),
                             on) != 0)
            {
                return -1;
            }
            m->expansions = on != 0 ? (m->expansions | k_boards[i].flag)
                                    : (m->expansions & ~k_boards[i].flag);
            return 0;
        }
    }
    if ((slot = carrier_key(key)) >= 0)
    {
        if (!equal_nocase(value, "auto") && value[0] != '\0' &&
            bbc_carrier_from_id(value) == BBC_CARRIER_NONE)
        {
            return -1;
        }
        (void)bbc_snprintf(m->slot[slot].carrier, sizeof(m->slot[slot].carrier),
                           "%s", equal_nocase(value, "auto") ? "" : value);
        return 0;
    }
    if ((slot = slot_key(key)) < 0)
    {
        return -2;
    }
    if (equal_nocase(value, "ram"))
    {
        m->slot[slot].kind = BBC_SLOT_RAM;
        set_path(m->slot[slot].path, "");
    }
    else if (value[0] == '\0' || equal_nocase(value, "none"))
    {
        m->slot[slot].kind = BBC_SLOT_EMPTY;
        set_path(m->slot[slot].path, "");
    }
    else
    {
        set_rom(m, slot, value);
    }
    return 0;
}

/* Circle's C library has no memchr. */
static const char *find_char(const char *p, const char *end, char c)
{
    for (; p < end; p++)
    {
        if (*p == c)
        {
            return p;
        }
    }
    return NULL;
}

int bbc_config_autoboot(const bbc_config_t *config, bbc_model_t model)
{
    int own = config->model[model].autoboot;

    return own != 0 ? own == 1 : config->autoboot != 0;
}

int bbc_config_set_model(bbc_config_t *config, const char *id,
                         const char *key, const char *value, char *why,
                         size_t size)
{
    guard_t guard = {1, why, size};
    bbc_model_t model;

    if (why != NULL && size > 0u)
    {
        why[0] = '\0';
    }
    if (bbc_config_model_from_id(id, &model) != 0)
    {
        return -2;
    }
    return model_setting(model, &config->model[model], key, value, &guard);
}

/* Take the item out of the configuration, wherever it is held. */
static void item_clear(bbc_config_model_t *m, bbc_item_t item)
{
    switch (item)
    {
    case BBC_ITEM_PLUS1:
        m->expansions &= ~(unsigned)ELK_EXP_PLUS1;
        break;
    case BBC_ITEM_PLUS3:
        m->expansions &= ~(unsigned)ELK_EXP_PLUS3;
        break;
    case BBC_ITEM_AP5:
        m->expansions &= ~(unsigned)ELK_EXP_AP5;
        break;
    case BBC_ITEM_FIRSTBYTE:
        m->expansions &= ~(unsigned)ELK_EXP_FIRSTBYTE;
        break;
    case BBC_ITEM_TUBE:
        m->tube[0] = '\0';
        break;
    case BBC_ITEM_JIM:
        m->jim_ram_mb = 0u;
        break;
    case BBC_ITEM_MUSIC5000:
        m->music5000 = 0;
        break;
    case BBC_ITEM_BEEBSID:
        m->beebsid = 0;
        break;
    case BBC_ITEM_AMX:
        m->amx_mouse = 0;
        break;
    case BBC_ITEM_HDISC:
        memset(m->hd_image, 0, sizeof(m->hd_image));
        break;
    default:
        for (int i = 0; i < BBC_BOARD_MAX; i++)
        {
            if (bbc_item_find(m->fitted[i].id) == item)
            {
                memset(&m->fitted[i], 0, sizeof(m->fitted[i]));
            }
        }
        break;
    }
}

static void resolve_report(bbc_config_bad_fn fn, void *ctx, bbc_item_t item,
                           const bbc_compat_why_t *why)
{
    char reason[BBC_CONFIG_BAD_TEXT];
    char text[BBC_CONFIG_BAD_TEXT];

    if (fn == NULL)
    {
        return;
    }
    bbc_compat_text(why, item, reason, sizeof(reason));
    (void)bbc_snprintf(text, sizeof(text), "%s: %s", bbc_item_title(item),
                       reason);
    fn(ctx, 0u, BBC_PROB_INI_EXPANSION_CLASH, text);
}

int bbc_config_resolve(bbc_config_model_t *m, bbc_model_t model,
                       bbc_config_bad_fn bad_fn, void *ctx)
{
    bbc_compat_set_t want = bbc_config_compat_set(m, model);
    bbc_compat_set_t kept = {0u, 0};
    int dropped = 0;

    for (int i = 0; i < BBC_ITEM_COUNT; i++)
    {
        bbc_compat_why_t why;

        if ((want.items & BBC_ITEM_BIT(i)) == 0u ||
            bbc_item_conn((bbc_item_t)i) == BBC_CONN_CART)
        {
            continue;
        }
        if (bbc_compat_check(model, &kept, (bbc_item_t)i, &why) ==
            BBC_COMPAT_OK)
        {
            kept.items |= BBC_ITEM_BIT(i);
            continue;
        }
        item_clear(m, (bbc_item_t)i);
        resolve_report(bad_fn, ctx, (bbc_item_t)i, &why);
        dropped++;
    }
    for (int c = 0; c < BBC_CONFIG_CARTS; c++)
    {
        bbc_item_t item = bbc_item_find(m->cart[c].id);
        bbc_compat_why_t why;

        if (item == BBC_ITEM_COUNT)
        {
            continue;
        }
        if (bbc_compat_check(model, &kept, item, &why) == BBC_COMPAT_OK)
        {
            kept.items |= BBC_ITEM_BIT(item);
            kept.carts++;
            continue;
        }
        memset(&m->cart[c], 0, sizeof(m->cart[c]));
        resolve_report(bad_fn, ctx, item, &why);
        dropped++;
    }
    return dropped;
}

void bbc_config_case_fix(bbc_config_t *config)
{
    bbc_case_settings_t user = config->case_;
    bbc_case_settings_t *c = &config->case_;
    const unsigned set = config->case_set;
    const unsigned pins = BBC_CASE_SET_POWER_PIN | BBC_CASE_SET_RESET_PIN |
                          BBC_CASE_SET_HOLD_PIN | BBC_CASE_SET_HOLD2_PIN |
                          BBC_CASE_SET_LED_PIN;
    bbc_case_preset_t preset = user.preset;

    if ((set & pins) != 0u && preset == BBC_CASE_NONE)
    {
        preset = BBC_CASE_CUSTOM;
    }
    bbc_case_preset_fill(preset, c);
    if ((set & BBC_CASE_SET_POWER_PIN) != 0u)
        c->power.pin = user.power.pin;
    if ((set & BBC_CASE_SET_POWER_ACTIVE) != 0u)
        c->power.active_high = user.power.active_high;
    if ((set & BBC_CASE_SET_POWER_MODE) != 0u)
        c->power_mode = user.power_mode;
    if ((set & BBC_CASE_SET_RESET_PIN) != 0u)
        c->reset.pin = user.reset.pin;
    if ((set & BBC_CASE_SET_RESET_ACTIVE) != 0u)
        c->reset.active_high = user.reset.active_high;
    if ((set & BBC_CASE_SET_HOLD_PIN) != 0u)
        c->hold.pin = user.hold.pin;
    if ((set & BBC_CASE_SET_HOLD_ACTIVE) != 0u)
        c->hold.active_high = user.hold.active_high;
    if ((set & BBC_CASE_SET_HOLD2_PIN) != 0u)
        c->hold2.pin = user.hold2.pin;
    if ((set & BBC_CASE_SET_HOLD2_ACTIVE) != 0u)
        c->hold2.active_high = user.hold2.active_high;
    if ((set & BBC_CASE_SET_LED_PIN) != 0u)
        c->led.pin = user.led.pin;
    if ((set & BBC_CASE_SET_LED_ACTIVE) != 0u)
        c->led.active_high = user.led.active_high;
    if ((set & BBC_CASE_SET_RESET_SHORT) != 0u)
        c->reset_short = user.reset_short;
    if ((set & BBC_CASE_SET_RESET_LONG) != 0u)
        c->reset_long = user.reset_long;
    if ((set & BBC_CASE_SET_FAN_PIN) == 0u)
    {
        config->fan.pin = bbc_case_preset_fan_pin(preset);
    }
}

void bbc_config_case_select(bbc_config_t *config, bbc_case_preset_t preset)
{
    config->case_set = 0;
    config->case_.preset = preset;
    bbc_config_case_fix(config);
}

int bbc_config_parse_ex(bbc_config_t *config, const char *text, size_t len,
                        bbc_config_bad_fn bad_fn, void *ctx)
{
    const char *p = text;
    const char *end = text + len;
    bbc_config_model_t *section = NULL;
    bbc_model_t model = BBC_MODEL_B;
    int in_global = 1;
    int in_joy = 0;
    int bad = 0;
    unsigned seen = 0u;
    unsigned line_no = 0;

    while (p < end)
    {
        const char *eol = find_char(p, end, '\n');
        const char *line_end = eol != NULL ? eol : end;
        const char *first = p;
        const char *eq;
        char key[32];
        char value[BBC_CONFIG_PATH_MAX];
        int why = -1;
        int r;

        line_no++;
        while (first < line_end &&
               (*first == ' ' || *first == '\t' || *first == '\r'))
        {
            first++;
        }
        if (first == line_end || *first == '#' || *first == ';')
        {
        }
        else if (*first == '[')
        {
            size_t n;

            in_global = 0;
            section = NULL;
            in_joy = 0;
            if (trimmed(first, line_end, key, sizeof(key)) != 0 ||
                (n = strlen(key)) < 3 || key[n - 1] != ']')
            {
                why = BBC_PROB_INI_SECTION_BAD;
            }
            else
            {
                key[n - 1] = '\0';
                if (strcmp(key + 1, "joystick") == 0)
                {
                    in_joy = 1;
                }
                else if (bbc_config_model_from_id(key + 1, &model) == 0)
                {
                    /* A section lists every filled slot. */
                    section = &config->model[model];
                    seen |= 1u << (unsigned)model;
                    memset(section->slot, 0, sizeof(section->slot));
                    memset(section->fitted, 0, sizeof(section->fitted));
                    memset(section->cart, 0, sizeof(section->cart));
                }
                else
                {
                    why = BBC_PROB_INI_SECTION_UNKNOWN;
                }
            }
        }
        else if ((eq = find_char(p, line_end, '=')) == NULL)
        {
            why = BBC_PROB_INI_NO_EQUALS;
        }
        else if (trimmed(p, eq, key, sizeof(key)) != 0 ||
                 trimmed(eq + 1, line_end, value, sizeof(value)) != 0)
        {
            why = BBC_PROB_INI_TOO_LONG;
        }
        else if (in_joy)
        {
            r = joy_setting(&config->joy, key, value);
            if (r != 0)
            {
                why = r == -2 ? BBC_PROB_INI_KEY_UNKNOWN
                              : BBC_PROB_INI_VALUE_BAD;
            }
        }
        else if (!in_global && section == NULL)
        {
            why = BBC_PROB_INI_NO_SECTION;
        }
        else if ((r = in_global ? global_setting(config, key, value)
                                : model_setting(model, section, key, value, NULL)) !=
                 0)
        {
            why = r == -2 ? BBC_PROB_INI_KEY_UNKNOWN : BBC_PROB_INI_VALUE_BAD;
        }
        if (why >= 0)
        {
            bad++;
            if (bad_fn != NULL)
            {
                char text_out[BBC_CONFIG_BAD_TEXT];

                trimmed(first, line_end, text_out, sizeof(text_out));
                if ((size_t)(line_end - first) >= sizeof(text_out))
                {
                    memcpy(text_out, first, sizeof(text_out) - 1u);
                    text_out[sizeof(text_out) - 1u] = '\0';
                }
                bad_fn(ctx, line_no, (bbc_prob_code_t)why, text_out);
            }
        }
        p = eol != NULL ? eol + 1 : end;
    }
    for (int i = 0; i < BBC_CONFIG_MODELS; i++)
    {
        if ((seen & (1u << (unsigned)i)) != 0u)
        {
            bad += bbc_config_resolve(&config->model[i], (bbc_model_t)i,
                                      bad_fn, ctx);
        }
    }
    if (!bbc_fan_temps_ok(config->fan.on_c, config->fan.off_c))
    {
        config->fan.on_c = BBC_FAN_ON_DEFAULT;
        config->fan.off_c = BBC_FAN_OFF_DEFAULT;
        bad++;
    }
    bbc_config_case_fix(config);
    return bad;
}

int bbc_config_parse(bbc_config_t *config, const char *text, size_t len)
{
    return bbc_config_parse_ex(config, text, len, NULL, NULL);
}

typedef struct
{
    char *out;
    size_t cap;
    size_t len;
    int overflow;
} text_out_t;

/* v as decimal digits (up to 9999) in buf, which holds 8 bytes. */
static const char *decimal(char *buf, unsigned v)
{
    char rev[8];
    size_t n = 0;
    size_t i = 0;

    do
    {
        rev[n++] = (char)('0' + v % 10u);
        v /= 10u;
    } while (v != 0 && n < 4);
    while (n > 0)
    {
        buf[i++] = rev[--n];
    }
    buf[i] = '\0';
    return buf;
}

static void put(text_out_t *t, const char *fmt, const char *a, const char *b)
{
    int n;

    if (t->overflow)
    {
        return;
    }
    n = bbc_snprintf(t->out + t->len, t->cap - t->len, fmt, a, b);
    if (n < 0 || (size_t)n >= t->cap - t->len)
    {
        t->overflow = 1;
        return;
    }
    t->len += (size_t)n;
}

/* The preset, then each key that differs from what the preset fills in. */
static void put_pin(text_out_t *t, const char *pin_fmt,
                    const char *active_fmt, const bbc_case_pin_t *have,
                    const bbc_case_pin_t *base)
{
    char num[8];

    if (have->pin != base->pin)
    {
        (void)bbc_snprintf(num, sizeof(num), "%d", have->pin);
        put(t, pin_fmt, have->pin == BBC_CASE_NO_PIN ? "off" : num, "");
    }
    if (have->active_high != base->active_high)
    {
        put(t, active_fmt, have->active_high ? "high" : "low", "");
    }
}

static void put_case(text_out_t *t, const bbc_config_t *config)
{
    const bbc_case_settings_t *c = &config->case_;
    bbc_case_settings_t base;

    bbc_case_preset_fill(c->preset, &base);
    if (c->preset != BBC_CASE_NONE)
    {
        put(t, "case = %s%s\n", bbc_case_preset_name(c->preset), "");
    }
    put_pin(t, "case_power_pin = %s%s\n", "case_power_active = %s%s\n", &c->power, &base.power);
    put_pin(t, "case_reset_pin = %s%s\n", "case_reset_active = %s%s\n", &c->reset, &base.reset);
    put_pin(t, "case_hold_pin = %s%s\n", "case_hold_active = %s%s\n", &c->hold, &base.hold);
    put_pin(t, "case_hold2_pin = %s%s\n", "case_hold2_active = %s%s\n", &c->hold2, &base.hold2);
    put_pin(t, "case_led_pin = %s%s\n", "case_led_active = %s%s\n", &c->led, &base.led);
    if (c->power_mode != base.power_mode)
    {
        put(t, "case_power_mode = %s%s\n",
            c->power_mode == BBC_CASE_POWER_MOMENTARY
                ? "momentary"
                : (c->power_mode == BBC_CASE_POWER_LATCHING
                       ? "latching"
                       : (c->power_mode == BBC_CASE_POWER_PULSE ? "pulse"
                                                                : "auto")),
            "");
    }
    if (c->reset_short != base.reset_short)
    {
        put(t, "case_reset_short = %s%s\n", "none", "");
    }
    if (c->reset_long != base.reset_long)
    {
        put(t, "case_reset_long = %s%s\n", "none", "");
    }
}

int bbc_config_format(const bbc_config_t *config, char *out, size_t cap)
{
    text_out_t t = {out, cap, 0, cap == 0};
    static const bbc_model_t order[BBC_CONFIG_MODELS] = {
        BBC_MODEL_B, BBC_MODEL_BPLUS, BBC_MODEL_MASTER128,
        BBC_MODEL_ELECTRON};

    put(&t, "# Acorn machine configuration%s%s\n", "", "");
    put(&t, "machine = %s%s\n", bbc_config_model_id(config->machine), "");
    for (int d = 0; d < BBC_CONFIG_DRIVES; d++)
    {
        char key[16];

        if (config->drive[d].path[0] == '\0')
        {
            continue;
        }
        (void)bbc_snprintf(key, sizeof(key), "drive%d", d);
        put(&t, "%s = %s\n", key, config->drive[d].path);
        put(&t, "%s_protect = %s\n", key,
            config->drive[d].write_protect ? "1" : "0");
    }
    if (config->mmb.path[0] != '\0')
    {
        put(&t, "mmb = %s%s\n", config->mmb.path, "");
        put(&t, "mmb_protect = %s%s\n",
            config->mmb.write_protect ? "1" : "0", "");
    }
    if (strcmp(config->rom_folder, BBC_CONFIG_ROM_FOLDER) != 0)
    {
        put(&t, "rom_folder = %s%s\n", config->rom_folder, "");
    }
    put(&t, "fps = %s%s\n", config->show_fps ? "on" : "off", "");
    put(&t, "cpu_clock = %s%s\n", config->cpu_auto ? "automatic" : "maximum", "");
    put(&t, "picture = %s%s\n",
        config->picture == BBC_PICTURE_STRETCH ? "stretch"
        : config->picture == BBC_PICTURE_WHOLE ? "whole"
                                               : "4:3",
        "");
    if (config->host != BBC_HOST_UNKNOWN)
    {
        put(&t, "host = %s%s\n", bbc_host_key(config->host), "");
    }
    put(&t, "autoboot = %s%s\n", config->autoboot ? "on" : "off", "");
    put(&t, "key_ghosting = %s%s\n", config->key_ghosting ? "on" : "off", "");
    if (config->tape[0] != '\0')
    {
        put(&t, "tape = %s%s\n", config->tape, "");
    }
    put(&t, "statusbar = %s%s\n",
        config->statusbar == BBC_STATUSBAR_ON         ? "on"
        : config->statusbar == BBC_STATUSBAR_ACTIVITY ? "activity"
                                                      : "off",
        "");
    if (config->fastfwd != BBC_FASTFWD_OFF)
    {
        put(&t, "fastfwd = %s%s\n", bbc_fastfwd_name(config->fastfwd), "");
    }
    put(&t, "scanlines = %s%s\n",
        config->scanlines == BBC_SCANLINES_LIGHT    ? "light"
        : config->scanlines == BBC_SCANLINES_STRONG ? "strong"
                                                    : "off",
        "");
    {
        bbc_notice_levels_t standard;

        bbc_notice_defaults(&standard);
        for (int k = 0; k < BBC_NOTICE_KINDS; k++)
        {
            if (config->notice.level[k] != standard.level[k])
            {
                put(&t, "notice.%s = %s\n",
                    bbc_notice_kind_name((bbc_notice_kind_t)k),
                    bbc_notice_level_name(
                        (bbc_notice_level_t)config->notice.level[k]));
            }
        }
    }
    put(&t, "remote = %s%s\n", config->net.remote ? "on" : "off", "");
    put(&t, "hostname = %s%s\n", config->net.hostname, "");
    if (config->net.link != BBC_LINK_AUTO)
    {
        put(&t, "link = %s%s\n",
            config->net.link == BBC_LINK_WIFI ? "wifi" : "ethernet", "");
    }
    if (config->net.ntp != BBC_NTP_AUTO)
    {
        put(&t, "ntp = %s%s\n", config->net.ntp == BBC_NTP_ON ? "on" : "off", "");
    }
    if (strcmp(config->net.ntp_server, BBC_CONFIG_NTP_SERVER_DEFAULT) != 0)
    {
        put(&t, "ntp_server = %s%s\n", config->net.ntp_server, "");
    }
    if (config->net.tz.uk)
    {
        put(&t, "timezone = uk%s%s\n", "", "");
    }
    else if (config->net.tz.minutes != 0)
    {
        char num[8];

        (void)bbc_snprintf(num, sizeof(num), "%d", config->net.tz.minutes);
        put(&t, "timezone = %s%s\n", num, "");
    }
    if (config->net.wait)
    {
        put(&t, "net_wait = on%s%s\n", "", "");
    }
    if (config->net.wait_timeout != BBC_CONFIG_NET_WAIT_DEFAULT)
    {
        char digits[8];

        put(&t, "net_wait_timeout = %s%s\n",
            decimal(digits, config->net.wait_timeout), "");
    }
    if (config->net.password[0] != '\0')
    {
        put(&t, "remote_password = %s%s\n", config->net.password, "");
    }
    if (config->fan.pin != bbc_case_preset_fan_pin(config->case_.preset))
    {
        char num[8];

        (void)bbc_snprintf(num, sizeof(num), "%d", config->fan.pin);
        put(&t, "fan_pin = %s%s\n",
            config->fan.pin == BBC_FAN_NO_PIN ? "off" : num, "");
    }
    /* The thresholds and level are kept while the pin is off. */
    if (config->fan.pin != BBC_FAN_NO_PIN ||
        config->fan.on_c != BBC_FAN_ON_DEFAULT ||
        config->fan.off_c != BBC_FAN_OFF_DEFAULT || !config->fan.active_high)
    {
        char num[8];

        (void)bbc_snprintf(num, sizeof(num), "%u", config->fan.on_c);
        put(&t, "fan_on = %s%s\n", num, "");
        (void)bbc_snprintf(num, sizeof(num), "%u", config->fan.off_c);
        put(&t, "fan_off = %s%s\n", num, "");
        if (!config->fan.active_high)
        {
            put(&t, "fan_active = low%s%s\n", "", "");
        }
    }
    put_case(&t, config);
    if (config->control.on || config->control.password[0] != '\0')
    {
        put(&t, "control = %s%s\n", config->control.on ? "on" : "off", "");
    }
    if (config->control.password[0] != '\0')
    {
        put(&t, "control_password = %s%s\n", config->control.password, "");
    }
    if (config->control.open)
    {
        put(&t, "control_open = on%s%s\n", "", "");
    }
    if (config->control.firmware)
    {
        put(&t, "control_firmware = on%s%s\n", "", "");
    }
    if (config->control.evict_seconds != BBC_CONFIG_CONTROL_EVICT_DEFAULT)
    {
        char digits[8];

        put(&t, "control_evict_seconds = %s%s\n",
            decimal(digits, config->control.evict_seconds), "");
    }
    if (config->net.ip[0] != '\0')
    {
        put(&t, "ip = %s%s\n", config->net.ip, "");
    }
    if (config->net.netmask[0] != '\0')
    {
        put(&t, "netmask = %s%s\n", config->net.netmask, "");
    }
    if (config->net.gateway[0] != '\0')
    {
        put(&t, "gateway = %s%s\n", config->net.gateway, "");
    }
    if (config->net.dns[0] != '\0')
    {
        put(&t, "dns = %s%s\n", config->net.dns, "");
    }
    for (int i = 0; i < BBC_CONFIG_MODELS; i++)
    {
        const bbc_config_model_t *m = &config->model[order[i]];

        put(&t, "\n[%s]%s\n", bbc_config_model_id(order[i]), "");
        put(&t, "system_rom = %s%s\n", m->system_rom, "");
        put(&t, "font_rom = %s%s\n", m->font_rom, "");
        if (order[i] == BBC_MODEL_B || order[i] == BBC_MODEL_BPLUS)
        {
            char kb[8];

            (void)bbc_snprintf(kb, sizeof(kb), "%d",
                               bbc_config_ram_kb(m, order[i]));
            put(&t, "ram = %s\n%s", kb, "");
        }
        for (size_t b = 0; b < sizeof(k_boards) / sizeof(k_boards[0]); b++)
        {
            if (order[i] == BBC_MODEL_ELECTRON)
            {
                put(&t, "%s = %s\n", k_boards[b].key,
                    (m->expansions & k_boards[b].flag) != 0u ? "on" : "off");
            }
        }
        if (order[i] == BBC_MODEL_ELECTRON)
        {
            put(&t, "plus3_dfs = %s%s\n", m->plus3_dfs != 0 ? "on" : "off", "");
            put(&t, "board = %s%s\n",
                m->board == ELK_BOARD_MRB    ? "mrb"
                : m->board == ELK_BOARD_OSTC ? "ostc"
                                             : "none",
                "");
            put(&t, "mrb_mode = %s%s\n",
                m->mrb_mode == 1 ? "turbo" : m->mrb_mode == 2 ? "64k"
                                                              : "normal",
                "");
            put(&t, "ostc_switch = %s%s\n", m->ostc_switch != 0 ? "on" : "off",
                "");
            put(&t, "unrestricted_2mhz = %s%s\n",
                m->unrestricted != 0 ? "on" : "off", "");
        }
        if (m->autoboot != 0)
        {
            put(&t, "autoboot = %s%s\n", m->autoboot == 1 ? "on" : "off", "");
        }
        if (m->tube[0] != '\0')
        {
            put(&t, "tube = %s%s\n", m->tube, "");
            if (m->tube_mhz != 0u)
            {
                char mhz[8];

                (void)bbc_snprintf(mhz, sizeof(mhz), "%u", m->tube_mhz);
                put(&t, "tube_clock = %s%s\n", mhz, "");
            }
            if (order[i] == BBC_MODEL_MASTER128)
            {
                put(&t, "tube_fit = %s%s\n",
                    m->tube_external != 0 ? "external" : "internal", "");
            }
            if (m->tube_rom[0] != '\0')
            {
                put(&t, "tube_rom = %s%s\n", m->tube_rom, "");
            }
        }
        if (m->jim_ram_mb != 0u)
        {
            char mb[8];

            (void)bbc_snprintf(mb, sizeof(mb), "%u", m->jim_ram_mb);
            put(&t, "bus_jim_ram_mb = %s%s\n", mb, "");
        }
        for (int u = 0; u < BBC_CONFIG_HD_UNITS; u++)
        {
            if (m->hd_image[u][0] != '\0')
            {
                char key[32];

                (void)bbc_snprintf(key, sizeof(key), "bus_harddisc_image%d", u);
                put(&t, "%s = %s\n", key, m->hd_image[u]);
            }
        }
        if (m->music5000 != 0)
        {
            put(&t, "bus_music5000 = %s%s\n", "on", "");
            if (m->music5000_gain != 0u)
            {
                char g[8];

                (void)bbc_snprintf(g, sizeof(g), "%u", m->music5000_gain);
                put(&t, "music5000_gain = %s%s\n", g, "");
            }
        }
        if (m->overclock != BBC_OVERCLOCK_OFF)
        {
            put(&t, "overclock = %s%s\n", bbc_overclock_name(m->overclock), "");
        }
        if (m->beebsid != 0)
        {
            put(&t, "bus_beebsid = %s%s\n", "on", "");
        }
        if (m->amx_mouse != 0)
        {
            put(&t, "user_port = %s%s\n", "amx_mouse", "");
        }
        if (order[i] == BBC_MODEL_ELECTRON && m->ap5_narrow != 0)
        {
            put(&t, "ap5_bus = %s%s\n", "narrow", "");
        }
        for (int b = 0; b < BBC_BOARD_MAX; b++)
        {
            if (m->fitted[b].id[0] != '\0')
            {
                char key[16];

                (void)bbc_snprintf(key, sizeof(key), "board%d", b + 1);
                put(&t, "%s = %s", key, m->fitted[b].id);
                put(&t, "%s%s\n", m->fitted[b].wp != 0 ? ",wp" : "", "");
            }
        }
        for (int c = 0; c < BBC_CONFIG_CARTS; c++)
        {
            char key[16];

            if (m->cart[c].id[0] == '\0')
            {
                continue;
            }
            (void)bbc_snprintf(key, sizeof(key), "cart%d", c + 1);
            put(&t, "%s = %s", key, m->cart[c].id);
            put(&t, "%s%s\n", m->cart[c].wp != 0 ? ",wp" : "", "");
            if (m->cart[c].rom[0] != '\0')
            {
                (void)bbc_snprintf(key, sizeof(key), "cart%d_rom", c + 1);
                put(&t, "%s = %s\n", key, m->cart[c].rom);
            }
        }
        for (int slot = BBC_MACHINE_SLOT_COUNT - 1; slot >= 0; slot--)
        {
            char key[16];

            if (m->slot[slot].kind == BBC_SLOT_EMPTY)
            {
                continue;
            }
            (void)bbc_snprintf(key, sizeof(key), "slot%d", slot);
            put(&t, "%s = %s\n", key,
                m->slot[slot].kind == BBC_SLOT_RAM ? "ram"
                                                   : m->slot[slot].path);
            if (m->slot[slot].carrier[0] != '\0')
            {
                (void)bbc_snprintf(key, sizeof(key), "slot%d_carrier", slot);
                put(&t, "%s = %s\n", key, m->slot[slot].carrier);
            }
        }
    }
    {
        char num[16];
        char name[BBC_JOY_NAME_MAX];
        const bbc_config_joy_t *j = &config->joy;
        const char *keys[6] = {NULL};
        char list[6 * (BBC_JOY_NAME_MAX + 1) + 1];
        const uint8_t usage[6] = {j->keys.up,   j->keys.down, j->keys.left,
                                  j->keys.right, j->keys.fire, j->keys.fire2};

        put(&t, "\n[joystick]%s%s\n", "", "");
        put(&t, "joy1 = %s%s\n", k_joy_ports[j->port[0]], "");
        put(&t, "joy2 = %s%s\n", k_joy_ports[j->port[1]], "");
        put(&t, "source = %s%s\n", k_joy_sources[j->map.source], "");
        (void)bbc_snprintf(num, sizeof(num), "%u", j->map.deadzone);
        put(&t, "deadzone = %s%s\n", num, "");
        put(&t, "invert_x1 = %s%s\n", j->map.invert_x[0] != 0 ? "on" : "off", "");
        put(&t, "invert_y1 = %s%s\n", j->map.invert_y[0] != 0 ? "on" : "off", "");
        put(&t, "invert_x2 = %s%s\n", j->map.invert_x[1] != 0 ? "on" : "off", "");
        put(&t, "invert_y2 = %s%s\n", j->map.invert_y[1] != 0 ? "on" : "off", "");
        put(&t, "fire1 = %s%s\n",
            j->map.fire1 >= 0 ? bbc_joy_button_name(j->map.fire1) : "none", "");
        put(&t, "fire2 = %s%s\n",
            j->map.fire2 >= 0 ? bbc_joy_button_name(j->map.fire2) : "none", "");
        list[0] = '\0';
        for (int i = 0; i < 6; i++)
        {
            const char *n = bbc_joy_usage_name(usage[i], name);

            keys[i] = n != NULL ? n : "up";
            if (i > 0)
            {
                strcat(list, ",");
            }
            strcat(list, keys[i]);
        }
        put(&t, "keys = %s%s\n", list, "");
        for (int i = 0; i < j->padkeys.count; i++)
        {
            const char *u = bbc_joy_usage_name(j->padkeys.key[i].usage, name);

            if (u == NULL)
            {
                continue;
            }
            (void)bbc_snprintf(list, sizeof(list), "%s %s",
                               bbc_joy_button_name(j->padkeys.key[i].button), u);
            put(&t, "padkey = %s%s\n", list, "");
        }
    }
    return t.overflow ? -1 : (int)t.len;
}

static int ends_with(const char *name, const char *ext)
{
    size_t n = strlen(name);
    size_t e = strlen(ext);

    return n > e && equal_nocase(name + n - e, ext);
}

int bbc_config_disc_kind(const char *name, bbc_disc_layout_t *layout,
                         int *sides)
{
    static const struct
    {
        const char *ext;
        bbc_disc_layout_t layout;
        int sides;
    } kinds[] = {
        {".ssd", BBC_DISC_DFS, 1},  {".dsd", BBC_DISC_DFS, 2},
        {".adf", BBC_DISC_ADFS, 1}, {".adm", BBC_DISC_ADFS, 1},
        {".adl", BBC_DISC_ADFS, 2},
        /* Track images take their geometry from the file. */
        {".hfe", BBC_DISC_DFS, 0},  {".fsd", BBC_DISC_DFS, 0},
    };

    for (size_t i = 0; i < sizeof(kinds) / sizeof(kinds[0]); i++)
    {
        if (ends_with(name, kinds[i].ext))
        {
            *layout = kinds[i].layout;
            *sides = kinds[i].sides;
            return 0;
        }
    }
    return -1;
}

size_t bbc_config_disc_size(bbc_disc_layout_t layout, int sides)
{
    return (size_t)sides * 80u * (layout == BBC_DISC_ADFS ? 4096u : 2560u);
}

/* A path names the file at fault; for the other problems the text itself is
 * the detail, unless the caller gives one. */
static void note_detail(const bbc_config_io_t *io, bbc_prob_code_t code,
                        const char *fmt, const char *a, const char *detail)
{
    char text[BBC_CONFIG_PATH_MAX + 48];

    if (io == NULL || (io->note == NULL && io->report == NULL))
    {
        return;
    }
    (void)bbc_snprintf(text, sizeof(text), fmt, a);
    if (io->note != NULL)
    {
        io->note(io->context, text);
    }
    if (io->report != NULL)
    {
        int is_path = code >= BBC_PROB_ROM_SYSTEM_MISSING &&
                      code <= BBC_PROB_HD_BAD;

        io->report(io->context, code, is_path ? a : NULL,
                   detail != NULL ? detail : is_path ? NULL : text);
    }
}

static void note(const bbc_config_io_t *io, bbc_prob_code_t code,
                 const char *fmt, const char *a)
{
    note_detail(io, code, fmt, a, NULL);
}

/* A ROM of the wrong size: say how big it was. */
static void note_size(const bbc_config_io_t *io, bbc_prob_code_t code,
                      const char *fmt, const char *path, size_t size)
{
    char found[24];

    (void)bbc_snprintf(found, sizeof(found), "found %u bytes",
                       (unsigned)size);
    note_detail(io, code, fmt, path, found);
}

/* Fit an image in a BBC slot: a plain ROM, or the image of a carrier board,
 * found from the image or named by the slot. Says why when it cannot. */
static void fit_slot_rom(bbc_machine_t *machine, int slot,
                         const bbc_config_slot_t *s, const uint8_t *data,
                         size_t size, const bbc_config_io_t *io)
{
    bbc_carrier_match_t match = {NULL, NULL, BBC_CARRIER_NONE, NULL};
    bbc_carrier_type_t type = bbc_carrier_from_id(s->carrier);
    int known = bbc_carrier_identify(data, size, &match);
    char text[BBC_CONFIG_PATH_MAX];

    if (type == BBC_CARRIER_NONE && known != 0 && match.whole != NULL)
    {
        (void)bbc_snprintf(text, sizeof(text), "wanted the whole image of %s",
                           match.whole);
        note_detail(io, BBC_PROB_ROM_HALF, "%s is part of a carrier ROM",
                    s->path, text);
        return;
    }
    if (type == BBC_CARRIER_NONE && known != 0)
    {
        type = match.type;
    }
    if (type != BBC_CARRIER_NONE)
    {
        if (bbc_machine_set_slot_carrier(machine, slot, type, data, size) != 0)
        {
            note_size(io, BBC_PROB_ROM_SIZE,
                      "%s is the wrong size for its carrier", s->path, size);
        }
        return;
    }
    if (size > BBC_MACHINE_ROM_SIZE)
    {
        (void)bbc_snprintf(text, sizeof(text), "%u KB%s%s",
                           (unsigned)(size / 1024u),
                           known != 0 ? ", a carrier not yet supported: " : "",
                           known != 0 ? match.carrier_id : "");
        note_detail(io, BBC_PROB_ROM_CARRIER, "%s needs a carrier board",
                    s->path, text);
        return;
    }
    if (bbc_machine_set_slot_rom(machine, slot, data, size) != 0)
    {
        note(io, BBC_PROB_ROM_SIZE, "%s is not an 8 or 16 KB ROM", s->path);
    }
}

/* A system ROM the machine refused: a size it cannot take, or a whole image
 * whose reset vector is not in the top 16 KB. */
static void note_system_refused(const bbc_config_io_t *io, const char *path,
                                size_t size)
{
    if (size == 16384u || size == 32768u || size == 131072u)
    {
        note_detail(io, BBC_PROB_ROM_SYSTEM_BAD, "%s is not a system ROM", path,
                    "no reset vector in the top 16 KB");
        return;
    }
    note_size(io, BBC_PROB_ROM_SYSTEM_SIZE, "%s is not a system ROM", path,
              size);
}

/* The boards of the model that fit together, in the order listed; the rest
 * are noted and left out. Returns how many are kept. */
static int fit_boards(const bbc_config_model_t *m, bbc_model_t model,
                      const bbc_config_io_t *io, const bbc_board_t **kept)
{
    const char *ids[BBC_BOARD_MAX];
    int n = 0;

    for (int i = 0; i < BBC_BOARD_MAX; i++)
    {
        bbc_board_set_t set = {model, bbc_config_ram_kb(m, model),
                               bbc_config_edge_items(m), ids, n};
        const bbc_board_t *b = bbc_board_find(m->fitted[i].id);
        bbc_board_fit_t fit;
        char reason[80];

        if (b == NULL)
        {
            continue;
        }
        fit = bbc_board_fits_why(&set, b, reason, sizeof(reason));
        if (fit != BBC_BOARD_FITS)
        {
            char why[BBC_CONFIG_PATH_MAX];

            (void)bbc_snprintf(why, sizeof(why), "%s, %s", b->title, reason);
            note(io, BBC_PROB_ADDON_NOT_FITTED, "board not fitted: %s", why);
            continue;
        }
        ids[n] = b->id;
        kept[n] = b;
        n++;
    }
    return n;
}

static int boards_that_fit(const bbc_config_t *config,
                           const bbc_config_io_t *io,
                           const bbc_board_t **kept)
{
    return fit_boards(&config->model[config->machine], config->machine, io,
                      kept);
}

static const bbc_board_t *cart_that_fits(const bbc_config_model_t *m,
                                         bbc_model_t model, int c,
                                         const char **ids, int n,
                                         const bbc_config_io_t *io);

uint32_t bbc_config_edge_items(const bbc_config_model_t *m)
{
    uint32_t items = 0u;

    if ((m->expansions & ELK_EXP_PLUS1) != 0u)
    {
        items |= BBC_ITEM_BIT(BBC_ITEM_PLUS1);
    }
    if ((m->expansions & ELK_EXP_PLUS3) != 0u)
    {
        items |= BBC_ITEM_BIT(BBC_ITEM_PLUS3);
    }
    if ((m->expansions & ELK_EXP_AP5) != 0u)
    {
        items |= BBC_ITEM_BIT(BBC_ITEM_AP5);
    }
    if ((m->expansions & ELK_EXP_FIRSTBYTE) != 0u)
    {
        items |= BBC_ITEM_BIT(BBC_ITEM_FIRSTBYTE);
    }
    return items;
}

bbc_compat_set_t bbc_config_compat_set(const bbc_config_model_t *m,
                                       bbc_model_t model)
{
    bbc_compat_set_t set = {0u, 0};

    if (model == BBC_MODEL_ELECTRON)
    {
        set.items = bbc_config_edge_items(m);
    }
    for (int i = 0; i < BBC_BOARD_MAX; i++)
    {
        bbc_item_t item = bbc_item_find(m->fitted[i].id);

        if (item != BBC_ITEM_COUNT)
        {
            set.items |= BBC_ITEM_BIT(item);
        }
    }
    for (int c = 0; c < BBC_CONFIG_CARTS; c++)
    {
        bbc_item_t item = bbc_item_find(m->cart[c].id);

        if (item != BBC_ITEM_COUNT)
        {
            set.items |= BBC_ITEM_BIT(item);
            set.carts++;
        }
    }
    set.items |= (m->tube[0] != '\0' ? BBC_ITEM_BIT(BBC_ITEM_TUBE) : 0u) |
                 (m->jim_ram_mb != 0u ? BBC_ITEM_BIT(BBC_ITEM_JIM) : 0u) |
                 (m->music5000 != 0 ? BBC_ITEM_BIT(BBC_ITEM_MUSIC5000) : 0u) |
                 (m->beebsid != 0 ? BBC_ITEM_BIT(BBC_ITEM_BEEBSID) : 0u) |
                 (m->amx_mouse != 0 ? BBC_ITEM_BIT(BBC_ITEM_AMX) : 0u);
    for (int u = 0; u < BBC_CONFIG_HD_UNITS; u++)
    {
        if (m->hd_image[u][0] != '\0')
        {
            set.items |= BBC_ITEM_BIT(BBC_ITEM_HDISC);
        }
    }
    return set;
}

int bbc_config_firstbyte_blocked(const bbc_config_model_t *m)
{
    bbc_compat_set_t have = bbc_config_compat_set(m, BBC_MODEL_ELECTRON);

    have.items &= ~BBC_ITEM_BIT(BBC_ITEM_FIRSTBYTE);
    return bbc_compat_check(BBC_MODEL_ELECTRON, &have, BBC_ITEM_FIRSTBYTE,
                            NULL) == BBC_COMPAT_CLASH;
}

unsigned bbc_config_expansions(const bbc_config_model_t *m)
{
    return bbc_config_firstbyte_blocked(m) != 0
               ? m->expansions & ~(unsigned)ELK_EXP_FIRSTBYTE
               : m->expansions;
}

int bbc_config_drop_unfit(bbc_config_model_t *m, bbc_model_t model)
{
    const char *ids[BBC_BOARD_MAX];
    int n = 0;
    int dropped = 0;

    for (int i = 0; i < BBC_BOARD_MAX; i++)
    {
        bbc_board_set_t set = {model, bbc_config_ram_kb(m, model),
                               bbc_config_edge_items(m), ids, n};
        const bbc_board_t *b = bbc_board_find(m->fitted[i].id);

        if (m->fitted[i].id[0] == '\0')
        {
            continue;
        }
        if (b != NULL && bbc_board_fits(&set, b) == BBC_BOARD_FITS)
        {
            ids[n++] = b->id;
            continue;
        }
        memset(&m->fitted[i], 0, sizeof(m->fitted[i]));
        dropped++;
    }
    n = 0;
    for (int c = 0; c < BBC_CONFIG_CARTS; c++)
    {
        const bbc_board_t *b = cart_that_fits(m, model, c, ids, n, NULL);

        if (b != NULL)
        {
            ids[n++] = b->id;
        }
        else if (m->cart[c].id[0] != '\0')
        {
            memset(&m->cart[c], 0, sizeof(m->cart[c]));
            dropped++;
        }
    }
    return dropped;
}

int bbc_config_boards_offered(const bbc_config_model_t *m, bbc_model_t model,
                              const bbc_board_t **out, int max)
{
    const char *ids[BBC_BOARD_MAX];
    int fitted = 0;
    int n = 0;

    for (int i = 0; i < BBC_BOARD_MAX; i++)
    {
        if (m->fitted[i].id[0] != '\0')
        {
            ids[fitted++] = m->fitted[i].id;
        }
    }
    for (int i = 0; i < bbc_board_count() && n < max; i++)
    {
        const bbc_board_t *b = bbc_board_at(i);
        bbc_board_set_t set = {model, bbc_config_ram_kb(m, model),
                               bbc_config_edge_items(m), ids,
                               fitted};

        if ((b->kind == BBC_BOARD_BANKS || b->kind == BBC_BOARD_MAIN_RAM) &&
            bbc_board_fits(&set, b) == BBC_BOARD_FITS)
        {
            out[n++] = b;
        }
    }
    return n;
}

int bbc_config_carts_offered(const bbc_config_model_t *m, bbc_model_t model,
                             int socket, const bbc_board_t **out, int max)
{
    const char *ids[1];
    int fitted = 0;
    int n = 0;

    if (m->cart[1 - socket].id[0] != '\0')
    {
        ids[fitted++] = m->cart[1 - socket].id;
    }
    for (int i = 0; i < bbc_board_count() && n < max; i++)
    {
        const bbc_board_t *b = bbc_board_at(i);
        bbc_board_set_t set = {model, 0,
                               bbc_config_edge_items(m), ids,
                               fitted};

        if (b->kind == BBC_BOARD_CART && bbc_board_fits(&set, b) == BBC_BOARD_FITS)
        {
            out[n++] = b;
        }
    }
    return n;
}

int bbc_config_board_add(bbc_config_model_t *m, const char *id)
{
    for (int i = 0; i < BBC_BOARD_MAX; i++)
    {
        if (m->fitted[i].id[0] == '\0')
        {
            memset(&m->fitted[i], 0, sizeof(m->fitted[i]));
            (void)bbc_snprintf(m->fitted[i].id, sizeof(m->fitted[i].id), "%s",
                               id);
            return i;
        }
    }
    return -1;
}

void bbc_config_board_remove(bbc_config_model_t *m, int index)
{
    for (int i = index; i >= 0 && i < BBC_BOARD_MAX; i++)
    {
        if (i + 1 < BBC_BOARD_MAX)
        {
            m->fitted[i] = m->fitted[i + 1];
        }
        else
        {
            memset(&m->fitted[i], 0, sizeof(m->fitted[i]));
        }
    }
}

void bbc_config_nvram_path(bbc_model_t model, unsigned banks, size_t size,
                           char *out, size_t cap)
{
    size_t plain = 0;

    for (unsigned b = banks & 0xFFFFu; b != 0; b &= b - 1u)
    {
        plain += 0x4000u;
    }
    if (size == 0 || size == plain)
    {
        (void)bbc_snprintf(out, cap, "nvram/%s-%04x.bin",
                           bbc_config_model_id(model), banks & 0xFFFFu);
        return;
    }
    /* A cartridge with its own store, such as the AQR, shares its bank mask
     * with a plain battery-backed one but holds a different stream. */
    (void)bbc_snprintf(out, cap, "nvram/%s-%04x-%x.bin",
                       bbc_config_model_id(model), banks & 0xFFFFu,
                       (unsigned)size);
}

/* Battery-backed banks start from what the card last saved. */
static int nv_put_bbc(void *machine, const uint8_t *data, size_t size)
{
    return bbc_machine_nv_write(machine, data, size);
}

static int nv_put_acorn(void *machine, const uint8_t *data, size_t size)
{
    return acorn_machine_nv_write(machine, data, size);
}

/* banks is the mask of the fitted battery-backed banks and want the bytes
 * they hold. Each set of banks has its own file, so changing boards never
 * loads one board's contents into another. */
static void load_nvram(const bbc_config_t *config, unsigned banks, size_t want,
                       int (*put_nvram)(void *, const uint8_t *, size_t),
                       void *machine, const bbc_config_io_t *io)
{
    char path[BBC_CONFIG_PATH_MAX];
    size_t size = 0;
    uint8_t *data;

    if (want == 0)
    {
        return;
    }
    bbc_config_nvram_path(config->machine, banks, want, path, sizeof(path));
    data = io->read(io->context, path, &size);
    if (data == NULL)
    {
        return;
    }
    if (put_nvram(machine, data, size) != 0)
    {
        note(io, BBC_PROB_ADDON_NOT_FITTED,
             "%s does not match the battery-backed RAM fitted", path);
    }
    free(data);
}

/* The first of a cartridge socket's two banks: the Electron's front socket
 * is 2 and 3, its rear 0 and 1; the Master's slot 1 is 0 and 1, slot 2 is 2
 * and 3. */
static int cart_base(bbc_model_t model, int cart)
{
    return (cart == 0) == (model == BBC_MODEL_ELECTRON) ? 2 : 0;
}

/* The cartridge in socket c if it fits with the ones before it, else NULL
 * with a note. */
static const bbc_board_t *cart_that_fits(const bbc_config_model_t *m,
                                         bbc_model_t model, int c,
                                         const char **ids, int n,
                                         const bbc_config_io_t *io)
{
    const bbc_board_t *b = bbc_board_find(m->cart[c].id);
    bbc_board_set_t set = {model, 0, bbc_config_edge_items(m), ids, n};
    bbc_board_fit_t fit;
    char reason[80];

    if (b == NULL)
    {
        return NULL;
    }
    fit = bbc_board_fits_why(&set, b, reason, sizeof(reason));
    if (fit != BBC_BOARD_FITS)
    {
        char why[BBC_CONFIG_PATH_MAX];

        (void)bbc_snprintf(why, sizeof(why), "%s, %s", b->title, reason);
        note(io, BBC_PROB_ADDON_NOT_FITTED, "cartridge not fitted: %s", why);
        return NULL;
    }
    return b;
}

/* Why nothing can be put in a slot on this machine as it is fitted, or
 * NULL. The Electron's and the Master's banks 0 to 3 exist only in a
 * cartridge, the B+ has no banks 0 and 1 without the 128K, and a board's
 * RAM banks are not ROM sockets. */
static const char *slot_blocked(const bbc_config_model_t *m, bbc_model_t model,
                                int slot)
{
    const bbc_board_t *kept[BBC_BOARD_MAX];
    const char *ids[BBC_CONFIG_CARTS];
    uint16_t carts = 0;
    int n = 0;

    if (model == BBC_MODEL_ELECTRON || model == BBC_MODEL_MASTER128)
    {
        for (int c = 0; c < BBC_CONFIG_CARTS; c++)
        {
            const bbc_board_t *b = cart_that_fits(m, model, c, ids, n, NULL);

            if (b != NULL)
            {
                ids[n++] = b->id;
                carts |= (uint16_t)(3u << cart_base(model, c));
            }
        }
        if (slot < 4)
        {
            return (carts & (1u << slot)) != 0u ? "cartridge" : "no cartridge";
        }
    }
    if (model == BBC_MODEL_BPLUS && slot < 2 &&
        bbc_config_ram_kb(m, model) != 128)
    {
        return "no socket";
    }
    n = fit_boards(m, model, NULL, kept);
    for (int i = 0; i < n; i++)
    {
        if ((kept[i]->kind == BBC_BOARD_BANKS ||
             kept[i]->kind == BBC_BOARD_EDGE) &&
            (kept[i]->ram & (1u << slot)) != 0u)
        {
            return "board RAM";
        }
    }
    return NULL;
}

bbc_slot_rule_t bbc_config_slot_rule_for(const bbc_config_model_t *m,
                                         bbc_model_t model, int slot,
                                         const char **why)
{
    bbc_slot_rule_t rule = bbc_config_slot_rule(model, slot);
    const char *reason;

    if (why != NULL)
    {
        *why = NULL;
    }
    if (rule == BBC_SLOT_RULE_LOCKED)
    {
        return rule;
    }
    reason = slot_blocked(m, model, slot);
    if (reason == NULL)
    {
        return rule;
    }
    if (why != NULL)
    {
        *why = reason;
    }
    return BBC_SLOT_RULE_LOCKED;
}

bbc_slot_rule_t bbc_config_slot_check(const bbc_config_model_t *m,
                                      bbc_model_t model, int slot,
                                      const bbc_slot_image_t *image,
                                      size_t system_rom_size,
                                      const char **why)
{
    const char *reason = NULL;
    bbc_slot_rule_t rule = bbc_config_slot_rule_for(m, model, slot, &reason);

    if (rule != BBC_SLOT_RULE_LOCKED)
    {
        if (model == BBC_MODEL_BPLUS && slot == 15 &&
            system_rom_size == 0x8000u)
        {
            reason = "BASIC is in the system ROM";
        }
        else if (image != NULL && image->pair32k != 0)
        {
            if ((slot & 1) != 0)
            {
                reason = "a 32K image goes in the lower slot of a pair";
            }
            else if (slot + 1 >= BBC_MACHINE_SLOT_COUNT ||
                     bbc_config_slot_rule_for(m, model, slot + 1, NULL) ==
                         BBC_SLOT_RULE_LOCKED)
            {
                reason = "no slot beside it for the other half";
            }
        }
        if (reason != NULL)
        {
            rule = BBC_SLOT_RULE_LOCKED;
        }
    }
    if (why != NULL)
    {
        *why = reason;
    }
    return rule;
}

/* The MasterSD's MMFS is the sideways RAM build, which keeps its workspace
 * in its own bank: the image goes into the cartridge's RAM bank, and a cold
 * reset puts it back. Without an image the bank is plain RAM. Runs after the
 * catalogue's RAM banks are set up. */
static void fit_mastersd_rom(const bbc_config_model_t *m,
                             bbc_machine_t *machine, const bbc_config_io_t *io,
                             int c, int base)
{
    size_t size = 0;
    uint8_t *data;

    if (m->cart[c].rom[0] == '\0')
    {
        return;
    }
    data = io->read(io->context, m->cart[c].rom, &size);
    if (data == NULL)
    {
        note(io, BBC_PROB_ROM_MISSING, "cannot read ROM %s", m->cart[c].rom);
    }
    else if (bbc_machine_set_mastersd_image(machine, base, data, size) != 0)
    {
        note(io, BBC_PROB_ROM_SIZE, "%s is not a 16 KB ROM", m->cart[c].rom);
    }
    free(data);
}

/* The Master's two cartridge slots: banks 0,1 and 2,3. Returns the banks the
 * cartridges hold. */
static uint16_t apply_master_carts(const bbc_config_model_t *m,
                                   bbc_machine_t *machine,
                                   const bbc_config_io_t *io)
{
    const char *ids[BBC_CONFIG_CARTS];
    uint16_t held = 0;
    int n = 0;

    for (int c = 0; c < BBC_CONFIG_CARTS; c++)
    {
        const bbc_board_t *b =
            cart_that_fits(m, BBC_MODEL_MASTER128, c, ids, n, io);
        int base = cart_base(BBC_MODEL_MASTER128, c);

        if (b == NULL)
        {
            continue;
        }
        ids[n++] = b->id;
        held |= (uint16_t)(3u << base);
        if (strcmp(b->id, "abr") == 0)
        {
            bbc_machine_set_abr(machine, c, base);
        }
        for (int i = 0; i < 2; i++)
        {
            if ((b->ram & (1u << i)) != 0u)
            {
                bbc_machine_set_slot_ram(machine, base + i);
                bbc_machine_set_slot_nv(machine, base + i,
                                        (b->nv & (1u << i)) != 0u);
                bbc_machine_set_slot_lock(machine, base + i, m->cart[c].wp);
            }
        }
        if (strcmp(b->id, "mastersd") == 0)
        {
            bbc_machine_set_mastersd(machine, 1);
            fit_mastersd_rom(m, machine, io, c, base);
        }
        if (strcmp(b->id, "aqr") == 0 &&
            bbc_machine_set_aqr(machine, c, base) != 0)
        {
            note(io, BBC_PROB_NO_MEMORY, "%s: no memory for the AQR", b->id);
        }
        if (b->ram == 0u && m->cart[c].rom[0] != '\0')
        {
            size_t size = 0;
            uint8_t *data = io->read(io->context, m->cart[c].rom, &size);
            size_t half = BBC_MACHINE_ROM_SIZE;

            if (data == NULL)
            {
                note(io, BBC_PROB_ROM_MISSING,
                     "cannot read ROM %s", m->cart[c].rom);
            }
            else if ((size != half && size != 2u * half) ||
                     bbc_machine_set_slot_rom(machine, base, data, half) != 0 ||
                     bbc_machine_set_slot_rom(machine, base + 1,
                               size > half ? data + half : data, half) != 0)
            {
                note(io, BBC_PROB_ROM_SIZE,
                     "%s is not a 16 or 32 KB ROM", m->cart[c].rom);
            }
            free(data);
        }
    }
    return held;
}

static bbc_xram_latch_t main_ram_latch(const char *id)
{
    if (strcmp(id, "we32kram") == 0)
    {
        return BBC_XRAM_WE32K;
    }
    return strcmp(id, "ariesb20") == 0 ? BBC_XRAM_ARIES : BBC_XRAM_MEMEX;
}

/* Sideways RAM from the boards, with their battery and write-protect
 * settings. */
static void apply_banks(bbc_machine_t *machine, const bbc_config_model_t *m,
                        const bbc_board_t *const *kept, int n)
{
    for (int i = 0; i < n; i++)
    {
        int wp = 0;

        for (int j = 0; j < BBC_BOARD_MAX; j++)
        {
            if (strcmp(m->fitted[j].id, kept[i]->id) == 0)
            {
                wp = m->fitted[j].wp;
            }
        }
        if (kept[i]->kind == BBC_BOARD_MAIN_RAM)
        {
            bbc_machine_set_main_ram(machine, main_ram_latch(kept[i]->id));
        }
        for (int bank = 0; bank < BBC_MACHINE_SLOT_COUNT; bank++)
        {
            if (kept[i]->kind != BBC_BOARD_BANKS ||
                (kept[i]->ram & (1u << bank)) == 0u)
            {
                continue;
            }
            bbc_machine_set_slot_ram(machine, bank);
            bbc_machine_set_slot_nv(machine, bank,
                                    (kept[i]->nv & (1u << bank)) != 0u);
            bbc_machine_set_slot_lock(machine, bank, wp);
        }
    }
}

int bbc_config_build(const bbc_config_t *config, bbc_machine_t *machine,
                     const bbc_config_io_t *io)
{
    const bbc_config_model_t *m = &config->model[config->machine];
    const bbc_board_t *kept[BBC_BOARD_MAX];
    uint16_t board_ram = 0;
    uint16_t cart_banks = 0;
    int nboards;
    uint8_t *data;
    size_t size = 0;
    int ok;

    bbc_machine_set_model(machine, config->machine);
    data = m->system_rom[0] != '\0'
               ? io->read(io->context, m->system_rom, &size)
               : NULL;
    if (data == NULL)
    {
        note(io, BBC_PROB_ROM_SYSTEM_MISSING,
             "cannot read system ROM %s", m->system_rom);
        return -1;
    }
    ok = bbc_machine_load_system_rom(machine, data, size) == 0;
    free(data);
    if (!ok)
    {
        note_system_refused(io, m->system_rom, size);
        return -1;
    }
    bbc_machine_set_ram_kb(machine, m->ram_kb);
    nboards = boards_that_fit(config, io, kept);
    for (int i = 0; i < nboards; i++)
    {
        board_ram |= kept[i]->kind == BBC_BOARD_BANKS ? kept[i]->ram : 0u;
    }
    if (config->machine == BBC_MODEL_MASTER128)
    {
        cart_banks = apply_master_carts(m, machine, io);
    }
    for (int slot = 0; slot < BBC_MACHINE_SLOT_COUNT; slot++)
    {
        const bbc_config_slot_t *s = &m->slot[slot];

        if ((cart_banks & (1u << slot)) != 0u && s->kind != BBC_SLOT_EMPTY)
        {
            char where[BBC_CONFIG_PATH_MAX];

            (void)bbc_snprintf(where, sizeof(where), "slot %d", slot);
            note(io, BBC_PROB_ROM_NOT_FITTED,
                 "%s not loaded: a cartridge is there", where);
            continue;
        }
        if ((board_ram & (1u << slot)) != 0u && s->kind == BBC_SLOT_ROM)
        {
            note(io, BBC_PROB_ROM_NOT_FITTED,
                 "%s not loaded: its bank is board RAM", s->path);
            continue;
        }
        if (s->kind == BBC_SLOT_ROM &&
            slot_blocked(m, config->machine, slot) != NULL)
        {
            note(io, BBC_PROB_ROM_NOT_FITTED,
                 "%s not loaded: nowhere to fit it", s->path);
            continue;
        }
        if (s->kind == BBC_SLOT_RAM)
        {
            bbc_machine_set_slot_ram(machine, slot);
            continue;
        }
        if (s->kind != BBC_SLOT_ROM)
        {
            continue;
        }
        data = io->read(io->context, s->path, &size);
        if (data == NULL)
        {
            note(io, BBC_PROB_ROM_MISSING, "cannot read ROM %s", s->path);
            continue;
        }
        fit_slot_rom(machine, slot, s, data, size, io);
        free(data);
    }
    apply_banks(machine, m, kept, nboards);
    load_nvram(config, bbc_machine_nv_banks(machine),
               bbc_machine_nv_read(machine, NULL, 0), nv_put_bbc, machine, io);
    if (m->font_rom[0] != '\0')
    {
        data = io->read(io->context, m->font_rom, &size);
        if (data == NULL ||
            bbc_machine_set_teletext_font(machine, data, size) != 0)
        {
            note(io, BBC_PROB_ROM_MISSING,
                 "cannot load character ROM %s", m->font_rom);
        }
        free(data);
    }
    return 0;
}

acorn_kind_t bbc_config_model_kind(bbc_model_t model)
{
    return model == BBC_MODEL_ELECTRON ? ACORN_ELECTRON : ACORN_BBC;
}

/* The ElkSD Plus 1: its ROM image in the first bank with RAM over the top
 * &A00, 16 KB of RAM in the second, and the SD card. Runs after the
 * catalogue's RAM banks are set up. */
static void fit_elksd_plus1(const bbc_config_model_t *m,
                            acorn_machine_t *machine,
                            const bbc_config_io_t *io, int c, int base)
{
    size_t size = 0;
    uint8_t *data = m->cart[c].rom[0] != '\0'
                        ? io->read(io->context, m->cart[c].rom, &size)
                        : NULL;

    if (data != NULL &&
        acorn_machine_set_slot_rom(machine, base, data, size) != 0)
    {
        note(io, BBC_PROB_ROM_SIZE, "%s is not a 16 KB ROM", m->cart[c].rom);
    }
    else if (data == NULL && m->cart[c].rom[0] != '\0')
    {
        note(io, BBC_PROB_ROM_MISSING, "cannot read ROM %s", m->cart[c].rom);
    }
    free(data);
    acorn_machine_set_top_ram(machine, base, 0x3600u);
    acorn_machine_set_sd(machine, ELK_SD_P1);
}

/* Fit the Electron's cartridges: RAM banks with their battery and
 * write-protect settings, and the images of ROM cartridges. Returns the
 * banks the cartridges hold. */
static uint16_t apply_carts(const bbc_config_model_t *m,
                            acorn_machine_t *machine,
                            const bbc_config_io_t *io)
{
    const char *ids[BBC_CONFIG_CARTS];
    uint16_t held = 0;
    int n = 0;

    for (int c = 0; c < BBC_CONFIG_CARTS; c++)
    {
        const bbc_board_t *b =
            cart_that_fits(m, BBC_MODEL_ELECTRON, c, ids, n, io);
        int base = cart_base(BBC_MODEL_ELECTRON, c);

        if (b == NULL)
        {
            continue;
        }
        ids[n++] = b->id;
        held |= (uint16_t)(3u << base);
        if (strcmp(b->id, "abr") == 0)
        {
            acorn_machine_set_abr(machine, c, base);
        }
        for (int i = 0; i < 2; i++)
        {
            if ((b->ram & (1u << i)) != 0u)
            {
                acorn_machine_set_slot_ram(machine, base + i);
                acorn_machine_set_slot_nv(machine, base + i,
                                          (b->nv & (1u << i)) != 0u);
                acorn_machine_set_slot_lock(machine, base + i, m->cart[c].wp);
            }
        }
        if (strcmp(b->id, "aqr") == 0 &&
            acorn_machine_set_aqr(machine, c, base) != 0)
        {
            note(io, BBC_PROB_NO_MEMORY, "%s: no memory for the AQR", b->id);
        }
        if (strcmp(b->id, "elksdp1") == 0)
        {
            fit_elksd_plus1(m, machine, io, c, base);
        }
        if (b->ram == 0u && m->cart[c].rom[0] != '\0')
        {
            size_t size = 0;
            uint8_t *data = io->read(io->context, m->cart[c].rom, &size);

            if (data == NULL)
            {
                note(io, BBC_PROB_ROM_MISSING,
                     "cannot read ROM %s", m->cart[c].rom);
            }
            else if (acorn_machine_set_cartridge(machine, base / 2, data,
                                                 size) != 0)
            {
                note(io, BBC_PROB_ROM_SIZE,
                     "%s is not a 16 or 32 KB ROM", m->cart[c].rom);
            }
            free(data);
        }
    }
    return held;
}

/* The edge-connector boards that fit: their RAM banks and the SD interface.
 * Returns the banks they hold. */
static uint16_t apply_edge(const bbc_config_t *config, acorn_machine_t *machine,
                           const bbc_config_io_t *io)
{
    const bbc_board_t *kept[BBC_BOARD_MAX];
    int n = boards_that_fit(config, io, kept);
    uint16_t held = 0;

    for (int i = 0; i < n; i++)
    {
        if (kept[i]->kind != BBC_BOARD_EDGE)
        {
            continue;
        }
        for (int bank = 0; bank < BBC_MACHINE_SLOT_COUNT; bank++)
        {
            if ((kept[i]->ram & (1u << bank)) != 0u)
            {
                acorn_machine_set_slot_ram(machine, bank);
                held |= (uint16_t)(1u << bank);
            }
        }
        if (strcmp(kept[i]->id, "elksd64") == 0)
        {
            acorn_machine_set_sd(machine, ELK_SD_64);
        }
        else if (strcmp(kept[i]->id, "elksd128") == 0)
        {
            acorn_machine_set_sd(machine, ELK_SD_128);
        }
    }
    return held;
}

/* Fit the second processor the model asks for: its client ROM is read and
 * the processor made, unless the board cannot hold it or something it needs
 * is missing. Each reason is noted and the machine runs without it. */
/* The Electron reaches its Tube through support code in the interface ROM
 * in the Plus 1 slot. 1 when that ROM carries it. */
static int electron_tube_host(const bbc_config_model_t *m,
                              const bbc_config_io_t *io)
{
    static const char title[] = "TUBE HOST";
    size_t size = 0;
    uint8_t *data = m->slot[12].kind == BBC_SLOT_ROM
                        ? io->read(io->context, m->slot[12].path, &size)
                        : NULL;
    int found = 0;

    for (size_t i = 0; data != NULL && i + sizeof(title) - 1u <= size; i++)
    {
        if (memcmp(data + i, title, sizeof(title) - 1u) == 0)
        {
            found = 1;
            break;
        }
    }
    free(data);
    return found;
}

/* The B and B+ reach their Tube through a filing system ROM that answers
 * service calls &FE and &FF. 1 when a fitted ROM carries that code. */
static int bbc_tube_host(const bbc_config_model_t *m, const bbc_config_io_t *io)
{
    int found = 0;

    for (int i = 0; i < 16 && !found; i++)
    {
        size_t size = 0;
        uint8_t *data = m->slot[i].kind == BBC_SLOT_ROM
                            ? io->read(io->context, m->slot[i].path, &size)
                            : NULL;

        found = data != NULL && bbc_romscan_has_tube_host(data, size);
        free(data);
    }
    return found;
}

static void apply_tube(const bbc_config_t *config, acorn_machine_t *machine,
                       const bbc_config_io_t *io)
{
    const bbc_config_model_t *m = &config->model[config->machine];
    const bbc_addon_t *addon;
    const tube_cpu_def_t *def;
    tube_cpu_cfg_t cfg;
    tube_t *tube;
    uint8_t *data;
    size_t size = 0;
    int core = 0;
    int rc;

    if (m->tube[0] == '\0')
    {
        return;
    }
    addon = bbc_addon_tube_find(m->tube, m->tube_mhz);
    def = tube_cpu_find(m->tube);
    if (addon == NULL || def == NULL)
    {
        note(io, BBC_PROB_TUBE_NO_ROM, "Tube %s is not available", m->tube);
        return;
    }
    if (io->host != NULL)
    {
        bbc_addon_set_t set;

        memset(&set, 0, sizeof(set));
        set.model = config->machine;
        set.ap5 = (m->expansions & ELK_EXP_AP5) != 0u;
        set.core0_extra_k = io->core0_extra_k;
        set.own_core = io->own_core;
        set.ram_mb = 1024;
        if (bbc_addon_fits(io->host, &set, addon, &core) != BBC_ADDON_FITS)
        {
            note(io, BBC_PROB_ADDON_NOT_FITTED,
                 "%s not fitted: this board cannot hold it", addon->title);
            return;
        }
    }
    if (config->machine == BBC_MODEL_ELECTRON && !electron_tube_host(m, io))
    {
        note(io, BBC_PROB_TUBE_NO_ROM,
             "%s not fitted: the Plus 1 slot has no Tube host ROM",
             addon->title);
        return;
    }
    if ((config->machine == BBC_MODEL_B || config->machine == BBC_MODEL_BPLUS) &&
        !bbc_tube_host(m, io))
    {
        note(io, BBC_PROB_TUBE_NO_ROM,
             "%s not fitted: no filing system ROM with Tube host code",
             addon->title);
        return;
    }
    data = m->tube_rom[0] != '\0' ? io->read(io->context, m->tube_rom, &size)
                                  : NULL;
    if (data == NULL)
    {
        note(io, BBC_PROB_TUBE_NO_ROM,
             "%s not fitted: no client ROM", addon->title);
        return;
    }
    if (config->machine == BBC_MODEL_ELECTRON &&
        tube_cpu_patch_for_electron(def, data, size) != 0)
    {
        free(data);
        note(io, BBC_PROB_TUBE_NO_ROM,
             "%s not fitted: the Electron needs a client ROM it knows",
             addon->title);
        return;
    }
    memset(&cfg, 0, sizeof(cfg));
    cfg.clock_hz = m->tube_mhz * 1000000u;
    tube = tube_create(def, m->tube_mhz != 0u ? &cfg : NULL,
                       core == 1 ? TUBE_RUN_OWN : TUBE_RUN_SAME);
    rc = tube != NULL ? tube_load_rom(tube, data, size) : -1;
    free(data);
    if (rc != 0)
    {
        tube_destroy(tube);
        note(io, BBC_PROB_ROM_MISSING,
             "cannot load the Tube client ROM %s", m->tube_rom);
        return;
    }
    acorn_machine_set_tube(machine, tube,
                           config->machine == BBC_MODEL_MASTER128 &&
                               m->tube_external == 0);
}

/* A whole image held in memory, read-only: the fallback when the caller has no
 * way to open a file in place. */
typedef struct
{
    uint8_t *data;
    size_t size;
} memory_image_t;

static int memory_read(void *ctx, uint64_t offset, uint8_t *buf, size_t len)
{
    const memory_image_t *img = (const memory_image_t *)ctx;

    if (offset + len > img->size)
    {
        return -1;
    }
    memcpy(buf, img->data + offset, len);
    return 0;
}

static void memory_close(void *ctx)
{
    memory_image_t *img = (memory_image_t *)ctx;

    free(img->data);
    free(img);
}

static int open_memory_image(const bbc_config_io_t *io, const char *path,
                             bus_scsi_backing_t *out)
{
    memory_image_t *img = (memory_image_t *)calloc(1, sizeof(*img));

    if (img == NULL)
    {
        return -1;
    }
    img->data = io->read(io->context, path, &img->size);
    if (img->data == NULL)
    {
        free(img);
        return -1;
    }
    memset(out, 0, sizeof(*out));
    out->ctx = img;
    out->read = memory_read;
    out->close = memory_close;
    out->size = img->size;
    return 0;
}

/* The geometry file beside an image: the same name ending in .dsc. */
static uint8_t *read_geometry(const bbc_config_io_t *io, const char *path,
                              size_t *size)
{
    char name[BBC_CONFIG_PATH_MAX + 4];
    size_t n;
    size_t dot = 0;

    (void)bbc_snprintf(name, sizeof(name), "%s", path);
    n = strlen(name);
    for (size_t i = n; i > 0 && name[i - 1] != '/'; i--)
    {
        if (name[i - 1] == '.')
        {
            dot = i - 1;
            break;
        }
    }
    (void)bbc_snprintf(name + (dot != 0u ? dot : n), sizeof(name) - (dot != 0u ? dot : n),
                       ".dsc");
    return io->read(io->context, name, size);
}

/* Fit the hard disc images the model names. Returns how many were fitted. */
static int fit_harddisc(const bbc_config_model_t *m, bus1m_t *bus,
                        const bbc_config_io_t *io)
{
    bus_scsi_t *scsi = bus_scsi_create();
    bus1m_device_t dev;
    int fitted = 0;

    if (scsi == NULL)
    {
        return 0;
    }
    for (unsigned u = 0; u < BBC_CONFIG_HD_UNITS; u++)
    {
        bus_scsi_backing_t b;
        uint8_t *dsc;
        size_t dsc_size = 0;
        int writable = 1;
        int rc;

        if (m->hd_image[u][0] == '\0')
        {
            continue;
        }
        rc = io->open_image != NULL
                 ? io->open_image(io->context, m->hd_image[u], 1, &b)
                 : open_memory_image(io, m->hd_image[u], &b);
        if (rc != 0)
        {
            note(io, BBC_PROB_HD_MISSING,
                 "cannot open the hard disc image %s", m->hd_image[u]);
            continue;
        }
        dsc = read_geometry(io, m->hd_image[u], &dsc_size);
        if (bus_scsi_attach(scsi, u, &b, dsc, dsc_size, writable) != 0)
        {
            note(io, BBC_PROB_HD_BAD,
                 "%s is not a usable hard disc image", m->hd_image[u]);
            if (b.close != NULL)
            {
                b.close(b.ctx);
            }
        }
        else
        {
            fitted++;
        }
        free(dsc);
    }
    bus_scsi_device(scsi, &dev);
    if (fitted == 0 || bus1m_add(bus, &dev) < 0)
    {
        bus_scsi_destroy(scsi);
        return 0;
    }
    return fitted;
}

/* Whether the board keeps 50 Hz with the mouse's per-field slicing. */
static int amx_fits(const bbc_config_t *config, const bbc_config_io_t *io)
{
    bbc_addon_set_t set;

    if (io->host == NULL)
    {
        return 1;
    }
    memset(&set, 0, sizeof(set));
    set.model = config->machine;
    set.core0_extra_k = io->core0_extra_k;
    set.ram_mb = 1024;
    return bbc_addon_fits(io->host, &set, bbc_addon_find("port.amx"), NULL) ==
           BBC_ADDON_FITS;
}

/* Fit the Music 5000. Returns 1 when it is on the bus. */
static int fit_music5000(const bbc_config_t *config, bus1m_t *bus,
                         const bbc_config_io_t *io)
{
    const bbc_config_model_t *m = &config->model[config->machine];
    bbc_addon_set_t set;
    bus_music5000_t *synth;
    bus1m_device_t dev;

    memset(&set, 0, sizeof(set));
    set.model = config->machine;
    set.ap5 = (m->expansions & ELK_EXP_AP5) != 0u;
    set.ram_mb = 1024;
    if (io->host != NULL &&
        bbc_addon_fits(io->host, &set, bbc_addon_find("bus.music5000"),
                       NULL) != BBC_ADDON_FITS)
    {
        note(io, BBC_PROB_ADDON_NOT_FITTED,
             "%s not fitted: this board cannot hold it", "Music 5000");
        return 0;
    }
    synth = bus_music5000_create(m->music5000_gain != 0u ? m->music5000_gain
                                                         : 5u);
    if (synth == NULL)
    {
        note(io, BBC_PROB_NO_MEMORY,
             "%s not fitted: out of memory", "Music 5000");
        return 0;
    }
    bus_music5000_device(synth, &dev);
    if (bus1m_add(bus, &dev) < 0)
    {
        bus_music5000_destroy(synth);
        note(io, BBC_PROB_ADDON_NOT_FITTED,
             "%s not fitted: the bus cannot hold it", "Music 5000");
        return 0;
    }
    return 1;
}

/* Fit BeebSID. Returns 1 when it is on the bus. */
static int fit_beebsid(const bbc_config_t *config, bus1m_t *bus,
                       const bbc_config_io_t *io)
{
    const bbc_config_model_t *m = &config->model[config->machine];
    bbc_addon_set_t set;
    bus_beebsid_t *sid;
    bus1m_device_t dev;

    memset(&set, 0, sizeof(set));
    set.model = config->machine;
    set.ap5 = (m->expansions & ELK_EXP_AP5) != 0u;
    set.ram_mb = 1024;
    if (io->host != NULL &&
        bbc_addon_fits(io->host, &set, bbc_addon_find("bus.beebsid"), NULL) !=
            BBC_ADDON_FITS)
    {
        note(io, BBC_PROB_ADDON_NOT_FITTED,
             "%s not fitted: this board cannot hold it", "BeebSID");
        return 0;
    }
    sid = bus_beebsid_create();
    if (sid == NULL)
    {
        note(io, BBC_PROB_NO_MEMORY, "%s not fitted: out of memory", "BeebSID");
        return 0;
    }
    bus_beebsid_device(sid, &dev);
    if (bus1m_add(bus, &dev) < 0)
    {
        bus_beebsid_destroy(sid);
        note(io, BBC_PROB_ADDON_NOT_FITTED,
             "%s not fitted: the bus cannot hold it", "BeebSID");
        return 0;
    }
    return 1;
}

/* Fit the 1 MHz bus devices the model asks for. */
static void apply_bus(const bbc_config_t *config, acorn_machine_t *machine,
                      const bbc_config_io_t *io)
{
    const bbc_config_model_t *m = &config->model[config->machine];
    bus1m_t *bus;
    int disc = 0;
    int jim_ok = 0;
    int music_ok = 0;
    int sid_ok = 0;

    for (int u = 0; u < BBC_CONFIG_HD_UNITS; u++)
    {
        disc |= m->hd_image[u][0] != '\0';
    }
    if (m->jim_ram_mb == 0u && !disc && m->music5000 == 0 &&
        m->beebsid == 0)
    {
        return;
    }
    if (config->machine == BBC_MODEL_ELECTRON &&
        (m->expansions & ELK_EXP_AP5) == 0u)
    {
        note(io, BBC_PROB_ADDON_NOT_FITTED,
             "%s not fitted: the Electron needs its AP5", "1 MHz bus devices");
        return;
    }
    bus = bus1m_create(m->ap5_narrow != 0 ? BUS1M_AP5_NARROW : BUS1M_WIDE);
    if (bus == NULL)
    {
        note(io, BBC_PROB_NO_MEMORY,
             "%s not fitted: out of memory", "1 MHz bus");
        return;
    }
    if (m->jim_ram_mb != 0u)
    {
        bus_jim_t *jim = NULL;
        bus1m_device_t dev;
        bbc_addon_set_t set;
        bbc_addon_t addon = *bbc_addon_find("bus.jim_ram");

        memset(&set, 0, sizeof(set));
        set.model = config->machine;
        set.ap5 = (m->expansions & ELK_EXP_AP5) != 0u;
        set.ram_mb = 1024;
        addon.ram_mb = m->jim_ram_mb;
        if (io->host != NULL &&
            bbc_addon_fits(io->host, &set, &addon, NULL) != BBC_ADDON_FITS)
        {
            note(io, BBC_PROB_ADDON_NOT_FITTED,
                 "%s not fitted: this board cannot hold it", "JIM RAM");
        }
        else if ((jim = bus_jim_create(m->jim_ram_mb)) == NULL)
        {
            note(io, BBC_PROB_NO_MEMORY,
                 "%s not fitted: out of memory", "JIM RAM");
        }
        else
        {
            bus_jim_device(jim, &dev);
            if (bus1m_add(bus, &dev) < 0)
            {
                bus_jim_destroy(jim);
                note(io, BBC_PROB_ADDON_NOT_FITTED,
                     "%s not fitted: the bus cannot hold it", "JIM RAM");
            }
            else
            {
                jim_ok = 1;
            }
        }
    }
    if (m->music5000 != 0)
    {
        music_ok = fit_music5000(config, bus, io);
    }
    if (m->beebsid != 0)
    {
        sid_ok = fit_beebsid(config, bus, io);
    }
    music_ok |= sid_ok;
    if (disc && fit_harddisc(m, bus, io) == 0 && !jim_ok && !music_ok)
    {
        bus1m_destroy(bus);
        return;
    }
    if (!disc && !jim_ok && !music_ok)
    {
        bus1m_destroy(bus);
        return;
    }
    (void)acorn_machine_set_bus(machine, bus);
}

/* Whether a sideways ROM image is an ADFS. */
static int rom_is_adfs(const uint8_t *data, size_t size)
{
    bbc_romscan_info_t info;

    bbc_romscan_identify(data, size < BBC_ROMSCAN_READ ? size : BBC_ROMSCAN_READ,
                         size, &info);
    return info.kind == BBC_ROMSCAN_SIDEWAYS && strstr(info.title, "ADFS") != NULL;
}

/* The Plus 3 has its ADFS ROM inside it. When the slots hold none, fit the
 * boot set's in 13, else 12, else the first free bank. */
void bbc_config_fit_plus3_rom(const bbc_config_model_t *m,
                              acorn_machine_t *machine,
                              const bbc_config_io_t *io, uint16_t taken)
{
    static const int order[] = {13, 12, 15, 14, 7, 6, 5, 4};
    uint8_t *data;
    size_t size = 0;

    data = io->read(io->context, BBC_CONFIG_ELK_ADFS_ROM, &size);
    if (data == NULL)
    {
        note(io, BBC_PROB_PLUS3_NO_ROM,
             "Plus 3 has no ADFS ROM: wanted %s, looked in the card's boot folder",
             BBC_CONFIG_ELK_ADFS_ROM);
        return;
    }
    for (size_t i = 0; i < sizeof(order) / sizeof(order[0]); i++)
    {
        int slot = order[i];

        if (m->slot[slot].kind != BBC_SLOT_EMPTY ||
            (taken & (1u << slot)) != 0u ||
            slot_blocked(m, BBC_MODEL_ELECTRON, slot) != NULL)
        {
            continue;
        }
        if (acorn_machine_set_slot_rom(machine, slot, data, size) == 0)
        {
            free(data);
            return;
        }
        break;
    }
    free(data);
    note(io, BBC_PROB_PLUS3_NO_ROM,
         "Plus 3 has no ADFS ROM: %s is not a ROM for a free slot",
         BBC_CONFIG_ELK_ADFS_ROM);
}

void bbc_config_fit_plus3_dfs(const bbc_config_model_t *m,
                              acorn_machine_t *machine,
                              const bbc_config_io_t *io, uint16_t taken)
{
    uint8_t bank[BBC_MACHINE_ROM_SIZE];
    uint8_t *data;
    size_t size = 0;

    if (m->slot[0].kind != BBC_SLOT_EMPTY || (taken & 1u) != 0u)
    {
        note(io, BBC_PROB_PLUS3_NO_DFS,
             "Plus 3 has no DFS ROM: %s",
             "bank 0, where it must sit, is in use");
        return;
    }
    data = io->read(io->context, BBC_CONFIG_ELK_DFS_ROM, &size);
    if (data == NULL)
    {
        note(io, BBC_PROB_PLUS3_NO_DFS,
             "Plus 3 has no DFS ROM: wanted %s, looked in the card's boot folder",
             BBC_CONFIG_ELK_DFS_ROM);
        return;
    }
    if (size == 0 || size > sizeof(bank))
    {
        free(data);
        note(io, BBC_PROB_PLUS3_NO_DFS,
             "Plus 3 has no DFS ROM: %s is not a 16 KB ROM",
             BBC_CONFIG_ELK_DFS_ROM);
        return;
    }
    memset(bank, 0xFF, sizeof(bank));
    memcpy(bank, data, size);
    free(data);
    acorn_machine_set_slot_ram(machine, 0);
    acorn_machine_set_slot_nv(machine, 0, 1);
    (void)acorn_machine_poke(machine, ACORN_SPACE_ROM, 0, 0, bank,
                             sizeof(bank));
}

int bbc_config_build_acorn(const bbc_config_t *config, acorn_machine_t *machine,
                           const bbc_config_io_t *caller_io)
{
    bbc_config_io_t own = *caller_io;
    const bbc_config_io_t *io = &own;
    const bbc_config_model_t *m = &config->model[config->machine];
    uint8_t *data;
    size_t size = 0;
    uint16_t held;
    uint16_t edge;
    int have_adfs = 0;
    int ok;
    bbc_overclock_t rate = m->overclock;

    /* A board that cannot hold the rate beside the display options runs a
     * lower one; what it costs comes off the add-ons' budget. */
    if (io->host != NULL)
    {
        rate = bbc_cost_overclock_effective_k(io->host, config->machine, rate,
                                              io->core0_extra_k,
                                              io->core0_scaled);
    }
    own.core0_extra_k += bbc_cost_overclock_k(config->machine, rate);
    /* Max starts at the governor floor, not the host ceiling. */
    acorn_machine_set_overclock(machine, rate == BBC_OVERCLOCK_MAX
                                             ? 2u : bbc_overclock_ratio(rate));
    if (acorn_machine_kind(machine) == ACORN_BBC)
    {
        int rc = bbc_config_build(config, acorn_machine_bbc(machine), io);

        if (rc == 0)
        {
            if (m->amx_mouse != 0 && !amx_fits(config, io))
            {
                note(io, BBC_PROB_ADDON_NOT_FITTED,
                     "%s not fitted: this board cannot hold it", "AMX mouse");
            }
            else if (m->amx_mouse != 0 &&
                     acorn_machine_set_mouse(machine, 1) != 0)
            {
                note(io, BBC_PROB_ADDON_NOT_FITTED,
                     "%s not fitted: the user port is in use", "AMX mouse");
            }
            apply_tube(config, machine, io);
            apply_bus(config, machine, io);
        }
        return rc;
    }
    data = m->system_rom[0] != '\0'
               ? io->read(io->context, m->system_rom, &size)
               : NULL;
    if (data == NULL)
    {
        note(io, BBC_PROB_ROM_SYSTEM_MISSING,
             "cannot read system ROM %s", m->system_rom);
        return -1;
    }
    ok = acorn_machine_load_system_rom(machine, data, size) == 0;
    free(data);
    if (!ok)
    {
        note_size(io, BBC_PROB_ROM_SYSTEM_SIZE, "%s is not a 16 or 32 KB system ROM", m->system_rom,
                  size);
        return -1;
    }
    acorn_machine_set_expansions(machine, bbc_config_expansions(m));
    acorn_machine_set_board(machine, (elk_board_t)m->board,
                            m->board == ELK_BOARD_MRB ? m->mrb_mode
                                                      : m->ostc_switch);
    acorn_machine_set_unrestricted(machine, m->unrestricted);
    acorn_machine_set_key_ghosting(machine, config->key_ghosting);
    held = apply_carts(m, machine, io);
    edge = apply_edge(config, machine, io);
    for (int slot = 0; slot < BBC_MACHINE_SLOT_COUNT; slot++)
    {
        const bbc_config_slot_t *s = &m->slot[slot];

        if ((held & (1u << slot)) != 0u && s->kind != BBC_SLOT_EMPTY)
        {
            char where[BBC_CONFIG_PATH_MAX];

            (void)bbc_snprintf(where, sizeof(where), "slot %d", slot);
            note(io, BBC_PROB_ROM_NOT_FITTED,
                 "%s not loaded: a cartridge is there", where);
            continue;
        }
        if ((edge & (1u << slot)) != 0u && s->kind != BBC_SLOT_EMPTY)
        {
            /* The board already made it RAM, with its own locks. */
            if (s->kind == BBC_SLOT_ROM)
            {
                note(io, BBC_PROB_ROM_NOT_FITTED,
                     "%s not loaded: its bank is board RAM", s->path);
            }
            continue;
        }
        if (s->kind == BBC_SLOT_ROM &&
            slot_blocked(m, BBC_MODEL_ELECTRON, slot) != NULL)
        {
            note(io, BBC_PROB_ROM_NOT_FITTED,
                 "%s not loaded: nowhere to fit it", s->path);
            continue;
        }
        if (s->kind == BBC_SLOT_RAM)
        {
            acorn_machine_set_slot_ram(machine, slot);
        }
        else if (s->kind == BBC_SLOT_ROM)
        {
            data = io->read(io->context, s->path, &size);
            if (data == NULL)
            {
                note(io, BBC_PROB_ROM_MISSING, "cannot read ROM %s", s->path);
                continue;
            }
            if (acorn_machine_set_slot_rom(machine, slot, data, size) != 0)
            {
                bbc_carrier_match_t match;

                if (size > 0x4000u && bbc_carrier_identify(data, size, &match))
                {
                    note(io, BBC_PROB_ROM_CARRIER,
                         "%s needs a carrier board, which the Electron does not take",
                         s->path);
                }
                else
                {
                    note(io, BBC_PROB_ROM_SIZE,
                         "%s is not a ROM for its slot", s->path);
                }
            }
            else if (rom_is_adfs(data, size))
            {
                have_adfs = 1;
            }
            free(data);
        }
    }
    if ((bbc_config_expansions(m) & ELK_EXP_PLUS3) != 0u && !have_adfs)
    {
        bbc_config_fit_plus3_rom(m, machine, io, (uint16_t)(held | edge));
    }
    load_nvram(config, acorn_machine_nv_banks(machine),
               acorn_machine_nv_read(machine, NULL, 0), nv_put_acorn, machine,
               io);
    if ((bbc_config_expansions(m) & ELK_EXP_PLUS3) != 0u && m->plus3_dfs != 0)
    {
        /* After the saved banks, so the image is always the ROM's own. */
        bbc_config_fit_plus3_dfs(m, machine, io, (uint16_t)(held | edge));
    }
    apply_tube(config, machine, io);
    apply_bus(config, machine, io);
    return 0;
}

/* Boards and cartridges only, for a machine whose ROMs are already set up. */
void bbc_config_build_hardware(const bbc_config_t *config,
                               acorn_machine_t *machine,
                               const bbc_config_io_t *io)
{
    const bbc_config_model_t *m = &config->model[config->machine];

    if (acorn_machine_kind(machine) == ACORN_BBC)
    {
        bbc_machine_t *bbc = acorn_machine_bbc(machine);
        const bbc_board_t *kept[BBC_BOARD_MAX];
        int nboards = boards_that_fit(config, io, kept);

        if (config->machine == BBC_MODEL_MASTER128)
        {
            (void)apply_master_carts(m, bbc, io);
        }
        apply_banks(bbc, m, kept, nboards);
        load_nvram(config, bbc_machine_nv_banks(bbc),
                   bbc_machine_nv_read(bbc, NULL, 0), nv_put_bbc, bbc, io);
        return;
    }
    (void)apply_carts(m, machine, io);
    (void)apply_edge(config, machine, io);
    load_nvram(config, acorn_machine_nv_banks(machine),
               acorn_machine_nv_read(machine, NULL, 0), nv_put_acorn, machine,
               io);
}


int bbc_config_path_fields(bbc_config_t *c, char *list[BBC_CONFIG_PATH_FIELDS_MAX])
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

int bbc_config_scrub_protected(bbc_config_t *config, int (*is_protected)(const char *path))
{
    char *list[BBC_CONFIG_PATH_FIELDS_MAX];
    int n = bbc_config_path_fields(config, list);
    int cleared = 0;

    for (int i = 0; i < n; i++)
    {
        if (list[i][0] != '\0' && is_protected(list[i]))
        {
            list[i][0] = '\0';
            cleared++;
        }
    }
    return cleared;
}
