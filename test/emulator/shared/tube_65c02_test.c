#include "tube_cpu.h"

#include <stdio.h>
#include <string.h>
#include <time.h>

static int failures;

#define CHECK(c) do { if (!(c)) { fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #c); failures++; } } while (0)

/* Boot ROM: reset vector to &F800, which jumps to the program at &0200. */
static void make_rom(uint8_t *rom)
{
    memset(rom, 0xea, 0x800);
    rom[0] = 0x4c; rom[1] = 0x00; rom[2] = 0x02;
    rom[0x7fc] = 0x00; rom[0x7fd] = 0xf8;
}

/* Send &41, wait for a byte from the host, send it plus one. */
static const uint8_t echo[] = {
    0xad, 0xf8, 0xfe, 0xa9, 0x41, 0x8d, 0xf9, 0xfe,
    0xad, 0xf8, 0xfe, 0x29, 0x80, 0xf0, 0xf9,
    0xad, 0xf9, 0xfe, 0x18, 0x69, 0x01, 0x8d, 0xf9, 0xfe,
    0x4c, 0x18, 0x02,
};

static tube_cpu_t *make(const tube_cpu_def_t *def, tube_ula_t *u)
{
    uint8_t rom[0x800];
    tube_cpu_t *c = def->create(u, NULL);

    make_rom(rom);
    CHECK(c != NULL);
    CHECK(c->ops->load_rom(c, rom, sizeof rom) == 0);
    for (unsigned i = 0; i < sizeof echo; i++)
        c->ops->poke(c, 0x200 + i, echo[i]);
    c->ops->reset(c);
    return c;
}

static void test_echo(const tube_cpu_def_t *def)
{
    tube_ula_t u;
    tube_cpu_t *c;

    tube_ula_init(&u);
    c = make(def, &u);
    c->ops->run(c, 200);
    CHECK(tube_ula_host_read(&u, 1, 1) == 0x41);
    tube_ula_host_write(&u, 1, 0x10);
    c->ops->run(c, 200);
    CHECK(tube_ula_host_read(&u, 1, 1) == 0x11);

    /* Holding P stops the parasite; releasing it boots again. */
    tube_ula_host_write(&u, 0, 0x80 | TUBE_CTRL_P);
    c->ops->run(c, 200);
    tube_ula_host_write(&u, 0, TUBE_CTRL_P);
    c->ops->run(c, 200);
    CHECK(tube_ula_host_read(&u, 1, 1) == 0x41);
    c->ops->destroy(c);
}

/* IRQ: the program idles with interrupts on and its handler sends &99. */
static void test_irq(const tube_cpu_def_t *def)
{
    static const uint8_t prog[] = {
        0xad, 0xf8, 0xfe,                   /* LDA &FEF8: map the ROM out */
        0x58,                               /* CLI */
        0x4c, 0x04, 0x02,                   /* idle */
    };
    static const uint8_t handler[] = {
        0xa9, 0x99, 0x8d, 0xf9, 0xfe,       /* LDA #&99: STA &FEF9 */
        0xad, 0xf9, 0xfe,                   /* LDA &FEF9: take the host byte */
        0x40,                               /* RTI */
    };
    tube_ula_t u;
    tube_cpu_t *c;

    tube_ula_init(&u);
    c = make(def, &u);
    for (unsigned i = 0; i < sizeof prog; i++)
        c->ops->poke(c, 0x200 + i, prog[i]);
    for (unsigned i = 0; i < sizeof handler; i++)
        c->ops->poke(c, 0x300 + i, handler[i]);
    c->ops->poke(c, 0xfffe, 0x00);
    c->ops->poke(c, 0xffff, 0x03);
    /* The vectors live in RAM once the ROM is out; the first read of the
     * ULA happens before the CPU needs them. */
    tube_ula_host_write(&u, 0, 0x80 | TUBE_CTRL_I);
    c->ops->run(c, 100);
    CHECK(tube_ula_host_read(&u, 1, 1) != 0x99);
    tube_ula_host_write(&u, 1, 0x01);
    c->ops->run(c, 100);
    CHECK(tube_ula_host_read(&u, 1, 1) == 0x99);
    c->ops->destroy(c);
}

/* Throughput of the loop with the ULA attached, for the cost figures. */
static void timing(const tube_cpu_def_t *def)
{
    tube_ula_t u;
    tube_cpu_t *c;
    struct timespec a, b;
    double s;

    tube_ula_init(&u);
    c = make(def, &u);
    clock_gettime(CLOCK_MONOTONIC, &a);
    for (int i = 0; i < 300; i++)
        c->ops->run(c, 10000);
    clock_gettime(CLOCK_MONOTONIC, &b);
    s = (double)(b.tv_sec - a.tv_sec) + (double)(b.tv_nsec - a.tv_nsec) / 1e9;
    printf("%s: %.1f M cycles/s\n", def->id, 3.0 / s);
    c->ops->destroy(c);
}

/* Opcode &1A is INC A on a CMOS part and a one-byte NOP on an NMOS 6502:
 * every 6502 second processor is CMOS, at any clock. */
static unsigned inc_a_result(const tube_cpu_def_t *def, uint32_t clock)
{
    static const uint8_t prog[] = {
        0xa9, 0x10, 0x1a, 0x8d, 0x00, 0x03, 0x4c, 0x06, 0x02,
    };
    tube_ula_t u;
    tube_cpu_cfg_t cfg;
    tube_cpu_t *c;
    unsigned v;

    memset(&cfg, 0, sizeof cfg);
    cfg.clock_hz = clock;
    tube_ula_init(&u);
    c = def->create(&u, &cfg);
    CHECK(c != NULL);
    for (unsigned i = 0; i < sizeof prog; i++)
        c->ops->poke(c, 0x200 + i, prog[i]);
    {
        uint8_t rom[0x800];

        make_rom(rom);
        CHECK(c->ops->load_rom(c, rom, sizeof rom) == 0);
    }
    c->ops->reset(c);
    c->ops->run(c, 100);
    v = c->ops->peek(c, 0x300);
    c->ops->destroy(c);
    return v;
}

static void test_opcode_set(void)
{
    CHECK(inc_a_result(&tube_def_65c02, 0) == 0x11);
    CHECK(inc_a_result(&tube_def_65c02, 3000000u) == 0x11);
    CHECK(inc_a_result(&tube_def_65c02, 8000000u) == 0x11);
    CHECK(inc_a_result(&tube_def_65c102, 0) == 0x11);
}

int main(void)
{
    test_opcode_set();
    CHECK(tube_cpu_find("65c02") == &tube_def_65c02);
    CHECK(tube_cpu_find("nope") == NULL);
    CHECK(tube_def_65c102.default_clock == 4000000u);
    static const tube_cpu_def_t *const mos6502[] = {&tube_def_65c02,
                                                    &tube_def_65c102};

    for (unsigned i = 0; i < 2; i++) {
        test_echo(mos6502[i]);
        test_irq(mos6502[i]);
        timing(mos6502[i]);
    }
    if (failures) {
        fprintf(stderr, "%d failures\n", failures);
        return 1;
    }
    puts("tube_65c02: ok");
    return 0;
}
