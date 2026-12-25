#include "tube_cpu.h"

#include <stdio.h>
#include <string.h>

static int failures;

#define CHECK(c) do { if (!(c)) { fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #c); failures++; } } while (0)

/* Boot ROM: copy the first 64 bytes into RAM (the ROM leaves the map at the
 * first ULA access), send &41, then add one to each byte the host sends. The
 * reset vector is at &FEFE, which the 2 KB ROM answers as offset &6FE. */
static void make_rom(uint8_t *rom)
{
    static const uint8_t code[] = {
        0x8e, 0xf8, 0x00,                   /* LDX #&F800 */
        0xc6, 0x40,                         /* LDB #&40 */
        0xa6, 0x84, 0xa7, 0x80,             /* copy: LDA ,X : STA ,X+ */
        0x5a, 0x26, 0xf9,                   /* DECB : BNE copy */
        0x86, 0x41, 0xb7, 0xfe, 0xe1,       /* LDA #&41 : STA &FEE1 */
        0xb6, 0xfe, 0xe0, 0x84, 0x80,       /* wait: LDA &FEE0 : ANDA #&80 */
        0x27, 0xf9,                         /* BEQ wait */
        0xb6, 0xfe, 0xe1, 0x4c,             /* LDA &FEE1 : INCA */
        0xb7, 0xfe, 0xe1, 0x20, 0xf0,       /* STA &FEE1 : BRA wait */
    };

    memset(rom, 0, 0x800);
    memcpy(rom, code, sizeof code);
    rom[0x6fe] = 0xf8;
    rom[0x6ff] = 0x00;
}

static tube_cpu_t *make(tube_ula_t *u)
{
    uint8_t rom[0x800];
    tube_cpu_t *c = tube_def_6809.create(u, NULL);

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

    CHECK(tube_cpu_find("6809") == &tube_def_6809);
    CHECK(tube_def_6809.default_clock == 2000000u);
    tube_ula_init(&u);
    c = make(&u);
    c->ops->run(c, 3000);
    CHECK(tube_ula_host_read(&u, 1, 1) == 0x41);
    tube_ula_host_write(&u, 1, 0x10);
    c->ops->run(c, 3000);
    CHECK(tube_ula_host_read(&u, 1, 1) == 0x11);

    /* Holding P stops the parasite; releasing it boots again. */
    tube_ula_host_write(&u, 0, 0x80 | TUBE_CTRL_P);
    c->ops->run(c, 3000);
    tube_ula_host_write(&u, 0, TUBE_CTRL_P);
    c->ops->run(c, 3000);
    CHECK(tube_ula_host_read(&u, 1, 1) == 0x41);
    c->ops->destroy(c);
    if (failures) {
        fprintf(stderr, "%d failures\n", failures);
        return 1;
    }
    puts("tube_6809: ok");
    return 0;
}
