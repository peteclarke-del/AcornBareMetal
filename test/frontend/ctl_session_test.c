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

    /* A new client starts clean. */
    connect();
    CHECK(strstr(ctl_talk(&proto, "bp list\n"), "c003") == NULL);
    CHECK(strncmp(ctl_talk(&proto, "basic put 0 force\n"), "err 6", 5) != 0);
    ctl_hub_remove(&session.hub, &proto);
    ctl_session_release(&session);
    CHECK(acorn_machine_debug(machine) == NULL);

    acorn_machine_destroy(machine);
    if (failures != 0)
    {
        return 1;
    }
    printf("ctl_session_test: ok\n");
    return 0;
}
