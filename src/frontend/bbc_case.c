#include "bbc_case.h"

#include <ctype.h>
#include <stddef.h>
#include <string.h>

#define NP BBC_CASE_NO_PIN

typedef struct
{
    const char *name;
    bbc_case_pin_t power, reset, hold, hold2, led;
    bbc_case_power_mode_t mode;
    int fan_pin;
} preset_row_t;

/* Pins from each vendor's published safe-shutdown script. */
static const preset_row_t k_rows[BBC_CASE_PRESETS] = {
    [BBC_CASE_NONE] = {"none", {NP, 1}, {NP, 1}, {NP, 1}, {NP, 1}, {NP, 1},
                       BBC_CASE_POWER_AUTO, BBC_FAN_NO_PIN},
    [BBC_CASE_RETROFLAG] = {"retroflag", {3, 0}, {2, 0}, {4, 1}, {NP, 1},
                            {14, 1}, BBC_CASE_POWER_LATCHING,
                            BBC_FAN_NO_PIN},
    [BBC_CASE_RETROFLAG_GPI] = {"retroflag-gpi", {26, 0}, {NP, 1}, {27, 1},
                                {NP, 1}, {NP, 1}, BBC_CASE_POWER_LATCHING,
                                BBC_FAN_NO_PIN},
    [BBC_CASE_GEEKWORM_XC1] = {"geekworm-xc1", {4, 1}, {NP, 1}, {17, 1},
                               {27, 1}, {NP, 1}, BBC_CASE_POWER_MOMENTARY,
                               18},
    [BBC_CASE_ARGON_ONE] = {"argon-one", {4, 1}, {NP, 1}, {NP, 1}, {NP, 1},
                            {NP, 1}, BBC_CASE_POWER_MOMENTARY,
                            BBC_FAN_NO_PIN},
    [BBC_CASE_PI5] = {"pi5", {NP, 1}, {NP, 1}, {NP, 1}, {NP, 1}, {NP, 1},
                      BBC_CASE_POWER_AUTO, BBC_FAN_PI5_PIN},
    [BBC_CASE_FAN] = {"fan", {NP, 1}, {NP, 1}, {NP, 1}, {NP, 1}, {NP, 1},
                      BBC_CASE_POWER_AUTO, BBC_FAN_NO_PIN},
    [BBC_CASE_CUSTOM] = {"custom", {NP, 1}, {NP, 1}, {NP, 1}, {NP, 1},
                         {NP, 1}, BBC_CASE_POWER_AUTO, BBC_FAN_NO_PIN},
};

static const struct
{
    const char *alias;
    bbc_case_preset_t preset;
} k_aliases[] = {
    {"megapi", BBC_CASE_RETROFLAG},     {"nespi", BBC_CASE_RETROFLAG},
    {"nespi+", BBC_CASE_RETROFLAG},     {"nespi4", BBC_CASE_RETROFLAG},
    {"superpi", BBC_CASE_RETROFLAG},    {"gpi", BBC_CASE_RETROFLAG_GPI},
    {"naspi", BBC_CASE_GEEKWORM_XC1},   {"x-c1", BBC_CASE_GEEKWORM_XC1},
    {"xc1", BBC_CASE_GEEKWORM_XC1},     {"argon", BBC_CASE_ARGON_ONE},
};

void bbc_case_defaults(bbc_case_settings_t *s)
{
    bbc_case_preset_fill(BBC_CASE_NONE, s);
}

const char *bbc_case_preset_name(bbc_case_preset_t p)
{
    return (unsigned)p < BBC_CASE_PRESETS ? k_rows[p].name : "none";
}

static int same_name(const char *a, const char *b)
{
    for (; *a && *b; a++, b++)
    {
        if (tolower((unsigned char)*a) != tolower((unsigned char)*b))
        {
            return 0;
        }
    }
    return *a == *b;
}

int bbc_case_preset_from_name(const char *name, bbc_case_preset_t *p)
{
    for (int i = 0; i < BBC_CASE_PRESETS; i++)
    {
        if (same_name(name, k_rows[i].name))
        {
            *p = (bbc_case_preset_t)i;
            return 1;
        }
    }
    for (size_t i = 0; i < sizeof(k_aliases) / sizeof(k_aliases[0]); i++)
    {
        if (same_name(name, k_aliases[i].alias))
        {
            *p = k_aliases[i].preset;
            return 1;
        }
    }
    return 0;
}

void bbc_case_preset_fill(bbc_case_preset_t p, bbc_case_settings_t *s)
{
    const preset_row_t *r = &k_rows[(unsigned)p < BBC_CASE_PRESETS ? p : 0];

    memset(s, 0, sizeof(*s));
    s->preset = (unsigned)p < BBC_CASE_PRESETS ? p : BBC_CASE_NONE;
    s->power = r->power;
    s->reset = r->reset;
    s->hold = r->hold;
    s->hold2 = r->hold2;
    s->led = r->led;
    s->power_mode = r->mode;
    s->reset_short = BBC_CASE_SHORT_BREAK;
    s->reset_long = BBC_CASE_LONG_RESET;
}

int bbc_case_preset_fan_pin(bbc_case_preset_t p)
{
    return (unsigned)p < BBC_CASE_PRESETS ? k_rows[p].fan_pin
                                          : BBC_FAN_NO_PIN;
}

bbc_case_power_mode_t bbc_case_power_mode(const bbc_case_settings_t *s)
{
    if (s->power_mode != BBC_CASE_POWER_AUTO)
    {
        return s->power_mode;
    }
    return s->preset == BBC_CASE_RETROFLAG ||
                   s->preset == BBC_CASE_RETROFLAG_GPI
               ? BBC_CASE_POWER_LATCHING
               : BBC_CASE_POWER_MOMENTARY;
}
