#include <stdio.h>
#include <string.h>

#include "ctl_proto.h"

/* Run control: pause, resume, the three kinds of step, run to an address and
 * wait. A command replies as soon as the machine is released; the stop comes
 * later as an event or ends a wait. */

#define STEP_MAX 1000000u
#define WAIT_DEFAULT_MS 5000u
#define WAIT_MAX_MS 30000u
#define COND_MAX_MS 600000u

static int paused(ctl_proto_t *p)
{
    ctl_info_t info;

    memset(&info, 0, sizeof info);
    if (p->ops->info != NULL)
    {
        p->ops->info(p->user, &info);
    }
    return info.paused;
}

static int released(ctl_proto_t *p, int err)
{
    if (err != 0)
    {
        return ctl_reply_err(p, err, NULL);
    }
    ctl_reply_ok(p);
    if (p->hub != NULL)
    {
        ctl_hub_resumed(p->hub);
    }
    return 0;
}

static int run(ctl_proto_t *p, ctl_run_t how, uint32_t count)
{
    if (p->ops->run == NULL)
    {
        return ctl_reply_err(p, CTL_E_NO_MACHINE, NULL);
    }
    if (!paused(p))
    {
        return ctl_reply_err(p, CTL_E_NOT_PAUSED, NULL);
    }
    return released(p, p->ops->run(p->user, how, count));
}

static int cmd_pause(ctl_proto_t *p, int argc, char **argv)
{
    int err = 0;

    (void)argc;
    (void)argv;
    if (p->ops->pause == NULL)
    {
        return ctl_reply_err(p, CTL_E_NO_MACHINE, NULL);
    }
    if (!paused(p))
    {
        err = p->ops->pause(p->user);
    }
    return err != 0 ? ctl_reply_err(p, err, NULL) : ctl_reply_ok(p);
}

static int cmd_resume(ctl_proto_t *p, int argc, char **argv)
{
    (void)argc;
    (void)argv;
    return run(p, CTL_RUN_RESUME, 0);
}

static int cmd_step(ctl_proto_t *p, int argc, char **argv)
{
    uint32_t n = 1;

    if (argc > 2 || (argc == 2 && (ctl_parse_dec(argv[1], &n) != 0 || n == 0 ||
                                   n > STEP_MAX)))
    {
        return ctl_reply_err(p, CTL_E_ARG, "step [N]");
    }
    return run(p, CTL_RUN_STEP, n);
}

static int cmd_stepover(ctl_proto_t *p, int argc, char **argv)
{
    (void)argc;
    (void)argv;
    return run(p, CTL_RUN_OVER, 0);
}

static int cmd_stepout(ctl_proto_t *p, int argc, char **argv)
{
    (void)argc;
    (void)argv;
    return run(p, CTL_RUN_OUT, 0);
}

static int cmd_run(ctl_proto_t *p, int argc, char **argv)
{
    uint32_t addr;
    acorn_debug_t *d;
    int id;

    if (argc != 2 || ctl_parse_hex(argv[1], &addr) != 0 || addr > 0xFFFFu)
    {
        return ctl_reply_err(p, CTL_E_ARG, "run ADDR");
    }
    d = p->ops->debug != NULL ? p->ops->debug(p->user) : NULL;
    if (d == NULL)
    {
        return ctl_reply_err(p, CTL_E_NO_MACHINE, NULL);
    }
    if (!paused(p))
    {
        return ctl_reply_err(p, CTL_E_NOT_PAUSED, NULL);
    }
    id = acorn_debug_bp_add(d, (uint16_t)addr, -1, NULL, 1, 0);
    if (id < 0)
    {
        return ctl_reply_err(p, CTL_E_BUSY, "no breakpoint free");
    }
    return run(p, CTL_RUN_RESUME, 0);
}

int ctl_cond_met(ctl_proto_t *p)
{
    ctl_info_t info;
    ctl_regs_t regs;
    char text[3072];

    switch ((ctl_cond_t)p->cond)
    {
    case CTL_COND_TEXT_ON_SCREEN:
        text[0] = '\0';
        return p->ops->screen_text(p->user, text, sizeof text) == 0 &&
               strstr(text, p->cond_text) != NULL;
    case CTL_COND_PC:
        return p->ops->regs(p->user, &regs) == 0 && regs.pc == p->cond_arg;
    case CTL_COND_FIELDS:
        memset(&info, 0, sizeof info);
        p->ops->info(p->user, &info);
        return (int32_t)(info.fields - p->cond_arg) >= 0;
    case CTL_COND_IDLE:
        return p->ops->keys_pending(p->user) == 0;
    case CTL_COND_NONE:
        break;
    }
    return 0;
}

/* wait text STRING MS | pc ADDR MS | fields N [MS] | idle [MS] */
static int wait_cond(ctl_proto_t *p, int argc, char **argv)
{
    ctl_cond_t kind = CTL_COND_NONE;
    uint32_t ms = WAIT_DEFAULT_MS;
    uint32_t arg = 0;
    int optional_ms = 0;
    ctl_info_t info;

    if (ctl_streq(argv[1], "text") && argc == 4)
    {
        kind = CTL_COND_TEXT_ON_SCREEN;
        if (strlen(argv[2]) == 0 || strlen(argv[2]) > CTL_COND_TEXT ||
            strchr(argv[2], '\n') != NULL)
        {
            return ctl_reply_err(p, CTL_E_ARG, "text is 1 to 64 characters");
        }
    }
    else if (ctl_streq(argv[1], "pc") && argc == 4)
    {
        kind = CTL_COND_PC;
        if (ctl_parse_hex(argv[2], &arg) != 0 || arg > 0xFFFFu)
        {
            return ctl_reply_err(p, CTL_E_ADDR, NULL);
        }
    }
    else if (ctl_streq(argv[1], "fields") && (argc == 3 || argc == 4))
    {
        kind = CTL_COND_FIELDS;
        optional_ms = argc == 4;
        if (ctl_parse_dec(argv[2], &arg) != 0 || arg > 1000000u)
        {
            return ctl_reply_err(p, CTL_E_ARG, "wait fields N [MS]");
        }
    }
    else if (ctl_streq(argv[1], "idle") && (argc == 2 || argc == 3))
    {
        kind = CTL_COND_IDLE;
        optional_ms = argc == 3;
    }
    if (kind == CTL_COND_NONE)
    {
        return ctl_reply_err(p, CTL_E_ARG,
                             "wait text S MS|pc ADDR MS|fields N [MS]|idle [MS]");
    }
    if (kind == CTL_COND_TEXT_ON_SCREEN || kind == CTL_COND_PC)
    {
        optional_ms = 1;
    }
    if (optional_ms)
    {
        if (ctl_parse_dec(argv[argc - 1], &ms) != 0 || ms > COND_MAX_MS)
        {
            return ctl_reply_err(p, CTL_E_ARG, "bad timeout");
        }
    }
    if (p->ops->info == NULL || p->ops->now_ms == NULL ||
        p->ops->screen_text == NULL || p->ops->regs == NULL ||
        p->ops->keys_pending == NULL)
    {
        return ctl_reply_err(p, CTL_E_UNSUPPORTED, NULL);
    }
    if (kind == CTL_COND_FIELDS)
    {
        memset(&info, 0, sizeof info);
        p->ops->info(p->user, &info);
        arg += info.fields;
    }
    p->cond = (uint8_t)kind;
    p->cond_arg = arg;
    strcpy(p->cond_text, kind == CTL_COND_TEXT_ON_SCREEN ? argv[2] : "");
    if (ctl_cond_met(p))
    {
        p->cond = CTL_COND_NONE;
        return ctl_reply_ok(p);
    }
    p->waiting = 1;
    p->wait_until = p->ops->now_ms(p->user) + ms;
    return 0;
}

static int cmd_wait(ctl_proto_t *p, int argc, char **argv)
{
    uint32_t ms = WAIT_DEFAULT_MS;
    acorn_stop_t stop;
    ctl_regs_t regs;
    char text[96];

    if (argc >= 2 && (ctl_streq(argv[1], "text") || ctl_streq(argv[1], "pc") ||
                      ctl_streq(argv[1], "fields") ||
                      ctl_streq(argv[1], "idle")))
    {
        return wait_cond(p, argc, argv);
    }
    if (argc > 2 || (argc == 2 && (ctl_parse_dec(argv[1], &ms) != 0 ||
                                   ms > WAIT_MAX_MS)))
    {
        return ctl_reply_err(p, CTL_E_ARG, "wait [MS]");
    }
    if (p->ops->stop_info == NULL || p->ops->now_ms == NULL)
    {
        return ctl_reply_err(p, CTL_E_NO_MACHINE, NULL);
    }
    if (paused(p) && p->ops->stop_info(p->user, &stop, &regs) == 0)
    {
        ctl_stop_text(&stop, text, sizeof text);
        return ctl_reply(p, "ok state=paused %s", text);
    }
    p->waiting = 1;
    p->wait_until = p->ops->now_ms(p->user) + ms;
    return 0;
}

const ctl_command_t ctl_run_commands[] = {
    {"pause", cmd_pause, 0},       {"resume", cmd_resume, 0},
    {"step", cmd_step, 0},         {"stepover", cmd_stepover, 0},
    {"stepout", cmd_stepout, 0},   {"finish", cmd_stepout, 0},
    {"run", cmd_run, 0},           {"wait", cmd_wait, 0},
    {NULL, NULL, 0}};
