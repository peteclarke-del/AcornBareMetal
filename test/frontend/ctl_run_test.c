#include "ctl_talk.h"

#include <stdlib.h>

/* Run control: pause, resume, step, stepover, stepout, run to an address and
 * the argument checks of wait. */

#define PREFIX(p, text, pre) (strncmp(ctl_talk((p), (text)), (pre), strlen(pre)) == 0)
#define EXACT(p, text, want) (strcmp(ctl_talk((p), (text)), (want)) == 0)

static int paused_now;
static int pause_err, run_err;
static int pauses;
static ctl_run_t run_how = (ctl_run_t)-1;
static uint32_t run_count;
static acorn_debug_t *dbg;
static acorn_stop_t last_stop = {ACORN_STOP_BP, 3, 0xC000, 0, 0, 0};
static uint32_t now;

static void o_info(void *u, ctl_info_t *out)
{
    (void)u;
    out->machine = "modelb";
    out->build = "b";
    out->paused = paused_now;
}

static int o_pause(void *u)
{
    (void)u;
    pauses++;
    return pause_err;
}

static int o_run(void *u, ctl_run_t how, uint32_t n)
{
    (void)u;
    if (run_err == 0)
    {
        paused_now = 0;
    }
    run_how = how;
    run_count = n;
    return run_err;
}

static int o_stop(void *u, acorn_stop_t *stop, ctl_regs_t *regs)
{
    (void)u;
    *stop = last_stop;
    memset(regs, 0, sizeof *regs);
    return 0;
}

static acorn_debug_t *o_debug(void *u)
{
    (void)u;
    return dbg;
}

static uint32_t o_now(void *u)
{
    (void)u;
    return now;
}

static ctl_ops_t ops = {.info = o_info, .pause = o_pause, .run = o_run,
                        .stop_info = o_stop, .debug = o_debug, .now_ms = o_now};
static ctl_ops_t bare;

static void test_run_control(void)
{
    ctl_proto_t p;
    ctl_hub_t hub;

    memset(&hub, 0, sizeof hub);
    ctl_proto_init(&p, &ops, NULL, 0, NULL);
    ctl_hub_add(&hub, &p);

    CHECK(EXACT(&p, "pause\n", "ok\n") && pauses == 1);
    paused_now = 1;
    CHECK(EXACT(&p, "pause\n", "ok\n") && pauses == 1);
    pause_err = CTL_E_BUSY;
    paused_now = 0;
    CHECK(PREFIX(&p, "pause\n", "err 6"));
    pause_err = 0;

    CHECK(PREFIX(&p, "resume\n", "err 5"));
    CHECK(PREFIX(&p, "step\n", "err 5"));
    paused_now = 1;
    CHECK(EXACT(&p, "resume\n", "ok\n") && run_how == CTL_RUN_RESUME);
    paused_now = 1;
    CHECK(EXACT(&p, "step\n", "ok\n") && run_how == CTL_RUN_STEP && run_count == 1);
    paused_now = 1;
    CHECK(EXACT(&p, "step 1000000\n", "ok\n") && run_count == 1000000);
    paused_now = 1;
    CHECK(PREFIX(&p, "step 1000001\n", "err 2 step"));
    CHECK(PREFIX(&p, "step 0\n", "err 2 step"));
    CHECK(PREFIX(&p, "step x\n", "err 2 step"));
    CHECK(PREFIX(&p, "step 1 2\n", "err 2 step"));
    CHECK(EXACT(&p, "stepover\n", "ok\n") && run_how == CTL_RUN_OVER);
    paused_now = 1;
    CHECK(EXACT(&p, "stepout\n", "ok\n") && run_how == CTL_RUN_OUT);
    paused_now = 1;
    CHECK(EXACT(&p, "finish\n", "ok\n") && run_how == CTL_RUN_OUT);
    paused_now = 1;
    run_err = CTL_E_BUSY;
    CHECK(PREFIX(&p, "resume\n", "err 6"));
    run_err = 0;

    ctl_proto_init(&p, &bare, NULL, 0, NULL);
    CHECK(PREFIX(&p, "pause\n", "err 12"));
    CHECK(PREFIX(&p, "resume\n", "err 12"));
}

static void test_run_to(void)
{
    ctl_proto_t p;

    dbg = malloc(sizeof *dbg);
    acorn_debug_init(dbg);
    ctl_proto_init(&p, &ops, NULL, 0, NULL);
    paused_now = 0;
    CHECK(PREFIX(&p, "run E000\n", "err 5"));
    paused_now = 1;
    CHECK(EXACT(&p, "run E000\n", "ok\n") && run_how == CTL_RUN_RESUME);
    CHECK(dbg->bp[0].addr == 0xE000 && dbg->bp[0].enabled && dbg->bp[0].temp);
    CHECK(PREFIX(&p, "run\n", "err 2 run ADDR"));
    CHECK(PREFIX(&p, "run 10000\n", "err 2 run ADDR"));
    CHECK(PREFIX(&p, "run zz\n", "err 2 run ADDR"));
    CHECK(PREFIX(&p, "run 1 2\n", "err 2 run ADDR"));
    for (int i = 0; i < ACORN_DEBUG_MAX_BREAKPOINTS; i++)
    {
        paused_now = 1;
        ctl_talk(&p, "run E000\n");
    }
    paused_now = 1;
    CHECK(PREFIX(&p, "run E001\n", "err 6 no breakpoint free"));
    acorn_debug_free(dbg);
    dbg = NULL;
    CHECK(PREFIX(&p, "run E000\n", "err 12"));
}

static void test_wait_args(void)
{
    ctl_proto_t p;

    ctl_proto_init(&p, &ops, NULL, 0, NULL);
    paused_now = 1;
    CHECK(PREFIX(&p, "wait\n", "ok state=paused"));
    CHECK(PREFIX(&p, "wait 30001\n", "err 2 wait [MS]"));
    CHECK(PREFIX(&p, "wait x\n", "err 2 wait [MS]"));
    CHECK(PREFIX(&p, "wait 1 2\n", "err 2 wait [MS]"));
    paused_now = 0;
    now = 100;
    CHECK(EXACT(&p, "wait 200\n", "") && p.waiting == 1 && p.wait_until == 300);
    p.waiting = 0;
    CHECK(PREFIX(&p, "wait text\n", "err 2 wait text"));
    CHECK(PREFIX(&p, "wait pc 12345 10\n", "err 3"));
    CHECK(PREFIX(&p, "wait pc zz 10\n", "err 3"));
    CHECK(PREFIX(&p, "wait fields x\n", "err 2 wait fields"));
    CHECK(PREFIX(&p, "wait fields 1000001\n", "err 2 wait fields"));
    CHECK(PREFIX(&p, "wait text hello 600001\n", "err 2 bad timeout"));
    CHECK(PREFIX(&p, "wait idle x\n", "err 2 bad timeout"));
    CHECK(PREFIX(&p, "wait idle 1 2\n", "err 2 wait text"));
    /* Conditions need the screen, registers and key queue: this host has none. */
    CHECK(PREFIX(&p, "wait idle\n", "err 13"));
    CHECK(PREFIX(&p, "wait text a\x01 5\n", "err"));
    CHECK(PREFIX(&p, "wait text 0123456789012345678901234567890123456789012345678901234567890123456789 5\n",
                 "err 2 text is 1 to 64"));
    ctl_proto_init(&p, &bare, NULL, 0, NULL);
    CHECK(PREFIX(&p, "wait 100\n", "err 12"));
}

int main(void)
{
    test_run_control();
    test_run_to();
    test_wait_args();
    if (failures != 0)
    {
        printf("%d failures\n", failures);
        return 1;
    }
    printf("ctl run tests passed\n");
    return 0;
}
