#include "acorn_machine.h"
#include "inflate.h"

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

/* Fill buf so that its last four bytes make its CRC-32 equal target. */
static void forge_crc(uint8_t *buf, size_t n, uint32_t target)
{
    uint32_t reg = ~inflate_crc32(0, buf, n - 4u);
    uint32_t want = ~target;

    for (int i = 0; i < 32; i++)
    {
        want = (want & 0x80000000u) != 0u ? ((want ^ 0xEDB88320u) << 1) | 1u
                                          : want << 1;
    }
    want ^= reg;
    for (int i = 0; i < 4; i++)
    {
        buf[n - 4u + (size_t)i] = (uint8_t)(want >> (8 * i));
    }
    CHECK(inflate_crc32(0, buf, n) == target);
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
}

int main(void)
{
    identify();
    zones(BBC_MODEL_B);
    zones(BBC_MODEL_BPLUS);
    zones(BBC_MODEL_MASTER128);
    resets();
    refusals();
    ids();
    ccibase();
    peek_is_quiet();
    if (failures != 0)
    {
        printf("%d failures\n", failures);
        return 1;
    }
    printf("carrier ok\n");
    return 0;
}
