#include "acorn_machine.h"
#include "inflate.h"
#include "../../support/forge_crc.h"

#include <stdio.h>
#include <string.h>

static int failures;

#define CHECK(cond)                                                            \
    do                                                                         \
    {                                                                          \
        if (!(cond))                                                           \
        {                                                                      \
            printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);             \
            failures++;                                                        \
        }                                                                      \
    } while (0)

static uint8_t os[0x4000];
static uint8_t image[0x8000];

/* Bank 0 reads 0xA0 and bank 1 reads 0xB1 everywhere. */
static void make_image(void)
{
    memset(image, 0xA0, 0x4000);
    memset(image + 0x4000, 0xB1, 0x4000);
}

/* Installs 'code' at &C000 as the reset code, ending in a jump to itself. */
static void install(acorn_machine_t *m, const uint8_t *code, size_t len)
{
    memset(os, 0xEA, sizeof os);
    memcpy(os, code, len);
    os[len] = 0x4C;
    os[len + 1] = (uint8_t)(0xC000u + len);
    os[len + 2] = 0xC0;
    os[0x3FFC] = 0x00;
    os[0x3FFD] = 0xC0;
    CHECK(acorn_machine_load_system_rom(m, os, sizeof os) == 0);
}

#define LDA_ABS(a) 0xAD, (uint8_t)(a), (uint8_t)((a) >> 8)
#define STA_ZP(z) 0x85, (z)

/* Page the carrier in, then read zones and plain addresses, storing each
 * result in zero page. */
static void run_reads(acorn_machine_t *m)
{
    const uint8_t code[] = {
        0xA9, 0x05, 0x8D, 0x30, 0xFE,        /* ROMSEL = 5 */
        LDA_ABS(0x8000), STA_ZP(0x70),       /* bank 0 at power-on */
        LDA_ABS(0x8100), STA_ZP(0x71),       /* not a zone: no change */
        LDA_ABS(0x8040), STA_ZP(0x72),       /* zone: bank 1, read from it */
        LDA_ABS(0x8100), STA_ZP(0x73),       /* stays on bank 1 */
        LDA_ABS(0x8060), STA_ZP(0x74),       /* zone: bank 0 */
        LDA_ABS(0xBFA0), STA_ZP(0x75),       /* zone: bank 1 */
        LDA_ABS(0xBFC0), STA_ZP(0x76),       /* zone: bank 0 */
        LDA_ABS(0xBFE0), STA_ZP(0x77),       /* zone: bank 1 */
    };

    install(m, code, sizeof code);
    acorn_machine_reset(m, BBC_MACHINE_RESET_COLD);
    acorn_machine_run_field(m);
}

static void zones(bbc_model_t model)
{
    acorn_machine_t *m = acorn_machine_create(ACORN_BBC);

    make_image();
    bbc_machine_set_model(acorn_machine_bbc(m), model);
    CHECK(acorn_machine_set_slot_carrier(m, 5, BBC_CARRIER_CCIWORD, image,
                                         sizeof image) == 0);
    run_reads(m);
    CHECK(acorn_machine_peek_memory(m, 0x70) == 0xA0);
    CHECK(acorn_machine_peek_memory(m, 0x71) == 0xA0);
    CHECK(acorn_machine_peek_memory(m, 0x72) == 0xB1);
    CHECK(acorn_machine_peek_memory(m, 0x73) == 0xB1);
    CHECK(acorn_machine_peek_memory(m, 0x74) == 0xA0);
    CHECK(acorn_machine_peek_memory(m, 0x75) == 0xB1);
    CHECK(acorn_machine_peek_memory(m, 0x76) == 0xA0);
    CHECK(acorn_machine_peek_memory(m, 0x77) == 0xB1);
    acorn_machine_destroy(m);
}

/* Four banks, each filled with its own number, chosen by the top four zones. */
static void ccibase(void)
{
    static uint8_t big[0x10000];
    bbc_carrier_t *c;
    static const uint16_t zone[4] = {0x3F80, 0x3FA0, 0x3FC0, 0x3FE0};

    for (unsigned b = 0; b < 4; b++)
    {
        memset(big + b * 0x4000u, (int)(0x10u + b), 0x4000u);
    }
    c = bbc_carrier_create(BBC_CARRIER_CCIBASE, big, sizeof big);
    CHECK(c != NULL);
    CHECK(bbc_carrier_read(c, 0x0000) == 0x10);
    for (unsigned b = 0; b < 4; b++)
    {
        CHECK(bbc_carrier_read(c, zone[3u - b]) == 0x10u + (3u - b));
        CHECK(bbc_carrier_read(c, 0x0100) == 0x10u + (3u - b));
        CHECK(bbc_carrier_read(c, (uint16_t)(zone[3u - b] + 0x1F)) == 0x10u + (3u - b));
    }
    CHECK(bbc_carrier_read(c, 0x3F00) == 0x10);
    CHECK(bbc_carrier_read(c, 0x3F7F) == 0x10);
    bbc_carrier_destroy(c);
    /* The 32K Wordwise Plus II image repeats in the upper banks. */
    c = bbc_carrier_create(BBC_CARRIER_CCIBASE, big, 0x8000u);
    CHECK(c != NULL);
    CHECK(bbc_carrier_read(c, 0x3FC0) == 0x10);
    CHECK(bbc_carrier_read(c, 0x3FA0) == 0x11);
    CHECK(bbc_carrier_create(BBC_CARRIER_CCIBASE, big, 0x4000u) == NULL);
    bbc_carrier_destroy(c);
}

/* Fill a unit-sized piece n of the image with 0x40 + n. */
static void tag(uint8_t *img, size_t size, size_t unit)
{
    for (size_t i = 0; i < size / unit; i++)
    {
        memset(img + i * unit, (int)(0x40u + i), unit);
    }
}

static uint8_t at(bbc_carrier_t *c, unsigned off)
{
    return bbc_carrier_read(c, (uint16_t)off);
}

/* SpellMaster: bank 0 is left only by a zone, and only exactly &BFE0 returns. */
static void ccispell(void)
{
    static uint8_t big[0x20000];
    bbc_carrier_t *c;

    tag(big, sizeof big, 0x4000u);
    c = bbc_carrier_create(BBC_CARRIER_CCISPELL, big, sizeof big);
    CHECK(c != NULL);
    CHECK(at(c, 0x0000) == 0x40);
    CHECK(at(c, 0x3FC0) == 0x41);
    CHECK(at(c, 0x3F00) == 0x41); /* not from bank 0: stays */
    CHECK(at(c, 0x3FE1) == 0x41);
    CHECK(at(c, 0x3FE0) == 0x40);
    CHECK(at(c, 0x3FE1) == 0x40);
    CHECK(at(c, 0x3F00) == 0x47);
    CHECK(at(c, 0x3FE0) == 0x40);
    CHECK(at(c, 0x3FA0) == 0x42);
    CHECK(at(c, 0x3FE0) == 0x40);
    CHECK(at(c, 0x3F20) == 0x46);
    bbc_carrier_destroy(c);
}

/* The 8K scheme: the low 8K never moves, the high 8K follows the bank. */
static void eight_k(bbc_carrier_type_t type, size_t size, const uint16_t *zone,
                    unsigned banks)
{
    static uint8_t img[0x10000];
    bbc_carrier_t *c;

    tag(img, size, 0x2000u);
    c = bbc_carrier_create(type, img, size);
    CHECK(c != NULL);
    CHECK(at(c, 0x0000) == 0x40 && at(c, 0x2000) == 0x40);
    for (unsigned b = banks; b-- > 0;)
    {
        CHECK(at(c, zone[b]) == 0x40); /* zones in the low half read fixed ROM */
        CHECK(at(c, 0x2100) == 0x40 + b);
        CHECK(at(c, 0x0100) == 0x40);
    }
    bbc_carrier_destroy(c);
}

static void two_bank(bbc_carrier_type_t type, unsigned low, unsigned high)
{
    static uint8_t img[0x8000];
    bbc_carrier_t *c;

    tag(img, sizeof img, 0x4000u);
    c = bbc_carrier_create(type, img, sizeof img);
    CHECK(c != NULL);
    CHECK(at(c, 0x0000) == 0x40);
    CHECK(at(c, high) == 0x41);
    CHECK(at(c, 0x0000) == 0x41);
    CHECK(at(c, low) == 0x40);
    CHECK(at(c, 0x0000) == 0x40);
    CHECK(at(c, high + 3u) == 0x41); /* the zone is four bytes wide */
    CHECK(at(c, 0x3FF4) == 0x41);
    bbc_carrier_destroy(c);
}

/* Instant Mini Office II: a read in &A000-&A00F sets the bank to its low
 * four bits, and the bank number is ORed into the image address above bit 12. */
static void palmo2(void)
{
    static uint8_t img[0x20000];
    bbc_carrier_t *c;

    tag(img, sizeof img, 0x2000u);
    c = bbc_carrier_create(BBC_CARRIER_PALMO2, img, sizeof img);
    CHECK(c != NULL);
    CHECK(at(c, 0x0000) == 0x40);
    CHECK(at(c, 0x2005) == 0x45); /* the select read itself sees bank 5 */
    CHECK(at(c, 0x0000) == 0x45);
    CHECK(at(c, 0x2100) == 0x45); /* bank bits are ORed into the address */
    CHECK(at(c, 0x2000) == 0x41); /* bank 0 again */
    CHECK(at(c, 0x2010) == 0x41); /* outside the zone: no change */
    CHECK(at(c, 0x200E) == 0x4F);
    bbc_carrier_destroy(c);
}

static void pal_types(void)
{
    static const uint16_t qst[4] = {0x1340, 0x11E0, 0x0820, 0x12C0};
    static const uint16_t wap[8] = {0x1F00, 0x1F20, 0x1F40, 0x1F60,
                                    0x1F80, 0x1FA0, 0x1FC0, 0x1FE0};

    ccispell();
    eight_k(BBC_CARRIER_PALQST, 0x8000u, qst, 4);
    eight_k(BBC_CARRIER_PALWAP, 0x10000u, wap, 8);
    eight_k(BBC_CARRIER_PALWAP, 0x4000u, wap, 2);
    eight_k(BBC_CARRIER_PALTED, 0x8000u, wap + 4, 4);
    two_bank(BBC_CARRIER_PALABEP, 0x3FF8u, 0x3FFCu);
    two_bank(BBC_CARRIER_PALABE, 0x3FFCu, 0x3FF8u);
    palmo2();
}

/* Power-on selects bank 0; BREAK keeps the bank. */
static void resets(void)
{
    acorn_machine_t *m = acorn_machine_create(ACORN_BBC);
    const uint8_t code[] = {0xA9, 0x05, 0x8D, 0x30, 0xFE,
                            LDA_ABS(0x8040), STA_ZP(0x70)};

    make_image();
    bbc_machine_set_model(acorn_machine_bbc(m), BBC_MODEL_B);
    CHECK(acorn_machine_set_slot_carrier(m, 5, BBC_CARRIER_CCIWORD, image,
                                         sizeof image) == 0);
    install(m, code, sizeof code);
    acorn_machine_reset(m, BBC_MACHINE_RESET_COLD);
    acorn_machine_run_field(m);
    CHECK(acorn_machine_peek_memory(m, 0x70) == 0xB1);
    CHECK(bbc_machine_carrier_bank(acorn_machine_bbc(m), 5) == 1);
    acorn_machine_reset(m, BBC_MACHINE_RESET_WARM);
    CHECK(bbc_machine_carrier_bank(acorn_machine_bbc(m), 5) == 1);
    acorn_machine_reset(m, BBC_MACHINE_RESET_BREAK);
    CHECK(bbc_machine_carrier_bank(acorn_machine_bbc(m), 5) == 1);
    acorn_machine_reset(m, BBC_MACHINE_RESET_COLD);
    CHECK(bbc_machine_carrier_bank(acorn_machine_bbc(m), 5) == 0);
    acorn_machine_destroy(m);
}

/* A slot that held a carrier and is then given a plain ROM reads the ROM. */
static void refit(void)
{
    acorn_machine_t *m = acorn_machine_create(ACORN_BBC);
    static uint8_t plain[0x4000];
    const uint8_t code[] = {0xA9, 0x05, 0x8D, 0x30, 0xFE,
                            LDA_ABS(0x8040), STA_ZP(0x70)};

    make_image();
    memset(plain, 0x77, sizeof plain);
    bbc_machine_set_model(acorn_machine_bbc(m), BBC_MODEL_B);
    CHECK(acorn_machine_set_slot_carrier(m, 5, BBC_CARRIER_CCIWORD, image,
                                         sizeof image) == 0);
    CHECK(acorn_machine_set_slot_rom(m, 5, plain, sizeof plain) == 0);
    install(m, code, sizeof code);
    acorn_machine_reset(m, BBC_MACHINE_RESET_COLD);
    acorn_machine_run_field(m);
    CHECK(acorn_machine_peek_memory(m, 0x70) == 0x77);
    acorn_machine_set_slot_ram(m, 5);
    CHECK(acorn_machine_set_slot_carrier(m, 5, BBC_CARRIER_CCIWORD, image,
                                         sizeof image) == 0);
    acorn_machine_set_slot_ram(m, 5);
    acorn_machine_destroy(m);
}

static void refusals(void)
{
    acorn_machine_t *m = acorn_machine_create(ACORN_BBC);
    acorn_machine_t *e = acorn_machine_create(ACORN_ELECTRON);

    make_image();
    CHECK(acorn_machine_set_slot_carrier(m, 5, BBC_CARRIER_CCIWORD, image,
                                         0x4000) == -1);
    CHECK(acorn_machine_set_slot_carrier(m, 5, BBC_CARRIER_NONE, image,
                                         sizeof image) == -1);
    CHECK(acorn_machine_set_slot_carrier(m, 16, BBC_CARRIER_CCIWORD, image,
                                         sizeof image) == -1);
    CHECK(acorn_machine_set_slot_carrier(e, 5, BBC_CARRIER_CCIWORD, image,
                                         sizeof image) == -1);
    acorn_machine_destroy(m);
    acorn_machine_destroy(e);
}

static void ids(void)
{
    CHECK(strcmp(bbc_carrier_id(BBC_CARRIER_CCIWORD), "cciword") == 0);
    CHECK(bbc_carrier_from_id("cciword") == BBC_CARRIER_CCIWORD);
    CHECK(bbc_carrier_from_id("nonesuch") == BBC_CARRIER_NONE);
    CHECK(bbc_carrier_from_id(NULL) == BBC_CARRIER_NONE);
    CHECK(bbc_carrier_id(BBC_CARRIER_NONE) == NULL);
    CHECK(bbc_carrier_size(BBC_CARRIER_CCIWORD) == 0x8000u);
}

/* A debugger peek does not select a bank. */
static void peek_is_quiet(void)
{
    bbc_carrier_t *c;

    make_image();
    c = bbc_carrier_create(BBC_CARRIER_CCIWORD, image, sizeof image);
    CHECK(c != NULL);
    CHECK(bbc_carrier_peek(c, 0x0040) == 0xA0);
    CHECK(bbc_carrier_bank(c) == 0);
    CHECK(bbc_carrier_read(c, 0x0040) == 0xB1);
    CHECK(bbc_carrier_bank(c) == 1);
    CHECK(bbc_carrier_view(c)[0] == 0xB1);
    bbc_carrier_reset(c);
    CHECK(bbc_carrier_bank(c) == 0);
    bbc_carrier_destroy(c);
}

static void identify(void)
{
    static uint8_t buf[0x8000];
    bbc_carrier_match_t m;

    memset(buf, 0x55, sizeof buf);
    CHECK(bbc_carrier_identify(buf, sizeof buf, &m) == 0);
    CHECK(bbc_carrier_identify(NULL, sizeof buf, &m) == 0);

    /* AMX Design 1.00: the 32K image sits on an Inter-Word carrier. */
    forge_crc(buf, 0x8000u, 0xA72E2E59u);
    CHECK(bbc_carrier_identify(buf, 0x8000u, &m) == 1);
    CHECK(strcmp(m.name, "AMX Design") == 0);
    CHECK(strcmp(m.carrier_id, "cciword") == 0);
    CHECK(m.type == BBC_CARRIER_CCIWORD && m.whole == NULL);

    /* A flat 16K dump of half of it. */
    forge_crc(buf, 0x4000u, 0xB8AB60BDu);
    CHECK(bbc_carrier_identify(buf, 0x4000u, &m) == 1);
    CHECK(m.carrier_id == NULL && m.type == BBC_CARRIER_NONE);
    CHECK(strcmp(m.whole, "AMX Design") == 0);

    /* The size must match as well as the CRC. */
    forge_crc(buf, 0x2000u, 0xA72E2E59u);
    CHECK(bbc_carrier_identify(buf, 0x2000u, &m) == 0);

    /* Larger images by their first 32K: Inter-Base 1.0A, 64K. */
    forge_crc(buf, 0x8000u, 0x62D98590u);
    CHECK(bbc_carrier_identify_head(buf, 0x10000u, &m) == 1);
    CHECK(strcmp(m.carrier_id, "ccibase") == 0);
    CHECK(bbc_carrier_identify_head(buf, 0x20000u, &m) == 0);
    CHECK(bbc_carrier_identify_head(buf, 0x8000u, &m) == 0);
}

int main(void)
{
    identify();
    zones(BBC_MODEL_B);
    zones(BBC_MODEL_BPLUS);
    zones(BBC_MODEL_MASTER128);
    resets();
    refit();
    refusals();
    ids();
    ccibase();
    pal_types();
    peek_is_quiet();
    if (failures != 0)
    {
        printf("%d failures\n", failures);
        return 1;
    }
    printf("carrier ok\n");
    return 0;
}
