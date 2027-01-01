#include "acorn_machine.h"
#include "bbc_machine_internal.h"
#include "bytes_equal.h"
#include "disc_hfe.h"
#include "disc_image.h"
#include "elk_machine.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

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

static void test_bbc(void)
{
    acorn_machine_t *m = acorn_machine_create(ACORN_BBC);
    char text[4096];

    CHECK(m != NULL);
    CHECK(acorn_machine_kind(m) == ACORN_BBC);
    CHECK(acorn_machine_bbc(m) != NULL);
    CHECK(acorn_machine_elk(m) == NULL);
    CHECK(acorn_machine_field_cycles(m) == 40000u);
    acorn_machine_reset(m, BBC_MACHINE_RESET_COLD);
    acorn_machine_run_cycles(m, 1000);
    CHECK(acorn_machine_cycles(m) >= 1000);
    acorn_machine_run_field(m);
    CHECK(acorn_machine_field_count(m) >= 1);
    acorn_machine_text_snapshot(m, text, sizeof text);
    CHECK(acorn_machine_keys_pending(m) == 0);
    acorn_machine_destroy(m);
    acorn_machine_destroy(NULL);
}

/* A program that prints through its own WRCHV routine once the field tick has
 * seen the vector; the grid then holds the text, and teletext still reads
 * screen memory. */
static void test_bbc_text(void)
{
    static const uint8_t code[] = {
        0xA9, 0x00, 0x8D, 0x0E, 0x02, 0xA9, 0xC2, 0x8D, 0x0F, 0x02, /* vector */
        0xA2, 0x00,             /* C00A: LDX #0 */
        0xBD, 0x00, 0xC1,       /* C00C: LDA &C100,X */
        0xF0, 0x07,             /* BEQ C018 */
        0x20, 0x00, 0xC2,       /* JSR &C200 */
        0xE8,                   /* INX */
        0x4C, 0x0C, 0xC0,       /* JMP C00C */
        0x4C, 0x0A, 0xC0        /* C018: JMP C00A */
    };
    uint8_t rom[16384] = {0};
    acorn_machine_t *m = acorn_machine_create(ACORN_BBC);
    bbc_machine_t *bbc = acorn_machine_bbc(m);
    char text[4096];

    memcpy(rom, code, sizeof code);
    memcpy(rom + 0x100, "HELLO\0", 6);
    rom[0x200] = 0x60;
    rom[0x3FFC] = 0x00;
    rom[0x3FFD] = 0xC0;
    acorn_machine_load_system_rom(m, rom, sizeof rom);
    acorn_machine_reset(m, BBC_MACHINE_RESET_COLD);
    for (int i = 0; i < 3; i++)
        acorn_machine_run_field(m);
    acorn_machine_text_snapshot(m, text, sizeof text);
    CHECK(strstr(text, "HELLOHELLO") != NULL);
    CHECK(acorn_machine_text_contains(m, "HELLO") != 0);
    /* Teletext is read from the screen RAM, not from the print stream. */
    bbc->video_ula_control = 2u;
    memset(bbc->base + 0x7C00, ' ', 1024);
    memcpy(bbc->base + 0x7C00, "TELETEXT", 8);
    acorn_machine_text_snapshot(m, text, sizeof text);
    CHECK(strncmp(text, "TELETEXT", 8) == 0);
    acorn_machine_destroy(m);
}

/* An empty image takes the tape out; a capture puts it back. */
static void test_bbc_tape(void)
{
    static const uint8_t none[1] = {0};
    acorn_machine_t *m = acorn_machine_create(ACORN_BBC);
    bbc_machine_t *bbc = acorn_machine_bbc(m);

    CHECK(acorn_machine_load_tape(m, (const uint8_t *)"1000 1\n", 7, NULL, 0) == 0);
    CHECK(bbc->tape_attached != 0);
    CHECK(acorn_machine_load_tape(m, none, 0, NULL, 0) == 0);
    CHECK(bbc->tape_attached == 0);
    acorn_machine_destroy(m);
}

static void test_electron(void)
{
    acorn_machine_t *m = acorn_machine_create(ACORN_ELECTRON);

    CHECK(m != NULL);
    CHECK(acorn_machine_kind(m) == ACORN_ELECTRON);
    CHECK(acorn_machine_bbc(m) == NULL);
    CHECK(acorn_machine_elk(m) != NULL);
    CHECK(acorn_machine_field_cycles(m) == 39936u);
    acorn_machine_reset(m, BBC_MACHINE_RESET_COLD);
    acorn_machine_run_field(m);
    CHECK(acorn_machine_field_count(m) == 1);
    CHECK(acorn_machine_cycles(m) >= 39936u);
    CHECK(acorn_machine_key_named(m, "return", 1) == 0);
    CHECK(acorn_machine_key_named(m, "no such key", 1) == -1);
    CHECK(acorn_machine_keys_pending(m) == 1);
    acorn_machine_destroy(m);
}

static void test_spaces(acorn_kind_t kind, bbc_model_t model, int plus)
{
    acorn_machine_t *m = acorn_machine_create(kind);
    uint8_t in[4] = {0x11, 0x22, 0x33, 0x44};
    uint8_t out[4];

    CHECK(m != NULL);
    if (kind == ACORN_BBC)
    {
        bbc_machine_set_model(acorn_machine_bbc(m), model);
    }
    acorn_machine_reset(m, BBC_MACHINE_RESET_COLD);
    /* RAM round trip, visible through the CPU view. */
    CHECK(acorn_machine_poke(m, ACORN_SPACE_RAM, 0, 0x0400, in, 4) == 0);
    CHECK(acorn_machine_peek(m, ACORN_SPACE_RAM, 0, 0x0400, out, 4) == 0);
    CHECK(memcmp(in, out, 4) == 0);
    memset(out, 0, sizeof out);
    CHECK(acorn_machine_peek(m, ACORN_SPACE_CPU, 0, 0x0400, out, 4) == 0);
    CHECK(memcmp(in, out, 4) == 0);
    /* CPU poke lands in RAM. */
    in[0] = 0x99;
    CHECK(acorn_machine_poke(m, ACORN_SPACE_CPU, 0, 0x0500, in, 1) == 0);
    CHECK(acorn_machine_peek(m, ACORN_SPACE_RAM, 0, 0x0500, out, 1) == 0);
    CHECK(out[0] == 0x99);
    /* Ranges that leave the space fail and leave the buffer alone. */
    out[0] = 0x5A;
    CHECK(acorn_machine_peek(m, ACORN_SPACE_RAM, 0, 0x7FFE, out, 4) == -1);
    CHECK(acorn_machine_peek(m, ACORN_SPACE_CPU, 0, 0xFFFE, out, 4) == -1);
    CHECK(out[0] == 0x5A);
    CHECK(acorn_machine_peek(m, ACORN_SPACE_RAM, 7, 0, out, 1) == -1);
    /* The OS ROM reads but does not take writes. */
    CHECK(acorn_machine_peek(m, ACORN_SPACE_MOS, 0, 0, out, 4) == 0);
    CHECK(acorn_machine_poke(m, ACORN_SPACE_MOS, 0, 0, in, 1) == -1);
    CHECK(acorn_machine_peek(m, ACORN_SPACE_MOS, 0, 0x3FFF, out, 2) == -1);
    /* An empty slot is absent; a missing space is refused. */
    CHECK(acorn_machine_peek(m, ACORN_SPACE_ROM, 16, 0, out, 1) == -1);
    CHECK(acorn_machine_peek(m, ACORN_SPACE_ROM, -1, 0, out, 1) == -1);
    if (plus)
    {
        CHECK(acorn_machine_poke(m, ACORN_SPACE_SHADOW, 0, 0x4FFF, in, 1) == 0);
        CHECK(acorn_machine_poke(m, ACORN_SPACE_SHADOW, 0, 0x5000, in, 1) == -1);
        CHECK(acorn_machine_poke(m, ACORN_SPACE_ANDY, 0, 0, in, 4) == 0);
        CHECK(acorn_machine_peek(m, ACORN_SPACE_ANDY, 0, 0, out, 4) == 0);
        CHECK(out[0] == 0x99);
        CHECK(acorn_machine_poke(m, ACORN_SPACE_HAZEL, 0, 0x1FFF, in, 1) == 0);
        CHECK(acorn_machine_poke(m, ACORN_SPACE_HAZEL, 0, 0x2000, in, 1) == -1);
    }
    else
    {
        CHECK(acorn_machine_peek(m, ACORN_SPACE_SHADOW, 0, 0, out, 1) == -1);
        CHECK(acorn_machine_peek(m, ACORN_SPACE_ANDY, 0, 0, out, 1) == -1);
        CHECK(acorn_machine_peek(m, ACORN_SPACE_HAZEL, 0, 0, out, 1) == -1);
    }
    CHECK(acorn_machine_peek(NULL, ACORN_SPACE_RAM, 0, 0, out, 1) == -1);
    acorn_machine_destroy(m);
}

static acorn_machine_t *make_io_machine(acorn_kind_t kind, bbc_model_t model)
{
    acorn_machine_t *m = acorn_machine_create(kind);

    if (kind == ACORN_BBC)
    {
        bbc_machine_set_model(acorn_machine_bbc(m), model);
    }
    acorn_machine_reset(m, BBC_MACHINE_RESET_COLD);
    acorn_machine_run_field(m);
    acorn_machine_run_field(m);
    return m;
}

/* Reading the I/O space must not change the machine: a twin that was read
 * every which way runs on exactly as one that was not. */
static void test_io_peek(acorn_kind_t kind, bbc_model_t model)
{
    acorn_machine_t *a = make_io_machine(kind, model);
    acorn_machine_t *b = make_io_machine(kind, model);
    uint8_t io1[0x300];
    uint8_t io2[0x300];
    uint8_t va[0x10000];
    uint8_t vb[0x10000];

    CHECK(acorn_machine_peek(a, ACORN_SPACE_IO, 0, 0xFBFF, io1, 1) == -1);
    CHECK(acorn_machine_peek(a, ACORN_SPACE_IO, 0, 0xFC00, io1, 0x301) == -1);
    CHECK(acorn_machine_peek(a, ACORN_SPACE_IO, 1, 0xFC00, io1, 1) == -1);
    CHECK(acorn_machine_poke(a, ACORN_SPACE_IO, 0, 0xFE00, io1, 1) == -1);
    for (int pass = 0; pass < 3; pass++)
    {
        CHECK(acorn_machine_peek(a, ACORN_SPACE_IO, 0, 0xFC00, io1,
                                 sizeof io1) == 0);
        CHECK(acorn_machine_peek(a, ACORN_SPACE_IO, 0, 0xFC00, io2,
                                 sizeof io2) == 0);
        CHECK(memcmp(io1, io2, sizeof io1) == 0);
    }
    acorn_machine_run_field(a);
    acorn_machine_run_field(b);
    CHECK(acorn_machine_peek(a, ACORN_SPACE_CPU, 0, 0, va, sizeof va) == 0);
    CHECK(acorn_machine_peek(b, ACORN_SPACE_CPU, 0, 0, vb, sizeof vb) == 0);
    CHECK(memcmp(va, vb, sizeof va) == 0);
    CHECK(acorn_machine_pc(a) == acorn_machine_pc(b));
    CHECK(acorn_machine_cycles(a) == acorn_machine_cycles(b));
    acorn_machine_destroy(a);
    acorn_machine_destroy(b);
}

/* A machine with no system ROM runs a program placed in RAM; run it for a
 * fixed number of cycles and report where the PC is. */
static uint16_t pc_after(acorn_machine_t *m, uint16_t addr, unsigned cycles)
{
    uint8_t prog[27];
    unsigned n = 0;

    /* LDA addr, eight times, then JMP back to the start. */
    for (int i = 0; i < 8; i++)
    {
        prog[n++] = 0xAD;
        prog[n++] = (uint8_t)addr;
        prog[n++] = (uint8_t)(addr >> 8);
    }
    prog[n++] = 0x4C;
    prog[n++] = 0x00;
    prog[n++] = 0x04;
    CHECK(acorn_machine_poke(m, ACORN_SPACE_CPU, 0, 0x0400, prog, n) == 0);
    CHECK(acorn_machine_set_reg(m, ACORN_REG_PC, 0x0400) == 0);
    acorn_machine_run_cycles(m, cycles);
    return acorn_machine_pc(m);
}

static void test_tube_fit(bbc_model_t model)
{
    acorn_machine_t *m = make_io_machine(ACORN_BBC, model);
    tube_t *t = tube_create(&tube_def_65c02, NULL, TUBE_RUN_SAME);
    uint8_t v;
    uint8_t probe = 0x80 | 0x3f;
    uint8_t acccon;
    int ext = model == BBC_MODEL_MASTER128;

    CHECK(t != NULL);
    CHECK(acorn_machine_tube(m) == NULL);
    CHECK(acorn_machine_peek(m, ACORN_SPACE_IO, 0, 0xFEE0, &v, 1) == 0);
    CHECK(v >= 0xFE);

    /* A Tube fitted after the machine has run takes the same path. */
    CHECK(pc_after(m, 0xFE4D, 300) != 0);
    acorn_machine_set_tube(m, t, 0);
    CHECK(acorn_machine_tube(m) == t);

    /* The MOS probe: set every control bit, read them back. */
    CHECK(acorn_machine_poke(m, ACORN_SPACE_CPU, 0, 0xFEE0, &probe, 1) == 0);
    CHECK(acorn_machine_peek(m, ACORN_SPACE_IO, 0, 0xFEE0, &v, 1) == 0);
    CHECK((v & 0x3f) == 0x3f);

    /* A Tube access runs at 2 MHz, like ROM select, not at the VIAs' 1 MHz. */
    {
        uint16_t fast = pc_after(m, 0xFE30, 300);
        uint16_t tube = pc_after(m, 0xFEE1, 300);
        CHECK(fast == tube);
        CHECK(pc_after(m, 0xFE4D, 300) != tube);
    }

    /* A Master's internal Tube answers only with ACCCON bit 4 set. */
    if (ext)
    {
        acorn_machine_set_tube(m, t, 1);
        CHECK(acorn_machine_peek(m, ACORN_SPACE_IO, 0, 0xFEE0, &v, 1) == 0);
        CHECK(v >= 0xFE);
        acccon = 0x10;
        CHECK(acorn_machine_poke(m, ACORN_SPACE_CPU, 0, 0xFE34, &acccon, 1) == 0);
        CHECK(acorn_machine_peek(m, ACORN_SPACE_IO, 0, 0xFEE0, &v, 1) == 0);
        CHECK((v & 0x3f) == 0x3f);
    }
    acorn_machine_set_tube(m, NULL, 0);
    CHECK(acorn_machine_tube(m) == NULL);
    CHECK(pc_after(m, 0xFE4D, 300) != 0);
    acorn_machine_destroy(m);
}

/* The AP5's Tube window is &FCE0 to &FCEF and exists only with the AP5. */
static void test_tube_ap5(void)
{
    acorn_machine_t *m = make_io_machine(ACORN_ELECTRON, BBC_MODEL_B);
    tube_t *t = tube_create(&tube_def_65c02, NULL, TUBE_RUN_SAME);
    uint8_t v;
    uint8_t probe = 0x80 | 0x3f;
    uint8_t clear = 0x3f;

    CHECK(t != NULL);
    acorn_machine_set_tube(m, t, 0);
    CHECK(acorn_machine_tube(m) == t);
    CHECK(acorn_machine_poke(m, ACORN_SPACE_CPU, 0, 0xFCE0, &clear, 1) == 0);
    CHECK(acorn_machine_peek(m, ACORN_SPACE_IO, 0, 0xFCE0, &v, 1) == 0);
    CHECK((v & 0x3f) == 0x3f);

    acorn_machine_set_expansions(m, ELK_EXP_AP5);
    CHECK(acorn_machine_poke(m, ACORN_SPACE_CPU, 0, 0xFCE0, &clear, 1) == 0);
    CHECK(acorn_machine_peek(m, ACORN_SPACE_IO, 0, 0xFCE0, &v, 1) == 0);
    CHECK((v & 0x3f) == 0);
    CHECK(acorn_machine_poke(m, ACORN_SPACE_CPU, 0, 0xFCE0, &probe, 1) == 0);
    CHECK(acorn_machine_peek(m, ACORN_SPACE_IO, 0, 0xFCE0, &v, 1) == 0);
    CHECK((v & 0x3f) == 0x3f);
    CHECK(acorn_machine_peek(m, ACORN_SPACE_IO, 0, 0xFCE8, &v, 1) == 0);
    CHECK((v & 0x3f) == 0x3f);
    acorn_machine_destroy(m);
}

/* A second processor and a bus device that count their resets. */
static unsigned cpu_resets;
static unsigned dev_resets[2];

static void c_reset(tube_cpu_t *c) { (void)c; cpu_resets++; }
static uint32_t c_run(tube_cpu_t *c, uint32_t budget) { (void)c; return budget; }
static int c_load(tube_cpu_t *c, const uint8_t *d, size_t n) { (void)c; (void)d; (void)n; return 0; }
static uint8_t c_peek(const tube_cpu_t *c, uint32_t a) { (void)c; (void)a; return 0; }
static void c_poke(tube_cpu_t *c, uint32_t a, uint8_t v) { (void)c; (void)a; (void)v; }
static void c_destroy(tube_cpu_t *c) { free(c); }

static const tube_cpu_ops_t count_ops = { c_reset, c_run, c_load, c_peek, c_poke, c_destroy };

static tube_cpu_t *c_create(tube_ula_t *u, const tube_cpu_cfg_t *cfg)
{
    tube_cpu_t *c = (tube_cpu_t *)calloc(1, sizeof *c);

    (void)u;
    (void)cfg;
    c->ops = &count_ops;
    c->clock_hz = 3000000u;
    return c;
}

static const tube_cpu_def_t count_def = { "count", "count", TUBE_HOST_ALL, 3000000u, 3000000u, 64, 0, c_create };

static void d_reset(void *ctx, int cold)
{
    (void)ctx;
    dev_resets[cold != 0]++;
}

/* The reset line runs to the Tube and the 1 MHz bus: BREAK restarts the
 * second processor and clears the Tube registers, and tells each bus device
 * it was a warm reset. */
static void test_break_expansions(acorn_kind_t kind, bbc_model_t model)
{
    acorn_machine_t *m = make_io_machine(kind, model);
    tube_t *t = tube_create(&count_def, NULL, TUBE_RUN_SAME);
    bus1m_t *bus = bus1m_create(BUS1M_WIDE);
    bus1m_device_t d = {0};

    d.id = "count";
    d.fred_lo = d.fred_hi = 0xFC50u;
    d.reset = d_reset;
    CHECK(bus1m_add(bus, &d) == 0);
    CHECK(acorn_machine_set_bus(m, bus) == 0);
    acorn_machine_set_tube(m, t, 0);
    acorn_machine_run_field(m);

    tube_ula_host_write(&t->ula, 0, 0x80 | 0x1f);
    tube_ula_host_write(&t->ula, 1, 0x55);
    CHECK((tube_ula_host_read(&t->ula, 0, 0) & 0x1f) == 0x1f);
    cpu_resets = dev_resets[0] = dev_resets[1] = 0;
    acorn_machine_reset(m, BBC_MACHINE_RESET_BREAK);
    CHECK(cpu_resets == 1);
    CHECK(dev_resets[0] == 1 && dev_resets[1] == 0);
    CHECK((tube_ula_host_read(&t->ula, 0, 0) & 0x3f) == 0);
    CHECK((tube_ula_para_read(&t->ula, 0) & 0x80) == 0);
    acorn_machine_run_field(m);

    acorn_machine_reset(m, BBC_MACHINE_RESET_COLD);
    CHECK(cpu_resets == 2);
    CHECK(dev_resets[0] == 1 && dev_resets[1] == 1);
    acorn_machine_destroy(m);
}

static void tone(void *ctx, int32_t *lr, unsigned frames)
{
    (void)ctx;
    for (unsigned i = 0; i < frames; i++)
    {
        lr[2 * i] += 100;
        lr[2 * i + 1] += 100000; /* past the 16-bit range */
    }
}

/* The stereo take puts the machine's sound on both sides and adds the bus
 * devices', clipped. */
static void test_stereo(acorn_kind_t kind)
{
    acorn_machine_t *m = make_io_machine(kind, BBC_MODEL_B);
    int16_t mono[2048];
    int16_t lr[4096];
    size_t n;

    acorn_machine_reset(m, BBC_MACHINE_RESET_COLD);
    acorn_machine_run_field(m);
    n = acorn_machine_take_audio_stereo(m, lr, 2048);
    CHECK(n > 0 && n <= 2048);
    for (size_t i = 0; i < n; i++)
    {
        CHECK(lr[2 * i] == lr[2 * i + 1]);
    }
    {
        bus1m_t *bus = bus1m_create(BUS1M_WIDE);
        bus1m_device_t d = {0};

        d.id = "tone";
        d.fred_lo = d.fred_hi = 0xFC50u;
        d.audio = tone;
        CHECK(bus1m_add(bus, &d) == 0);
        CHECK(acorn_machine_set_bus(m, bus) == 0);
    }
    acorn_machine_run_field(m);
    n = acorn_machine_take_audio_stereo(m, lr, 2048);
    CHECK(n > 0);
    for (size_t i = 0; i < n; i++)
    {
        CHECK(lr[2 * i + 1] == 32767);
        CHECK(lr[2 * i] != lr[2 * i + 1]);
    }
    (void)mono;
    acorn_machine_destroy(m);
}

/* A counting loop in RAM: INC zp; JMP. With the CPU at N ticks per hardware
 * cycle it counts N times as fast over the same hardware time, a reset keeps
 * the ratio, and the hardware cycle count does not depend on it. */
static unsigned count_after(acorn_kind_t kind, unsigned ratio,
                            unsigned cycles, uint64_t *hw, uint64_t *ticks)
{
    static const uint8_t prog[] = {0xE6, 0x80, 0x4C, 0x00, 0x04};
    acorn_machine_t *m = acorn_machine_create(kind);
    uint8_t n = 0;
    unsigned got = 0;

    acorn_machine_set_overclock(m, ratio);
    CHECK(acorn_machine_overclock(m) == (ratio < 2u ? 1u : ratio));
    acorn_machine_reset(m, BBC_MACHINE_RESET_COLD);
    CHECK(acorn_machine_overclock(m) == (ratio < 2u ? 1u : ratio));
    CHECK(acorn_machine_poke(m, ACORN_SPACE_CPU, 0, 0x0400, prog,
                             sizeof prog) == 0);
    CHECK(acorn_machine_poke(m, ACORN_SPACE_CPU, 0, 0x0080, &n, 1) == 0);
    CHECK(acorn_machine_set_reg(m, ACORN_REG_PC, 0x0400) == 0);
    *hw = acorn_machine_cycles(m);
    acorn_machine_run_cycles(m, cycles);
    *hw = acorn_machine_cycles(m) - *hw;
    *ticks = kind == ACORN_BBC ? acorn_machine_bbc(m)->cpu_ticks : 0u;
    CHECK(acorn_machine_peek(m, ACORN_SPACE_CPU, 0, 0x0080, &n, 1) == 0);
    got = n;
    acorn_machine_destroy(m);
    return got;
}

static void test_overclock(void)
{
    uint64_t hw1, hw4, t1, t4;
    /* 8 cycles per pass: 25 passes in 200 cycles at 1x, 100 at 4x. */
    unsigned c1 = count_after(ACORN_BBC, 1, 200, &hw1, &t1);
    unsigned c4 = count_after(ACORN_BBC, 4, 200, &hw4, &t4);
    unsigned c8;
    uint64_t hw8, t8;

    CHECK(hw1 == 200u && hw4 == 200u);
    CHECK(t1 == 0u);
    CHECK(c1 >= 24u && c1 <= 26u);
    CHECK(c4 >= 4u * c1 - 4u && c4 <= 4u * c1 + 4u);
    CHECK(t4 > 3u * 200u);
    c8 = count_after(ACORN_BBC, 8, 100, &hw8, &t8);
    CHECK(hw8 == 100u && c8 >= 96u && c8 <= 104u);
}

/* The Electron's ULA holds a RAM access during display lines. The extra
 * ticks of an overclocked cycle are not held, so the loop runs at least
 * 3x as fast at 4x, over the same number of hardware cycles. */
static void test_overclock_electron(void)
{
    uint64_t hw1, hw4, t;
    unsigned c1 = count_after(ACORN_ELECTRON, 1, 400, &hw1, &t);
    unsigned c4 = count_after(ACORN_ELECTRON, 4, 400, &hw4, &t);

    CHECK(c1 > 0u);
    CHECK(hw1 == hw4);
    CHECK(c4 >= 3u * c1);
}

/* The MasterSD registers answer only with ACCCON bit 5 (IFJ) set and the
 * cartridge fitted; a byte stays busy until its clocks have run. */
static void test_mastersd(void)
{
    acorn_machine_t *m = make_io_machine(ACORN_BBC, BBC_MODEL_MASTER128);
    uint8_t ifj = 0x20;
    uint8_t ff = 0xFF;
    uint8_t v;

    CHECK(acorn_machine_peek(m, ACORN_SPACE_CPU, 0, 0xFC81, &v, 1) == 0);
    CHECK(v == 0xFF);
    acorn_machine_set_mastersd(m, 1);
    CHECK(acorn_machine_peek(m, ACORN_SPACE_CPU, 0, 0xFC81, &v, 1) == 0);
    CHECK(v == 0xFF);
    CHECK(acorn_machine_poke(m, ACORN_SPACE_CPU, 0, 0xFE34, &ifj, 1) == 0);
    CHECK(acorn_machine_peek(m, ACORN_SPACE_CPU, 0, 0xFC81, &v, 1) == 0);
    CHECK(v == 0);
    CHECK(acorn_machine_poke(m, ACORN_SPACE_CPU, 0, 0xFC80, &ff, 1) == 0);
    CHECK(acorn_machine_peek(m, ACORN_SPACE_CPU, 0, 0xFC81, &v, 1) == 0);
    CHECK(v == 1);
    acorn_machine_run_cycles(m, 300);
    CHECK(acorn_machine_peek(m, ACORN_SPACE_CPU, 0, 0xFC81, &v, 1) == 0);
    CHECK(v == 0);
    acorn_machine_set_mastersd(m, 0);
    CHECK(acorn_machine_peek(m, ACORN_SPACE_CPU, 0, 0xFC81, &v, 1) == 0);
    CHECK(v == 0xFF);
    acorn_machine_destroy(m);
}

static const acorn_hw_reg_t *hw_find(const acorn_hw_reg_t *r, int n, const char *name)
{
    for (int i = 0; i < n; i++)
    {
        if (strcmp(r[i].name, name) == 0)
        {
            return &r[i];
        }
    }
    return NULL;
}

static void test_hw_state(acorn_kind_t kind, bbc_model_t model)
{
    acorn_hw_reg_t r[ACORN_HW_MAX];
    acorn_machine_t *m = acorn_machine_create(kind);
    int n;
    int via;
    int ula;

    if (kind == ACORN_BBC)
    {
        bbc_machine_set_model(acorn_machine_bbc(m), model);
    }
    acorn_machine_reset(m, BBC_MACHINE_RESET_COLD);
    n = acorn_machine_hw_state(m, NULL, r);
    via = acorn_machine_hw_state(m, "via", r);
    ula = acorn_machine_hw_state(m, "ula", r);
    CHECK(n > 0 && n <= ACORN_HW_MAX);
    CHECK(ula > 0);
    CHECK(kind != ACORN_BBC || via == 24);
    CHECK(kind != ACORN_ELECTRON || via == 0);
    n = acorn_machine_hw_state(m, "paging", r);
    CHECK(n > 0 && hw_find(r, n, kind == ACORN_BBC ? "paging.romsel" : "paging.rompage") != NULL);
    CHECK(acorn_machine_hw_state(m, "nothing", r) == 0);
    acorn_machine_destroy(m);
}

/* The word compare agrees with memcmp at every length and difference. */
static void test_bytes_equal(void)
{
    uint8_t a[40];
    uint8_t b[40];

    for (unsigned i = 0; i < sizeof a; i++)
    {
        a[i] = b[i] = (uint8_t)(i * 7u + 1u);
    }
    for (size_t n = 0; n <= sizeof a; n++)
    {
        CHECK(acorn_bytes_equal(a, b, n));
        for (size_t at = 0; at < n; at++)
        {
            b[at] ^= 0x80u;
            CHECK(!acorn_bytes_equal(a, b, n));
            CHECK(acorn_bytes_equal(a, b, at));
            b[at] ^= 0x80u;
        }
    }
    CHECK(acorn_bytes_equal(a + 1, b + 1, 33));
}

/* HFE files are told from sector images by their contents, a sector image
 * that is given a track it cannot hold moves into the spare buffer, and the
 * boot check reads the catalogue through the tracks. */
static void test_track_discs(acorn_kind_t kind)
{
    static uint8_t hfe[2200000];
    static uint8_t spare[2200000];
    static uint8_t ssd[40 * 2560];
    static disc_track_t t;
    acorn_machine_t *m = acorn_machine_create(kind);
    uint8_t head[512];
    size_t size = 0;
    size_t hsize = disc_hfe_create(hfe, sizeof hfe, 40, 1, DISC_FM);
    disc_image_t *img;
    int adfs = 0;

    CHECK(m != NULL && hsize != 0);
    if (kind == ACORN_ELECTRON)
    {
        acorn_machine_set_expansions(m, ELK_EXP_PLUS3);
    }
    else
    {
        bbc_machine_set_model(acorn_machine_bbc(m), BBC_MODEL_B);
    }
    acorn_machine_reset(m, BBC_MACHINE_RESET_COLD);
    img = kind == ACORN_BBC ? &acorn_machine_bbc(m)->fdc.drive[0].img : NULL;

    CHECK(acorn_machine_insert_disc(m, 0, hfe, hsize, 1, BBC_DISC_DFS, 1) == 0);
    CHECK(acorn_machine_disc_image(m, 0, &size) == hfe && size == hsize);
    CHECK(img == NULL || img->format == DISC_HFE);
    acorn_machine_eject_disc(m, 0);

    /* A DFS title that starts like a signature is still a sector image. */
    memcpy(ssd, "FSD title", 9);
    memcpy(ssd + 256, "\0\0\0\0\0\0\x20", 7);
    CHECK(acorn_machine_insert_disc(m, 0, ssd, sizeof ssd, 1, BBC_DISC_DFS,
                                    1) == 0);
    CHECK(img == NULL || img->format == DISC_SECTOR);
    if (kind == ACORN_BBC)
    {
        CHECK(bbc_machine_disc_head(acorn_machine_bbc(m), 0, head, &adfs) == 1 &&
              head[256 + 6] == 0x20 && head[0] == 'F' && !adfs);
    }
    else
    {
        CHECK(elk_machine_disc_head(acorn_machine_elk(m), 0, head, &adfs) == 1 &&
              head[256 + 6] == 0x20 && head[0] == 'F' && !adfs);
    }

    if (img == NULL)
    {
        acorn_machine_destroy(m);
        return;
    }
    /* Without room, a track of another shape is refused; with it the disc
     * becomes an HFE file and dirty reports 2. */
    disc_track_clear(&t, DISC_FM);
    disc_track_add_sector(&t, 5, 0, 0, 1, DISC_DDAM, NULL, 0, 0);
    disc_track_scan(&t);
    CHECK(disc_image_store(img, 5, 0, &t) == DISC_SHAPE);
    acorn_machine_set_disc_spare(m, 0, spare, sizeof spare);
    acorn_machine_eject_disc(m, 0);
    CHECK(acorn_machine_insert_disc(m, 0, ssd, sizeof ssd, 1, BBC_DISC_DFS,
                                    1) == 0);
    CHECK(disc_image_store(img, 5, 0, &t) == 0 && img->format == DISC_HFE);
    img->dirty = 0;
    acorn_machine_bbc(m)->fdc.drive[0].dirty = 1;
    CHECK(acorn_machine_take_disc_dirty(m, 0) == 2);
    CHECK(acorn_machine_take_disc_dirty(m, 0) == 0);
    CHECK(acorn_machine_disc_spare_size(BBC_DISC_DFS, 1) ==
          disc_hfe_size(80, 1, DISC_FM));
    CHECK(acorn_machine_disc_image(m, 0, &size) == spare &&
          size == disc_hfe_size(40, 1, DISC_FM));
    CHECK(disc_image_load(img, 5, 0, &t) == 0 && t.nsec == 1 &&
          t.sec[0].deleted);
    CHECK(disc_image_load(img, 6, 0, &t) == 0 && t.nsec == 10);
    acorn_machine_destroy(m);
}

int main(void)
{
    test_bytes_equal();
    test_bbc();
    test_track_discs(ACORN_BBC);
    test_track_discs(ACORN_ELECTRON);
    test_bbc_text();
    test_bbc_tape();
    test_electron();
    test_spaces(ACORN_BBC, BBC_MODEL_B, 0);
    test_spaces(ACORN_BBC, BBC_MODEL_BPLUS, 1);
    test_spaces(ACORN_BBC, BBC_MODEL_MASTER128, 1);
    test_spaces(ACORN_ELECTRON, BBC_MODEL_B, 0);
    test_io_peek(ACORN_BBC, BBC_MODEL_B);
    test_io_peek(ACORN_BBC, BBC_MODEL_BPLUS);
    test_io_peek(ACORN_BBC, BBC_MODEL_MASTER128);
    test_io_peek(ACORN_ELECTRON, BBC_MODEL_B);
    test_tube_fit(BBC_MODEL_B);
    test_tube_fit(BBC_MODEL_BPLUS);
    test_tube_fit(BBC_MODEL_MASTER128);
    test_tube_ap5();
    test_break_expansions(ACORN_BBC, BBC_MODEL_B);
    test_break_expansions(ACORN_BBC, BBC_MODEL_BPLUS);
    test_break_expansions(ACORN_BBC, BBC_MODEL_MASTER128);
    test_break_expansions(ACORN_ELECTRON, BBC_MODEL_B);
    test_overclock();
    test_overclock_electron();
    test_mastersd();
    test_hw_state(ACORN_BBC, BBC_MODEL_B);
    test_hw_state(ACORN_BBC, BBC_MODEL_MASTER128);
    test_hw_state(ACORN_ELECTRON, BBC_MODEL_B);
    test_stereo(ACORN_BBC);
    test_stereo(ACORN_ELECTRON);
    if (failures != 0)
    {
        printf("%d failure(s)\n", failures);
        return 1;
    }
    printf("acorn machine tests passed\n");
    return 0;
}
