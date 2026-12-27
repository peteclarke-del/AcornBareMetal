#include "acorn_debug.h"

#include <stdio.h>
#include <string.h>

static int failures;

#define CHECK(cond)                                                     \
    do                                                                  \
    {                                                                   \
        if (!(cond))                                                    \
        {                                                               \
            printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);      \
            failures++;                                                 \
        }                                                               \
    } while (0)

static uint8_t g_mem[0x10000];

static uint8_t peek(void *user, uint16_t a)
{
    (void)user;
    return g_mem[a];
}

static acorn_debug_ctx_t ctx(void)
{
    acorn_debug_ctx_t c;

    memset(&c, 0, sizeof c);
    c.pc = 0x2000;
    c.a = 0x12;
    c.x = 0x03;
    c.y = 0xFF;
    c.s = 0xF0;
    c.p = 0x24;
    c.rom_slot = 5;
    c.peek = peek;
    return c;
}

static long eval(const char *text, int *err)
{
    acorn_expr_t e;
    acorn_debug_ctx_t c = ctx();

    *err = acorn_expr_parse(text, &e);
    return *err != 0 ? -1 : (long)acorn_expr_eval(&e, &c);
}

static void expr(const char *text, long want)
{
    int err;
    long got = eval(text, &err);

    if (err != 0 || got != want)
    {
        printf("FAIL \"%s\": err %d value %ld want %ld\n", text, err, got, want);
        failures++;
    }
}

static void bad(const char *text, int column)
{
    int err;

    eval(text, &err);
    if (err != column)
    {
        printf("FAIL \"%s\": error column %d want %d\n", text, err, column);
        failures++;
    }
}

static void test_expr(void)
{
    g_mem[0x70] = 0x55;
    g_mem[0x71] = 0x02;
    expr("A", 0x12);
    expr("ROM", 5);
    expr("rom == 5 && A == $12", 1);
    expr("a == 12", 1);
    expr("x+y", 0x102);
    expr("PC == &2000", 1);
    expr("PC==$2000", 1);
    expr("pc == 0x2000", 1);
    expr("S", 0xF0);
    expr("P & 4", 4);
    expr("P & 4 == 4", 1);
    expr("A == #18", 1);
    expr("A == 18", 0);
    expr("@70", 0x55);
    expr("@&70 == 55 && @71 == 2", 1);
    expr("@(70 + 1)", 2);
    expr("@@70", g_mem[0x55]);
    expr("1 | 2 ^ 3 & 1", 1 | (2 ^ (3 & 1)));
    expr("!A", 0);
    expr("!0", 1);
    expr("~0 & 0FF", 0xFF);
    expr("-1 + 2", 1);
    expr("10 - 3 - 2", 11);
    expr("A < X || Y > 80", 1);
    expr("A < X && Y > 80", 0);
    expr("1 != 2", 1);
    expr("2 >= 2", 1);
    expr("2 <= 1", 0);
    expr("(1 + 2) & 2", 2);
    expr("  A   ==   12  ", 1);
    expr("0FFFFFFFF + 1", 0);
    /* The short-circuit operators do not read memory they do not need. */
    expr("0 && @1234", 0);
    bad("", 1);
    bad("A ==", 5);
    bad("(A", 3);
    bad("A )", 3);
    bad("Q", 1);
    bad("12G", 3);
    bad("A B", 3);
    bad("100000000", 9);
    bad("0x", 3);
    bad("#", 2);
}

static void test_bp(void)
{
    acorn_debug_t d;
    acorn_debug_ctx_t c = ctx();
    int a;
    int b;

    acorn_debug_init(&d);
    CHECK(!acorn_debug_armed(&d));
    CHECK(!acorn_debug_armed(NULL));
    a = acorn_debug_bp_add(&d, 0x2000, -1, NULL, 0, 0);
    b = acorn_debug_bp_add(&d, 0x2004, -1, "A == 12", 0, 0);
    CHECK(a == 1 && b == 2);
    CHECK(acorn_debug_armed(&d));
    CHECK(acorn_debug_exec_maybe(&d, 0x2000));
    CHECK(acorn_debug_exec_maybe(&d, 0x2004));
    CHECK(!acorn_debug_exec_maybe(&d, 0x2001));
    CHECK(!acorn_debug_exec_maybe(&d, 0x0000));
    CHECK(acorn_debug_exec_hit(&d, &c) == a);
    c.pc = 0x2001;
    CHECK(acorn_debug_exec_hit(&d, &c) == 0);
    c.pc = 0x2004;
    CHECK(acorn_debug_exec_hit(&d, &c) == b);
    c.a = 0;
    CHECK(acorn_debug_exec_hit(&d, &c) == 0);
    CHECK(acorn_debug_bp_at(&d, 1)->hits == 1);
    CHECK(acorn_debug_bp_at(&d, 0)->hits == 1);
    CHECK(acorn_debug_bp_at(&d, 2) == NULL);
    /* Ids are never reused. */
    CHECK(acorn_debug_delete(&d, a) == 0);
    CHECK(acorn_debug_delete(&d, a) == ACORN_DEBUG_E_NONE);
    CHECK(!acorn_debug_exec_maybe(&d, 0x2000));
    CHECK(acorn_debug_bp_add(&d, 0x2000, -1, NULL, 0, 0) == 3);
    /* Disabled breakpoints leave the bitmap and disarm. */
    CHECK(acorn_debug_enable(&d, 3, 0) == 0);
    CHECK(!acorn_debug_exec_maybe(&d, 0x2000));
    CHECK(acorn_debug_enable(&d, 99, 0) == ACORN_DEBUG_E_NONE);
    acorn_debug_clear(&d);
    CHECK(!acorn_debug_armed(&d));
    CHECK(!acorn_debug_exec_maybe(&d, 0x2004));
    CHECK(acorn_debug_bp_add(&d, 0, -1, "A ==", 0, 0) == ACORN_DEBUG_E_EXPR);
    CHECK(acorn_debug_bp_add(&d, 0, 16, NULL, 0, 0) == ACORN_DEBUG_E_ARG);
    CHECK(!acorn_debug_armed(&d));
    /* Conditions as long as a BASIC step makes are accepted, longer ones are not. */
    {
        char longcond[ACORN_DEBUG_MAX_COND + 400] = "";
        int id;

        for (int i = 0; i < 3; i++)
        {
            strcat(longcond, "@04==0x0A&&@05>0x7B&&(S!=0xFF||@1FC==0x0E)||");
        }
        strcat(longcond, "@25<2");
        CHECK(strlen(longcond) > 64);
        id = acorn_debug_bp_add(&d, 0, -1, longcond, 0, 0);
        CHECK(id > 0);
        acorn_debug_clear(&d);
        for (int i = 0; i < 5; i++)
        {
            strcat(longcond, "@04==0x0A&&@05>0x7B&&(S!=0xFF||@1FC==0x0E)||");
        }
        CHECK(strlen(longcond) >= ACORN_DEBUG_MAX_COND);
        CHECK(acorn_debug_bp_add(&d, 0, -1, longcond, 0, 0) == ACORN_DEBUG_E_EXPR);
    }
    /* Ignore count: the first two hits do not stop but are counted. */
    c = ctx();
    a = acorn_debug_bp_add(&d, 0x2000, -1, NULL, 0, 2);
    CHECK(acorn_debug_exec_hit(&d, &c) == 0);
    CHECK(acorn_debug_exec_hit(&d, &c) == 0);
    CHECK(acorn_debug_exec_hit(&d, &c) == a);
    CHECK(acorn_debug_bp_at(&d, 0)->hits == 3);
    /* A condition that is false does not use up the ignore count. */
    acorn_debug_clear(&d);
    a = acorn_debug_bp_add(&d, 0x2000, -1, "X == 9", 0, 1);
    CHECK(acorn_debug_exec_hit(&d, &c) == 0);
    CHECK(acorn_debug_bp_at(&d, 0)->ignore == 1);
    /* A temporary breakpoint goes with its first stop. */
    acorn_debug_clear(&d);
    a = acorn_debug_bp_add(&d, 0x2000, -1, NULL, 1, 0);
    CHECK(acorn_debug_exec_hit(&d, &c) == a);
    CHECK(!acorn_debug_armed(&d));
    CHECK(acorn_debug_exec_hit(&d, &c) == 0);
    /* A bank only matters for the paged ROM window. */
    a = acorn_debug_bp_add(&d, 0x9000, 3, NULL, 0, 0);
    c.pc = 0x9000;
    CHECK(acorn_debug_exec_hit(&d, &c) == 0);
    c.rom_slot = 3;
    CHECK(acorn_debug_exec_hit(&d, &c) == a);
    b = acorn_debug_bp_add(&d, 0x2000, 3, NULL, 0, 0);
    c.pc = 0x2000;
    c.rom_slot = 5;
    CHECK(acorn_debug_exec_hit(&d, &c) == b);
    /* Run requests arm the loop without any entry. */
    acorn_debug_clear(&d);
    acorn_debug_set_run_requests(&d, 1);
    CHECK(acorn_debug_armed(&d));
    acorn_debug_set_run_requests(&d, 0);
    CHECK(!acorn_debug_armed(&d));
}

static void test_watch(void)
{
    acorn_debug_t d;
    acorn_debug_ctx_t c = ctx();
    acorn_watch_hit_t hits[8];
    int w;
    int r;

    acorn_debug_init(&d);
    CHECK(acorn_debug_watch_add(&d, 0x70, 0, ACORN_WATCH_WRITE, 0, -1, 0) ==
          ACORN_DEBUG_E_ARG);
    CHECK(acorn_debug_watch_add(&d, 0xFFFF, 2, ACORN_WATCH_WRITE, 0, -1, 0) ==
          ACORN_DEBUG_E_ARG);
    CHECK(acorn_debug_watch_add(&d, 0x70, 1, 0, 0, -1, 0) == ACORN_DEBUG_E_ARG);
    CHECK(acorn_debug_watch_add(&d, 0x70, 1, 4, 0, -1, 0) == ACORN_DEBUG_E_ARG);
    w = acorn_debug_watch_add(&d, 0x70, 2, ACORN_WATCH_WRITE, 0, -1, 0);
    r = acorn_debug_watch_add(&d, 0x80, 1, ACORN_WATCH_READ, 0, -1, 0);
    CHECK(w > 0 && r > w);
    CHECK(acorn_debug_armed(&d));
    CHECK(acorn_debug_write_maybe(&d, 0x70) && acorn_debug_write_maybe(&d, 0x71));
    CHECK(!acorn_debug_write_maybe(&d, 0x72));
    CHECK(!acorn_debug_read_maybe(&d, 0x70));
    CHECK(acorn_debug_read_maybe(&d, 0x80));
    CHECK(acorn_debug_watch_hit(&d, &c, 0x71, 1, 0xAB) == w);
    CHECK(acorn_debug_watch_hit(&d, &c, 0x71, 0, 0xAB) == 0);
    CHECK(acorn_debug_watch_hit(&d, &c, 0x80, 0, 0x01) == r);
    CHECK(acorn_debug_watch_hit(&d, &c, 0x80, 1, 0x01) == 0);
    CHECK(acorn_debug_watch_hit(&d, &c, 0x72, 1, 0x01) == 0);
    CHECK(acorn_debug_watch_recent(&d, hits, 8) == 2);
    CHECK(hits[0].id == w && hits[0].addr == 0x71 && hits[0].pc == 0x2000 &&
          hits[0].value == 0xAB && hits[0].write == 1);
    CHECK(hits[1].id == r && hits[1].write == 0);
    CHECK(acorn_debug_watch_at(&d, 0)->hits == 1);
    CHECK(acorn_debug_watch_at(&d, 2) == NULL);
    /* The ring keeps the last eight, oldest first. */
    for (int i = 0; i < 12; i++)
    {
        acorn_debug_watch_hit(&d, &c, 0x70, 1, (uint8_t)i);
    }
    CHECK(acorn_debug_watch_recent(&d, hits, 8) == 8);
    CHECK(hits[0].value == 4 && hits[7].value == 11);
    CHECK(acorn_debug_watch_recent(&d, hits, 3) == 3);
    /* ROM-only watches ignore code below &8000; bank watches the slot. */
    acorn_debug_clear(&d);
    w = acorn_debug_watch_add(&d, 0x70, 1, ACORN_WATCH_WRITE, 1, -1, 0);
    CHECK(acorn_debug_watch_hit(&d, &c, 0x70, 1, 1) == 0);
    c.pc = 0x8123;
    CHECK(acorn_debug_watch_hit(&d, &c, 0x70, 1, 1) == w);
    acorn_debug_clear(&d);
    w = acorn_debug_watch_add(&d, 0x70, 1, ACORN_WATCH_WRITE, 0, 2, 0);
    CHECK(acorn_debug_watch_hit(&d, &c, 0x70, 1, 1) == 0);
    c.rom_slot = 2;
    CHECK(acorn_debug_watch_hit(&d, &c, 0x70, 1, 1) == w);
    /* An ignore count skips hits but they still count. */
    acorn_debug_clear(&d);
    w = acorn_debug_watch_add(&d, 0x70, 1, ACORN_WATCH_READ | ACORN_WATCH_WRITE,
                              0, -1, 1);
    CHECK(acorn_debug_watch_hit(&d, &c, 0x70, 0, 1) == 0);
    CHECK(acorn_debug_watch_hit(&d, &c, 0x70, 1, 1) == w);
    CHECK(acorn_debug_watch_at(&d, 0)->hits == 2);
    /* Delete and enable work on watches through the shared id space. */
    CHECK(acorn_debug_enable(&d, w, 0) == 0);
    CHECK(!acorn_debug_armed(&d));
    CHECK(acorn_debug_enable(&d, w, 1) == 0);
    CHECK(acorn_debug_delete(&d, w) == 0);
    CHECK(!acorn_debug_read_maybe(&d, 0x70));
    /* Tables fill up. */
    for (int i = 0; i < ACORN_DEBUG_MAX_WATCHPOINTS; i++)
    {
        CHECK(acorn_debug_watch_add(&d, (uint16_t)i, 1, ACORN_WATCH_READ, 0, -1,
                                    0) > 0);
    }
    CHECK(acorn_debug_watch_add(&d, 0, 1, ACORN_WATCH_READ, 0, -1, 0) ==
          ACORN_DEBUG_E_FULL);
    for (int i = 0; i < ACORN_DEBUG_MAX_BREAKPOINTS; i++)
    {
        CHECK(acorn_debug_bp_add(&d, (uint16_t)i, -1, NULL, 0, 0) > 0);
    }
    CHECK(acorn_debug_bp_add(&d, 0, -1, NULL, 0, 0) == ACORN_DEBUG_E_FULL);
}

static void test_watch_cond(void)
{
    acorn_debug_t d;
    acorn_debug_ctx_t c = ctx();
    acorn_expr_t e;
    int w;

    acorn_debug_init(&d);
    CHECK(acorn_expr_parse("V==6", &e) == 0);
    CHECK(acorn_expr_parse("ADDR >= 70 && v != 0", &e) == 0);
    CHECK(acorn_expr_parse("AD", &e) != 0);
    CHECK(acorn_debug_watch_add_cond(&d, 0x70, 1, ACORN_WATCH_WRITE, 0, -1, 0,
                                     "V==") == ACORN_DEBUG_E_EXPR);
    w = acorn_debug_watch_add_cond(&d, 0x70, 1, ACORN_WATCH_WRITE, 0, -1, 0,
                                   "V==6");
    CHECK(w > 0);
    CHECK(strcmp(acorn_debug_watch_at(&d, 0)->cond, "V==6") == 0);
    /* A false condition is not a hit: it neither counts nor stops. */
    CHECK(acorn_debug_watch_hit(&d, &c, 0x70, 1, 5) == 0);
    CHECK(acorn_debug_watch_at(&d, 0)->hits == 0);
    CHECK(acorn_debug_watch_hit(&d, &c, 0x70, 1, 6) == w);
    CHECK(acorn_debug_watch_at(&d, 0)->hits == 1);
    acorn_debug_clear(&d);
    /* ADDR and the write flag are judged per access; an ignore count only
     * counts the accesses the condition passes. */
    w = acorn_debug_watch_add_cond(&d, 0x70, 4, ACORN_WATCH_READ | ACORN_WATCH_WRITE,
                                   0, -1, 1, "ADDR==72");
    CHECK(acorn_debug_watch_hit(&d, &c, 0x71, 1, 0) == 0);
    CHECK(acorn_debug_watch_hit(&d, &c, 0x72, 1, 0) == 0);
    CHECK(acorn_debug_watch_hit(&d, &c, 0x72, 0, 0) == w);
    CHECK(acorn_debug_watch_at(&d, 0)->hits == 2);
    /* V and ADDR read 0 in a breakpoint, whatever the context holds. */
    acorn_debug_clear(&d);
    c.addr = 0x1234;
    c.value = 9;
    w = acorn_debug_bp_add(&d, 0x2000, -1, "V==0 && ADDR==0", 0, 0);
    CHECK(acorn_debug_exec_hit(&d, &c) == w);
}

int main(void)
{
    test_expr();
    test_bp();
    test_watch();
    test_watch_cond();
    if (failures != 0)
    {
        printf("%d failure(s)\n", failures);
        return 1;
    }
    printf("acorn debug tables: all tests passed\n");
    return 0;
}
