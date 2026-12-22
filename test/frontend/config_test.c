/* Unit tests for the machine configuration file and machine set-up. */
#include "bbc_config.h"

#include <stdio.h>
#include <string.h>

static int failures;

#define CHECK(cond)                                                       \
    do {                                                                  \
        if (!(cond)) {                                                    \
            printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);        \
            failures++;                                                   \
        }                                                                 \
    } while (0)

static char text[8192];

static void test_defaults(void)
{
    bbc_config_t c;
    const bbc_config_model_t *b = &c.model[BBC_MODEL_B];
    const bbc_config_model_t *m = &c.model[BBC_MODEL_MASTER128];

    bbc_config_defaults(&c);
    CHECK(c.machine == BBC_MODEL_B);
    CHECK(strcmp(b->system_rom, "OS12.ROM") == 0);
    CHECK(b->slot[15].kind == BBC_SLOT_ROM &&
          strcmp(b->slot[15].path, "BASIC2.ROM") == 0);
    CHECK(b->slot[14].kind == BBC_SLOT_ROM);
    CHECK(b->slot[4].kind == BBC_SLOT_EMPTY);
    CHECK(strcmp(m->system_rom, "MOS320.ROM") == 0);
    CHECK(m->slot[4].kind == BBC_SLOT_RAM && m->slot[7].kind == BBC_SLOT_RAM);
    CHECK(c.drive[0].path[0] == '\0');
}

static void test_round_trip(void)
{
    bbc_config_t a;
    bbc_config_t b;
    int n;

    bbc_config_defaults(&a);
    a.machine = BBC_MODEL_MASTER128;
    strcpy(a.drive[1].path, "discs/My Games/elite.dsd");
    a.drive[1].write_protect = 1;
    a.model[BBC_MODEL_B].slot[14].kind = BBC_SLOT_EMPTY;
    memset(a.model[BBC_MODEL_B].slot[14].path, 0, BBC_CONFIG_PATH_MAX);
    a.model[BBC_MODEL_B].slot[3].kind = BBC_SLOT_RAM;
    strcpy(a.model[BBC_MODEL_MASTER128].slot[0].path, "roms/BBC Master/x.rom");
    a.model[BBC_MODEL_MASTER128].slot[0].kind = BBC_SLOT_ROM;
    n = bbc_config_format(&a, text, sizeof(text));
    CHECK(n > 0 && (size_t)n == strlen(text));
    bbc_config_defaults(&b);
    CHECK(bbc_config_parse(&b, text, (size_t)n) == 0);
    CHECK(memcmp(&a, &b, sizeof(a)) == 0);
    CHECK(bbc_config_format(&a, text, 40) == -1);
}

static void test_parse(void)
{
    static const char ini[] =
        "# comment\r\n"
        "; another\n"
        "  machine =  Master128  \n"
        "drive0 = discs/a b.ssd\n"
        "drive0_protect = yes\n"
        "drive2 = nope.ssd\n"
        "colour = green\n"
        "\n"
        "[modelb]\n"
        "system_rom = roms/BBC B/os12.rom\n"
        "slot15 = roms/basic2.rom\n"
        "slot9 = RAM\n"
        "slot16 = x.rom\n"
        "[electron]\n"
        "system_rom = os.rom\n"
        "no equals here\n";
    bbc_config_t c;
    const bbc_config_model_t *b = &c.model[BBC_MODEL_B];

    bbc_config_defaults(&c);
    CHECK(bbc_config_parse(&c, ini, sizeof(ini) - 1u) == 6);
    CHECK(c.machine == BBC_MODEL_MASTER128);
    CHECK(strcmp(c.drive[0].path, "discs/a b.ssd") == 0);
    CHECK(c.drive[0].write_protect == 1);
    CHECK(strcmp(b->system_rom, "roms/BBC B/os12.rom") == 0);
    CHECK(strcmp(b->font_rom, "SAA5050.ROM") == 0);
    CHECK(strcmp(b->slot[15].path, "roms/basic2.rom") == 0);
    CHECK(b->slot[9].kind == BBC_SLOT_RAM);
    /* The section lists every filled slot, so DNFS has gone. */
    CHECK(b->slot[14].kind == BBC_SLOT_EMPTY);
    CHECK(c.model[BBC_MODEL_MASTER128].slot[4].kind == BBC_SLOT_RAM);
}

static void test_disc_kind(void)
{
    bbc_disc_layout_t layout;
    int sides;

    CHECK(bbc_config_disc_kind("a/GAME.SSD", &layout, &sides) == 0 &&
          layout == BBC_DISC_DFS && sides == 1);
    CHECK(bbc_config_disc_kind("x.dsd", &layout, &sides) == 0 &&
          layout == BBC_DISC_DFS && sides == 2);
    CHECK(bbc_config_disc_kind("x.adl", &layout, &sides) == 0 &&
          layout == BBC_DISC_ADFS && sides == 2);
    CHECK(bbc_config_disc_kind("x.adm", &layout, &sides) == 0 &&
          layout == BBC_DISC_ADFS && sides == 1);
    CHECK(bbc_config_disc_kind("x.uef", &layout, &sides) == -1);
    CHECK(bbc_config_disc_kind(".ssd", &layout, &sides) == -1);
    CHECK(bbc_config_disc_size(BBC_DISC_DFS, 2) == 409600u);
    CHECK(bbc_config_disc_size(BBC_DISC_ADFS, 2) == 655360u);
}

int main(void)
{
    test_defaults();
    test_round_trip();
    test_parse();
    test_disc_kind();
    if (failures != 0) {
        printf("config: %d failures\n", failures);
        return 1;
    }
    printf("config: all tests passed\n");
    return 0;
}
