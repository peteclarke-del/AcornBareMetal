#include "../../../src/emulator/bbc/bbc_machine.c"

#include <stdio.h>

static int failures;

#define CHECK(cond)                                                            \
    do                                                                         \
    {                                                                          \
        if (!(cond))                                                           \
        {                                                                      \
            printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);             \
            failures++;                                                        \
        }                                                                      \
    } while (0)

/* Runs a program from C000 until it spins at the JMP at its end, and returns
 * the machine. Writes in the program: each store is the last cycle of its
 * instruction. */
static bbc_machine_t *run(bbc_model_t model, const uint8_t *code, size_t len)
{
    static uint8_t rom[2u * BBC_MACHINE_ROM_SIZE];
    uint8_t *os = rom + BBC_MACHINE_ROM_SIZE;
    bbc_machine_t *m = bbc_machine_create();

    memset(rom, 0xEA, sizeof(rom));
    memcpy(os, code, len);
    os[0x3FFC] = 0x00;
    os[0x3FFD] = 0xC0;
    bbc_machine_set_model(m, model);
    CHECK(bbc_machine_load_system_rom(m, rom, sizeof(rom)) == 0);
    bbc_machine_reset(m, BBC_MACHINE_RESET_COLD);
    while (m->tick.address != 0xC000u + len - 3u || !qe6502_is_fetch(m->tick))
    {
        step_cpu(m, 0);
        if (m->cycles >= 20000u)
        {
            CHECK(0);
            break;
        }
    }
    return m;
}

static void test_events(bbc_model_t model)
{
    /* LDA #1 / STA &FE20 / LDA #&17 / STA &FE21 / LDA #1 / STA &FE20 /
     * LDA #&4E / STA &FE01 (R0 selected: address register still 0) /
     * JMP self */
    static const uint8_t code[] = {
        0xA9, 0x01, 0x8D, 0x20, 0xFE,
        0xA9, 0x17, 0x8D, 0x21, 0xFE,
        0xA9, 0x01, 0x8D, 0x20, 0xFE,
        0xA9, 0x4E, 0x8D, 0x01, 0xFE,
        0x4C, 0x14, 0xC0 };
    bbc_machine_t *m = run(model, code, sizeof(code));
    const bbc_vidlog_t *log = &m->vlog[m->vlog_cur];

    CHECK(log->count == 3);
    CHECK(log->ev[0].kind == BBC_VEV_ULA && log->ev[0].value == 1);
    CHECK(log->ev[1].kind == BBC_VEV_PALETTE && log->ev[1].value == 0x17);
    /* The second ULA write repeats the value and is dropped. */
    CHECK(log->ev[2].kind == BBC_VEV_CRTC && log->ev[2].reg == 0 &&
          log->ev[2].value == 0x4E);
    CHECK(log->ev[0].cycle < log->ev[1].cycle);
    /* LDA # is 2 cycles and STA abs 4 from the reset fetch; the write is the
     * last bus cycle of the STA. */
    CHECK(log->ev[1].cycle - log->ev[0].cycle == 6);
    CHECK(log->ev[2].cycle - log->ev[1].cycle >= 12);
    CHECK(m->video_ula_palette[1] == 0x17);
    free(m);
}

static void test_frame_swap(void)
{
    static const uint8_t code[] = { 0xA9, 0x05, 0x8D, 0x20, 0xFE, 0x4C, 0x05, 0xC0 };
    bbc_machine_t *m = run(BBC_MODEL_B, code, sizeof(code));

    CHECK(m->vlog[m->vlog_cur].count == 1);
    bbc_machine_run_field(m);
    {
        const bbc_vidlog_t *now = &m->vlog[m->vlog_cur];
        const bbc_vidlog_t *last = &m->vlog[m->vlog_cur ^ 1u];

        CHECK(now->count == 0);
        CHECK(now->ula_control == 5);
        CHECK(last->count <= 1);
        CHECK(m->vlog_start % 40000u == 0);
    }
    free(m);
}

int main(void)
{
    test_events(BBC_MODEL_B);
    test_events(BBC_MODEL_MASTER128);
    test_frame_swap();
    if (failures) {
        printf("%d failures\n", failures);
        return 1;
    }
    printf("bbc_vidlog_test: ok\n");
    return 0;
}
