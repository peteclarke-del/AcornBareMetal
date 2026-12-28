#include "tube_cpu.h"

#include <stdio.h>
#include <string.h>

/* The Z80 parasite's memory map: the boot ROM overlays low memory until the
 * first access at &8000 or above, after which low memory is RAM. The program
 * reads &0000 once the overlay is gone and gets the RAM byte, not the ROM's. */

static int failures;

#define CHECK(c) do { if (!(c)) { fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #c); failures++; } } while (0)

int main(void)
{
    static const uint8_t prog[] = {
        0x3a, 0x00, 0x80,   /* LD A,(8000) */
        0x32, 0x00, 0x10,   /* LD (1000),A */
        0x3a, 0x00, 0x00,   /* LD A,(0000): RAM now, not the ROM */
        0x32, 0x01, 0x10,   /* LD (1001),A */
        0x18, 0xfe,         /* JR to self */
    };
    uint8_t rom[0x1000];
    tube_ula_t u;
    tube_cpu_t *c;

    memset(rom, 0xff, sizeof rom);
    memcpy(rom, prog, 3); /* only the first instruction is in the ROM */
    tube_ula_init(&u);
    c = tube_def_z80.create(&u, NULL);
    CHECK(c != NULL);
    CHECK(c->ops->load_rom(c, rom, sizeof rom) == 0);
    c->ops->reset(c);
    /* The rest of the program is in RAM under the ROM overlay. */
    for (size_t i = 3; i < sizeof prog; i++)
        c->ops->poke(c, (uint32_t)i, prog[i]);
    c->ops->poke(c, 0x8000, 0x5a);
    c->ops->poke(c, 0x0000, 0xa5);
    CHECK(c->ops->peek(c, 0x8000) == 0x5a);
    CHECK(c->ops->peek(c, 0x18000) == 0x5a); /* addresses wrap at 64K */
    c->ops->run(c, 4000);
    CHECK(c->ops->peek(c, 0x1000) == 0x5a);
    CHECK(c->ops->peek(c, 0x1001) == 0xa5);
    c->ops->destroy(c);

    /* The clock comes from the config when one is given. */
    {
        tube_cpu_cfg_t cfg = {.clock_hz = 3000000u};

        c = tube_def_z80.create(&u, &cfg);
        CHECK(c != NULL && c->clock_hz == 3000000u);
        c->ops->destroy(c);
        c = tube_def_z80.create(&u, NULL);
        CHECK(c != NULL && c->clock_hz == 6000000u);
        c->ops->destroy(c);
    }
    if (failures != 0)
    {
        return 1;
    }
    puts("tube_z80 map: ok");
    return 0;
}
