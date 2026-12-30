#include <malloc.h>

#include "ctl_session.h"
#include "ctl_talk.h"

/* The control port compiled in and not used: a session no client has touched
 * must leave the machine exactly as it would run without one, make no debug
 * table or trace ring, and hold no memory. The same run on a machine with no
 * session is the reference. */

#define FIELDS 120

static uint8_t rom_bytes[0x4000];

static uint32_t digest(acorn_machine_t *m)
{
    uint32_t h = 2166136261u;
    uint8_t ram[0x8000];

    acorn_machine_peek(m, ACORN_SPACE_CPU, 0, 0, ram, sizeof ram);
    for (size_t i = 0; i < sizeof ram; i++)
    {
        h = (h ^ ram[i]) * 16777619u;
    }
    return h ^ (uint32_t)acorn_machine_cycles(m) ^ acorn_machine_pc(m);
}

static acorn_machine_t *make(acorn_kind_t type)
{
    static const uint8_t code[] = {0xA2, 0x00, 0xE8, 0x8E, 0x00, 0x30,
                                   0xE6, 0x70, 0x4C, 0x00, 0xC0};
    acorn_machine_t *m = acorn_machine_create(type);

    memset(rom_bytes, 0xEA, sizeof rom_bytes);
    memcpy(rom_bytes, code, sizeof code);
    rom_bytes[0x3FFC] = 0x00;
    rom_bytes[0x3FFD] = 0xC0;
    acorn_machine_load_system_rom(m, rom_bytes, sizeof rom_bytes);
    acorn_machine_reset(m, 0);
    return m;
}

static void check_type(acorn_kind_t type)
{
    acorn_machine_t *ref = make(type);
    acorn_machine_t *with = make(type);
    ctl_session_t session;
    struct mallinfo2 before, after;

    for (int i = 0; i < FIELDS; i++)
    {
        acorn_machine_run_field(ref);
    }
    ctl_session_init(&session, "t", "debug,basic,media,screen,menu,config,hw");
    ctl_session_set_machine(&session, with, "x");
    before = mallinfo2();
    for (int i = 0; i < FIELDS; i++)
    {
        ctl_session_field(&session);
        if (i % 40 == 0)
        {
            ctl_session_release(&session);
        }
    }
    after = mallinfo2();
    CHECK(digest(with) == digest(ref));
    CHECK(after.uordblks == before.uordblks);
    CHECK(acorn_machine_debug(with) == NULL);
    CHECK(g_devtrace == NULL);
    CHECK(ctl_session_paused(&session) == 0);
    CHECK(ctl_hub_count(&session.hub) == 0);

    /* A hook the session offers with nothing armed changes nothing. */
    DEVTRACE(DEVTRACE_FDC, DEVTRACE_CMD, 0x53, 1);
    CHECK(g_devtrace == NULL);
    acorn_machine_destroy(with);
    acorn_machine_destroy(ref);
}

int main(void)
{
    check_type(ACORN_BBC);
    check_type(ACORN_ELECTRON);
    if (failures != 0)
    {
        return 1;
    }
    printf("ctl_off_test: ok\n");
    return 0;
}
