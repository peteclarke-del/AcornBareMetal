#include <malloc.h>

#include "ctl_session.h"
#include "ctl_talk.h"

/* What a session gives back when its clients go: a stopped machine, break
 * and watch points, trace and profile memory, held keys, a driven stick and
 * the debug table. A session nobody touches never makes the table. */

static acorn_machine_t *machine;
static ctl_session_t session;
static ctl_ops_t ops;
static ctl_proto_t proto;

static void load_rom(void)
{
    static const uint8_t code[] = {0xA2, 0x00, 0xE8, 0x86, 0x70,
                                   0xA5, 0x70, 0x4C, 0x02, 0xC0};
    static uint8_t rom[0x4000];

    memset(rom, 0xEA, sizeof rom);
    memcpy(rom, code, sizeof code);
    rom[0x3FFC] = 0x00;
    rom[0x3FFD] = 0xC0;
    acorn_machine_load_system_rom(machine, rom, sizeof rom);
    acorn_machine_reset(machine, 0);
}

static void connect(void)
{
    ctl_proto_init(&proto, &ops, &session, 0, NULL);
    ctl_hub_add(&session.hub, &proto);
}

static void run_fields(int n)
{
    while (n-- > 0)
    {
        ctl_session_field(&session);
    }
}

int main(void)
{
    joy_stick_t stick;

    machine = acorn_machine_create(ACORN_BBC);
    ctl_session_init(&session, "t", "debug");
    ctl_session_fill_ops(&ops);
    ctl_session_set_machine(&session, machine, "modelb");
    load_rom();

    /* Nothing has asked: no table, and running makes none. */
    CHECK(acorn_machine_debug(machine) == NULL);
    run_fields(3);
    CHECK(acorn_machine_debug(machine) == NULL);
    CHECK(session.hub.client[0] == NULL);

    connect();
    CHECK(strcmp(ctl_talk(&proto, "joy 1 100 -100 1\n"), "ok\n") == 0);
    CHECK(ctl_session_joy(&session, 0, &stick) == 1 && stick.buttons == 1);
    CHECK(strcmp(ctl_talk(&proto, "key a 1\n"), "ok\n") == 0);
    CHECK(strcmp(ctl_talk(&proto, "bp add c003\n"), "") != 0);
    CHECK(acorn_machine_debug(machine) != NULL);
    CHECK(strcmp(ctl_talk(&proto, "trace on\n"), "ok\n") == 0);
    CHECK(strcmp(ctl_talk(&proto, "profile on\n"), "ok\n") == 0);
    run_fields(2);
    CHECK(ctl_session_paused(&session) == 1);
    CHECK(session.debug->trace != NULL || session.debug->trace_count > 0);

    /* The client goes while the machine is stopped. */
    ctl_hub_remove(&session.hub, &proto);
    CHECK(ctl_hub_count(&session.hub) == 0);
    ctl_session_release(&session);
    CHECK(ctl_session_paused(&session) == 0);
    CHECK(acorn_machine_debug(machine) == NULL);
    CHECK(ctl_session_joy(&session, 0, &stick) == 0);
    CHECK(session.client_keys[0][0] == '\0');
    run_fields(2);
    CHECK(ctl_session_paused(&session) == 0);

    /* Every key a client holds is let go with it; one that cannot be
     * remembered is not pressed. */
    connect();
    for (char k = 'a'; k < 'a' + CTL_CLIENT_KEYS; k++)
    {
        char cmd[16];

        snprintf(cmd, sizeof cmd, "key %c 1\n", k);
        CHECK(strcmp(ctl_talk(&proto, cmd), "ok\n") == 0);
    }
    CHECK(strncmp(ctl_talk(&proto, "key z 1\n"), "err 6", 5) == 0);
    CHECK(strcmp(ctl_talk(&proto, "key a 0\n"), "ok\n") == 0);
    CHECK(strcmp(ctl_talk(&proto, "key z 1\n"), "ok\n") == 0);
    ctl_hub_remove(&session.hub, &proto);
    ctl_session_release(&session);
    for (int i = 0; i < CTL_CLIENT_KEYS; i++)
    {
        CHECK(session.client_keys[i][0] == '\0');
    }

    /* Trace and profile replies are built in memory that goes back at once. */
    {
        struct mallinfo2 before = mallinfo2();

        connect();
        CHECK(strcmp(ctl_talk(&proto, "trace on\n"), "ok\n") == 0);
        CHECK(strcmp(ctl_talk(&proto, "profile on\n"), "ok\n") == 0);
        run_fields(2);
        CHECK(strncmp(ctl_talk(&proto, "trace get 8\n"), "data", 4) == 0);
        CHECK(strncmp(ctl_talk(&proto, "profile get 8\n"), "data", 4) == 0);
        ctl_hub_remove(&session.hub, &proto);
        ctl_session_release(&session);
        CHECK(mallinfo2().uordblks == before.uordblks);
    }

    /* A new client starts clean. */
    connect();
    CHECK(strstr(ctl_talk(&proto, "bp list\n"), "c003") == NULL);
    CHECK(strncmp(ctl_talk(&proto, "basic put 0 force\n"), "err 6", 5) != 0);
    ctl_hub_remove(&session.hub, &proto);
    ctl_session_release(&session);
    CHECK(acorn_machine_debug(machine) == NULL);

    /* The device trace: nothing runs until armed, events are stamped, and
     * the last client leaving frees the ring. */
    CHECK(g_devtrace == NULL);
    DEVTRACE(DEVTRACE_FDC, DEVTRACE_CMD, 0x53, 1);
    CHECK(g_devtrace == NULL);
    connect();
    CHECK(strcmp(ctl_talk(&proto, "trace dev fdc on\n"), "ok\n") == 0);
    CHECK(g_devtrace != NULL);
    DEVTRACE(DEVTRACE_FDC, DEVTRACE_CMD, 0x53, 1);
    DEVTRACE(DEVTRACE_VIA, DEVTRACE_WRITE, 0x10E, 0xC0);
    CHECK(strstr(ctl_talk(&proto, "trace dev get\n"), " fdc cmd 0053 0001") != NULL);
    CHECK(strstr(ctl_talk(&proto, "trace dev get 8\n"), "via") == NULL);
    CHECK(strcmp(ctl_talk(&proto, "trace dev all on\n"), "ok\n") == 0);
    DEVTRACE(DEVTRACE_VIA, DEVTRACE_WRITE, 0x10E, 0xC0);
    CHECK(strstr(ctl_talk(&proto, "trace dev get\n"), " via write 010E 00C0") != NULL);
    CHECK(strncmp(ctl_talk(&proto, "trace dev disc on\n"), "err 2", 5) == 0);
    CHECK(strcmp(ctl_talk(&proto, "trace dev all off\n"), "ok\n") == 0);
    CHECK(g_devtrace == NULL);
    CHECK(strcmp(ctl_talk(&proto, "trace dev tape on\n"), "ok\n") == 0);
    ctl_hub_remove(&session.hub, &proto);
    ctl_session_release(&session);
    CHECK(g_devtrace == NULL);

    acorn_machine_destroy(machine);
    if (failures != 0)
    {
        return 1;
    }
    printf("ctl_session_test: ok\n");
    return 0;
}
