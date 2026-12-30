#include "ctl_session.h"

#include <string.h>

void ctl_session_init(ctl_session_t *s, const char *fw, const char *caps)
{
    memset(s, 0, sizeof *s);
    s->fw = fw;
    s->build = "host";
    s->caps = caps;
    s->machine_name = "none";
    s->clock = &s->clock_own;
}

void ctl_session_set_machine(ctl_session_t *s, acorn_machine_t *machine,
                             const char *name)
{
    devtrace_disarm(DEVTRACE_ALL);
    s->machine = machine;
    s->machine_name = machine != NULL && name != NULL ? name : "none";
    s->debug = machine != NULL ? acorn_machine_debug(machine) : NULL;
    memset(s->client_keys, 0, sizeof s->client_keys);
    s->mouse_mask = 0;
    memset(s->joy_driven, 0, sizeof s->joy_driven);
    memset(&s->last_stop, 0, sizeof s->last_stop);
    if (s->paused != 0)
    {
        s->paused = 0;
        ctl_hub_resumed(&s->hub);
    }
}

/* The debug table, made when a client first needs it. */
static acorn_debug_t *debug_of(ctl_session_t *s)
{
    if (s->debug == NULL && s->machine != NULL)
    {
        s->debug = acorn_machine_debug_enable(s->machine);
    }
    return s->debug;
}

void ctl_session_release(ctl_session_t *s)
{
    ctl_basic_free();
    devtrace_disarm(DEVTRACE_ALL);
    if (s->debug != NULL)
    {
        acorn_debug_clear(s->debug);
        acorn_debug_resume(s->debug);
    }
    if (s->paused != 0)
    {
        s->paused = 0;
        ctl_hub_resumed(&s->hub);
    }
    if (s->machine != NULL)
    {
        joy_stick_t none;

        memset(&none, 0, sizeof none);
        for (int port = 0; port < 2; port++)
        {
            if (s->joy_driven[port])
            {
                acorn_machine_set_stick(s->machine, port, &none);
            }
        }
        for (int i = 0; i < CTL_CLIENT_KEYS; i++)
        {
            if (s->client_keys[i][0] != '\0')
            {
                acorn_machine_key_named(s->machine, s->client_keys[i], 0);
            }
        }
        if (s->mouse_mask != 0)
        {
            acorn_machine_mouse_buttons(s->machine,
                                        acorn_machine_mouse_held(s->machine) &
                                            ~s->mouse_mask);
        }
        if (s->debug != NULL)
        {
            acorn_machine_debug_disable(s->machine);
        }
    }
    s->debug = NULL;
    s->mouse_mask = 0;
    memset(s->joy_driven, 0, sizeof s->joy_driven);
    memset(s->client_keys, 0, sizeof s->client_keys);
}

int ctl_session_paused(const ctl_session_t *s)
{
    return s->paused;
}

static int regs_of(ctl_session_t *s, ctl_regs_t *out)
{
    acorn_debug_ctx_t r;

    if (s->machine == NULL)
    {
        return CTL_E_NO_MACHINE;
    }
    acorn_machine_regs(s->machine, &r);
    out->pc = r.pc;
    out->a = r.a;
    out->x = r.x;
    out->y = r.y;
    out->s = r.s;
    out->p = r.p;
    out->rom = r.rom_slot;
    out->cycles = acorn_machine_cycles(s->machine);
    return 0;
}

int ctl_session_field(ctl_session_t *s)
{
    ctl_regs_t regs;

    if (s->machine == NULL || s->paused != 0)
    {
        return 0;
    }
    if (s->held_fields > 0 && --s->held_fields == 0)
    {
        acorn_machine_key_named(s->machine, s->held_key, 0);
    }
    if (acorn_machine_run_field_debug(s->machine, &s->last_stop) != 0)
    {
        return 1;
    }
    s->paused = 1;
    if (regs_of(s, &regs) == 0)
    {
        ctl_hub_stopped(&s->hub, &s->last_stop, &regs);
    }
    return 0;
}

static void op_info(void *user, ctl_info_t *out)
{
    ctl_session_t *s = user;

    out->machine = s->machine_name;
    out->cpu = "6502";
    out->fw = s->fw;
    out->build = s->build;
    out->caps = s->caps;
    out->paused = s->paused;
    out->fields = s->machine != NULL ? acorn_machine_field_count(s->machine) : 0;
}

static int op_health(void *user, ctl_health_t *out)
{
    ctl_session_t *s = user;

    out->fields = s->machine != NULL ? acorn_machine_field_count(s->machine) : 0;
    return 0;
}

static int op_screen_text(void *user, char *out, size_t cap)
{
    ctl_session_t *s = user;

    if (s->machine == NULL)
    {
        return CTL_E_NO_MACHINE;
    }
    acorn_machine_text_snapshot(s->machine, out, cap);
    return 0;
}

static int op_regs(void *user, ctl_regs_t *out)
{
    return regs_of(user, out);
}

static int op_set_reg(void *user, int reg, uint16_t value)
{
    ctl_session_t *s = user;

    if (s->machine == NULL)
    {
        return CTL_E_NO_MACHINE;
    }
    return acorn_machine_set_reg(s->machine, reg, value) == 0 ? 0 : CTL_E_ARG;
}

static int op_peek(void *user, acorn_space_t space, int bank, uint32_t addr,
                   uint8_t *out, size_t len)
{
    ctl_session_t *s = user;

    if (s->machine == NULL)
    {
        return CTL_E_NO_MACHINE;
    }
    return acorn_machine_peek(s->machine, space, bank, addr, out, len) == 0
               ? 0
               : CTL_E_ADDR;
}

static int op_poke(void *user, acorn_space_t space, int bank, uint32_t addr,
                   const uint8_t *in, size_t len)
{
    ctl_session_t *s = user;

    if (s->machine == NULL)
    {
        return CTL_E_NO_MACHINE;
    }
    return acorn_machine_poke(s->machine, space, bank, addr, in, len) == 0
               ? 0
               : CTL_E_ADDR;
}

/* Remember the keys a client holds down, to let them go with it. Returns -1
 * when a key going down cannot be remembered, and it is then not pressed. */
static int note_key(ctl_session_t *s, const char *name, int down)
{
    int free_slot = -1;

    if (strlen(name) >= sizeof s->client_keys[0])
    {
        return down ? -1 : 0;
    }
    for (int i = 0; i < CTL_CLIENT_KEYS; i++)
    {
        if (strcmp(s->client_keys[i], name) == 0)
        {
            if (!down)
            {
                s->client_keys[i][0] = '\0';
            }
            return 0;
        }
        if (free_slot < 0 && s->client_keys[i][0] == '\0')
        {
            free_slot = i;
        }
    }
    if (down && free_slot < 0)
    {
        return -1;
    }
    if (down)
    {
        strcpy(s->client_keys[free_slot], name);
    }
    return 0;
}

static int op_key(void *user, const char *name, int down)
{
    ctl_session_t *s = user;

    if (s->machine == NULL)
    {
        return CTL_E_NO_MACHINE;
    }
    if (note_key(s, name, down) != 0)
    {
        return CTL_E_BUSY;
    }
    if (acorn_machine_key_named(s->machine, name, down) != 0)
    {
        note_key(s, name, 0);
        return CTL_E_ARG;
    }
    return 0;
}

static int op_joy(void *user, int port, int release, const joy_stick_t *stick)
{
    ctl_session_t *s = user;
    joy_stick_t none;

    memset(&none, 0, sizeof none);
    s->joy_driven[port] = !release;
    s->joy[port] = release ? none : *stick;
    if (s->machine != NULL)
    {
        acorn_machine_set_stick(s->machine, port, &s->joy[port]);
    }
    return 0;
}

static int op_mouse_move(void *user, int dx, int dy)
{
    ctl_session_t *s = user;

    if (s->machine == NULL)
    {
        return CTL_E_NO_MACHINE;
    }
    return acorn_machine_has_mouse(s->machine) &&
                   acorn_machine_mouse_move(s->machine, dx, dy) == 0
               ? 0
               : CTL_E_UNSUPPORTED;
}

static int op_mouse_button(void *user, int button, int down)
{
    ctl_session_t *s = user;
    unsigned held;
    unsigned bit = 1u << (unsigned)(button - 1);

    if (s->machine == NULL)
    {
        return CTL_E_NO_MACHINE;
    }
    if (!acorn_machine_has_mouse(s->machine))
    {
        return CTL_E_UNSUPPORTED;
    }
    held = acorn_machine_mouse_held(s->machine);
    held = down != 0 ? (held | bit) : (held & ~bit);
    s->mouse_mask = down != 0 ? (s->mouse_mask | bit) : (s->mouse_mask & ~bit);
    return acorn_machine_mouse_buttons(s->machine, held) == 0
               ? 0
               : CTL_E_UNSUPPORTED;
}

int ctl_session_joy(const ctl_session_t *s, int port, joy_stick_t *out)
{
    if (!s->joy_driven[port])
    {
        return 0;
    }
    *out = s->joy[port];
    return 1;
}

static int op_type_text(void *user, const char *text)
{
    ctl_session_t *s = user;

    if (s->machine == NULL)
    {
        return CTL_E_NO_MACHINE;
    }
    return acorn_machine_type_text(s->machine, text) == 0 ? 0 : CTL_E_ARG;
}

static int op_keys_pending(void *user)
{
    ctl_session_t *s = user;

    return s->machine != NULL && acorn_machine_keys_pending(s->machine);
}

static int op_hw_state(void *user, const char *group, acorn_hw_reg_t *out)
{
    ctl_session_t *s = user;

    if (s->machine == NULL)
    {
        return -CTL_E_NO_MACHINE;
    }
    return acorn_machine_hw_state(s->machine, group, out);
}

static int op_watch_set(void *user, uint16_t addr, uint16_t len, int rom)
{
    ctl_session_t *s = user;

    if (debug_of(s) == NULL)
    {
        return CTL_E_NO_MACHINE;
    }
    return acorn_debug_watch_log(s->debug, addr, len, rom) > 0 ? 0 : CTL_E_ARG;
}

static int op_watched(void *user, ctl_watch_hit_t *out, uint32_t *total)
{
    ctl_session_t *s = user;
    acorn_watch_hit_t hits[CTL_WATCH_HITS];
    int n;

    if (s->debug == NULL)
    {
        *total = 0;
        return 0;
    }
    n = acorn_debug_watch_recent(s->debug, hits, CTL_WATCH_HITS);
    for (int i = 0; i < n; i++)
    {
        out[i].addr = hits[i].addr;
        out[i].pc = hits[i].pc;
        out[i].value = hits[i].value;
    }
    *total = s->debug->ring_count;
    return n;
}

static int op_pause(void *user)
{
    ctl_session_t *s = user;

    if (debug_of(s) == NULL)
    {
        return CTL_E_NO_MACHINE;
    }
    acorn_debug_request_pause(s->debug);
    return 0;
}

static int op_run(void *user, ctl_run_t how, uint32_t count)
{
    ctl_session_t *s = user;

    if (s->machine == NULL)
    {
        return CTL_E_NO_MACHINE;
    }
    if (s->paused == 0)
    {
        return CTL_E_NOT_PAUSED;
    }
    switch (how)
    {
    case CTL_RUN_RESUME: acorn_debug_resume(s->debug); break;
    case CTL_RUN_STEP: acorn_debug_step(s->debug, count); break;
    case CTL_RUN_OVER: acorn_machine_step_over(s->machine); break;
    case CTL_RUN_OUT: acorn_machine_step_out(s->machine); break;
    }
    s->paused = 0;
    return 0;
}

static int op_stop_info(void *user, acorn_stop_t *stop, ctl_regs_t *regs)
{
    ctl_session_t *s = user;

    *stop = s->last_stop;
    return regs_of(s, regs);
}

static int op_rtc_get(void *user, unsigned f[6])
{
    ctl_session_t *s = user;

    return s->machine != NULL && acorn_machine_rtc_get(s->machine, f) == 0
               ? 0
               : CTL_E_UNSUPPORTED;
}

static int op_rtc_set(void *user, const unsigned f[6])
{
    ctl_session_t *s = user;

    if (s->machine == NULL || acorn_machine_rtc_set(s->machine, f) != 0)
    {
        return CTL_E_UNSUPPORTED;
    }
    if (s->board_clock != NULL)
    {
        s->board_clock(s->board_ctx, f);
    }
    bbc_clock_note(s->clock, BBC_CLOCK_HAND);
    return 0;
}

static const char *op_clock_source(void *user)
{
    ctl_session_t *s = user;

    return bbc_clock_source_name(bbc_clock_source(s->clock));
}

static acorn_debug_t *op_debug(void *user)
{
    return debug_of(user);
}

static uint64_t devtrace_now(void *machine)
{
    return acorn_machine_cycles(machine);
}

static int op_devtrace(void *user, unsigned sources, int on)
{
    ctl_session_t *s = user;

    if (s->machine == NULL)
    {
        return CTL_E_NO_MACHINE;
    }
    if (on == 0)
    {
        devtrace_disarm(sources);
        return 0;
    }
    return devtrace_arm(sources, devtrace_now, s->machine) == 0 ? 0 : CTL_E_BUSY;
}

void ctl_session_fill_ops(ctl_ops_t *ops)
{
    ops->info = op_info;
    ops->regs = op_regs;
    ops->health = op_health;
    ops->screen_text = op_screen_text;
    ops->set_reg = op_set_reg;
    ops->peek = op_peek;
    ops->poke = op_poke;
    ops->key = op_key;
    ops->joy = op_joy;
    ops->mouse_move = op_mouse_move;
    ops->mouse_button = op_mouse_button;
    ops->rtc_get = op_rtc_get;
    ops->rtc_set = op_rtc_set;
    ops->clock_source = op_clock_source;
    ops->type_text = op_type_text;
    ops->keys_pending = op_keys_pending;
    ops->hw_state = op_hw_state;
    ops->watch_set = op_watch_set;
    ops->watched = op_watched;
    ops->pause = op_pause;
    ops->run = op_run;
    ops->stop_info = op_stop_info;
    ops->debug = op_debug;
    ops->devtrace = op_devtrace;
}

#define RESET_HOLD_FIELDS 100

int ctl_session_reset(ctl_session_t *s, ctl_reset_t kind)
{
    const char *key = kind == CTL_RESET_CTRL ? "ctrl" : NULL;

    if (s->machine == NULL)
    {
        return CTL_E_NO_MACHINE;
    }
    if (s->held_fields > 0)
    {
        acorn_machine_key_named(s->machine, s->held_key, 0);
        s->held_fields = 0;
    }
    if (kind == CTL_RESET_SHIFT)
    {
        acorn_machine_shift_break(s->machine);
        return 0;
    }
    if (key != NULL)
    {
        acorn_machine_key_named(s->machine, key, 1);
        strcpy(s->held_key, key);
        s->held_fields = RESET_HOLD_FIELDS;
    }
    acorn_machine_reset(s->machine, kind == CTL_RESET_POWER
                                        ? BBC_MACHINE_RESET_COLD
                                        : BBC_MACHINE_RESET_BREAK);
    return 0;
}
