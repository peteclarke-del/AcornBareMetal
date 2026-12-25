#include "tube_cpu.h"

#include <stdio.h>
#include <string.h>

static int failures;

#define CHECK(c) do { if (!(c)) { fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #c); failures++; } } while (0)

/* Boot ROM: the reset vector branches into the ROM at &03000000, which sends
 * &41 and then adds one to each byte the host sends. The Tube registers sit
 * at &01000000 on word addresses. */
static void make_rom(uint8_t *rom)
{
    static const uint32_t code[] = {
        0xeabfffff,                         /* B &03000004 */
        0xe3a00401,                         /* MOV R0,#&01000000 */
        0xe3a02041,                         /* MOV R2,#&41 */
        0xe5802004,                         /* STR R2,[R0,#4] */
        0xe5901000,                         /* wait: LDR R1,[R0] */
        0xe3110080,                         /* TST R1,#&80 */
        0x0afffffc,                         /* BEQ wait */
        0xe5902004,                         /* LDR R2,[R0,#4] */
        0xe2822001,                         /* ADD R2,R2,#1 */
        0xe5802004,                         /* STR R2,[R0,#4] */
        0xeafffff8,                         /* B wait */
    };

    memset(rom, 0, 0x4000);
    for (unsigned i = 0; i < sizeof code / sizeof code[0]; i++) {
        rom[4 * i] = (uint8_t)code[i];
        rom[4 * i + 1] = (uint8_t)(code[i] >> 8);
        rom[4 * i + 2] = (uint8_t)(code[i] >> 16);
        rom[4 * i + 3] = (uint8_t)(code[i] >> 24);
    }
}

static tube_cpu_t *make(tube_ula_t *u)
{
    uint8_t rom[0x4000];
    tube_cpu_t *c = tube_def_arm2.create(u, NULL);

    make_rom(rom);
    CHECK(c != NULL);
    CHECK(c->ops->load_rom(c, rom, sizeof rom) == 0);
    CHECK(c->ops->load_rom(c, rom, 100) == -1);
    c->ops->reset(c);
    return c;
}

int main(void)
{
    tube_ula_t u;
    tube_cpu_t *c;

    CHECK(tube_cpu_find("arm2") == &tube_def_arm2);
    CHECK(tube_def_arm2.default_clock == 8000000u);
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
    if (failures) {
        fprintf(stderr, "%d failures\n", failures);
        return 1;
    }
    puts("tube_arm2: ok");
    return 0;
}
