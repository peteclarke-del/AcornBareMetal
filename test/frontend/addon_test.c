/* Unit tests for the add-on catalogue and the fit rule. */
#include "bbc_addon.h"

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

static bbc_addon_fit_t fit(bbc_host_family_t f, bbc_model_t model,
                           const char *id, int own, int *core)
{
    bbc_host_t h;
    bbc_addon_set_t s;

    bbc_host_make(&h, f, 0);
    memset(&s, 0, sizeof s);
    s.model = model;
    s.ap5 = 1;
    s.own_core = own;
    s.render_core = own;
    s.ram_mb = 512;
    return bbc_addon_fits(&h, &s, bbc_addon_find(id), core);
}

static void test_catalogue(void)
{
    CHECK(bbc_addon_count() == 12);
    CHECK(bbc_addon_find("tube.arm2") != NULL);
    CHECK(bbc_addon_find("tube.nothing") == NULL);
    for (int i = 0; i < bbc_addon_count(); i++) {
        for (int j = i + 1; j < bbc_addon_count(); j++) {
            CHECK(strcmp(bbc_addon_at(i)->id, bbc_addon_at(j)->id) != 0);
        }
    }
}

static void test_tube_parts(void)
{
    char cpu[16];
    unsigned mhz;

    CHECK(bbc_addon_tube_find("65c02", 0) == bbc_addon_find("tube.65c02"));
    CHECK(bbc_addon_tube_find("65c02", 8) == bbc_addon_find("tube.65c02_8"));
    CHECK(bbc_addon_tube_find("65c02", 5) == NULL);
    CHECK(bbc_addon_tube_find("music5000", 0) == NULL);
    CHECK(bbc_addon_tube_known("arm2") && !bbc_addon_tube_known("pdp11"));
    bbc_addon_tube_parts(bbc_addon_find("tube.65c02_8"), cpu, sizeof(cpu), &mhz);
    CHECK(strcmp(cpu, "65c02") == 0 && mhz == 8u);
}

static void test_models(void)
{
    int core;

    CHECK(fit(BBC_HOST_PI4, BBC_MODEL_B, "tube.65c102", 1, &core) ==
          BBC_ADDON_NOT_FOR_MODEL);
    CHECK(fit(BBC_HOST_PI4, BBC_MODEL_MASTER128, "tube.65c102", 1, &core) ==
          BBC_ADDON_FITS);
    CHECK(fit(BBC_HOST_PI4, BBC_MODEL_ELECTRON, "tube.80186", 1, &core) ==
          BBC_ADDON_NOT_FOR_MODEL);
    /* Every parasite but the 65C102 and 80186 suits the B and B+. */
    CHECK(fit(BBC_HOST_PI4, BBC_MODEL_B, "tube.65c02", 1, &core) ==
          BBC_ADDON_FITS);
    CHECK(fit(BBC_HOST_PI4, BBC_MODEL_BPLUS, "tube.z80", 1, &core) ==
          BBC_ADDON_FITS);
    CHECK(fit(BBC_HOST_PI4, BBC_MODEL_B, "tube.80186", 1, &core) ==
          BBC_ADDON_NOT_FOR_MODEL);
}

static void test_electron_needs_ap5(void)
{
    bbc_host_t h;
    bbc_addon_set_t s;

    bbc_host_make(&h, BBC_HOST_PI4, 0);
    memset(&s, 0, sizeof s);
    s.model = BBC_MODEL_ELECTRON;
    s.ram_mb = 512;
    CHECK(bbc_addon_fits(&h, &s, bbc_addon_find("tube.z80"), NULL) ==
          BBC_ADDON_NEEDS_AP5);
    s.ap5 = 1;
    CHECK(bbc_addon_fits(&h, &s, bbc_addon_find("tube.z80"), NULL) ==
          BBC_ADDON_FITS);
    s.tube_taken = 1;
    CHECK(bbc_addon_fits(&h, &s, bbc_addon_find("tube.z80"), NULL) ==
          BBC_ADDON_TUBE_TAKEN);
    CHECK(bbc_addon_fits(&h, &s, bbc_addon_find("bus.jim_ram"), NULL) ==
          BBC_ADDON_FITS);
}

static void test_boards(void)
{
    int core = -1;

    /* With no spare core a Pi 4 holds everything on core 0 but the 8 MHz
     * 65C02. */
    for (int i = 0; i < bbc_addon_count(); i++) {
        if (strcmp(bbc_addon_at(i)->id, "tube.65c02_8") == 0) {
            continue;
        }
        CHECK(fit(BBC_HOST_PI4, BBC_MODEL_MASTER128, bbc_addon_at(i)->id, 0,
                  &core) == BBC_ADDON_FITS);
        CHECK(core == 0);
    }
    CHECK(fit(BBC_HOST_PI4, BBC_MODEL_MASTER128, "tube.65c02_8", 0, &core) ==
          BBC_ADDON_NO_CORE);
    CHECK(fit(BBC_HOST_PI4, BBC_MODEL_MASTER128, "tube.65c02_8", 1, &core) ==
          BBC_ADDON_FITS);
    CHECK(core == 1);
    /* A parasite that would fit beside the host still takes the spare
     * core; a synth that fits stays on core 0. */
    CHECK(fit(BBC_HOST_PI4, BBC_MODEL_MASTER128, "tube.65c02", 1, &core) ==
          BBC_ADDON_FITS);
    CHECK(core == 1);
    CHECK(fit(BBC_HOST_PI4, BBC_MODEL_B, "tube.z80", 1, &core) ==
          BBC_ADDON_FITS);
    CHECK(core == 1);
    CHECK(fit(BBC_HOST_PI4, BBC_MODEL_MASTER128, "bus.music5000", 1, &core) ==
          BBC_ADDON_FITS);
    CHECK(core == 0);
    /* A Pi 3 has no room on core 0 for a parasite, so it needs its own. */
    CHECK(fit(BBC_HOST_PI3, BBC_MODEL_MASTER128, "tube.65c02", 0, &core) ==
          BBC_ADDON_NO_CORE);
    CHECK(fit(BBC_HOST_PI3, BBC_MODEL_MASTER128, "tube.65c02", 1, &core) ==
          BBC_ADDON_FITS);
    CHECK(core == 1);
    /* One synth fits beside the machine; the second goes to core 2. */
    CHECK(fit(BBC_HOST_PI3, BBC_MODEL_MASTER128, "bus.music5000", 1, &core) ==
          BBC_ADDON_FITS);
    CHECK(core == 0);
    {
        bbc_host_t h;
        bbc_addon_set_t s;

        bbc_host_make(&h, BBC_HOST_PI3, 0);
        memset(&s, 0, sizeof s);
        s.model = BBC_MODEL_MASTER128;
        s.ram_mb = 512;
        s.render_core = 1;
        s.core0_extra_k = 2500;
        CHECK(bbc_addon_fits(&h, &s, bbc_addon_find("bus.beebsid"), &core) ==
              BBC_ADDON_FITS);
        CHECK(core == 2);
        s.render_core = 0;
        CHECK(bbc_addon_fits(&h, &s, bbc_addon_find("bus.beebsid"), &core) ==
              BBC_ADDON_NO_CORE);
    }
    /* The mouse slices the machine's own field, so a spare core does not
     * take it, and the Electron has no user port for it. */
    {
        bbc_host_t h;
        bbc_addon_set_t s;

        bbc_host_make(&h, BBC_HOST_PI3, 0);
        memset(&s, 0, sizeof s);
        s.model = BBC_MODEL_MASTER128;
        s.ram_mb = 512;
        s.own_core = 1;
        s.render_core = 1;
        CHECK(bbc_addon_fits(&h, &s, bbc_addon_find("port.amx"), &core) ==
              BBC_ADDON_FITS);
        CHECK(core == 0);
        s.core0_extra_k = 2500;
        CHECK(bbc_addon_fits(&h, &s, bbc_addon_find("port.amx"), &core) ==
              BBC_ADDON_NO_CORE);
        s.model = BBC_MODEL_ELECTRON;
        s.ap5 = 1;
        s.core0_extra_k = 0;
        CHECK(bbc_addon_fits(&h, &s, bbc_addon_find("port.amx"), &core) ==
              BBC_ADDON_NOT_FOR_MODEL);
    }
    /* ARM2 and the 8 MHz 65C02 are not offered on the Pi 3 family. */
    CHECK(fit(BBC_HOST_PI3, BBC_MODEL_MASTER128, "tube.arm2", 1, &core) ==
          BBC_ADDON_NO_CORE);
    CHECK(fit(BBC_HOST_PI3, BBC_MODEL_MASTER128, "tube.65c02_8", 1, &core) ==
          BBC_ADDON_NO_CORE);
    /* The Zero 2 W gives a BBC model nothing, the Electron what fits. */
    for (int i = 0; i < bbc_addon_count(); i++) {
        CHECK(fit(BBC_HOST_ZERO2W, BBC_MODEL_B, bbc_addon_at(i)->id, 1,
                  &core) != BBC_ADDON_FITS);
    }
    CHECK(fit(BBC_HOST_ZERO2W, BBC_MODEL_ELECTRON, "tube.65c02", 1, &core) ==
          BBC_ADDON_FITS);
    CHECK(core == 1);
    CHECK(fit(BBC_HOST_ZERO2W, BBC_MODEL_ELECTRON, "tube.arm2", 1, &core) ==
          BBC_ADDON_NO_CORE);
}

static void test_display_options_count(void)
{
    bbc_host_t h;
    bbc_addon_set_t s;

    bbc_host_make(&h, BBC_HOST_PI4, 0);
    memset(&s, 0, sizeof s);
    s.model = BBC_MODEL_MASTER128;
    s.ram_mb = 512;
    CHECK(bbc_addon_fits(&h, &s, bbc_addon_find("tube.arm2"), NULL) ==
          BBC_ADDON_FITS);
    s.core0_extra_k = 20000;
    CHECK(bbc_addon_fits(&h, &s, bbc_addon_find("tube.arm2"), NULL) ==
          BBC_ADDON_NO_CORE);
    /* RAM is judged before the core. */
    s.core0_extra_k = 0;
    s.ram_mb = 4;
    CHECK(bbc_addon_fits(&h, &s, bbc_addon_find("tube.arm2"), NULL) ==
          BBC_ADDON_NO_RAM);
}

static void test_left_out(void)
{
    bbc_host_t h;
    bbc_addon_set_t s;
    char text[128];

    memset(&s, 0, sizeof s);
    s.model = BBC_MODEL_MASTER128;
    s.ram_mb = 512;
    s.own_core = 1;
    s.render_core = 1;
    bbc_host_make(&h, BBC_HOST_PI4, 0);
    bbc_addon_left_out(&h, &s, text, sizeof text);
    CHECK(text[0] == '\0');
    bbc_host_make(&h, BBC_HOST_PI3, 0);
    bbc_addon_left_out(&h, &s, text, sizeof text);
    CHECK(strstr(text, "ARM2") != NULL);
    CHECK(strstr(text, "65C02 8 MHz") != NULL);
    CHECK(strstr(text, "Z80") == NULL);
}

int main(void)
{
    test_catalogue();
    test_tube_parts();
    test_models();
    test_electron_needs_ap5();
    test_boards();
    test_display_options_count();
    test_left_out();
    if (failures != 0) {
        printf("%d failure(s)\n", failures);
        return 1;
    }
    printf("addon: ok\n");
    return 0;
}
