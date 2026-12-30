#include "bbc_case.h"

#include "format.h"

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
                               {27, 1}, {NP, 1}, BBC_CASE_POWER_PULSE, 18},
    /* Its button signals with 20 to 50 ms pulses, shorter than the
     * debounce: nothing is read. */
    [BBC_CASE_ARGON_ONE] = {"argon-one", {NP, 1}, {NP, 1}, {NP, 1}, {NP, 1},
                            {NP, 1}, BBC_CASE_POWER_AUTO, BBC_FAN_NO_PIN},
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

static char lower(char c)
{
    return c >= 'A' && c <= 'Z' ? (char)(c - 'A' + 'a') : c;
}

static int same_name(const char *a, const char *b)
{
    for (; *a && *b; a++, b++)
    {
        if (lower(*a) != lower(*b))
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
    if (s->preset == BBC_CASE_GEEKWORM_XC1)
    {
        return BBC_CASE_POWER_PULSE;
    }
    return s->preset == BBC_CASE_RETROFLAG ||
                   s->preset == BBC_CASE_RETROFLAG_GPI
               ? BBC_CASE_POWER_LATCHING
               : BBC_CASE_POWER_MOMENTARY;
}

int bbc_case_hold_active(const bbc_case_settings_t *s, int second,
                         bbc_case_phase_t phase)
{
    const bbc_case_pin_t *pin = second ? &s->hold2 : &s->hold;

    if (pin->pin == BBC_CASE_NO_PIN)
    {
        return 0;
    }
    if (second)
    {
        return phase == BBC_CASE_PHASE_CUT;
    }
    return phase == BBC_CASE_PHASE_RUN || s->hold2.pin != BBC_CASE_NO_PIN;
}

void bbc_case_init(bbc_case_state_t *st)
{
    memset(st, 0, sizeof(*st));
}

static int asserted(const bbc_case_pin_t *pin, unsigned levels, unsigned bit)
{
    return ((levels & bit) != 0u) == (pin->active_high != 0);
}

static bbc_case_action_t step_reset(bbc_case_state_t *st,
                                    const bbc_case_settings_t *s,
                                    unsigned now_ms, unsigned levels)
{
    int down = asserted(&s->reset, levels, BBC_CASE_IN_RESET);

    if (down && !st->reset_down)
    {
        st->reset_down = 1;
        st->reset_since = now_ms;
        st->reset_fired = 0;
        if (s->reset_short == BBC_CASE_SHORT_BREAK)
        {
            st->break_held = 1;
            return BBC_CASE_ACT_BREAK_DOWN;
        }
    }
    else if (down)
    {
        if (!st->reset_fired && s->reset_long == BBC_CASE_LONG_RESET &&
            now_ms - st->reset_since >= BBC_CASE_RESET_LONG_MS)
        {
            st->reset_fired = 1;
            st->break_held = 0;
            return BBC_CASE_ACT_POWER_ON_RESET;
        }
    }
    else if (st->reset_down)
    {
        st->reset_down = 0;
        if (st->break_held)
        {
            st->break_held = 0;
            return BBC_CASE_ACT_BREAK_UP;
        }
    }
    return BBC_CASE_ACT_NONE;
}

/* A pulse width board: a press of at least BBC_CASE_PULSE_REBOOT_MS that
 * ends before BBC_CASE_PULSE_HALT_MS is a reboot, one that reaches the
 * longer time shuts down at once. */
static bbc_case_action_t step_pulse(bbc_case_state_t *st,
                                    const bbc_case_settings_t *s,
                                    unsigned now_ms, unsigned levels)
{
    if (asserted(&s->power, levels, BBC_CASE_IN_POWER))
    {
        if (!st->power_down)
        {
            st->power_down = 1;
            st->power_since = now_ms;
        }
        return now_ms - st->power_since >= BBC_CASE_PULSE_HALT_MS
                   ? BBC_CASE_ACT_SHUTDOWN
                   : BBC_CASE_ACT_NONE;
    }
    if (st->power_down)
    {
        st->power_down = 0;
        if (now_ms - st->power_since >= BBC_CASE_PULSE_REBOOT_MS)
        {
            return BBC_CASE_ACT_POWER_ON_RESET;
        }
    }
    return BBC_CASE_ACT_NONE;
}

static bbc_case_action_t step_power(bbc_case_state_t *st,
                                    const bbc_case_settings_t *s,
                                    unsigned now_ms, unsigned levels)
{
    int level = (levels & BBC_CASE_IN_POWER) != 0u;

    if (bbc_case_power_mode(s) == BBC_CASE_POWER_LATCHING)
    {
        if (now_ms - st->start_ms < BBC_CASE_SETTLE_MS)
        {
            return BBC_CASE_ACT_NONE;
        }
        if (!st->power_known)
        {
            st->power_known = 1;
            st->power_rest = level;
            return BBC_CASE_ACT_NONE;
        }
        return level != st->power_rest ? BBC_CASE_ACT_SHUTDOWN
                                       : BBC_CASE_ACT_NONE;
    }
    if (bbc_case_power_mode(s) == BBC_CASE_POWER_PULSE)
    {
        return step_pulse(st, s, now_ms, levels);
    }
    if (!asserted(&s->power, levels, BBC_CASE_IN_POWER))
    {
        st->power_down = 0;
        return BBC_CASE_ACT_NONE;
    }
    if (!st->power_down)
    {
        st->power_down = 1;
        st->power_since = now_ms;
    }
    return now_ms - st->power_since >= BBC_CASE_POWER_HOLD_MS
               ? BBC_CASE_ACT_SHUTDOWN
               : BBC_CASE_ACT_NONE;
}

bbc_case_action_t bbc_case_step(bbc_case_state_t *st,
                                const bbc_case_settings_t *s, unsigned now_ms,
                                unsigned levels)
{
    bbc_case_action_t act;

    if (!st->started)
    {
        st->started = 1;
        st->start_ms = now_ms;
    }
    if (st->done)
    {
        return BBC_CASE_ACT_NONE;
    }
    if (s->power.pin != BBC_CASE_NO_PIN)
    {
        act = step_power(st, s, now_ms, levels);
        if (act != BBC_CASE_ACT_NONE)
        {
            st->done = act == BBC_CASE_ACT_SHUTDOWN;
            return act;
        }
    }
    if (s->reset.pin != BBC_CASE_NO_PIN)
    {
        return step_reset(st, s, now_ms, levels);
    }
    return BBC_CASE_ACT_NONE;
}

int bbc_case_led(const bbc_case_state_t *st, unsigned now_ms, int card_busy)
{
    if (st->done)
    {
        return 0;
    }
    return card_busy ? (now_ms / BBC_CASE_LED_HALF_MS) % 2u == 0u : 1;
}

static const char *const k_user_names[BBC_CASE_USERS] = {
    "fan", "case power button", "case reset button", "case power hold",
    "case second power hold", "case LED"};

const char *bbc_case_user_name(bbc_case_user_t u)
{
    return (unsigned)u < BBC_CASE_USERS ? k_user_names[u] : "case";
}

/* "GPIO 0 (case LED): the HAT ID pins" or "GPIO 14: case LED and fan". */
static void refuse(bbc_case_check_t *out, bbc_case_user_t u, int pin,
                   const char *why, const char *other)
{
    out->refused |= 1u << (unsigned)u;
    if (other != NULL)
    {
        (void)bbc_snprintf(out->why[u], BBC_CASE_WHY_MAX, "GPIO %d: %s and %s",
                           pin, bbc_case_user_name(u), other);
        return;
    }
    (void)bbc_snprintf(out->why[u], BBC_CASE_WHY_MAX, "GPIO %d (%s): %s", pin,
                       bbc_case_user_name(u), why);
}

int bbc_case_check(const bbc_case_settings_t *s, const bbc_fan_settings_t *fan,
                   int pi5, int dpi_format, bbc_case_check_t *out)
{
    bbc_pins_plan_t plan;
    const struct
    {
        bbc_case_user_t user;
        int pin;
    } list[] = {{BBC_CASE_USER_FAN, fan->pin},
                {BBC_CASE_USER_POWER, s->power.pin},
                {BBC_CASE_USER_RESET, s->reset.pin},
                {BBC_CASE_USER_HOLD, s->hold.pin},
                {BBC_CASE_USER_HOLD2, s->hold2.pin},
                {BBC_CASE_USER_LED, s->led.pin}};
    int count = 0;

    memset(out, 0, sizeof(*out));
    bbc_pins_plan_init(&plan);
    bbc_pins_claim_dpi(&plan, dpi_format);
    for (size_t i = 0; i < sizeof(list) / sizeof(list[0]); i++)
    {
        const bbc_case_user_t u = list[i].user;
        const int pin = list[i].pin;
        const char *why;
        const char *other;

        if (pin == BBC_CASE_NO_PIN)
        {
            continue;
        }
        why = u == BBC_CASE_USER_FAN ? bbc_pins_refusal(pin, pi5)
                                     : bbc_pins_case_refusal(pin, pi5);
        if (why != NULL)
        {
            refuse(out, u, pin, why, NULL);
            count++;
            continue;
        }
        other = bbc_pins_claim(&plan, pin, bbc_case_user_name(u));
        if (other != NULL)
        {
            refuse(out, u, pin, NULL, other);
            count++;
        }
    }
    return count;
}

#define SIM_STEP_MS 5u

static unsigned sim_levels(const bbc_case_sim_t *sim,
                           const bbc_case_settings_t *s)
{
    unsigned levels = 0;

    if (((sim->pressed & BBC_CASE_IN_POWER) != 0u) == (s->power.active_high != 0))
    {
        levels |= BBC_CASE_IN_POWER;
    }
    if (((sim->pressed & BBC_CASE_IN_RESET) != 0u) == (s->reset.active_high != 0))
    {
        levels |= BBC_CASE_IN_RESET;
    }
    return levels;
}

void bbc_case_sim_init(bbc_case_sim_t *sim, const bbc_case_settings_t *s)
{
    memset(sim, 0, sizeof(*sim));
    bbc_case_init(&sim->st);
    for (unsigned t = 0; t <= 2u * BBC_CASE_SETTLE_MS; t += SIM_STEP_MS)
    {
        (void)bbc_case_step(&sim->st, s, sim->now_ms, sim_levels(sim, s));
        sim->now_ms += SIM_STEP_MS;
    }
}

int bbc_case_sim_input(bbc_case_sim_t *sim, const bbc_case_settings_t *s,
                       unsigned input, int down, unsigned ms,
                       bbc_case_action_t *acts, int cap)
{
    int count = 0;
    unsigned end;

    sim->pressed = down ? (sim->pressed | input) : (sim->pressed & ~input);
    end = sim->now_ms + (ms > SIM_STEP_MS ? ms : SIM_STEP_MS);
    while (sim->now_ms < end)
    {
        bbc_case_action_t a =
            bbc_case_step(&sim->st, s, sim->now_ms, sim_levels(sim, s));

        if (a != BBC_CASE_ACT_NONE && count < cap)
        {
            acts[count++] = a;
        }
        sim->now_ms += SIM_STEP_MS;
    }
    return count;
}
