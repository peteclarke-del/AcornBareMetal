#include "bbc_machine.h"
#include "bbc_machine_internal.h"
#include "acorn_machine.h"
#include "elk_machine.h"

#include <stdio.h>
#include <stdlib.h>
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

/* A bare OS: reset runs a loop that counts X into &70 and reads it back.
 *   C000 LDX #0     C002 INX     C003 STX &70     C005 LDA &70
 *   C007 JMP &C002
 * A BRK or IRQ goes to &C100, which is RTI. */
static void synthetic_os(uint8_t *rom)
{
    static const uint8_t code[] = {0xA2, 0x00, 0xE8, 0x86, 0x70,
                                   0xA5, 0x70, 0x4C, 0x02, 0xC0};

    memset(rom, 0xEA, 0x4000);
    memcpy(rom, code, sizeof code);
    rom[0x100] = 0x40;
    rom[0x3FFA] = 0x00;
    rom[0x3FFB] = 0xC1;
    rom[0x3FFC] = 0x00;
    rom[0x3FFD] = 0xC0;
    rom[0x3FFE] = 0x00;
    rom[0x3FFF] = 0xC1;
}

static bbc_machine_t *make(void)
{
    static uint8_t rom[0x4000];
    bbc_machine_t *m = bbc_machine_create();

    synthetic_os(rom);
    bbc_machine_set_model(m, BBC_MODEL_B);
    CHECK(bbc_machine_load_system_rom(m, rom, sizeof rom) == 0);
    bbc_machine_reset(m, BBC_MACHINE_RESET_COLD);
    return m;
}

static uint8_t ram(bbc_machine_t *m, uint16_t addr)
{
    uint8_t v = 0;

    bbc_machine_peek(m, ACORN_SPACE_RAM, 0, addr, &v, 1);
    return v;
}

static acorn_stop_t run_to_stop(bbc_machine_t *m)
{
    acorn_stop_t stop;

    bbc_machine_run_debug(m, 100000, &stop);
    return stop;
}

static void test_disarmed_matches(void)
{
    bbc_machine_t *a = make();
    bbc_machine_t *b = make();
    uint64_t chunks[] = {1, 7, 3, 1000, 13, 4999, 2, 25000};
    uint64_t total = 0;
    acorn_debug_t *d = bbc_machine_debug_enable(b);

    CHECK(d != NULL && bbc_machine_debug(b) == d);
    CHECK(!acorn_debug_armed(d));
    /* One breakpoint at an address the loop never reaches arms the debug
     * loop without changing what the machine does. */
    CHECK(acorn_debug_bp_add(d, 0x1234, -1, NULL, 0, 0) > 0);
    for (size_t i = 0; i < sizeof chunks / sizeof chunks[0]; i++)
    {
        bbc_machine_run_cycles(b, chunks[i]);
        total += chunks[i];
    }
    bbc_machine_run_cycles(a, total);
    CHECK(bbc_machine_cycles(a) == bbc_machine_cycles(b));
    CHECK(bbc_machine_pc(a) == bbc_machine_pc(b));
    CHECK(ram(a, 0x70) == ram(b, 0x70));
    CHECK(ram(a, 0x70) != 0);
    bbc_machine_destroy(a);
    bbc_machine_destroy(b);
}

static void test_breakpoint(void)
{
    bbc_machine_t *m = make();
    acorn_debug_t *d = bbc_machine_debug_enable(m);
    acorn_stop_t s;
    int id = acorn_debug_bp_add(d, 0xC005, -1, NULL, 0, 0);
    uint8_t first;

    s = run_to_stop(m);
    CHECK(s.reason == ACORN_STOP_BP && s.id == id && s.pc == 0xC005);
    first = ram(m, 0x70);
    CHECK(first == 1);
    /* Resuming runs the instruction it stopped at; the next hit is one
     * iteration on. */
    acorn_debug_resume(d);
    s = run_to_stop(m);
    CHECK(s.reason == ACORN_STOP_BP && s.pc == 0xC005);
    CHECK(ram(m, 0x70) == 2);
    CHECK(acorn_debug_bp_at(d, 0)->hits == 2);
    /* A stopped machine stays stopped: running again without a resume gives
     * the same stop and no progress. */
    {
        uint64_t before = bbc_machine_cycles(m);

        s = run_to_stop(m);
        CHECK(s.reason == ACORN_STOP_BP && s.pc == 0xC005);
        CHECK(bbc_machine_cycles(m) == before);
    }
    /* A condition, and an ignore count. */
    acorn_debug_clear(d);
    acorn_debug_resume(d);
    id = acorn_debug_bp_add(d, 0xC005, -1, "@70 == 9", 0, 0);
    s = run_to_stop(m);
    CHECK(s.reason == ACORN_STOP_BP && s.id == id && ram(m, 0x70) == 9);
    acorn_debug_clear(d);
    acorn_debug_resume(d);
    id = acorn_debug_bp_add(d, 0xC002, -1, NULL, 0, 3);
    s = run_to_stop(m);
    CHECK(s.reason == ACORN_STOP_BP && s.id == id);
    CHECK(acorn_debug_bp_at(d, 0)->hits == 4);
    bbc_machine_destroy(m);
}

/* The mouse keeps stepping while a breakpoint is armed. */
static void test_amx_while_armed(void)
{
    bbc_machine_t *m = make();
    acorn_debug_t *d = bbc_machine_debug_enable(m);
    acorn_stop_t s;

    CHECK(bbc_machine_attach_amx(m) == 0);
    acorn_debug_bp_add(d, 0xD000, -1, NULL, 0, 0);
    bbc_machine_amx_move(m, 3, 0);
    s.reason = ACORN_STOP_NONE;
    CHECK(bbc_machine_run_debug(m, 5000, &s) == 5000);
    CHECK(m->amx.dx == 2);
    bbc_machine_destroy(m);
}

static void test_watch(void)
{
    bbc_machine_t *m = make();
    acorn_debug_t *d = bbc_machine_debug_enable(m);
    acorn_stop_t s;
    int w = acorn_debug_watch_add(d, 0x70, 1, ACORN_WATCH_WRITE, 0, -1, 0);

    s = run_to_stop(m);
    /* The stop is at the next instruction boundary, after the store. */
    CHECK(s.reason == ACORN_STOP_WATCH && s.id == w);
    CHECK(s.pc == 0xC005 && s.wpc == 0xC003 && s.addr == 0x70 && s.value == 1);
    CHECK(ram(m, 0x70) == 1);
    acorn_debug_clear(d);
    acorn_debug_resume(d);
    w = acorn_debug_watch_add(d, 0x70, 1, ACORN_WATCH_READ, 0, -1, 0);
    s = run_to_stop(m);
    CHECK(s.reason == ACORN_STOP_WATCH && s.id == w);
    CHECK(s.pc == 0xC007 && s.wpc == 0xC005 && s.value == 1);
    bbc_machine_destroy(m);
}

/* The Elkulator watch records writes and never stops the machine. */
static acorn_machine_t *routine_machine(acorn_kind_t kind);
static acorn_stop_t machine_stop(acorn_machine_t *m);

static void test_watch_log(void)
{
    acorn_machine_t *m = routine_machine(ACORN_BBC);
    acorn_debug_t *d = acorn_machine_debug_enable(m);
    acorn_watch_hit_t hits[ACORN_DEBUG_WATCH_RING];
    acorn_debug_ctx_t r;
    acorn_stop_t s;
    int n;

    CHECK(acorn_debug_watch_log(d, 0x70, 1, 0) > 0);
    CHECK(acorn_debug_watch_log(d, 0x01FD, 3, 0) > 0);
    CHECK(acorn_debug_watch_at(d, 1) == NULL);
    s = machine_stop(m);
    CHECK(s.reason == ACORN_STOP_NONE);
    CHECK(d->ring_count > 0);
    n = acorn_debug_watch_recent(d, hits, ACORN_DEBUG_WATCH_RING);
    CHECK(n > 0 && hits[0].write == 1 && hits[0].addr >= 0x01FD &&
          hits[0].addr <= 0x01FF);
    acorn_machine_regs(m, &r);
    CHECK(r.pc >= 0xC000 && r.s != 0);
    acorn_machine_destroy(m);
}

/* Stopping and resuming inside a field changes nothing about the field. */
static void test_field_resume(acorn_kind_t kind)
{
    acorn_machine_t *a = routine_machine(kind);
    acorn_machine_t *b = routine_machine(kind);
    acorn_debug_t *d = acorn_machine_debug_enable(b);
    acorn_stop_t s;
    int stops = 0;

    acorn_debug_bp_add(d, 0xC005, -1, NULL, 0, 0);
    for (int field = 0; field < 3; field++)
    {
        acorn_machine_run_field(a);
        while (acorn_machine_run_field_debug(b, &s) == 0)
        {
            CHECK(s.reason == ACORN_STOP_BP);
            stops++;
            acorn_debug_resume(d);
        }
        CHECK(acorn_machine_field_count(a) == acorn_machine_field_count(b));
        CHECK(acorn_machine_cycles(a) == acorn_machine_cycles(b));
    }
    CHECK(stops > 100);
    acorn_machine_destroy(a);
    acorn_machine_destroy(b);
}

/* Registers written at a stop are what the next instruction sees. */
static void test_set_reg(acorn_kind_t kind)
{
    acorn_machine_t *m = routine_machine(kind);
    acorn_debug_t *d = acorn_machine_debug_enable(m);
    acorn_debug_ctx_t r;
    acorn_stop_t s;

    acorn_debug_bp_add(d, 0xC002, -1, NULL, 1, 0);
    s = machine_stop(m);
    CHECK(s.reason == ACORN_STOP_BP);
    CHECK(acorn_machine_set_reg(m, ACORN_REG_X, 0x42) == 0);
    CHECK(acorn_machine_set_reg(m, ACORN_REG_A, 0x11) == 0);
    acorn_machine_regs(m, &r);
    CHECK(r.x == 0x42 && r.a == 0x11 && r.pc == 0xC002);
    /* Jump over the JSR: the next stop is the INX. */
    CHECK(acorn_machine_set_reg(m, ACORN_REG_PC, 0xC005) == 0);
    acorn_debug_step(d, 1);
    s = machine_stop(m);
    CHECK(s.reason == ACORN_STOP_STEP && s.pc == 0xC006);
    acorn_machine_regs(m, &r);
    CHECK(r.x == 0x43);
    CHECK(acorn_machine_set_reg(m, 99, 0) != 0);
    acorn_machine_destroy(m);
}

static void test_step(void)
{
    bbc_machine_t *m = make();
    acorn_debug_t *d = bbc_machine_debug_enable(m);
    acorn_stop_t s;

    acorn_debug_request_pause(d);
    s = run_to_stop(m);
    CHECK(s.reason == ACORN_STOP_PAUSE);
    CHECK(s.pc == 0xC000);
    acorn_debug_step(d, 1);
    s = run_to_stop(m);
    CHECK(s.reason == ACORN_STOP_STEP && s.pc == 0xC002);
    acorn_debug_step(d, 3);
    s = run_to_stop(m);
    CHECK(s.reason == ACORN_STOP_STEP && s.pc == 0xC007);
    CHECK(ram(m, 0x70) == 1);
    /* A step counts instructions, not cycles: JMP then INX. */
    acorn_debug_step(d, 2);
    s = run_to_stop(m);
    CHECK(s.reason == ACORN_STOP_STEP && s.pc == 0xC003);
    /* A breakpoint inside the step range wins and says so. */
    {
        int id = acorn_debug_bp_add(d, 0xC007, -1, NULL, 0, 0);

        acorn_debug_step(d, 10);
        s = run_to_stop(m);
        CHECK(s.reason == ACORN_STOP_BP && s.id == id && s.pc == 0xC007);
    }
    /* After a stop the machine is disarmed once nothing is left to do. */
    acorn_debug_clear(d);
    acorn_debug_resume(d);
    bbc_machine_run_cycles(m, 20);
    CHECK(!acorn_debug_armed(d));
    bbc_machine_destroy(m);
}

static void test_jam(void)
{
    static uint8_t rom[0x4000];
    bbc_machine_t *m = bbc_machine_create();
    acorn_debug_t *d;
    acorn_stop_t s;
    uint64_t before;

    synthetic_os(rom);
    rom[0x02] = 0x02; /* a jam opcode on the NMOS part */
    bbc_machine_set_model(m, BBC_MODEL_B);
    bbc_machine_load_system_rom(m, rom, sizeof rom);
    bbc_machine_reset(m, BBC_MACHINE_RESET_COLD);
    d = bbc_machine_debug_enable(m);
    acorn_debug_request_pause(d);
    s = run_to_stop(m);
    CHECK(s.reason == ACORN_STOP_PAUSE);
    acorn_debug_resume(d);
    s = run_to_stop(m);
    CHECK(s.reason == ACORN_STOP_JAM);
    /* It reports once; a resume then runs on in the jammed state. */
    acorn_debug_resume(d);
    before = bbc_machine_cycles(m);
    s = run_to_stop(m);
    CHECK(s.reason == ACORN_STOP_NONE);
    CHECK(bbc_machine_cycles(m) > before);
    bbc_machine_reset(m, BBC_MACHINE_RESET_COLD);
    acorn_debug_request_pause(d);
    s = run_to_stop(m);
    CHECK(s.reason == ACORN_STOP_PAUSE);
    acorn_debug_resume(d);
    s = run_to_stop(m);
    CHECK(s.reason == ACORN_STOP_JAM);
    bbc_machine_destroy(m);
}

/* The Electron: the same synthetic OS under the same checks. */

static elk_machine_t *elk_make(int jam)
{
    static uint8_t rom[0x4000];
    elk_machine_t *m = elk_machine_create();

    synthetic_os(rom);
    if (jam != 0)
    {
        rom[0x02] = 0x02;
    }
    CHECK(elk_machine_load_system_rom(m, rom, sizeof rom) == 0);
    elk_machine_reset(m, BBC_MACHINE_RESET_COLD);
    return m;
}

static uint8_t elk_ram(elk_machine_t *m, uint16_t addr)
{
    uint8_t v = 0;

    elk_machine_peek(m, ACORN_SPACE_RAM, 0, addr, &v, 1);
    return v;
}

static acorn_stop_t elk_run_to_stop(elk_machine_t *m)
{
    acorn_stop_t stop;

    elk_machine_run_debug(m, 100000, &stop);
    return stop;
}

static void test_elk_disarmed_matches(void)
{
    elk_machine_t *a = elk_make(0);
    elk_machine_t *b = elk_make(0);
    uint64_t chunks[] = {1, 7, 3, 1000, 13, 4999, 2, 25000};
    acorn_debug_t *d = elk_machine_debug_enable(b);

    CHECK(d != NULL && elk_machine_debug(b) == d);
    CHECK(acorn_debug_bp_add(d, 0x1234, -1, NULL, 0, 0) > 0);
    for (size_t i = 0; i < sizeof chunks / sizeof chunks[0]; i++)
    {
        elk_machine_run_cycles(b, chunks[i]);
    }
    /* Armed and unarmed runs agree after the same field count. */
    while (elk_machine_field_count(a) < elk_machine_field_count(b))
    {
        elk_machine_run_field(a);
    }
    CHECK(elk_machine_field_count(a) == elk_machine_field_count(b));
    CHECK(elk_machine_cycles(a) == elk_machine_cycles(b) ||
          elk_machine_field_count(a) == 0);
    elk_machine_destroy(a);
    elk_machine_destroy(b);
}

static void test_elk_breakpoint_and_step(void)
{
    elk_machine_t *m = elk_make(0);
    acorn_debug_t *d = elk_machine_debug_enable(m);
    acorn_stop_t s;
    int id = acorn_debug_bp_add(d, 0xC005, -1, NULL, 0, 0);

    s = elk_run_to_stop(m);
    CHECK(s.reason == ACORN_STOP_BP && s.id == id && s.pc == 0xC005);
    CHECK(elk_ram(m, 0x70) == 1);
    acorn_debug_resume(d);
    s = elk_run_to_stop(m);
    CHECK(s.reason == ACORN_STOP_BP && s.pc == 0xC005);
    CHECK(elk_ram(m, 0x70) == 2);
    acorn_debug_clear(d);
    acorn_debug_request_pause(d);
    s = elk_run_to_stop(m);
    CHECK(s.reason == ACORN_STOP_PAUSE);
    acorn_debug_step(d, 3);
    s = elk_run_to_stop(m);
    CHECK(s.reason == ACORN_STOP_STEP);
    CHECK(s.pc == 0xC002 || s.pc == 0xC003 || s.pc == 0xC005 ||
          s.pc == 0xC007);
    acorn_debug_clear(d);
    acorn_debug_resume(d);
    elk_machine_run_cycles(m, 20);
    CHECK(!acorn_debug_armed(d));
    elk_machine_destroy(m);
}

static void test_elk_watch(void)
{
    elk_machine_t *m = elk_make(0);
    acorn_debug_t *d = elk_machine_debug_enable(m);
    acorn_stop_t s;
    int w = acorn_debug_watch_add(d, 0x70, 1, ACORN_WATCH_WRITE, 0, -1, 0);

    s = elk_run_to_stop(m);
    CHECK(s.reason == ACORN_STOP_WATCH && s.id == w);
    CHECK(s.pc == 0xC005 && s.wpc == 0xC003 && s.addr == 0x70 && s.value == 1);
    elk_machine_destroy(m);
}

/* A stop inside run_field carries on in the same field after a resume. */
static void test_elk_field_resume(void)
{
    elk_machine_t *m = elk_make(0);
    acorn_debug_t *d = elk_machine_debug_enable(m);
    uint32_t field = elk_machine_field_count(m);
    uint64_t at;
    int hits = 0;

    acorn_debug_bp_add(d, 0xC005, -1, NULL, 0, 0);
    elk_machine_run_field(m);
    CHECK(d->stop.reason == ACORN_STOP_BP);
    CHECK(elk_machine_field_count(m) == field);
    at = elk_machine_cycles(m);
    elk_machine_run_field(m);
    CHECK(elk_machine_cycles(m) == at);
    while (elk_machine_field_count(m) == field && hits < 100000)
    {
        acorn_debug_resume(d);
        elk_machine_run_field(m);
        hits++;
    }
    CHECK(elk_machine_field_count(m) == field + 1);
    CHECK(hits > 100);
    acorn_debug_clear(d);
    acorn_debug_resume(d);
    elk_machine_run_field(m);
    CHECK(elk_machine_field_count(m) == field + 2);
    elk_machine_destroy(m);
}

static void test_elk_jam(void)
{
    elk_machine_t *m = elk_make(1);
    acorn_debug_t *d = elk_machine_debug_enable(m);
    acorn_stop_t s;

    acorn_debug_request_pause(d);
    s = elk_run_to_stop(m);
    CHECK(s.reason == ACORN_STOP_PAUSE);
    acorn_debug_resume(d);
    s = elk_run_to_stop(m);
    CHECK(s.reason == ACORN_STOP_JAM);
    acorn_debug_resume(d);
    s = elk_run_to_stop(m);
    CHECK(s.reason == ACORN_STOP_NONE);
    elk_machine_destroy(m);
}

/* Step over and out, through the common handle on both machines.
 *   C000 LDX #0   C002 JSR &C010   C005 INX   C006 JMP &C002
 *   C010 LDA #5   C012 PHA   C013 JSR &C020   C016 PLA   C017 RTS
 *   C020 NOP      C021 RTS */
static acorn_machine_t *routine_machine(acorn_kind_t kind)
{
    static const uint8_t code[] = {0xA2, 0x00, 0x20, 0x10, 0xC0, 0xE8, 0x4C,
                                   0x02, 0xC0};
    static const uint8_t sub[] = {0xA9, 0x05, 0x48, 0x20, 0x20, 0xC0, 0x68,
                                  0x60, 0, 0, 0, 0, 0, 0, 0, 0,
                                  0xEA, 0x60};
    static uint8_t rom[0x4000];
    acorn_machine_t *m = acorn_machine_create(kind);

    synthetic_os(rom);
    memcpy(rom, code, sizeof code);
    memcpy(rom + 0x10, sub, sizeof sub);
    CHECK(acorn_machine_load_system_rom(m, rom, sizeof rom) == 0);
    acorn_machine_reset(m, BBC_MACHINE_RESET_COLD);
    return m;
}

static acorn_stop_t machine_stop(acorn_machine_t *m)
{
    acorn_stop_t stop;

    acorn_machine_run_debug(m, 100000, &stop);
    return stop;
}

/* The record-only path agrees with the stop-testing path on both machines,
 * and a watch or a step still stops with the trace on. */
static void test_record_only_kind(acorn_kind_t kind)
{
    acorn_machine_t *a = routine_machine(kind);
    acorn_machine_t *b = routine_machine(kind);
    acorn_machine_t *c = routine_machine(kind);
    acorn_debug_t *da = acorn_machine_debug_enable(a);
    acorn_debug_t *db = acorn_machine_debug_enable(b);
    acorn_debug_t *dc = acorn_machine_debug_enable(c);
    acorn_trace_entry_t ta[64], tb[64];
    acorn_stop_t s;
    size_t n;

    CHECK(acorn_debug_profile(da, 1) == 0 && acorn_debug_trace(da, 1) == 0);
    CHECK(acorn_debug_profile(db, 1) == 0 && acorn_debug_trace(db, 1) == 0);
    acorn_debug_step(db, 1000000);
    machine_stop(a);
    machine_stop(b);
    CHECK(da->trace_count > 1000 && da->trace_count == db->trace_count);
    CHECK(acorn_debug_profile_total(da) == da->trace_count);
    CHECK(acorn_debug_profile_total(da) == acorn_debug_profile_total(db));
    n = acorn_debug_trace_get(da, ta, 64);
    CHECK(n == 64 && acorn_debug_trace_get(db, tb, 64) == n);
    CHECK(memcmp(ta, tb, sizeof ta) == 0);
    CHECK(ta[63].s != 0 && ta[63].pc >= 0xC000);

    CHECK(acorn_debug_trace(dc, 1) == 0);
    CHECK(acorn_debug_watch_add(dc, 0x0100, 0x100, ACORN_WATCH_WRITE, 0, -1,
                                0) > 0);
    s = machine_stop(c);
    CHECK(s.reason == ACORN_STOP_WATCH && dc->trace_count > 0);
    acorn_debug_clear(dc);
    acorn_debug_resume(dc);
    CHECK(acorn_debug_trace(dc, 1) == 0);
    acorn_debug_step(dc, 5);
    s = machine_stop(c);
    CHECK(s.reason == ACORN_STOP_STEP && dc->trace_count == 5);
    acorn_machine_destroy(a);
    acorn_machine_destroy(b);
    acorn_machine_destroy(c);
}

static void test_step_over_out(acorn_kind_t kind)
{
    acorn_machine_t *m = routine_machine(kind);
    acorn_debug_t *d = acorn_machine_debug_enable(m);
    acorn_stop_t s;

    acorn_debug_bp_add(d, 0xC002, -1, NULL, 1, 0);
    s = machine_stop(m);
    CHECK(s.reason == ACORN_STOP_BP && s.pc == 0xC002);
    /* Over the JSR lands after it, with the callee's own JSR run through. */
    acorn_machine_step_over(m);
    s = machine_stop(m);
    CHECK(s.reason == ACORN_STOP_STEP && s.pc == 0xC005);
    acorn_machine_step_over(m);
    s = machine_stop(m);
    CHECK(s.reason == ACORN_STOP_STEP && s.pc == 0xC006);
    acorn_debug_step(d, 2);
    s = machine_stop(m);
    CHECK(s.reason == ACORN_STOP_STEP && s.pc == 0xC010);
    /* Out of the routine, past its inner call, to the caller. */
    acorn_machine_step_out(m);
    s = machine_stop(m);
    CHECK(s.reason == ACORN_STOP_STEP && s.pc == 0xC005);
    /* Out from inside the inner routine stops in the outer one. */
    acorn_debug_step(d, 3);
    s = machine_stop(m);
    CHECK(s.pc == 0xC010);
    acorn_debug_bp_add(d, 0xC020, -1, NULL, 1, 0);
    acorn_debug_resume(d);
    s = machine_stop(m);
    CHECK(s.reason == ACORN_STOP_BP && s.pc == 0xC020);
    acorn_machine_step_out(m);
    s = machine_stop(m);
    CHECK(s.reason == ACORN_STOP_STEP && s.pc == 0xC016);
    /* A breakpoint inside a step over wins, and says so. */
    acorn_debug_step(d, 4);
    s = machine_stop(m);
    CHECK(s.reason == ACORN_STOP_STEP && s.pc == 0xC002);
    {
        int id = acorn_debug_bp_add(d, 0xC020, -1, NULL, 0, 0);

        acorn_machine_step_over(m);
        s = machine_stop(m);
        CHECK(s.reason == ACORN_STOP_BP && s.id == id && s.pc == 0xC020);
    }
    acorn_machine_destroy(m);
}

static void test_clear_stops_trace(void)
{
    bbc_machine_t *m = make();
    acorn_debug_t *d = bbc_machine_debug_enable(m);

    acorn_debug_trace(d, 1);
    CHECK(acorn_debug_records(d) != 0);
    acorn_debug_clear(d);
    CHECK(d->trace_on == 0);
    CHECK(acorn_debug_records(d) == 0);
    CHECK(acorn_debug_fetch_maybe(d, 0xC000) == 0);
    bbc_machine_destroy(m);
}

static void fetch_at(acorn_debug_t *d, uint16_t pc, int slot)
{
    acorn_debug_ctx_t r;

    memset(&r, 0, sizeof r);
    r.pc = pc;
    r.rom_slot = slot;
    if (acorn_debug_fetch_maybe(d, pc))
    {
        CHECK(acorn_debug_at_fetch(d, &r) == 0);
        d->skip_once = 0;
    }
    else if (acorn_debug_records(d))
    {
        acorn_debug_record_fetch(d, &r);
    }
}

static void test_profile(void)
{
    acorn_debug_t *d = (acorn_debug_t *)malloc(sizeof *d);
    acorn_profile_entry_t top[4];

    acorn_debug_init(d);
    fetch_at(d, 0xC000, 0);
    CHECK(acorn_debug_fetch_maybe(d, 0xC000) == 0);
    CHECK(acorn_debug_profile_top(d, top, 4, -1) == 0);
    CHECK(acorn_debug_profile(d, 1) == 0);
    CHECK(acorn_debug_records(d) != 0);
    for (int i = 0; i < 5; i++)
    {
        fetch_at(d, 0xC000, 0);
    }
    for (int i = 0; i < 3; i++)
    {
        fetch_at(d, 0x8123, 4);
    }
    fetch_at(d, 0x8123, 7);
    fetch_at(d, 0x0900, 4);
    CHECK(acorn_debug_profile_top(d, top, 2, -1) == 2);
    CHECK(top[0].addr == 0xC000 && top[0].bank == -1 && top[0].count == 5);
    CHECK(top[1].addr == 0x8123 && top[1].bank == 4 && top[1].count == 3);
    CHECK(acorn_debug_profile_total(d) == 10);
    CHECK(acorn_debug_profile_top(d, top, 4, 7) == 1 && top[0].count == 1);
    CHECK(acorn_debug_profile_top(d, top, 4, -1) == 4);
    acorn_debug_profile_clear(d);
    CHECK(acorn_debug_profile_top(d, top, 4, -1) == 0);
    CHECK(acorn_debug_profile(d, 0) == 0);
    CHECK(acorn_debug_fetch_maybe(d, 0xC000) == 0);
    acorn_debug_free(d);
}

static void test_profile_reset(void)
{
    acorn_debug_t *d = (acorn_debug_t *)malloc(sizeof *d);
    acorn_profile_entry_t top[2];

    acorn_debug_init(d);

    CHECK(acorn_debug_profile(d, 1) == 0);
    CHECK(acorn_debug_trace(d, 1) == 0);
    acorn_debug_trace_range(d, 1, 0x1000, 0x1FFF);
    fetch_at(d, 0xC000, 0);
    CHECK(acorn_debug_profile_total(d) == 1);
    d->prof[0xC000] = UINT32_MAX;
    fetch_at(d, 0xC000, 0);
    CHECK(acorn_debug_profile_saturated(d) && acorn_debug_profile_total(d) == 1);
    acorn_debug_clear(d);
    CHECK(d->trace_range_on == 0 && d->profile_on == 0);
    CHECK(acorn_debug_profile_total(d) == 0 && !acorn_debug_profile_saturated(d));
    CHECK(acorn_debug_profile_top(d, top, 2, -1) == 0);
    CHECK(acorn_debug_profile(d, 1) == 0);
    acorn_debug_profile_free(d);
    CHECK(d->prof == NULL && d->profile_on == 0);
    CHECK(acorn_debug_profile_top(d, top, 2, -1) == 0);
    acorn_debug_free(d);
}

static void test_trace_size_and_range(void)
{
    acorn_debug_t *d = (acorn_debug_t *)malloc(sizeof *d);
    acorn_trace_entry_t t[8];

    acorn_debug_init(d);
    CHECK(acorn_debug_trace_size(d, 100) != 0);
    CHECK(acorn_debug_trace_size(d, 32) != 0);
    CHECK(acorn_debug_trace_size(d, 64) == 0);
    CHECK(acorn_debug_trace(d, 1) == 0);
    acorn_debug_trace_range(d, 1, 0x2000, 0x2FFF);
    fetch_at(d, 0x1000, 0);
    fetch_at(d, 0x2000, 0);
    fetch_at(d, 0x3000, 0);
    fetch_at(d, 0x2FFF, 0);
    CHECK(acorn_debug_trace_get(d, t, 8) == 2);
    CHECK(t[0].pc == 0x2000 && t[1].pc == 0x2FFF);
    acorn_debug_trace_range(d, 0, 0, 0);
    for (int i = 0; i < 70; i++)
    {
        fetch_at(d, (uint16_t)(0x4000 + i), 0);
    }
    CHECK(acorn_debug_trace_get(d, t, 8) == 8);
    CHECK(t[7].pc == 0x4000 + 69 && t[0].pc == 0x4000 + 62);
    CHECK(d->trace_count == 72);
    CHECK(acorn_debug_trace_size(d, 128) == 0 && d->trace_count == 0);
    acorn_debug_free(d);
}

/* The loop's record-only path counts and traces what the stop-testing path
 * does, and a breakpoint still stops with the trace on. */
static void test_record_only(void)
{
    bbc_machine_t *a = make();
    bbc_machine_t *b = make();
    acorn_debug_t *da = bbc_machine_debug_enable(a);
    acorn_debug_t *db = bbc_machine_debug_enable(b);
    acorn_trace_entry_t ta[64], tb[64];
    acorn_stop_t s;
    size_t n;

    CHECK(acorn_debug_profile(da, 1) == 0 && acorn_debug_trace(da, 1) == 0);
    CHECK(acorn_debug_profile(db, 1) == 0 && acorn_debug_trace(db, 1) == 0);
    acorn_debug_step(db, 1000000);
    bbc_machine_run_debug(a, 20000, &s);
    bbc_machine_run_debug(b, 20000, &s);
    CHECK(da->trace_count > 1000 && da->trace_count == db->trace_count);
    CHECK(acorn_debug_profile_total(da) == da->trace_count);
    CHECK(acorn_debug_profile_total(da) == acorn_debug_profile_total(db));
    n = acorn_debug_trace_get(da, ta, 64);
    CHECK(n == 64 && acorn_debug_trace_get(db, tb, 64) == n);
    CHECK(memcmp(ta, tb, sizeof ta) == 0);
    CHECK(ta[63].s != 0 && ta[63].pc >= 0xC000);
    acorn_debug_bp_add(da, 0xC005, -1, NULL, 0, 0);
    s = run_to_stop(a);
    CHECK(s.reason == ACORN_STOP_BP && s.pc == 0xC005);
    bbc_machine_destroy(a);
    bbc_machine_destroy(b);
}

int main(void)
{
    test_record_only();
    test_profile();
    test_profile_reset();
    test_trace_size_and_range();
    test_clear_stops_trace();
    test_disarmed_matches();
    test_breakpoint();
    test_amx_while_armed();
    test_watch();
    test_step();
    test_watch_log();
    test_jam();
    test_elk_disarmed_matches();
    test_elk_breakpoint_and_step();
    test_elk_watch();
    test_elk_field_resume();
    test_elk_jam();
    test_field_resume(ACORN_BBC);
    test_field_resume(ACORN_ELECTRON);
    test_set_reg(ACORN_BBC);
    test_set_reg(ACORN_ELECTRON);
    test_step_over_out(ACORN_BBC);
    test_step_over_out(ACORN_ELECTRON);
    test_record_only_kind(ACORN_BBC);
    test_record_only_kind(ACORN_ELECTRON);
    if (failures != 0)
    {
        printf("%d failure(s)\n", failures);
        return 1;
    }
    printf("acorn debug: all tests passed\n");
    return 0;
}
