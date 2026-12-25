#include "tube_cpu.h"

#include <stdio.h>
#include <string.h>

static int failures;

#define CHECK(c) do { if (!(c)) { fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #c); failures++; } } while (0)

/* Boot ROM: send &41, then add one to each byte the host sends. The CPU
 * starts at F000:FFF0, which the 16 KB ROM answers as offset &3FF0; it holds
 * a far jump back to the start. */
static void make_rom(uint8_t *rom)
{
    static const uint8_t code[] = {
        0xb0, 0x41, 0xe6, 0x82,             /* MOV AL,&41 : OUT &82,AL */
        0xe4, 0x80, 0xa8, 0x80,             /* wait: IN AL,&80 : TEST AL,&80 */
        0x74, 0xfa,                         /* JZ wait */
        0xe4, 0x82, 0xfe, 0xc0,             /* IN AL,&82 : INC AL */
        0xe6, 0x82, 0xeb, 0xf2,             /* OUT &82,AL : JMP wait */
    };
    static const uint8_t jump[] = { 0xea, 0x00, 0x00, 0x00, 0xf0 };

    memset(rom, 0, 0x4000);
    memcpy(rom, code, sizeof code);
    memcpy(rom + 0x3ff0, jump, sizeof jump);
}

static tube_cpu_t *make(tube_ula_t *u)
{
    uint8_t rom[0x4000];
    tube_cpu_t *c = tube_def_80186.create(u, NULL);

    make_rom(rom);
    CHECK(c != NULL);
    CHECK(c->ops->load_rom(c, rom, sizeof rom) == 0);
    CHECK(c->ops->load_rom(c, rom, 100) == -1);
    c->ops->reset(c);
    return c;
}

/* Building and dropping a second processor leaves the running one intact. */
static void test_second(void)
{
    tube_ula_t u, v;
    tube_cpu_t *c, *d;

    tube_ula_init(&u);
    tube_ula_init(&v);
    c = make(&u);
    c->ops->run(c, 6000);
    CHECK(tube_ula_host_read(&u, 1, 1) == 0x41);
    d = make(&v);
    d->ops->destroy(d);
    tube_ula_host_write(&u, 1, 0x20);
    c->ops->run(c, 6000);
    CHECK(tube_ula_host_read(&u, 1, 1) == 0x21);
    c->ops->destroy(c);
}

int main(void)
{
    tube_ula_t u;
    tube_cpu_t *c;

    CHECK(tube_cpu_find("80186") == &tube_def_80186);
    CHECK(tube_def_80186.default_clock == 10000000u);
    tube_ula_init(&u);
    c = make(&u);
    c->ops->run(c, 6000);
    CHECK(tube_ula_host_read(&u, 1, 1) == 0x41);
    tube_ula_host_write(&u, 1, 0x10);
    c->ops->run(c, 6000);
    CHECK(tube_ula_host_read(&u, 1, 1) == 0x11);

    /* Holding P stops the parasite; releasing it boots again. */
    tube_ula_host_write(&u, 0, 0x80 | TUBE_CTRL_P);
    c->ops->run(c, 6000);
    tube_ula_host_write(&u, 0, TUBE_CTRL_P);
    c->ops->run(c, 6000);
    CHECK(tube_ula_host_read(&u, 1, 1) == 0x41);
    c->ops->destroy(c);
    test_second();
    if (failures) {
        fprintf(stderr, "%d failures\n", failures);
        return 1;
    }
    puts("tube_80186: ok");
    return 0;
}
