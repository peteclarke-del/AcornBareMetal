#include "tube_cpu.h"

#include <stdio.h>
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

static void test_registry(void)
{
    static const char *const ids[] = {"65c02", "65c102", "z80", "6809",
                                      "80186", "arm2"};

    CHECK(tube_cpu_count() == 6);
    for (unsigned i = 0; i < tube_cpu_count(); i++)
    {
        const tube_cpu_def_t *d = tube_cpu_at(i);

        CHECK(d != NULL && strcmp(d->id, ids[i]) == 0);
        CHECK(tube_cpu_find(ids[i]) == d);
        CHECK(d->title != NULL && d->create != NULL);
        CHECK(d->default_clock > 0 && d->max_clock >= d->default_clock);
        CHECK(d->host_models != 0 && (d->host_models & ~TUBE_HOST_ALL) == 0);
    }
    CHECK(tube_cpu_at(6) == NULL);
    CHECK(tube_cpu_find("pdp11") == NULL);
    CHECK(tube_cpu_find("") == NULL);
    CHECK(tube_cpu_find(NULL) == NULL);
}

/* An image of 'size' zero bytes with 'sites' LDA &FEE5 operands and the last
 * six bytes chosen so the image hashes (FNV-1a) as the known client ROM does,
 * which is how the patch recognises it. */
static void known_image(uint8_t *rom, size_t size, unsigned sites,
                        const uint8_t tail[6])
{
    memset(rom, 0, size);
    for (unsigned i = 0; i < sites; i++)
    {
        size_t at = 100 + i * 200;

        rom[at] = 0xAD;
        rom[at + 1] = 0xE5;
        rom[at + 2] = 0xFE;
    }
    memcpy(rom + size - 6, tail, 6);
}

static void test_patch(void)
{
    static uint8_t rom[16384];
    static uint8_t copy[16384];
    static const uint8_t z80_tail[6] = {0xBD, 0xE6, 0x4F, 0x77, 0x01, 0x00};
    static const uint8_t i186_tail[6] = {0x85, 0x28, 0x47, 0x04, 0x04, 0x00};

    /* The Tube is at &FEE5 on the BBC and &FCE5 on the Electron; the two
     * client ROMs that run there have every absolute operand moved. */
    known_image(rom, 4096, 2, z80_tail);
    CHECK(tube_cpu_patch_for_electron(&tube_def_z80, rom, 4096) == 0);
    CHECK(rom[101] == 0xE5 && rom[102] == 0xFC);
    CHECK(rom[301] == 0xE5 && rom[302] == 0xFC);

    known_image(rom, 16384, 8, i186_tail);
    CHECK(tube_cpu_patch_for_electron(&tube_def_80186, rom, 16384) == 0);
    for (unsigned i = 0; i < 8; i++)
        CHECK(rom[100 + i * 200 + 2] == 0xFC);

    /* The same image on the other processor is not recognised. */
    known_image(rom, 4096, 2, z80_tail);
    memcpy(copy, rom, 4096);
    CHECK(tube_cpu_patch_for_electron(&tube_def_80186, rom, 4096) == -1);
    CHECK(memcmp(rom, copy, 4096) == 0);

    /* A ROM that differs by a byte is left alone, as is one of another size. */
    rom[1000] ^= 1;
    memcpy(copy, rom, 4096);
    CHECK(tube_cpu_patch_for_electron(&tube_def_z80, rom, 4096) == -1);
    CHECK(memcmp(rom, copy, 4096) == 0);
    CHECK(tube_cpu_patch_for_electron(&tube_def_z80, rom, 4095) == -1);

    /* Other processors need no patch. */
    CHECK(tube_cpu_patch_for_electron(&tube_def_65c02, rom, 4096) == 0);
    CHECK(tube_cpu_patch_for_electron(&tube_def_6809, rom, 4096) == 0);
    CHECK(tube_cpu_patch_for_electron(&tube_def_arm2, rom, 4096) == 0);
    CHECK(memcmp(rom, copy, 4096) == 0);
    CHECK(tube_cpu_patch_for_electron(NULL, rom, 4096) == -1);
}

int main(void)
{
    test_registry();
    test_patch();
    if (failures != 0)
    {
        printf("%d failures\n", failures);
        return 1;
    }
    printf("tube cpu tests passed\n");
    return 0;
}
