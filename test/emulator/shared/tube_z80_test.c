#include "tube_cpu.h"

#include <stdio.h>
#include <string.h>
#include <time.h>

static int failures;

#define CHECK(c) do { if (!(c)) { fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #c); failures++; } } while (0)

/* Boot ROM: a jump to the program at &0100, which sends &41, waits for a
 * byte from the host and sends it plus one. */
static void make_rom(uint8_t *rom)
{
    static const uint8_t echo[] = {
        0x3e, 0x41, 0xd3, 0x01,             /* LD A,&41: OUT (1),A */
        0xdb, 0x00, 0xe6, 0x80,             /* IN A,(0): AND &80 */
        0xca, 0x04, 0x01,                   /* JP Z,&0104 */
        0xdb, 0x01, 0x3c, 0xd3, 0x01,       /* IN A,(1): INC A: OUT (1),A */
        0xc3, 0x04, 0x01,                   /* JP &0104 */
    };

    memset(rom, 0, 0x1000);
    rom[0] = 0xc3; rom[1] = 0x00; rom[2] = 0x01;
    memcpy(rom + 0x100, echo, sizeof echo);
}

static tube_cpu_t *make(tube_ula_t *u)
{
    uint8_t rom[0x1000];
    tube_cpu_t *c = tube_def_z80.create(u, NULL);

    make_rom(rom);
    CHECK(c != NULL);
    CHECK(c->ops->load_rom(c, rom, sizeof rom) == 0);
    CHECK(c->ops->load_rom(c, rom, 100) == -1);
    c->ops->reset(c);
    return c;
}

static void test_echo(void)
{
    tube_ula_t u;
    tube_cpu_t *c;

    tube_ula_init(&u);
    c = make(&u);
    c->ops->run(c, 2000);
    CHECK(tube_ula_host_read(&u, 1, 1) == 0x41);
    tube_ula_host_write(&u, 1, 0x10);
    c->ops->run(c, 2000);
    CHECK(tube_ula_host_read(&u, 1, 1) == 0x11);

    /* Holding P stops the parasite; releasing it boots again. */
    tube_ula_host_write(&u, 0, 0x80 | TUBE_CTRL_P);
    c->ops->run(c, 2000);
    tube_ula_host_write(&u, 0, TUBE_CTRL_P);
    c->ops->run(c, 2000);
    CHECK(tube_ula_host_read(&u, 1, 1) == 0x41);
    c->ops->destroy(c);
}

/* The simulator is asked for instructions at 4.6 clocks each. */
static void test_rate(void)
{
    tube_ula_t u;
    tube_cpu_t *c;

    tube_ula_init(&u);
    c = make(&u);
    c->ops->run(c, 10);
    CHECK(tube_ula_host_read(&u, 1, 1) != 0x41);
    c->ops->run(c, 100);
    CHECK(tube_ula_host_read(&u, 1, 1) == 0x41);
    c->ops->destroy(c);
}

static void timing(void)
{
    tube_ula_t u;
    tube_cpu_t *c;
    struct timespec a, b;
    double s;

    tube_ula_init(&u);
    c = make(&u);
    clock_gettime(CLOCK_MONOTONIC, &a);
    for (int i = 0; i < 300; i++)
        c->ops->run(c, 10000);
    clock_gettime(CLOCK_MONOTONIC, &b);
    s = (double)(b.tv_sec - a.tv_sec) + (double)(b.tv_nsec - a.tv_nsec) / 1e9;
    printf("z80: %.1f M cycles/s\n", 3.0 / s);
    c->ops->destroy(c);
}

/* Building and dropping a second processor leaves the running one intact. */
static void test_second(void)
{
    tube_ula_t u, v;
    tube_cpu_t *c, *d;

    tube_ula_init(&u);
    tube_ula_init(&v);
    c = make(&u);
    c->ops->run(c, 2000);
    CHECK(tube_ula_host_read(&u, 1, 1) == 0x41);
    d = make(&v);
    d->ops->destroy(d);
    tube_ula_host_write(&u, 1, 0x20);
    c->ops->run(c, 2000);
    CHECK(tube_ula_host_read(&u, 1, 1) == 0x21);
    c->ops->destroy(c);
}

/* Only the two checked client images are patched for the Electron. */
static void test_electron_patch(void)
{
    uint8_t rom[4096];

    memset(rom, 0, sizeof rom);
    rom[10] = 0xAD;
    rom[11] = 0xE5;
    rom[12] = 0xFE;
    CHECK(tube_cpu_patch_for_electron(&tube_def_z80, rom, sizeof rom) == -1);
    CHECK(rom[12] == 0xFE);
    CHECK(tube_cpu_patch_for_electron(&tube_def_6809, rom, sizeof rom) == 0);
    CHECK(tube_cpu_patch_for_electron(&tube_def_65c02, rom, sizeof rom) == 0);
    CHECK(rom[12] == 0xFE);
}

int main(void)
{
    CHECK(tube_cpu_find("z80") == &tube_def_z80);
    CHECK(tube_def_z80.default_clock == 6000000u);
    test_echo();
    test_rate();
    test_second();
    test_electron_patch();
    timing();
    if (failures) {
        fprintf(stderr, "%d failures\n", failures);
        return 1;
    }
    puts("tube_z80: ok");
    return 0;
}
