#include "ctl_talk.h"

#include "acorn_debug.h"

#include <stdlib.h>

/* Breakpoints, watchpoints, the instruction trace and the execution profile
 * over the control port, on a real debug table. */

static acorn_debug_t *dbg;
static int have_table = 1;

static acorn_debug_t *m_debug(void *user)
{
    (void)user;
    return have_table ? dbg : NULL;
}

static const ctl_ops_t ops = {.debug = m_debug};

#define PREFIX(p, text, pre) (strncmp(ctl_talk((p), (text)), (pre), strlen(pre)) == 0)
#define EXACT(p, text, want) (strcmp(ctl_talk((p), (text)), (want)) == 0)

static void fresh(ctl_proto_t *p)
{
    acorn_debug_free(dbg);
    dbg = malloc(sizeof *dbg);
    acorn_debug_init(dbg);
    have_table = 1;
    ctl_proto_init(p, &ops, NULL, 0, NULL);
}

/* One executed instruction at pc with the registers a trace line shows. */
static void fetch(unsigned pc, int slot, uint8_t a)
{
    acorn_debug_ctx_t c;

    memset(&c, 0, sizeof c);
    c.pc = (uint16_t)pc;
    c.rom_slot = slot;
    c.a = a;
    c.x = 2;
    c.y = 3;
    c.s = 0xFD;
    c.p = 0x34;
    acorn_debug_record_fetch(dbg, &c);
}

static void test_no_table(void)
{
    ctl_proto_t p;

    fresh(&p);
    have_table = 0;
    CHECK(PREFIX(&p, "bp list\n", "err 12"));
    CHECK(PREFIX(&p, "watch add 70 w\n", "err 12"));
    CHECK(PREFIX(&p, "trace on\n", "err 12"));
    CHECK(PREFIX(&p, "profile on\n", "err 12"));
}

static void test_breakpoints(void)
{
    ctl_proto_t p;
    const char *r;

    fresh(&p);
    CHECK(EXACT(&p, "bp add C000\n", "ok id=1\n"));
    CHECK(EXACT(&p, "bp add 8000 bank=3 ignore=2\n", "ok id=2\n"));
    CHECK(EXACT(&p, "bp add D000 temp if a==5 && x\n", "ok id=3\n"));
    r = ctl_talk(&p, "bp list\n");
    CHECK(strstr(r, "id=1 addr=C000 hits=0 on=1\n") != NULL);
    CHECK(strstr(r, "id=2 addr=8000 bank=3 hits=0 on=1\n") != NULL);
    CHECK(strstr(r, "id=3 addr=D000 cond=a==5 && x hits=0 on=1\n") != NULL);
    CHECK(acorn_debug_bp_at(dbg, 1)->ignore == 2);
    CHECK(acorn_debug_bp_at(dbg, 2)->temp == 1);

    CHECK(EXACT(&p, "bp disable 1\n", "ok\n"));
    CHECK(strstr(ctl_talk(&p, "bp list\n"), "id=1 addr=C000 hits=0 on=0") != NULL);
    CHECK(EXACT(&p, "bp enable 1\n", "ok\n"));
    CHECK(EXACT(&p, "bp del 2\n", "ok\n"));
    CHECK(strstr(ctl_talk(&p, "bp list\n"), "id=2") == NULL);
    CHECK(EXACT(&p, "bp del all\n", "ok\n"));
    CHECK(EXACT(&p, "bp list\n", "data 0\n\n"));

    CHECK(PREFIX(&p, "bp add\n", "err 2 bp add ADDR"));
    CHECK(PREFIX(&p, "bp add 10000\n", "err 2"));
    CHECK(PREFIX(&p, "bp add zz\n", "err 2"));
    CHECK(PREFIX(&p, "bp add C000 bogus\n", "err 2 bad option"));
    CHECK(PREFIX(&p, "bp add C000 bank=16\n", "err 2 bad option"));
    CHECK(PREFIX(&p, "bp add C000 if a ==\n", "err 2"));
    CHECK(PREFIX(&p, "bp del\n", "err 2 ID"));
    CHECK(PREFIX(&p, "bp del x\n", "err 2 bad id"));
    CHECK(PREFIX(&p, "bp del 0\n", "err 2 bad id"));
    CHECK(PREFIX(&p, "bp del 99\n", "err 7 no such id"));
    CHECK(PREFIX(&p, "bp\n", "err 2 bp add|del"));
    CHECK(PREFIX(&p, "bp frob\n", "err 2 bp add|del"));
    {
        char longcond[300] = "bp add C000 if ";

        /* One word of 196 characters: over the 191 a condition may hold. */
        for (int i = 0; i < 49; i++)
            strcat(longcond, "a==1");
        strcat(longcond, "\n");
        CHECK(PREFIX(&p, longcond, "err 4 condition too long"));
    }
}

static void test_watchpoints(void)
{
    ctl_proto_t p;
    const char *r;

    fresh(&p);
    CHECK(EXACT(&p, "watch add 70 w\n", "ok id=1\n"));
    CHECK(EXACT(&p, "watch add 2000 16 rw rom bank=2 ignore=1\n", "ok id=2\n"));
    CHECK(EXACT(&p, "watch add 80 r if v==1\n", "ok id=3\n"));
    r = ctl_talk(&p, "watch list\n");
    CHECK(strstr(r, "id=1 addr=0070 len=1 kind=w hits=0 on=1\n") != NULL);
    CHECK(strstr(r, "id=2 addr=2000 len=16 kind=rw rom=1 hits=0 on=1\n") != NULL);
    CHECK(strstr(r, "id=3 addr=0080 len=1 kind=r cond=v==1 hits=0 on=1") != NULL);

    CHECK(EXACT(&p, "watch del 1\n", "ok\n"));
    CHECK(strstr(ctl_talk(&p, "watch list\n"), "id=1 ") == NULL);
    CHECK(EXACT(&p, "watch clear\n", "ok\n"));
    CHECK(EXACT(&p, "watch list\n", "data 0\n\n"));
    CHECK(EXACT(&p, "watch add 70 w\n", "ok id=4\n"));
    CHECK(EXACT(&p, "watch del all\n", "ok\n"));
    CHECK(acorn_debug_watch_at(dbg, 0) == NULL);

    CHECK(PREFIX(&p, "watch add 70\n", "err 2 watch add ADDR"));
    CHECK(PREFIX(&p, "watch add zz w\n", "err 2"));
    CHECK(PREFIX(&p, "watch add 10000 w\n", "err 2"));
    CHECK(PREFIX(&p, "watch add 70 8\n", "err 2 say r, w or rw"));
    CHECK(PREFIX(&p, "watch add 70 w bogus\n", "err 2 bad option"));
    CHECK(PREFIX(&p, "watch add 70 w if ==\n", "err 2"));
    CHECK(PREFIX(&p, "watch del x\n", "err 2 bad id"));
    CHECK(PREFIX(&p, "watch del\n", "err 2 ID"));
    CHECK(PREFIX(&p, "watch frob 70 w\n", "err 2 watch ADDR"));
}

static void test_trace(void)
{
    ctl_proto_t p;
    const char *r;

    fresh(&p);
    /* Nothing is recorded until the trace is on; a get on an empty ring is
     * an empty reply. */
    CHECK(EXACT(&p, "trace get\n", "data 0\n\n"));
    CHECK(EXACT(&p, "trace on\n", "ok\n"));
    fetch(0xC000, 0, 1);
    fetch(0xC002, 0, 2);
    fetch(0xC005, 4, 3);
    r = ctl_talk(&p, "trace get\n");
    CHECK(strcmp(r, "data 68\nC000 01 02 03 FD 34 00\nC002 02 02 03 FD 34 00\n"
                    "C005 03 02 03 FD 34 04\n") == 0);
    /* The newest N, oldest first. */
    CHECK(EXACT(&p, "trace get 1\n", "data 22\nC005 03 02 03 FD 34 04\n"));
    CHECK(EXACT(&p, "trace off\n", "ok\n"));
    fetch(0xC100, 0, 9);
    CHECK(strstr(ctl_talk(&p, "trace get 64\n"), "C100") == NULL);

    /* Only fetches inside a range are kept. */
    CHECK(EXACT(&p, "trace size 64\n", "ok\n"));
    CHECK(EXACT(&p, "trace range 8000 BFFF\n", "ok\n"));
    CHECK(EXACT(&p, "trace on\n", "ok\n"));
    fetch(0x7FFF, 0, 1);
    fetch(0x8000, 0, 2);
    fetch(0xBFFF, 0, 3);
    fetch(0xC000, 0, 4);
    r = ctl_talk(&p, "trace get\n");
    CHECK(strstr(r, "7FFF") == NULL && strstr(r, "8000") != NULL &&
          strstr(r, "BFFF") != NULL && strstr(r, "C000") == NULL);
    CHECK(EXACT(&p, "trace range off\n", "ok\n"));
    fetch(0xC000, 0, 4);
    CHECK(strstr(ctl_talk(&p, "trace get\n"), "C000") != NULL);

    /* The ring keeps the newest: 64 slots, 100 fetches. */
    CHECK(EXACT(&p, "trace size 64\n", "ok\n"));
    for (unsigned i = 0; i < 100; i++)
        fetch(0x1000 + i, 0, 0);
    r = ctl_talk(&p, "trace get 256\n");
    CHECK(strstr(r, "1000 ") == NULL && strstr(r, "1063 ") != NULL);
    CHECK(strstr(r, "1024 ") != NULL);

    CHECK(PREFIX(&p, "trace size 63\n", "err"));
    CHECK(PREFIX(&p, "trace size 99999\n", "err"));
    CHECK(PREFIX(&p, "trace range 9000 8000\n", "err 2 trace range"));
    CHECK(PREFIX(&p, "trace range 8000 10000\n", "err 2 trace range"));
    CHECK(PREFIX(&p, "trace range zz 8000\n", "err 2"));
    CHECK(PREFIX(&p, "trace get 0\n", "err 2 trace on|off"));
    CHECK(PREFIX(&p, "trace get 257\n", "err 2"));
    CHECK(PREFIX(&p, "trace get x\n", "err 2"));
    CHECK(PREFIX(&p, "trace\n", "err 2 trace on|off"));
    CHECK(PREFIX(&p, "trace frob\n", "err 2"));
    acorn_debug_free(dbg);
    dbg = NULL;
}

static void test_profile(void)
{
    ctl_proto_t p;
    const char *r;

    fresh(&p);
    CHECK(EXACT(&p, "profile get\n", "data 7\ntotal=0\n"));
    CHECK(EXACT(&p, "profile on\n", "ok\n"));
    for (int i = 0; i < 5; i++)
        fetch(0xC000, 0, 0);
    for (int i = 0; i < 3; i++)
        fetch(0xC002, 0, 0);
    fetch(0x8100, 5, 0);
    fetch(0x8100, 5, 0);

    /* The flat map: ADDR - COUNT, highest count first; sideways ROM
     * addresses show their slot. */
    r = ctl_talk(&p, "profile get\n");
    CHECK(strstr(r, "total=10\n") != NULL);
    CHECK(strstr(r, "C000 - 5\nC002 - 3\n8100 5 2") != NULL);
    r = ctl_talk(&p, "profile get 1\n");
    CHECK(strstr(r, "C000 - 5") != NULL && strstr(r, "C002") == NULL);
    r = ctl_talk(&p, "profile get bank=5\n");
    CHECK(strstr(r, "8100 5 2") != NULL && strstr(r, "C000") == NULL);
    r = ctl_talk(&p, "profile get 4 bank=5\n");
    CHECK(strstr(r, "8100 5 2") != NULL);

    CHECK(EXACT(&p, "profile clear\n", "ok\n"));
    CHECK(strstr(ctl_talk(&p, "profile get\n"), "total=0") != NULL);
    fetch(0xC000, 0, 0);
    CHECK(EXACT(&p, "profile off\n", "ok\n"));
    fetch(0xC000, 0, 0);
    CHECK(strstr(ctl_talk(&p, "profile get\n"), "total=1\n") != NULL);
    CHECK(EXACT(&p, "profile free\n", "ok\n"));
    CHECK(strstr(ctl_talk(&p, "profile get\n"), "total=0") != NULL);

    /* A total of a billion or more prints in two parts. */
    CHECK(EXACT(&p, "profile on\n", "ok\n"));
    dbg->prof_total = 12345678901ull;
    CHECK(strstr(ctl_talk(&p, "profile get\n"), "total=12345678901\n") != NULL);
    dbg->prof_saturated = 1;
    CHECK(strstr(ctl_talk(&p, "profile get\n"), "total=12345678901 saturated\n") != NULL);

    CHECK(PREFIX(&p, "profile get 0\n", "err 2 profile on|off"));
    CHECK(PREFIX(&p, "profile get 257\n", "err 2"));
    CHECK(PREFIX(&p, "profile get bank=16\n", "err 2"));
    CHECK(PREFIX(&p, "profile get 5 6\n", "err 2"));
    CHECK(PREFIX(&p, "profile\n", "err 2 profile on|off"));
    CHECK(PREFIX(&p, "profile frob\n", "err 2"));
    acorn_debug_free(dbg);
    dbg = NULL;
}

int main(void)
{
    test_no_table();
    test_breakpoints();
    test_watchpoints();
    test_trace();
    test_profile();
    if (failures != 0)
    {
        printf("%d failures\n", failures);
        return 1;
    }
    printf("ctl debug tests passed\n");
    return 0;
}
