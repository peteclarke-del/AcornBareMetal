#include "bbc_harness.h"
#include "format.h"
#include "platform.h"
#include "trace.h"

#include <qe6502/qe6502.h>

#include <stdarg.h>
#include <stdio.h>
#include <string.h>

static const uint8_t s_klaus_functional_rom[0x10000] =
#include "6502_functional_test.hex"

static const uint8_t s_klaus_extended_rom[0x10000] =
#include "65C02_extended_opcodes_test.hex"

#define KLAUS_START_ADDRESS 0x0400u
#define KLAUS_FUNCTIONAL_SUCCESS 0x3469u
#define KLAUS_FUNCTIONAL_EXPECTED_CYCLES 30646176ull
#define KLAUS_EXTENDED_SUCCESS 0x24F1u
#define KLAUS_EXTENDED_EXPECTED_CYCLES 21986985ull
#define KLAUS_TIMEOUT_MULTIPLIER 2ull

static const uint8_t s_cpu_model = qe6502_model_65c12;

static void passf(bbc_test_context_t *ctx, const char *fmt, ...)
{
    char detail[BBC_DETAIL_MAX];
    va_list ap;

    va_start(ap, fmt);
    (void)bbc_vsnprintf(detail, sizeof(detail), fmt, ap);
    va_end(ap);
    bbc_test_pass(ctx, detail);
}

static void failf(bbc_test_context_t *ctx, const char *fmt, ...)
{
    char detail[BBC_DETAIL_MAX];
    va_list ap;

    va_start(ap, fmt);
    (void)bbc_vsnprintf(detail, sizeof(detail), fmt, ap);
    va_end(ap);
    bbc_test_fail(ctx, detail);
}

typedef int (*bbc_proof_runner_t)(bbc_test_context_t *ctx);

typedef struct {
    uint16_t pc;
    uint8_t a;
    uint8_t x;
    uint8_t y;
    uint8_t s;
    uint8_t p;
} cpu_init_t;

static uint8_t s_klaus_mem[0x10000];
static uint8_t s_cpu_mem[0x10000];

static int run_klaus_test(const uint8_t *image, uint16_t success_address,
                          uint64_t expected_cycles, uint8_t model,
                          uint64_t *cycles_out, uint64_t *elapsed_out,
                          uint16_t *final_pc_out)
{
    qe6502_t cpu;
    qe6502_tick_t tick;
    uint64_t bus_ticks = 0;
    uint64_t fetches = 0;
    uint64_t fetch_limit;
    uint64_t bus_limit;
    uint64_t start_ns;
    uint64_t stop_ns;
    int ok = 0;

    memset(s_klaus_mem, 0, sizeof(s_klaus_mem));
    memcpy(s_klaus_mem, image, sizeof(s_klaus_mem));

    cpu = qe6502_setup(model);
    (void)qe6502_restart(&cpu);
    tick = qe6502_goto(&cpu, KLAUS_START_ADDRESS);

    fetch_limit = expected_cycles * KLAUS_TIMEOUT_MULTIPLIER;
    bus_limit = expected_cycles * 8ull;
    if (fetch_limit == 0) {
        fetch_limit = 100000000ull;
    }
    if (bus_limit == 0) {
        bus_limit = 200000000ull;
    }

    start_ns = bbc_platform_current()->now_ns();
    for (;;) {
        uint8_t data;

        if (tick.address == success_address) {
            ok = 1;
            break;
        }
        if (qe6502_is_jammed(tick)) {
            break;
        }
        if (qe6502_is_write(tick)) {
            s_klaus_mem[tick.address] = tick.bus;
            data = tick.bus;
        } else {
            data = s_klaus_mem[tick.address];
        }
        tick = qe6502_tick(&cpu, data);
        bus_ticks++;
        if (qe6502_is_fetch(tick)) {
            fetches++;
        }
        if (fetches > fetch_limit || bus_ticks > bus_limit) {
            break;
        }
    }
    stop_ns = bbc_platform_current()->now_ns();

    *cycles_out = bus_ticks;
    *elapsed_out = stop_ns >= start_ns ? stop_ns - start_ns : 0;
    *final_pc_out = qe6502_get_pc(&cpu);
    return ok;
}

static uint64_t mhz_hundredths(uint64_t cycles, uint64_t elapsed_ns)
{
    if (elapsed_ns == 0) {
        return 0;
    }
    return cycles * 100000ull / elapsed_ns;
}

static void test_klaus_functional(bbc_test_context_t *ctx)
{
    uint64_t cycles = 0;
    uint64_t elapsed_ns = 0;
    uint16_t final_pc = 0;
    int ok = run_klaus_test(s_klaus_functional_rom, KLAUS_FUNCTIONAL_SUCCESS,
                            KLAUS_FUNCTIONAL_EXPECTED_CYCLES, s_cpu_model,
                            &cycles, &elapsed_ns, &final_pc);
    uint64_t mhz100 = mhz_hundredths(cycles, elapsed_ns);

    bbc_test_set_metrics(ctx, cycles, elapsed_ns);
    if (!ok) {
        failf(ctx,
              "qe6502 65C12 profile did not reach Klaus functional "
              "success at 0x%04X; final PC=0x%04X cycles=%llu",
              KLAUS_FUNCTIONAL_SUCCESS, final_pc,
              (unsigned long long)cycles);
        return;
    }
    passf(ctx,
          "qe6502 65C12 profile reached Klaus functional success at "
          "0x%04X; cycles=%llu; host throughput=%llu.%02llu MHz",
          KLAUS_FUNCTIONAL_SUCCESS, (unsigned long long)cycles,
          (unsigned long long)(mhz100 / 100ull),
          (unsigned long long)(mhz100 % 100ull));
}

static void test_klaus_extended(bbc_test_context_t *ctx)
{
    uint64_t cycles = 0;
    uint64_t elapsed_ns = 0;
    uint16_t final_pc = 0;
    int ok = run_klaus_test(s_klaus_extended_rom, KLAUS_EXTENDED_SUCCESS,
                            KLAUS_EXTENDED_EXPECTED_CYCLES, qe6502_model_rw,
                            &cycles, &elapsed_ns, &final_pc);
    uint64_t mhz100 = mhz_hundredths(cycles, elapsed_ns);

    bbc_test_set_metrics(ctx, cycles, elapsed_ns);
    if (!ok) {
        failf(ctx,
              "qe6502 Rockwell 65C02 profile did not reach Klaus 65C02 "
              "extended-opcode success at 0x%04X; final PC=0x%04X "
              "cycles=%llu",
              KLAUS_EXTENDED_SUCCESS, final_pc,
              (unsigned long long)cycles);
        return;
    }
    passf(ctx,
          "qe6502 Rockwell 65C02 profile reached Klaus 65C02 extended-opcode "
          "success at 0x%04X; cycles=%llu; host throughput=%llu.%02llu MHz",
          KLAUS_EXTENDED_SUCCESS, (unsigned long long)cycles,
          (unsigned long long)(mhz100 / 100ull),
          (unsigned long long)(mhz100 % 100ull));
}

static void load_cpu_state(qe6502_t *cpu, const cpu_init_t *init)
{
    qe6502_set_a(cpu, init->a);
    qe6502_set_x(cpu, init->x);
    qe6502_set_y(cpu, init->y);
    qe6502_set_s(cpu, init->s);
    qe6502_set_p(cpu, init->p);
}

static int exec_one_instruction(uint8_t *mem, const cpu_init_t *init,
                                uint64_t *cycles_out, qe6502_t *cpu_out)
{
    qe6502_t cpu = qe6502_setup(s_cpu_model);
    qe6502_tick_t tick;
    uint64_t cycles = 0;

    load_cpu_state(&cpu, init);
    tick = qe6502_goto(&cpu, init->pc);

    for (unsigned guard = 0; guard < 32u; guard++) {
        uint8_t data;

        if (qe6502_is_jammed(tick)) {
            return -2;
        }
        if (qe6502_is_write(tick)) {
            mem[tick.address] = tick.bus;
            data = tick.bus;
        } else {
            data = mem[tick.address];
        }
        tick = qe6502_tick(&cpu, data);
        cycles++;
        if (qe6502_is_fetch(tick)) {
            *cycles_out = cycles;
            if (cpu_out != NULL) {
                *cpu_out = cpu;
            }
            return 0;
        }
    }
    return -1;
}

static int run_until_fetch(uint8_t *mem, const cpu_init_t *init,
                           uint16_t target, uint8_t assert_irq,
                           uint64_t *ticks_out, qe6502_t *cpu_out)
{
    qe6502_t cpu = qe6502_setup(s_cpu_model);
    qe6502_tick_t tick;
    uint64_t ticks = 0;

    load_cpu_state(&cpu, init);
    tick = qe6502_goto(&cpu, init->pc);
    if (assert_irq) {
        qe6502_irq_assert(&cpu, 1);
    }

    for (unsigned guard = 0; guard < 64u; guard++) {
        uint8_t data;

        if (tick.address == target && qe6502_is_fetch(tick)) {
            if (assert_irq) {
                qe6502_irq_assert(&cpu, 0);
            }
            *ticks_out = ticks;
            *cpu_out = cpu;
            return 0;
        }
        if (qe6502_is_jammed(tick)) {
            if (assert_irq) {
                qe6502_irq_assert(&cpu, 0);
            }
            return -2;
        }
        if (qe6502_is_write(tick)) {
            mem[tick.address] = tick.bus;
            data = tick.bus;
        } else {
            data = mem[tick.address];
        }
        tick = qe6502_tick(&cpu, data);
        ticks++;
    }
    if (assert_irq) {
        qe6502_irq_assert(&cpu, 0);
    }
    return -1;
}

static void test_decimal_timing(bbc_test_context_t *ctx)
{
    const uint8_t base_p = qe6502_flag_UN;
    cpu_init_t init;
    qe6502_t cpu;
    uint64_t cycles = 0;
    int rc;

    /* ADC #$27 with A=$15: binary 2 cycles, decimal 3 cycles. */
    memset(s_cpu_mem, 0, sizeof(s_cpu_mem));
    s_cpu_mem[0x0200] = 0x69;
    s_cpu_mem[0x0201] = 0x27;

    memset(&init, 0, sizeof(init));
    init.pc = 0x0200;
    init.a = 0x15;
    init.p = base_p;
    rc = exec_one_instruction(s_cpu_mem, &init, &cycles, &cpu);
    if (rc != 0 || cycles != 2 || qe6502_get_a(&cpu) != 0x3C) {
        failf(ctx,
              "binary ADC # failed: rc=%d cycles=%llu A=0x%02X "
              "(expected cycles=2 A=0x3C)",
              rc, (unsigned long long)cycles, qe6502_get_a(&cpu));
        return;
    }

    init.p = base_p | qe6502_flag_D;
    rc = exec_one_instruction(s_cpu_mem, &init, &cycles, &cpu);
    if (rc != 0 || cycles != 3 || qe6502_get_a(&cpu) != 0x42 ||
        !qe6502_get_flag_d(&cpu)) {
        failf(ctx,
              "decimal ADC # failed: rc=%d cycles=%llu A=0x%02X D=%u "
              "(expected cycles=3 A=0x42 D=1)",
              rc, (unsigned long long)cycles, qe6502_get_a(&cpu),
              qe6502_get_flag_d(&cpu) ? 1u : 0u);
        return;
    }

    /* SBC #$15 with A=$42 and carry set: binary 2 cycles, decimal 3 cycles. */
    memset(s_cpu_mem, 0, sizeof(s_cpu_mem));
    s_cpu_mem[0x0200] = 0xE9;
    s_cpu_mem[0x0201] = 0x15;

    memset(&init, 0, sizeof(init));
    init.pc = 0x0200;
    init.a = 0x42;
    init.p = base_p | qe6502_flag_C;
    rc = exec_one_instruction(s_cpu_mem, &init, &cycles, &cpu);
    if (rc != 0 || cycles != 2 || qe6502_get_a(&cpu) != 0x2D) {
        failf(ctx,
              "binary SBC # failed: rc=%d cycles=%llu A=0x%02X "
              "(expected cycles=2 A=0x2D)",
              rc, (unsigned long long)cycles, qe6502_get_a(&cpu));
        return;
    }

    init.p = base_p | qe6502_flag_C | qe6502_flag_D;
    rc = exec_one_instruction(s_cpu_mem, &init, &cycles, &cpu);
    if (rc != 0 || cycles != 3 || qe6502_get_a(&cpu) != 0x27 ||
        !qe6502_get_flag_d(&cpu)) {
        failf(ctx,
              "decimal SBC # failed: rc=%d cycles=%llu A=0x%02X D=%u "
              "(expected cycles=3 A=0x27 D=1)",
              rc, (unsigned long long)cycles, qe6502_get_a(&cpu),
              qe6502_get_flag_d(&cpu) ? 1u : 0u);
        return;
    }

    passf(ctx,
          "decimal ADC/SBC take 3 cycles and keep correct BCD results; "
          "binary ADC/SBC take 2 cycles");
}

static void test_interrupt_decimal(bbc_test_context_t *ctx)
{
    cpu_init_t init;
    qe6502_t cpu;
    uint64_t cycles = 0;
    int rc;

    /* BRK on 65C02/65C12: 7 cycles, clears D and sets I. */
    memset(s_cpu_mem, 0, sizeof(s_cpu_mem));
    s_cpu_mem[0x0200] = 0x00;
    s_cpu_mem[0x0201] = 0xEA;
    s_cpu_mem[0xFFFE] = 0x00;
    s_cpu_mem[0xFFFF] = 0x03;

    memset(&init, 0, sizeof(init));
    init.pc = 0x0200;
    init.s = 0xFF;
    init.p = qe6502_flag_UN | qe6502_flag_D;
    rc = exec_one_instruction(s_cpu_mem, &init, &cycles, &cpu);
    if (rc != 0 || cycles != 7 || qe6502_get_flag_d(&cpu) ||
        !qe6502_get_flag_i(&cpu) || qe6502_get_pc(&cpu) != 0x0300) {
        failf(ctx,
              "BRK failed: rc=%d cycles=%llu PC=0x%04X D=%u I=%u "
              "(expected cycles=7 PC=0x0300 D=0 I=1)",
              rc, (unsigned long long)cycles, qe6502_get_pc(&cpu),
              qe6502_get_flag_d(&cpu) ? 1u : 0u,
              qe6502_get_flag_i(&cpu) ? 1u : 0u);
        return;
    }

    /* IRQ taken with D set must clear D and enter the IRQ vector. */
    memset(s_cpu_mem, 0, sizeof(s_cpu_mem));
    s_cpu_mem[0x0200] = 0xEA;
    s_cpu_mem[0x0201] = 0xEA;
    s_cpu_mem[0xFFFE] = 0x00;
    s_cpu_mem[0xFFFF] = 0x03;

    memset(&init, 0, sizeof(init));
    init.pc = 0x0200;
    init.s = 0xFF;
    init.p = qe6502_flag_UN | qe6502_flag_D;
    rc = run_until_fetch(s_cpu_mem, &init, 0x0300, 1, &cycles, &cpu);
    if (rc != 0 || qe6502_get_flag_d(&cpu) ||
        !qe6502_get_flag_i(&cpu)) {
        failf(ctx,
              "IRQ failed: rc=%d ticks=%llu PC=0x%04X D=%u I=%u "
              "(expected handler PC=0x0300 D=0 I=1)",
              rc, (unsigned long long)cycles, qe6502_get_pc(&cpu),
              qe6502_get_flag_d(&cpu) ? 1u : 0u,
              qe6502_get_flag_i(&cpu) ? 1u : 0u);
        return;
    }

    passf(ctx,
          "BRK takes 7 cycles; BRK and IRQ clear D, set I and enter the "
          "interrupt vector");
}

static void test_bus_timing(bbc_test_context_t *ctx)
{
    cpu_init_t init;
    qe6502_t cpu;
    uint64_t cycles = 0;
    int rc;

    /* JMP ($02FF) must fetch the high byte from $0300 and take 6 cycles. */
    memset(s_cpu_mem, 0, sizeof(s_cpu_mem));
    s_cpu_mem[0x0200] = 0x6C;
    s_cpu_mem[0x0201] = 0xFF;
    s_cpu_mem[0x0202] = 0x02;
    s_cpu_mem[0x02FF] = 0x56;
    s_cpu_mem[0x0300] = 0x04;
    s_cpu_mem[0x0200] = 0x6C;

    memset(&init, 0, sizeof(init));
    init.pc = 0x0200;
    init.p = qe6502_flag_UN;
    rc = exec_one_instruction(s_cpu_mem, &init, &cycles, &cpu);
    if (rc != 0 || cycles != 6 || qe6502_get_pc(&cpu) != 0x0456) {
        failf(ctx,
              "JMP (ind) page-cross failed: rc=%d cycles=%llu PC=0x%04X "
              "(expected cycles=6 PC=0x0456)",
              rc, (unsigned long long)cycles, qe6502_get_pc(&cpu));
        return;
    }

    /* INC zp: 5 cycles. INC abs: 6 cycles. */
    memset(s_cpu_mem, 0, sizeof(s_cpu_mem));
    s_cpu_mem[0x0200] = 0xE6;
    s_cpu_mem[0x0201] = 0x10;
    s_cpu_mem[0x0010] = 0xFE;
    memset(&init, 0, sizeof(init));
    init.pc = 0x0200;
    init.p = qe6502_flag_UN;
    rc = exec_one_instruction(s_cpu_mem, &init, &cycles, &cpu);
    if (rc != 0 || cycles != 5 || s_cpu_mem[0x0010] != 0xFF) {
        failf(ctx,
              "INC zp failed: rc=%d cycles=%llu mem=0x%02X "
              "(expected cycles=5 mem=0xFF)",
              rc, (unsigned long long)cycles, s_cpu_mem[0x0010]);
        return;
    }

    memset(s_cpu_mem, 0, sizeof(s_cpu_mem));
    s_cpu_mem[0x0200] = 0xEE;
    s_cpu_mem[0x0201] = 0x00;
    s_cpu_mem[0x0202] = 0x10;
    s_cpu_mem[0x1000] = 0x7F;
    memset(&init, 0, sizeof(init));
    init.pc = 0x0200;
    init.p = qe6502_flag_UN;
    rc = exec_one_instruction(s_cpu_mem, &init, &cycles, &cpu);
    if (rc != 0 || cycles != 6 || s_cpu_mem[0x1000] != 0x80) {
        failf(ctx,
              "INC abs failed: rc=%d cycles=%llu mem=0x%02X "
              "(expected cycles=6 mem=0x80)",
              rc, (unsigned long long)cycles, s_cpu_mem[0x1000]);
        return;
    }

    /* STZ abs: 4 cycles, writes zero. STZ zp,X: 4 cycles. */
    memset(s_cpu_mem, 0, sizeof(s_cpu_mem));
    s_cpu_mem[0x0200] = 0x9C;
    s_cpu_mem[0x0201] = 0x34;
    s_cpu_mem[0x0202] = 0x12;
    s_cpu_mem[0x1234] = 0xAA;
    memset(&init, 0, sizeof(init));
    init.pc = 0x0200;
    init.p = qe6502_flag_UN;
    rc = exec_one_instruction(s_cpu_mem, &init, &cycles, &cpu);
    if (rc != 0 || cycles != 4 || s_cpu_mem[0x1234] != 0x00) {
        failf(ctx,
              "STZ abs failed: rc=%d cycles=%llu mem=0x%02X "
              "(expected cycles=4 mem=0x00)",
              rc, (unsigned long long)cycles, s_cpu_mem[0x1234]);
        return;
    }

    memset(s_cpu_mem, 0, sizeof(s_cpu_mem));
    s_cpu_mem[0x0200] = 0x74;
    s_cpu_mem[0x0201] = 0x10;
    s_cpu_mem[0x0012] = 0xAA;
    memset(&init, 0, sizeof(init));
    init.pc = 0x0200;
    init.x = 0x02;
    init.p = qe6502_flag_UN;
    rc = exec_one_instruction(s_cpu_mem, &init, &cycles, &cpu);
    if (rc != 0 || cycles != 4 || s_cpu_mem[0x0012] != 0x00) {
        failf(ctx,
              "STZ zp,X failed: rc=%d cycles=%llu mem=0x%02X "
              "(expected cycles=4 mem=0x00)",
              rc, (unsigned long long)cycles, s_cpu_mem[0x0012]);
        return;
    }

    /* LDA (zp): 65C02 zero-page indirect mode, 5 cycles. */
    memset(s_cpu_mem, 0, sizeof(s_cpu_mem));
    s_cpu_mem[0x0200] = 0xB2;
    s_cpu_mem[0x0201] = 0x10;
    s_cpu_mem[0x0010] = 0x34;
    s_cpu_mem[0x0011] = 0x12;
    s_cpu_mem[0x1234] = 0x5A;
    memset(&init, 0, sizeof(init));
    init.pc = 0x0200;
    init.p = qe6502_flag_UN;
    rc = exec_one_instruction(s_cpu_mem, &init, &cycles, &cpu);
    if (rc != 0 || cycles != 5 || qe6502_get_a(&cpu) != 0x5A) {
        failf(ctx,
              "LDA (zp) failed: rc=%d cycles=%llu A=0x%02X "
              "(expected cycles=5 A=0x5A)",
              rc, (unsigned long long)cycles, qe6502_get_a(&cpu));
        return;
    }

    passf(ctx,
          "JMP (ind) page-cross 6 cycles, INC zp 5, INC abs 6, STZ abs 4, "
          "STZ zp,X 4, LDA (zp) 5");
}

typedef struct {
    uint16_t address;
    uint8_t data;
    uint8_t is_write;
    uint8_t is_fetch;
} bus_cycle_t;

static int trace_instruction(uint8_t *mem, const cpu_init_t *init,
                             bus_cycle_t *out, size_t cap,
                             size_t *count_out, qe6502_t *cpu_out)
{
    qe6502_t cpu = qe6502_setup(s_cpu_model);
    qe6502_tick_t tick;
    size_t cycles = 0;

    load_cpu_state(&cpu, init);
    tick = qe6502_goto(&cpu, init->pc);

    for (unsigned guard = 0; guard < 32u; guard++) {
        uint8_t data;

        if (qe6502_is_jammed(tick)) {
            return -2;
        }
        if (cycles >= cap) {
            return -1;
        }
        if (qe6502_is_write(tick)) {
            mem[tick.address] = tick.bus;
            data = tick.bus;
        } else {
            data = mem[tick.address];
        }
        out[cycles].address = tick.address;
        out[cycles].data = data;
        out[cycles].is_write = qe6502_is_write(tick) ? 1u : 0u;
        out[cycles].is_fetch = qe6502_is_fetch(tick) ? 1u : 0u;
        tick = qe6502_tick(&cpu, data);
        cycles++;
        if (qe6502_is_fetch(tick)) {
            *count_out = cycles;
            if (cpu_out != NULL) {
                *cpu_out = cpu;
            }
            return 0;
        }
    }
    return -1;
}

static int check_trace(bbc_test_context_t *ctx, const char *name,
                       const bus_cycle_t *actual, size_t actual_count,
                       const bus_cycle_t *expected, size_t expected_count)
{
    if (actual_count != expected_count) {
        failf(ctx, "%s: expected %zu bus cycles, got %zu", name,
              expected_count, actual_count);
        return -1;
    }
    for (size_t i = 0; i < expected_count; i++) {
        if (actual[i].address != expected[i].address ||
            actual[i].data != expected[i].data ||
            actual[i].is_write != expected[i].is_write ||
            actual[i].is_fetch != expected[i].is_fetch) {
            failf(ctx,
                  "%s cycle %zu: expected %s %04X data=%02X, got %s %04X "
                  "data=%02X",
                  name, i,
                  expected[i].is_write ? "W" :
                      (expected[i].is_fetch ? "R/fetch" : "R"),
                  expected[i].address, expected[i].data,
                  actual[i].is_write ? "W" :
                      (actual[i].is_fetch ? "R/fetch" : "R"),
                  actual[i].address, actual[i].data);
            return -1;
        }
    }
    return 0;
}

static void test_rmw_page_crossing(bbc_test_context_t *ctx)
{
    static const bus_cycle_t inc_absx_cross[] = {
        {0x0200, 0xFE, 0, 1}, {0x0201, 0xFF, 0, 0}, {0x0202, 0x12, 0, 0},
        {0x0202, 0x12, 0, 0}, {0x1300, 0x7F, 0, 0}, {0x1300, 0x7F, 0, 0},
        {0x1300, 0x80, 1, 0},
    };
    static const bus_cycle_t inc_absx_same[] = {
        {0x0200, 0xFE, 0, 1}, {0x0201, 0x00, 0, 0}, {0x0202, 0x12, 0, 0},
        {0x0202, 0x12, 0, 0}, {0x1201, 0xFE, 0, 0}, {0x1201, 0xFE, 0, 0},
        {0x1201, 0xFF, 1, 0},
    };
    static const bus_cycle_t asl_absx_cross[] = {
        {0x0200, 0x1E, 0, 1}, {0x0201, 0xFF, 0, 0}, {0x0202, 0x12, 0, 0},
        {0x0202, 0x12, 0, 0}, {0x1300, 0x81, 0, 0}, {0x1300, 0x81, 0, 0},
        {0x1300, 0x02, 1, 0},
    };
    static const bus_cycle_t asl_absx_same[] = {
        {0x0200, 0x1E, 0, 1}, {0x0201, 0x00, 0, 0}, {0x0202, 0x12, 0, 0},
        {0x1201, 0x81, 0, 0}, {0x1201, 0x81, 0, 0}, {0x1201, 0x02, 1, 0},
    };
    bus_cycle_t trace[16];
    cpu_init_t init;
    qe6502_t cpu;
    size_t cycles = 0;
    int rc;

    /* INC $12FF,X with X=1 crosses to $1300 and takes 7 cycles. */
    memset(s_cpu_mem, 0, sizeof(s_cpu_mem));
    s_cpu_mem[0x0200] = 0xFE;
    s_cpu_mem[0x0201] = 0xFF;
    s_cpu_mem[0x0202] = 0x12;
    s_cpu_mem[0x12FF] = 0x11;
    s_cpu_mem[0x1300] = 0x7F;
    memset(&init, 0, sizeof(init));
    init.pc = 0x0200;
    init.x = 0x01;
    init.p = qe6502_flag_UN;
    rc = trace_instruction(s_cpu_mem, &init, trace, 16, &cycles, &cpu);
    if (rc != 0 ||
        check_trace(ctx, "INC $12FF,X page-cross", trace, cycles,
                    inc_absx_cross,
                    sizeof(inc_absx_cross) / sizeof(inc_absx_cross[0])) != 0 ||
        qe6502_get_pc(&cpu) != 0x0203 || s_cpu_mem[0x1300] != 0x80 ||
        s_cpu_mem[0x12FF] != 0x11) {
        if (rc != 0) {
            failf(ctx, "INC $12FF,X page-cross trace failed: rc=%d", rc);
        } else if (qe6502_get_pc(&cpu) != 0x0203 ||
                   s_cpu_mem[0x1300] != 0x80 ||
                   s_cpu_mem[0x12FF] != 0x11) {
            failf(ctx, "INC $12FF,X page-cross state mismatch: PC=0x%04X "
                       "$1300=0x%02X $12FF=0x%02X",
                  qe6502_get_pc(&cpu), s_cpu_mem[0x1300],
                  s_cpu_mem[0x12FF]);
        }
        return;
    }

    /* The same instruction without page crossing also takes 7 cycles. */
    memset(s_cpu_mem, 0, sizeof(s_cpu_mem));
    s_cpu_mem[0x0200] = 0xFE;
    s_cpu_mem[0x0201] = 0x00;
    s_cpu_mem[0x0202] = 0x12;
    s_cpu_mem[0x1201] = 0xFE;
    rc = trace_instruction(s_cpu_mem, &init, trace, 16, &cycles, &cpu);
    if (rc != 0 ||
        check_trace(ctx, "INC $1200,X same-page", trace, cycles,
                    inc_absx_same,
                    sizeof(inc_absx_same) / sizeof(inc_absx_same[0])) != 0 ||
        s_cpu_mem[0x1201] != 0xFF) {
        if (rc != 0) {
            failf(ctx, "INC $1200,X same-page trace failed: rc=%d", rc);
        } else if (s_cpu_mem[0x1201] != 0xFF) {
            failf(ctx, "INC $1200,X same-page state mismatch: $1201=0x%02X",
                  s_cpu_mem[0x1201]);
        }
        return;
    }

    /* ASL $12FF,X crosses to $1300, shifts and sets carry in 7 cycles. */
    memset(s_cpu_mem, 0, sizeof(s_cpu_mem));
    s_cpu_mem[0x0200] = 0x1E;
    s_cpu_mem[0x0201] = 0xFF;
    s_cpu_mem[0x0202] = 0x12;
    s_cpu_mem[0x1300] = 0x81;
    rc = trace_instruction(s_cpu_mem, &init, trace, 16, &cycles, &cpu);
    if (rc != 0 ||
        check_trace(ctx, "ASL $12FF,X page-cross", trace, cycles,
                    asl_absx_cross,
                    sizeof(asl_absx_cross) / sizeof(asl_absx_cross[0])) != 0 ||
        s_cpu_mem[0x1300] != 0x02 || !qe6502_get_flag_c(&cpu)) {
        if (rc != 0) {
            failf(ctx, "ASL $12FF,X page-cross trace failed: rc=%d", rc);
        } else if (s_cpu_mem[0x1300] != 0x02 || !qe6502_get_flag_c(&cpu)) {
            failf(ctx, "ASL $12FF,X page-cross state mismatch: $1300=0x%02X "
                       "C=%u", s_cpu_mem[0x1300],
                  qe6502_get_flag_c(&cpu) ? 1u : 0u);
        }
        return;
    }

    /* ASL $1200,X does not cross a page: 6 cycles and no dummy read. */
    memset(s_cpu_mem, 0, sizeof(s_cpu_mem));
    s_cpu_mem[0x0200] = 0x1E;
    s_cpu_mem[0x0201] = 0x00;
    s_cpu_mem[0x0202] = 0x12;
    s_cpu_mem[0x1201] = 0x81;
    rc = trace_instruction(s_cpu_mem, &init, trace, 16, &cycles, &cpu);
    if (rc != 0 ||
        check_trace(ctx, "ASL $1200,X same-page", trace, cycles,
                    asl_absx_same,
                    sizeof(asl_absx_same) / sizeof(asl_absx_same[0])) != 0 ||
        qe6502_get_pc(&cpu) != 0x0203 || s_cpu_mem[0x1201] != 0x02 ||
        !qe6502_get_flag_c(&cpu)) {
        if (rc != 0) {
            failf(ctx, "ASL $1200,X same-page trace failed: rc=%d", rc);
        } else if (qe6502_get_pc(&cpu) != 0x0203 ||
                   s_cpu_mem[0x1201] != 0x02 ||
                   !qe6502_get_flag_c(&cpu)) {
            failf(ctx, "ASL $1200,X same-page state mismatch: PC=0x%04X "
                       "$1201=0x%02X C=%u", qe6502_get_pc(&cpu),
                  s_cpu_mem[0x1201],
                  qe6502_get_flag_c(&cpu) ? 1u : 0u);
        }
        return;
    }

    passf(ctx,
          "RMW abs,X trace matches: INC takes 7 cycles with a dummy read "
          "even same-page; ASL takes 7 cycles on a page cross and 6 cycles "
          "with no dummy read when same-page");
}

static void test_bus_cycle_trace(bbc_test_context_t *ctx)
{
    static const bus_cycle_t inc_abs[] = {
        {0x0200, 0xEE, 0, 1}, {0x0201, 0xFF, 0, 0}, {0x0202, 0x12, 0, 0},
        {0x12FF, 0xFE, 0, 0}, {0x12FF, 0xFE, 0, 0}, {0x12FF, 0xFF, 1, 0},
    };
    static const bus_cycle_t inc_zp[] = {
        {0x0200, 0xE6, 0, 1}, {0x0201, 0xFF, 0, 0}, {0x00FF, 0xFE, 0, 0},
        {0x00FF, 0xFE, 0, 0}, {0x00FF, 0xFF, 1, 0},
    };
    static const bus_cycle_t lda_absx_cross[] = {
        {0x0200, 0xBD, 0, 1}, {0x0201, 0xFF, 0, 0}, {0x0202, 0x12, 0, 0},
        {0x0202, 0x12, 0, 0}, {0x1300, 0xA5, 0, 0},
    };
    static const bus_cycle_t lda_absx_same[] = {
        {0x0200, 0xBD, 0, 1}, {0x0201, 0x00, 0, 0}, {0x0202, 0x12, 0, 0},
        {0x1201, 0xA5, 0, 0},
    };
    static const bus_cycle_t sta_absx_cross[] = {
        {0x0200, 0x9D, 0, 1}, {0x0201, 0xFF, 0, 0}, {0x0202, 0x12, 0, 0},
        {0x0202, 0x12, 0, 0}, {0x1300, 0x3C, 1, 0},
    };
    bus_cycle_t trace[16];
    cpu_init_t init;
    qe6502_t cpu;
    size_t cycles = 0;
    int rc;

    /* INC abs $12FF: 6 cycles, second read of old value, then write. */
    memset(s_cpu_mem, 0, sizeof(s_cpu_mem));
    s_cpu_mem[0x0200] = 0xEE;
    s_cpu_mem[0x0201] = 0xFF;
    s_cpu_mem[0x0202] = 0x12;
    s_cpu_mem[0x12FF] = 0xFE;
    memset(&init, 0, sizeof(init));
    init.pc = 0x0200;
    init.p = qe6502_flag_UN;
    rc = trace_instruction(s_cpu_mem, &init, trace, 16, &cycles, &cpu);
    if (rc != 0 ||
        check_trace(ctx, "INC abs", trace, cycles, inc_abs,
                    sizeof(inc_abs) / sizeof(inc_abs[0])) != 0 ||
        s_cpu_mem[0x12FF] != 0xFF) {
        if (rc != 0) {
            failf(ctx, "INC abs trace failed: rc=%d", rc);
        } else if (s_cpu_mem[0x12FF] != 0xFF) {
            failf(ctx, "INC abs state mismatch: $12FF=0x%02X",
                  s_cpu_mem[0x12FF]);
        }
        return;
    }

    /* INC zp $FF wraps in zero page: 5 cycles. */
    memset(s_cpu_mem, 0, sizeof(s_cpu_mem));
    s_cpu_mem[0x0200] = 0xE6;
    s_cpu_mem[0x0201] = 0xFF;
    s_cpu_mem[0x00FF] = 0xFE;
    rc = trace_instruction(s_cpu_mem, &init, trace, 16, &cycles, &cpu);
    if (rc != 0 ||
        check_trace(ctx, "INC zp", trace, cycles, inc_zp,
                    sizeof(inc_zp) / sizeof(inc_zp[0])) != 0 ||
        s_cpu_mem[0x00FF] != 0xFF) {
        if (rc != 0) {
            failf(ctx, "INC zp trace failed: rc=%d", rc);
        } else if (s_cpu_mem[0x00FF] != 0xFF) {
            failf(ctx, "INC zp state mismatch: $00FF=0x%02X",
                  s_cpu_mem[0x00FF]);
        }
        return;
    }

    /* LDA $12FF,X with X=1: 5 cycles with a dummy read of the last byte. */
    memset(s_cpu_mem, 0, sizeof(s_cpu_mem));
    s_cpu_mem[0x0200] = 0xBD;
    s_cpu_mem[0x0201] = 0xFF;
    s_cpu_mem[0x0202] = 0x12;
    s_cpu_mem[0x12FF] = 0x11;
    s_cpu_mem[0x1300] = 0xA5;
    init.pc = 0x0200;
    init.x = 0x01;
    init.p = qe6502_flag_UN;
    rc = trace_instruction(s_cpu_mem, &init, trace, 16, &cycles, &cpu);
    if (rc != 0 ||
        check_trace(ctx, "LDA abs,X page-cross", trace, cycles,
                    lda_absx_cross,
                    sizeof(lda_absx_cross) / sizeof(lda_absx_cross[0])) != 0 ||
        qe6502_get_a(&cpu) != 0xA5 || qe6502_get_pc(&cpu) != 0x0203) {
        if (rc != 0) {
            failf(ctx, "LDA abs,X trace failed: rc=%d", rc);
        } else if (qe6502_get_a(&cpu) != 0xA5 ||
                   qe6502_get_pc(&cpu) != 0x0203) {
            failf(ctx, "LDA abs,X state mismatch: A=0x%02X PC=0x%04X",
                  qe6502_get_a(&cpu), qe6502_get_pc(&cpu));
        }
        return;
    }

    /* LDA $1200,X with X=1: 4 cycles with no dummy read. */
    memset(s_cpu_mem, 0, sizeof(s_cpu_mem));
    s_cpu_mem[0x0200] = 0xBD;
    s_cpu_mem[0x0201] = 0x00;
    s_cpu_mem[0x0202] = 0x12;
    s_cpu_mem[0x1201] = 0xA5;
    init.pc = 0x0200;
    init.x = 0x01;
    init.p = qe6502_flag_UN;
    rc = trace_instruction(s_cpu_mem, &init, trace, 16, &cycles, &cpu);
    if (rc != 0 ||
        check_trace(ctx, "LDA abs,X same-page", trace, cycles,
                    lda_absx_same,
                    sizeof(lda_absx_same) / sizeof(lda_absx_same[0])) != 0 ||
        qe6502_get_a(&cpu) != 0xA5 || qe6502_get_pc(&cpu) != 0x0203) {
        if (rc != 0) {
            failf(ctx, "LDA abs,X same-page trace failed: rc=%d", rc);
        } else if (qe6502_get_a(&cpu) != 0xA5 ||
                   qe6502_get_pc(&cpu) != 0x0203) {
            failf(ctx, "LDA abs,X same-page state mismatch: A=0x%02X "
                       "PC=0x%04X", qe6502_get_a(&cpu),
                  qe6502_get_pc(&cpu));
        }
        return;
    }

    /* STA $12FF,X with X=1: 5 cycles with a dummy read of the last byte. */
    memset(s_cpu_mem, 0, sizeof(s_cpu_mem));
    s_cpu_mem[0x0200] = 0x9D;
    s_cpu_mem[0x0201] = 0xFF;
    s_cpu_mem[0x0202] = 0x12;
    s_cpu_mem[0x12FF] = 0x11;
    s_cpu_mem[0x1300] = 0x00;
    init.pc = 0x0200;
    init.x = 0x01;
    init.a = 0x3C;
    init.p = qe6502_flag_UN;
    rc = trace_instruction(s_cpu_mem, &init, trace, 16, &cycles, &cpu);
    if (rc != 0 ||
        check_trace(ctx, "STA abs,X page-cross", trace, cycles,
                    sta_absx_cross,
                    sizeof(sta_absx_cross) / sizeof(sta_absx_cross[0])) != 0 ||
        s_cpu_mem[0x1300] != 0x3C || s_cpu_mem[0x12FF] != 0x11) {
        if (rc != 0) {
            failf(ctx, "STA abs,X trace failed: rc=%d", rc);
        } else if (s_cpu_mem[0x1300] != 0x3C ||
                   s_cpu_mem[0x12FF] != 0x11) {
            failf(ctx, "STA abs,X state mismatch: $1300=0x%02X $12FF=0x%02X",
                  s_cpu_mem[0x1300], s_cpu_mem[0x12FF]);
        }
        return;
    }

    passf(ctx,
          "bus-cycle traces match: INC abs 6 cycles, INC zp 5, LDA abs,X "
          "4 same-page and 5 page-cross, STA abs,X page-cross 5; dummy "
          "reads use the last instruction byte");
}

typedef struct {
    const char *name;
    uint8_t op_acc;
    uint8_t op_zp;
    uint8_t op_zpx;
    uint8_t op_abs;
    uint8_t op_abx;
    uint8_t expected;
    uint8_t expected_c;
    uint8_t incdec;
} rmw_op_t;

static void test_rmw_timing_all_modes(bbc_test_context_t *ctx)
{
    static const rmw_op_t rmw_ops[] = {
        {"ASL", 0x0A, 0x06, 0x16, 0x0E, 0x1E, 0x02, 1, 0},
        {"LSR", 0x4A, 0x46, 0x56, 0x4E, 0x5E, 0x40, 1, 0},
        {"ROL", 0x2A, 0x26, 0x36, 0x2E, 0x3E, 0x02, 1, 0},
        {"ROR", 0x6A, 0x66, 0x76, 0x6E, 0x7E, 0x40, 1, 0},
        {"INC", 0x1A, 0xE6, 0xF6, 0xEE, 0xFE, 0x82, 0, 1},
        {"DEC", 0x3A, 0xC6, 0xD6, 0xCE, 0xDE, 0x80, 0, 1},
    };
    static const char *mode_names[] = {
        "A", "zp", "zp,X", "abs", "abs,X same-page", "abs,X cross-page",
    };
    static const struct {
        const char *name;
        uint8_t op_zp;
        uint8_t op_abs;
        uint8_t is_tsb;
    } bit_ops[] = {
        {"TSB", 0x04, 0x0C, 1},
        {"TRB", 0x14, 0x1C, 0},
    };
    unsigned cases = 0;

    for (size_t i = 0; i < sizeof(rmw_ops) / sizeof(rmw_ops[0]); i++) {
        const rmw_op_t *op = &rmw_ops[i];

        for (unsigned mode = 0; mode < 6u; mode++) {
            cpu_init_t init;
            qe6502_t cpu;
            uint64_t cycles = 0;
            uint64_t expected_cycles = 0;
            uint16_t expected_pc = 0x0200;
            uint16_t addr = 0;
            uint8_t actual;
            uint8_t actual_c;
            int rc;

            memset(s_cpu_mem, 0, sizeof(s_cpu_mem));
            memset(&init, 0, sizeof(init));
            init.pc = 0x0200;
            init.p = qe6502_flag_UN;

            switch (mode) {
            case 0:
                s_cpu_mem[0x0200] = op->op_acc;
                init.a = 0x81;
                expected_cycles = 2;
                expected_pc = 0x0201;
                break;
            case 1:
                s_cpu_mem[0x0200] = op->op_zp;
                s_cpu_mem[0x0201] = 0x40;
                s_cpu_mem[0x0040] = 0x81;
                expected_cycles = 5;
                expected_pc = 0x0202;
                addr = 0x0040;
                break;
            case 2:
                s_cpu_mem[0x0200] = op->op_zpx;
                s_cpu_mem[0x0201] = 0x40;
                init.x = 0x02;
                s_cpu_mem[0x0042] = 0x81;
                expected_cycles = 6;
                expected_pc = 0x0202;
                addr = 0x0042;
                break;
            case 3:
                s_cpu_mem[0x0200] = op->op_abs;
                s_cpu_mem[0x0201] = 0x00;
                s_cpu_mem[0x0202] = 0x12;
                s_cpu_mem[0x1200] = 0x81;
                expected_cycles = 6;
                expected_pc = 0x0203;
                addr = 0x1200;
                break;
            case 4:
                s_cpu_mem[0x0200] = op->op_abx;
                s_cpu_mem[0x0201] = 0x00;
                s_cpu_mem[0x0202] = 0x12;
                init.x = 0x01;
                s_cpu_mem[0x1201] = 0x81;
                expected_cycles = op->incdec ? 7u : 6u;
                expected_pc = 0x0203;
                addr = 0x1201;
                break;
            default:
                s_cpu_mem[0x0200] = op->op_abx;
                s_cpu_mem[0x0201] = 0xFF;
                s_cpu_mem[0x0202] = 0x12;
                init.x = 0x01;
                s_cpu_mem[0x1300] = 0x81;
                expected_cycles = 7;
                expected_pc = 0x0203;
                addr = 0x1300;
                break;
            }

            rc = exec_one_instruction(s_cpu_mem, &init, &cycles, &cpu);
            actual = mode == 0 ? qe6502_get_a(&cpu) : s_cpu_mem[addr];
            actual_c = qe6502_get_flag_c(&cpu) ? 1u : 0u;
            if (rc != 0 || cycles != expected_cycles ||
                qe6502_get_pc(&cpu) != expected_pc ||
                actual != op->expected || actual_c != op->expected_c) {
                failf(ctx,
                      "%s %s RMW failed: rc=%d cycles=%llu (expected %llu) "
                      "PC=0x%04X (expected 0x%04X) value=0x%02X "
                      "(expected 0x%02X) C=%u (expected %u)",
                      op->name, mode_names[mode], rc,
                      (unsigned long long)cycles,
                      (unsigned long long)expected_cycles,
                      qe6502_get_pc(&cpu), expected_pc, actual,
                      op->expected, actual_c, op->expected_c);
                return;
            }
            cases++;
        }
    }

    for (size_t i = 0; i < sizeof(bit_ops) / sizeof(bit_ops[0]); i++) {
        for (unsigned mode = 0; mode < 2u; mode++) {
            cpu_init_t init;
            qe6502_t cpu;
            uint64_t cycles = 0;
            uint64_t expected_cycles = mode == 0 ? 5u : 6u;
            uint16_t expected_pc = mode == 0 ? 0x0202u : 0x0203u;
            uint16_t addr = mode == 0 ? 0x0040u : 0x1200u;
            uint8_t input = bit_ops[i].is_tsb ? 0x80u : 0x8Fu;
            uint8_t expected = bit_ops[i].is_tsb ? 0x8Fu : 0x80u;
            uint8_t expected_z = bit_ops[i].is_tsb ? 1u : 0u;
            uint8_t actual_z;
            int rc;

            memset(s_cpu_mem, 0, sizeof(s_cpu_mem));
            memset(&init, 0, sizeof(init));
            init.pc = 0x0200;
            init.a = 0x0F;
            init.p = qe6502_flag_UN;
            if (mode == 0) {
                s_cpu_mem[0x0200] = bit_ops[i].op_zp;
                s_cpu_mem[0x0201] = 0x40;
                s_cpu_mem[0x0040] = input;
            } else {
                s_cpu_mem[0x0200] = bit_ops[i].op_abs;
                s_cpu_mem[0x0201] = 0x00;
                s_cpu_mem[0x0202] = 0x12;
                s_cpu_mem[0x1200] = input;
            }

            rc = exec_one_instruction(s_cpu_mem, &init, &cycles, &cpu);
            actual_z = qe6502_get_flag_z(&cpu) ? 1u : 0u;
            if (rc != 0 || cycles != expected_cycles ||
                qe6502_get_pc(&cpu) != expected_pc ||
                s_cpu_mem[addr] != expected || actual_z != expected_z) {
                failf(ctx,
                      "%s %s failed: rc=%d cycles=%llu (expected %llu) "
                      "PC=0x%04X (expected 0x%04X) value=0x%02X "
                      "(expected 0x%02X) Z=%u (expected %u)",
                      bit_ops[i].name, mode == 0 ? "zp" : "abs", rc,
                      (unsigned long long)cycles,
                      (unsigned long long)expected_cycles,
                      qe6502_get_pc(&cpu), expected_pc, s_cpu_mem[addr],
                      expected, actual_z, expected_z);
                return;
            }
            cases++;
        }
    }

    passf(ctx,
          "all %u RMW cases take the expected 65C12 cycles across A, zp, "
          "zp,X, abs, abs,X same-page/cross-page and TSB/TRB zp/abs",
          cases);
}

typedef struct {
    const char *name;
    uint8_t opcode;
    uint8_t mode;
    uint8_t no_cross_cycles;
    uint8_t cross_cycles;
} page_cross_read_t;

static void test_page_cross_read_timing(bbc_test_context_t *ctx)
{
    static const page_cross_read_t reads[] = {
        {"ORA abs,X", 0x1D, 0, 4, 5},
        {"AND abs,X", 0x3D, 0, 4, 5},
        {"EOR abs,X", 0x5D, 0, 4, 5},
        {"ADC abs,X", 0x7D, 0, 4, 5},
        {"LDA abs,X", 0xBD, 0, 4, 5},
        {"LDY abs,X", 0xBC, 0, 4, 5},
        {"CMP abs,X", 0xDD, 0, 4, 5},
        {"SBC abs,X", 0xFD, 0, 4, 5},
        {"BIT abs,X", 0x3C, 0, 4, 5},
        {"ORA abs,Y", 0x19, 1, 4, 5},
        {"AND abs,Y", 0x39, 1, 4, 5},
        {"EOR abs,Y", 0x59, 1, 4, 5},
        {"ADC abs,Y", 0x79, 1, 4, 5},
        {"LDA abs,Y", 0xB9, 1, 4, 5},
        {"LDX abs,Y", 0xBE, 1, 4, 5},
        {"CMP abs,Y", 0xD9, 1, 4, 5},
        {"SBC abs,Y", 0xF9, 1, 4, 5},
        {"ORA (zp),Y", 0x11, 2, 5, 6},
        {"AND (zp),Y", 0x31, 2, 5, 6},
        {"EOR (zp),Y", 0x51, 2, 5, 6},
        {"ADC (zp),Y", 0x71, 2, 5, 6},
        {"LDA (zp),Y", 0xB1, 2, 5, 6},
        {"CMP (zp),Y", 0xD1, 2, 5, 6},
        {"SBC (zp),Y", 0xF1, 2, 5, 6},
    };
    unsigned cases = 0;

    for (size_t i = 0; i < sizeof(reads) / sizeof(reads[0]); i++) {
        const page_cross_read_t *read = &reads[i];

        for (unsigned cross = 0; cross < 2u; cross++) {
            cpu_init_t init;
            qe6502_t cpu;
            uint64_t cycles = 0;
            uint64_t expected_cycles = cross ? read->cross_cycles :
                                              read->no_cross_cycles;
            uint16_t expected_pc = read->mode == 2 ? 0x0202u : 0x0203u;
            uint16_t effective = cross ? 0x1300u : 0x1201u;
            int rc;

            memset(s_cpu_mem, 0, sizeof(s_cpu_mem));
            memset(&init, 0, sizeof(init));
            init.pc = 0x0200;
            init.p = qe6502_flag_UN;
            s_cpu_mem[0x0200] = read->opcode;

            if (read->mode == 0) {
                s_cpu_mem[0x0201] = cross ? 0xFFu : 0x00u;
                s_cpu_mem[0x0202] = 0x12;
                init.x = 0x01;
            } else if (read->mode == 1) {
                s_cpu_mem[0x0201] = cross ? 0xFFu : 0x00u;
                s_cpu_mem[0x0202] = 0x12;
                init.y = 0x01;
            } else {
                s_cpu_mem[0x0201] = 0x40;
                s_cpu_mem[0x0040] = cross ? 0xFFu : 0x00u;
                s_cpu_mem[0x0041] = 0x12;
                init.y = 0x01;
            }
            s_cpu_mem[effective] = 0x5A;

            rc = exec_one_instruction(s_cpu_mem, &init, &cycles, &cpu);
            if (rc != 0 || cycles != expected_cycles ||
                qe6502_get_pc(&cpu) != expected_pc) {
                failf(ctx,
                      "%s %s failed: rc=%d cycles=%llu (expected %llu) "
                      "PC=0x%04X (expected 0x%04X)",
                      read->name, cross ? "page-cross" : "same-page", rc,
                      (unsigned long long)cycles,
                      (unsigned long long)expected_cycles,
                      qe6502_get_pc(&cpu), expected_pc);
                return;
            }
            cases++;
        }
    }

    passf(ctx,
          "all %u 65C02 page-cross read cases take one extra cycle and the "
          "expected PC across abs,X, abs,Y and (zp),Y",
          cases);
}

static int unused_opcode_expect(uint8_t opcode, uint8_t *bytes_out,
                                uint8_t *cycles_out)
{
    uint8_t low = (uint8_t)(opcode & 0x0Fu);

    if (low == 0x03u || low == 0x0Bu || low == 0x07u || low == 0x0Fu) {
        *bytes_out = 1;
        *cycles_out = 1;
        return 1;
    }

    switch (opcode) {
    case 0x02:
    case 0x22:
    case 0x42:
    case 0x62:
    case 0x82:
    case 0xC2:
    case 0xE2:
        *bytes_out = 2;
        *cycles_out = 2;
        return 1;
    case 0x44:
        *bytes_out = 2;
        *cycles_out = 3;
        return 1;
    case 0x54:
    case 0xD4:
    case 0xF4:
        *bytes_out = 2;
        *cycles_out = 4;
        return 1;
    case 0x5C:
        *bytes_out = 3;
        *cycles_out = 8;
        return 1;
    case 0xDC:
    case 0xFC:
        *bytes_out = 3;
        *cycles_out = 4;
        return 1;
    default:
        return 0;
    }
}

static void test_undefined_opcode(bbc_test_context_t *ctx)
{
    bus_cycle_t trace[16];
    cpu_init_t init;
    qe6502_t cpu;
    uint64_t cycles = 0;
    unsigned holes = 0;
    unsigned failed = 0;
    unsigned jam_fail = 0;
    unsigned trace_fail = 0;
    unsigned cycle_fail = 0;
    unsigned length_fail = 0;
    unsigned write_fail = 0;
    unsigned state_fail = 0;
    unsigned bus_fail = 0;
    unsigned first_jam = 0;
    unsigned first_trace = 0;
    unsigned first_cycle = 0;
    unsigned first_length = 0;
    unsigned first_write = 0;
    unsigned first_state = 0;
    unsigned first_bus = 0;

    for (unsigned opcode = 0; opcode < 256u; opcode++) {
        uint8_t expected_bytes = 0;
        uint8_t expected_cycles = 0;
        unsigned writes = 0;
        int bad = 0;
        int rc;

        if (!unused_opcode_expect((uint8_t)opcode, &expected_bytes,
                                  &expected_cycles)) {
            continue;
        }
        holes++;

        memset(s_cpu_mem, 0, sizeof(s_cpu_mem));
        s_cpu_mem[0x0200] = (uint8_t)opcode;
        s_cpu_mem[0x0201] = 0x21;
        s_cpu_mem[0x0202] = 0x43;
        s_cpu_mem[0x0203] = 0xEA;
        s_cpu_mem[0x0021] = 0x5A;
        s_cpu_mem[0x4321] = 0x3C;
        s_cpu_mem[0xFF21] = 0xC3;
        s_cpu_mem[0xFFFF] = 0x69;

        memset(&init, 0, sizeof(init));
        init.pc = 0x0200;
        init.a = 0x12;
        init.x = 0x34;
        init.y = 0x56;
        init.s = 0x78;
        init.p = qe6502_flag_UN | qe6502_flag_C | qe6502_flag_Z |
                 qe6502_flag_I | qe6502_flag_D | qe6502_flag_V |
                 qe6502_flag_N;

        rc = trace_instruction(s_cpu_mem, &init, trace, 16, &cycles, &cpu);
        if (rc == -2) {
            if (jam_fail == 0) {
                first_jam = opcode;
            }
            jam_fail++;
            failed++;
            continue;
        }
        if (rc != 0) {
            if (trace_fail == 0) {
                first_trace = opcode;
            }
            trace_fail++;
            failed++;
            continue;
        }

        if (cycles != expected_cycles) {
            if (cycle_fail == 0) {
                first_cycle = opcode;
            }
            cycle_fail++;
            bad = 1;
        }
        if (qe6502_get_pc(&cpu) !=
            (uint16_t)(0x0200u + expected_bytes)) {
            if (length_fail == 0) {
                first_length = opcode;
            }
            length_fail++;
            bad = 1;
        }
        for (size_t i = 0; i < (size_t)cycles && i < 16u; i++) {
            if (trace[i].is_write) {
                writes = 1;
                break;
            }
        }
        if (writes) {
            if (write_fail == 0) {
                first_write = opcode;
            }
            write_fail++;
            bad = 1;
        }
        if (opcode == 0x5Cu) {
            static const uint16_t nop5c_reads[8] = {
                0x0200, 0x0201, 0x0202, 0xFF21,
                0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF,
            };
            int bus_bad = cycles != 8u;

            for (size_t i = 0; !bus_bad && i < 8u; i++) {
                if (trace[i].address != nop5c_reads[i] ||
                    trace[i].is_write || trace[i].data !=
                        (i == 0 ? 0x5Cu :
                         i == 1 ? 0x21u :
                         i == 2 ? 0x43u :
                         i == 3 ? 0xC3u : 0x69u)) {
                    bus_bad = 1;
                }
            }
            if (bus_bad) {
                if (bus_fail == 0) {
                    first_bus = opcode;
                }
                bus_fail++;
                bad = 1;
            }
        }
        if (qe6502_get_a(&cpu) != init.a ||
            qe6502_get_x(&cpu) != init.x ||
            qe6502_get_y(&cpu) != init.y ||
            qe6502_get_s(&cpu) != init.s ||
            qe6502_get_p(&cpu) != init.p) {
            if (state_fail == 0) {
                first_state = opcode;
            }
            state_fail++;
            bad = 1;
        }
        if (bad) {
            failed++;
        }
    }

    if (holes != 78u || failed != 0u) {
        failf(ctx,
              "65C12 undefined opcode proof failed: %u/%u holes bad; "
              "jam=%u(0x%02X) trace=%u(0x%02X) cycles=%u(0x%02X) "
              "length=%u(0x%02X) write=%u(0x%02X) state=%u(0x%02X) "
              "bus=%u(0x%02X)",
              failed, holes,
              jam_fail, first_jam,
              trace_fail, first_trace,
              cycle_fail, first_cycle,
              length_fail, first_length,
              write_fail, first_write,
              state_fail, first_state,
              bus_fail, first_bus);
        return;
    }

    passf(ctx,
          "all %u 65C12 unused opcodes act as NOPs with the expected length "
          "and cycles, no writes, no jam and unchanged registers/flags",
          holes);
}

static void test_pi_throughput_proof(bbc_test_context_t *ctx)
{
    const bbc_platform_t *platform = bbc_platform_current();
    uint64_t cycles = 0;
    uint64_t elapsed_ns = 0;
    uint64_t mhz100;
    uint16_t final_pc = 0;
    int ok;

    if (platform->kind == NULL || strcmp(platform->kind, "pi") != 0) {
        bbc_test_not_run(ctx,
                         "NOT RUN: Pi 3B+ throughput proof needs the Pi "
                         "Circle platform backend on real hardware; this is "
                         "a host or QEMU build");
        return;
    }

    ok = run_klaus_test(s_klaus_functional_rom, KLAUS_FUNCTIONAL_SUCCESS,
                        KLAUS_FUNCTIONAL_EXPECTED_CYCLES, s_cpu_model,
                        &cycles, &elapsed_ns, &final_pc);
    mhz100 = mhz_hundredths(cycles, elapsed_ns);
    bbc_test_set_metrics(ctx, cycles, elapsed_ns);

    if (!ok) {
        failf(ctx,
              "65C12 core did not reach Klaus functional success on the Pi: "
              "final PC=0x%04X cycles=%llu elapsed_us=%llu",
              final_pc, (unsigned long long)cycles,
              (unsigned long long)(elapsed_ns / 1000ull));
        return;
    }
    if (mhz100 < 800ull) {
        failf(ctx,
              "65C12 core on the Pi reached Klaus functional success but "
              "throughput is %llu.%02llu MHz, below the 8.00 MHz minimum; "
              "cycles=%llu elapsed_us=%llu",
              (unsigned long long)(mhz100 / 100ull),
              (unsigned long long)(mhz100 % 100ull),
              (unsigned long long)cycles,
              (unsigned long long)(elapsed_ns / 1000ull));
        return;
    }
    passf(ctx,
          "65C12 core on the Pi reached Klaus functional success at 0x%04X; "
          "cycles=%llu; throughput=%llu.%02llu MHz (minimum 8.00 MHz); "
          "elapsed_us=%llu",
          KLAUS_FUNCTIONAL_SUCCESS, (unsigned long long)cycles,
          (unsigned long long)(mhz100 / 100ull),
          (unsigned long long)(mhz100 % 100ull),
          (unsigned long long)(elapsed_ns / 1000ull));
}

static void test_80186_startup(bbc_test_context_t *ctx)
{
    bbc_test_not_run(ctx,
                     "NOT RUN: 80186 core is not integrated yet; this proof "
                     "is completed in Phase 0.3 and Phase 4");
}

static void test_host_environment(bbc_test_context_t *ctx)
{
    const bbc_platform_t *platform = bbc_platform_current();
    char info[BBC_DETAIL_MAX];

    info[0] = '\0';
    if (platform->describe != NULL) {
        platform->describe(info, sizeof(info));
    }
    passf(ctx, "C17 proof runner built and running; %s", info);
}

static void test_trace_ring(bbc_test_context_t *ctx)
{
    bbc_trace_ring_t ring;
    bbc_trace_event_t event;
    bbc_trace_event_t last[4];
    size_t n;

    bbc_trace_init(&ring);
    for (uint64_t i = 0; i < BBC_TRACE_CAPACITY + 5u; i++) {
        memset(&event, 0, sizeof(event));
        event.tick = i;
        event.pc = (uint16_t)i;
        event.address = (uint16_t)(0x0200u + i);
        event.data = (uint8_t)i;
        bbc_trace_add(&ring, event);
    }
    n = bbc_trace_last(&ring, last, 4);
    if (ring.count != BBC_TRACE_CAPACITY || n != 4 ||
        last[0].tick != BBC_TRACE_CAPACITY + 1u ||
        last[3].tick != BBC_TRACE_CAPACITY + 4u) {
        failf(ctx,
              "trace ring failed: count=%zu n=%zu first=%llu last=%llu",
              ring.count, n, (unsigned long long)last[0].tick,
              (unsigned long long)last[3].tick);
        return;
    }
    passf(ctx,
          "trace ring keeps the last %u events and returns them oldest first",
          (unsigned)BBC_TRACE_CAPACITY);
}

static void run_platform_proof(bbc_test_context_t *ctx, const char *proof_id)
{
    const bbc_platform_t *platform = bbc_platform_current();

    if (platform->run_platform_proof == NULL) {
        bbc_test_not_run(ctx,
                         "NOT RUN: no platform backend is linked for this proof");
        return;
    }
    platform->run_platform_proof(ctx, proof_id);
}

static void test_pi3b_boot(bbc_test_context_t *ctx)
{
    run_platform_proof(ctx, "pi3b.boot");
}

static void test_pi3b_hdmi_720p50(bbc_test_context_t *ctx)
{
    run_platform_proof(ctx, "pi3b.hdmi_720p50");
}

static void test_pi3b_audio_48k(bbc_test_context_t *ctx)
{
    run_platform_proof(ctx, "pi3b.audio_48khz_960_samples");
}

static void test_pi3b_usb_hid(bbc_test_context_t *ctx)
{
    run_platform_proof(ctx, "pi3b.usb_hid_hotplug");
}

static void test_pi3b_sd_fat(bbc_test_context_t *ctx)
{
    run_platform_proof(ctx, "pi3b.sd_fat");
}

static void test_pi3b_cores_timer(bbc_test_context_t *ctx)
{
    run_platform_proof(ctx, "pi3b.four_cores_timer");
}

static void test_pi3b_soak_30min(bbc_test_context_t *ctx)
{
    run_platform_proof(ctx, "pi3b.soak_30min");
}

static void test_pi5_hdmi50(bbc_test_context_t *ctx)
{
    run_platform_proof(ctx, "pi5.hdmi_50hz");
}

static void test_pi5_services(bbc_test_context_t *ctx)
{
    run_platform_proof(ctx, "pi5.usb_sd_audio_cores");
}

static const bbc_test_case_t s_phase0_cases[] = {
    {"phase0", "phase0.host.environment", "phase0,host,platform",
     test_host_environment},
    {"phase0", "phase0.harness.trace_ring", "phase0,harness",
     test_trace_ring},
    {"phase0", "phase0.cpu.65c12_klaus_functional", "phase0,cpu,65c12",
     test_klaus_functional},
    {"phase0", "phase0.cpu.65c12_klaus_extended", "phase0,cpu,65c12",
     test_klaus_extended},
    {"phase0", "phase0.cpu.65c12_decimal_timing", "phase0,cpu,65c12",
     test_decimal_timing},
    {"phase0", "phase0.cpu.65c12_interrupt_decimal", "phase0,cpu,65c12",
     test_interrupt_decimal},
    {"phase0", "phase0.cpu.65c12_bus_timing", "phase0,cpu,65c12",
     test_bus_timing},
    {"phase0", "phase0.cpu.65c12_undefined_opcode", "phase0,cpu,65c12",
     test_undefined_opcode},
    {"phase0", "phase0.cpu.65c12_rmw_page_crossing", "phase0,cpu,65c12",
     test_rmw_page_crossing},
    {"phase0", "phase0.cpu.65c12_rmw_timing_all_modes", "phase0,cpu,65c12",
     test_rmw_timing_all_modes},
    {"phase0", "phase0.cpu.65c12_page_cross_read_timing", "phase0,cpu,65c12",
     test_page_cross_read_timing},
    {"phase0", "phase0.cpu.65c12_bus_cycle_trace", "phase0,cpu,65c12",
     test_bus_cycle_trace},
    {"phase0", "phase0.cpu.65c12_pi_throughput", "phase0,cpu,65c12,pi3b",
     test_pi_throughput_proof},
    {"phase0", "phase0.cpu.80186_startup", "phase0,cpu,80186",
     test_80186_startup},
    {"phase0", "phase0.platform.pi3b.boot", "phase0,pi,platform",
     test_pi3b_boot},
    {"phase0", "phase0.platform.pi3b.hdmi_720p50", "phase0,pi,platform",
     test_pi3b_hdmi_720p50},
    {"phase0", "phase0.platform.pi3b.audio_48k", "phase0,pi,platform",
     test_pi3b_audio_48k},
    {"phase0", "phase0.platform.pi3b.usb_hid", "phase0,pi,platform",
     test_pi3b_usb_hid},
    {"phase0", "phase0.platform.pi3b.sd_fat", "phase0,pi,platform",
     test_pi3b_sd_fat},
    {"phase0", "phase0.platform.pi3b.cores_timer", "phase0,pi,platform",
     test_pi3b_cores_timer},
    {"phase0", "phase0.platform.pi3b.soak_30min", "phase0,pi,platform",
     test_pi3b_soak_30min},
    {"phase0", "phase0.platform.pi5.hdmi50", "phase0,pi,platform",
     test_pi5_hdmi50},
    {"phase0", "phase0.platform.pi5.services", "phase0,pi,platform",
     test_pi5_services},
};

static const bbc_test_suite_t s_suites[] = {
    {"phase0", s_phase0_cases,
     sizeof(s_phase0_cases) / sizeof(s_phase0_cases[0])},
};

const bbc_test_suite_t *bbc_test_suites(size_t *count)
{
    if (count != NULL) {
        *count = sizeof(s_suites) / sizeof(s_suites[0]);
    }
    return s_suites;
}
