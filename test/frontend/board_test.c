/* Unit tests for the board catalogue and the fit rule. */
#include "bbc_board.h"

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

#define P1 BBC_ITEM_BIT(BBC_ITEM_PLUS1)

static bbc_board_fit_t fits(bbc_model_t model, int ram_kb, uint32_t items,
                            const char *const *ids, int count,
                            const char *id)
{
    bbc_board_set_t set = {model, ram_kb, items, ids, count};

    return bbc_board_fits(&set, bbc_board_find(id));
}

static void test_catalogue(void)
{
    CHECK(bbc_board_count() > 10);
    for (int i = 0; i < bbc_board_count(); i++) {
        const bbc_board_t *b = bbc_board_at(i);

        CHECK(bbc_board_find(b->id) == b);
        CHECK((b->nv & ~b->ram) == 0u);
        CHECK(b->models != 0u);
        /* The B+ takes pairs of banks. */
        if ((b->models & BBC_BOARD_ON_BPLUS) != 0u &&
            b->kind == BBC_BOARD_BANKS) {
            for (int bank = 0; bank < 16; bank += 2) {
                CHECK(((b->ram >> bank) & 1u) == ((b->ram >> (bank + 1)) & 1u));
            }
        }
    }
    CHECK(bbc_board_find("nothing") == NULL);
    CHECK(bbc_board_at(-1) == NULL && bbc_board_at(bbc_board_count()) == NULL);
}

static void test_models(void)
{
    CHECK(fits(BBC_MODEL_B, 32, 0, NULL, 0, "swr128") == BBC_BOARD_FITS);
    CHECK(fits(BBC_MODEL_B, 32, 0, NULL, 0, "emram32") ==
          BBC_BOARD_NOT_FOR_MODEL);
    CHECK(fits(BBC_MODEL_BPLUS, 64, 0, NULL, 0, "ramamp") ==
          BBC_BOARD_NOT_FOR_MODEL);
    CHECK(fits(BBC_MODEL_BPLUS, 64, 0, NULL, 0, "swr128") == BBC_BOARD_FITS);
    CHECK(fits(BBC_MODEL_MASTER128, 0, 0, NULL, 0, "swr32") ==
          BBC_BOARD_NOT_FOR_MODEL);
    CHECK(fits(BBC_MODEL_MASTER128, 0, 0, NULL, 0, "abr") == BBC_BOARD_FITS);
    CHECK(fits(BBC_MODEL_MASTER128, 0, 0, NULL, 0, "elksd64") ==
          BBC_BOARD_NOT_FOR_MODEL);
    CHECK(fits(BBC_MODEL_B, 32, 0, NULL, 0, "we32kram") == BBC_BOARD_FITS);
    CHECK(fits(BBC_MODEL_BPLUS, 64, 0, NULL, 0, "we32kram") ==
          BBC_BOARD_NOT_FOR_MODEL);
}

static void test_electron(void)
{
    const char *sd[] = {"elksd64"};
    const char *carts[] = {"abr", "emram32"};

    CHECK(fits(BBC_MODEL_ELECTRON, 0, 0, NULL, 0, "emram32") ==
          BBC_BOARD_NEEDS);
    CHECK(fits(BBC_MODEL_ELECTRON, 0, P1, NULL, 0, "emram32") == BBC_BOARD_FITS);
    CHECK(fits(BBC_MODEL_ELECTRON, 0, P1, NULL, 0, "elksd64") ==
          BBC_BOARD_CLASH);
    CHECK(fits(BBC_MODEL_ELECTRON, 0, 0, NULL, 0, "elksd128") == BBC_BOARD_FITS);
    CHECK(fits(BBC_MODEL_ELECTRON, 0, 0, sd, 1, "elksd128") ==
          BBC_BOARD_CLASH);
    CHECK(fits(BBC_MODEL_ELECTRON, 0, 0, sd, 1, "elksd64") ==
          BBC_BOARD_ALREADY);
    CHECK(fits(BBC_MODEL_ELECTRON, 0, BBC_ITEM_BIT(BBC_ITEM_PLUS3), NULL, 0,
               "elksd128") == BBC_BOARD_CLASH);
    CHECK(fits(BBC_MODEL_ELECTRON, 0, BBC_ITEM_BIT(BBC_ITEM_PLUS3), NULL, 0,
               "elksd64") == BBC_BOARD_FITS);
    CHECK(fits(BBC_MODEL_ELECTRON, 0, P1, carts, 2, "jram") ==
          BBC_BOARD_SOCKETS_FULL);
    CHECK(fits(BBC_MODEL_ELECTRON, 0, P1, carts, 1, "jram") == BBC_BOARD_FITS);
}

static void test_banks(void)
{
    const char *fitted[] = {"swr64"};
    const char *main_ram[] = {"we32kram"};

    CHECK(fits(BBC_MODEL_B, 32, 0, fitted, 1, "swr128") ==
          BBC_BOARD_BANK_TAKEN);
    CHECK(fits(BBC_MODEL_B, 32, 0, fitted, 1, "swr32") ==
          BBC_BOARD_BANK_TAKEN);
    CHECK(fits(BBC_MODEL_B, 32, 0, fitted, 1, "ramamp") ==
          BBC_BOARD_BANK_TAKEN);
    CHECK(fits(BBC_MODEL_B, 32, 0, fitted, 1, "swr64") == BBC_BOARD_ALREADY);
    CHECK(fits(BBC_MODEL_B, 32, 0, fitted, 1, "swr16") == BBC_BOARD_BANK_TAKEN);
    CHECK(fits(BBC_MODEL_B, 32, 0, main_ram, 1, "ariesb20") ==
          BBC_BOARD_ONE_MAIN_RAM);
    CHECK(fits(BBC_MODEL_B, 32, 0, main_ram, 1, "swr64") == BBC_BOARD_FITS);
    /* The B+128 already has RAM in banks 0, 1, 12 and 13. */
    CHECK(fits(BBC_MODEL_BPLUS, 128, 0, NULL, 0, "swr64") ==
          BBC_BOARD_BANK_TAKEN);
    CHECK(fits(BBC_MODEL_BPLUS, 64, 0, NULL, 0, "swr64") == BBC_BOARD_FITS);
    CHECK(fits(BBC_MODEL_BPLUS, 128, 0, NULL, 0, "swr32") == BBC_BOARD_FITS);
}

static void test_cart_banks(void)
{
    const bbc_board_t *abr = bbc_board_find("abr");

    CHECK(bbc_board_ram_banks(abr, BBC_MODEL_ELECTRON, 0) == 0x000Cu);
    CHECK(bbc_board_ram_banks(abr, BBC_MODEL_ELECTRON, 1) == 0x0003u);
    CHECK(bbc_board_ram_banks(abr, BBC_MODEL_MASTER128, 0) == 0x0003u);
    CHECK(bbc_board_ram_banks(abr, BBC_MODEL_MASTER128, 1) == 0x000Cu);
    CHECK(bbc_board_ram_banks(bbc_board_find("swr32"), BBC_MODEL_B, 0) ==
          0xC000u);
    {
        bbc_board_set_t set = {BBC_MODEL_ELECTRON, 0, P1, NULL, 0};
        char why[80];

        CHECK(bbc_board_fits_why(&set, bbc_board_find("elksd64"), why,
                                 sizeof(why)) == BBC_BOARD_CLASH);
        CHECK(strcmp(why, "uses the expansion edge: remove the Plus 1") == 0);
        set.items = 0u;
        CHECK(bbc_board_fits_why(&set, bbc_board_find("abr"), why,
                                 sizeof(why)) == BBC_BOARD_NEEDS);
        CHECK(strcmp(why, "needs the Plus 1") == 0);
    }
}

int main(void)
{
    test_catalogue();
    test_models();
    test_electron();
    test_banks();
    test_cart_banks();
    if (failures != 0) {
        printf("board: %d failures\n", failures);
        return 1;
    }
    printf("board: all tests passed\n");
    return 0;
}
