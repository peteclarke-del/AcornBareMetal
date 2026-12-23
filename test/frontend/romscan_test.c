/* Unit tests for telling ROM images apart. */
#include "bbc_romscan.h"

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

static uint8_t image[0x8000];

/* A sideways ROM header at base with the given type, title and version. */
static void header(size_t base, uint8_t type, const char *title,
                   const char *version)
{
    size_t at = base + 9u;

    image[base + 0u] = 0x4C;
    image[base + 3u] = 0x4C;
    image[base + 6u] = type;
    image[base + 8u] = 3;
    memcpy(&image[at], title, strlen(title) + 1u);
    at += strlen(title) + 1u;
    if (version != NULL) {
        memcpy(&image[at], version, strlen(version) + 1u);
        at += strlen(version) + 1u;
    }
    image[base + 7u] = (uint8_t)(at - 1u - base);
    memcpy(&image[at], "(C)Acorn", 8);
}

static void identify(size_t size, bbc_romscan_info_t *info)
{
    bbc_romscan_identify(image, size < 0x4000u ? size : 0x4000u, size, info);
}

static void test_sideways(void)
{
    bbc_romscan_info_t info;

    memset(image, 0, sizeof(image));
    header(0, 0xC2, "BASIC", "2.00");
    identify(0x4000u, &info);
    CHECK(info.kind == BBC_ROMSCAN_SIDEWAYS);
    CHECK(strcmp(info.title, "BASIC") == 0);
    CHECK(strcmp(info.version, "2.00") == 0);
    CHECK(info.lang == 1 && info.service == 1);
    CHECK(info.size == 0x4000u);

    /* A service-only ROM with no version text shows its binary version. */
    memset(image, 0, sizeof(image));
    header(0, 0x82, "DFS", NULL);
    identify(0x4000u, &info);
    CHECK(info.kind == BBC_ROMSCAN_SIDEWAYS);
    CHECK(strcmp(info.version, "v3") == 0);
    CHECK(info.lang == 0 && info.service == 1);

    /* An 8 KB ROM, and a 16 KB image holding it in the upper half. */
    memset(image, 0, sizeof(image));
    header(0, 0x82, "Small", "1.0");
    identify(0x2000u, &info);
    CHECK(info.kind == BBC_ROMSCAN_SIDEWAYS && info.size == 0x2000u);
    memset(image, 0, sizeof(image));
    header(0x2000u, 0x82, "Upper", "1.0");
    identify(0x4000u, &info);
    CHECK(info.kind == BBC_ROMSCAN_SIDEWAYS && strcmp(info.title, "Upper") == 0);
}

static void test_not_sideways(void)
{
    bbc_romscan_info_t info;

    /* No copyright text. */
    memset(image, 0, sizeof(image));
    header(0, 0xC2, "BASIC", "2.00");
    image[image[7] + 1u] = 'X';
    identify(0x4000u, &info);
    CHECK(info.kind == BBC_ROMSCAN_UNKNOWN);

    /* No language or service bit. */
    memset(image, 0, sizeof(image));
    header(0, 0x02, "BASIC", "2.00");
    identify(0x4000u, &info);
    CHECK(info.kind == BBC_ROMSCAN_UNKNOWN);

    /* A copyright offset that points off the end. */
    memset(image, 0, sizeof(image));
    header(0, 0xC2, "BASIC", "2.00");
    image[7] = 0xFF;
    identify(0x100u, &info);
    CHECK(info.kind == BBC_ROMSCAN_UNKNOWN);
}

/* An operating system image: vectors at the end of the 16 KB at base. */
static void os_image(size_t base, const char *banner, const char *os)
{
    memcpy(&image[base + 0x100u], banner, strlen(banner) + 1u);
    memcpy(&image[base + 0x200u], os, strlen(os) + 1u);
    for (size_t v = 0x3FFAu; v < 0x4000u; v += 2u) {
        image[base + v] = 0x00;
        image[base + v + 1u] = 0xD9;
    }
}

static void test_system(void)
{
    bbc_romscan_info_t info;

    memset(image, 0, sizeof(image));
    os_image(0, "Acorn Electron", "OS 1.00");
    identify(0x4000u, &info);
    CHECK(info.kind == BBC_ROMSCAN_SYSTEM);
    CHECK(strcmp(info.title, "Electron OS 1.00") == 0);

    memset(image, 0, sizeof(image));
    os_image(0, "Acorn MOS", "OS 3.20");
    identify(0x4000u, &info);
    CHECK(info.kind == BBC_ROMSCAN_SYSTEM && strcmp(info.title, "MOS 3.20") == 0);

    memset(image, 0, sizeof(image));
    os_image(0, "Acorn OS", "OS 1.20");
    identify(0x4000u, &info);
    CHECK(strcmp(info.title, "OS 1.20") == 0);

    /* BASIC in the low half and the OS above it. */
    memset(image, 0, sizeof(image));
    header(0, 0xC2, "BASIC", "2.00");
    os_image(0x4000u, "Acorn OS", "OS 2.00");
    bbc_romscan_identify(image, 0x8000u, 0x8000u, &info);
    CHECK(info.kind == BBC_ROMSCAN_SYSTEM && strstr(info.title, "OS 2.00") != NULL);
    CHECK(strcmp(info.version, "with BASIC") == 0);

    /* Vectors below &C000 are not an operating system, and no text still
     * gives a plain name. */
    memset(image, 0, sizeof(image));
    os_image(0, "x", "y");
    identify(0x4000u, &info);
    CHECK(info.kind == BBC_ROMSCAN_SYSTEM && strcmp(info.title, "System ROM") == 0);
    image[0x3FFD] = 0x80;
    identify(0x4000u, &info);
    CHECK(info.kind == BBC_ROMSCAN_UNKNOWN);

    memset(image, 0, sizeof(image));
    identify(0x20000u, &info);
    CHECK(info.kind == BBC_ROMSCAN_SYSTEM && strcmp(info.title, "Master 128 ROM image") == 0);
}

static void test_char_and_cartridge(void)
{
    bbc_romscan_info_t info;

    memset(image, 0, sizeof(image));
    memset(&image[330], 0x18, 10);
    identify(960u, &info);
    CHECK(info.kind == BBC_ROMSCAN_CHAR);
    CHECK(strcmp(info.title, "Teletext font") == 0);
    image[0] = 1;
    identify(960u, &info);
    CHECK(info.kind == BBC_ROMSCAN_UNKNOWN);
    image[0] = 0;
    memset(&image[330], 0, 10);
    identify(960u, &info);
    CHECK(info.kind == BBC_ROMSCAN_UNKNOWN);

    memset(image, 0, sizeof(image));
    header(0, 0x82, "Game", "1.0");
    header(0x4000u, 0x82, "Game", "1.0");
    bbc_romscan_identify(image, 0x8000u, 0x8000u, &info);
    CHECK(info.kind == BBC_ROMSCAN_CARTRIDGE32);
    memset(&image[0x4000], 0, 0x4000);
    bbc_romscan_identify(image, 0x8000u, 0x8000u, &info);
    CHECK(info.kind == BBC_ROMSCAN_UNKNOWN);
}

typedef struct {
    const char *folder;
    const char *name;
    int is_dir;
    size_t size;
    int image; /* 0 sideways ROM, 1 operating system, 2 blank */
} card_file_t;

static const card_file_t k_card[] = {
    {"roms", "BASIC.rom", 0, 0x4000, 0},
    {"roms", "OS12.ROM", 0, 0x4000, 1},
    {"roms", "notes.txt", 0, 0x4000, 0},
    {"roms", "huge.rom", 0, 100000, 0},
    {"roms", "blank.bin", 0, 0x4000, 2},
    {"roms", ".hidden.rom", 0, 0x4000, 0},
    {"roms", "tools", 1, 0, 0},
    {"roms", "nodots", 0, 0x4000, 0},
    {"roms/tools", "Aaa.ic01", 0, 0x4000, 0},
    {"roms/tools", "more", 1, 0, 0},
    {"roms/tools/more", "Deep.rom", 0, 0x4000, 0},
    {"roms/tools/more", "deeper", 1, 0, 0},
    {"roms/tools/more/deeper", "TooDeep.rom", 0, 0x4000, 0},
};

static int fake_list(void *context, const char *folder, bbc_romscan_add_fn add,
                     void *list)
{
    int found = 0;

    (void)context;
    for (size_t i = 0; i < sizeof(k_card) / sizeof(k_card[0]); i++) {
        if (strcmp(k_card[i].folder, folder) == 0) {
            add(list, k_card[i].name, k_card[i].is_dir, k_card[i].size);
            found = 1;
        }
    }
    return found || strcmp(folder, "empty") == 0 ? 0 : -1;
}

static int fake_read(void *context, const char *path, uint8_t *buf, size_t cap,
                     size_t *len)
{
    (void)context;
    for (size_t i = 0; i < sizeof(k_card) / sizeof(k_card[0]); i++) {
        char full[128];

        snprintf(full, sizeof(full), "%s/%s", k_card[i].folder, k_card[i].name);
        if (strcmp(full, path) == 0) {
            memset(image, 0, sizeof(image));
            if (k_card[i].image == 0) {
                header(0, 0xC2, "Tool", "1.0");
            } else if (k_card[i].image == 1) {
                os_image(0, "Acorn OS", "OS 1.20");
            }
            *len = k_card[i].size < cap ? k_card[i].size : cap;
            memcpy(buf, image, *len > sizeof(image) ? sizeof(image) : *len);
            return 0;
        }
    }
    return -1;
}

static void test_scan(void)
{
    static bbc_romscan_t scan;

    bbc_romscan_clear(&scan);
    CHECK(bbc_romscan_folder(&scan, fake_list, fake_read, NULL, "roms", 2) == 0);
    /* BASIC, OS12, nodots, Aaa.ic01 and Deep.rom: not the text file, the
     * oversize one, the blank one, the hidden one or the third level. */
    CHECK(scan.count == 5);
    /* Finding them again adds nothing. */
    CHECK(bbc_romscan_folder(&scan, fake_list, fake_read, NULL, "roms", 2) == 0);
    CHECK(scan.count == 5);
    bbc_romscan_sort(&scan);
    CHECK(strcmp(scan.entry[0].info.title, "OS 1.20") == 0);
    CHECK(scan.entry[0].info.kind == BBC_ROMSCAN_SYSTEM);
    CHECK(strcmp(scan.entry[1].path, "roms/BASIC.rom") == 0 ||
          strcmp(scan.entry[1].path, "roms/nodots") == 0);
    CHECK(strcmp(scan.entry[1].info.title, "Tool") == 0);
    /* Depth 0 stays in the folder; a missing folder is reported. */
    bbc_romscan_clear(&scan);
    CHECK(bbc_romscan_folder(&scan, fake_list, fake_read, NULL, "roms", 0) == 0);
    CHECK(scan.count == 3);
    CHECK(bbc_romscan_folder(&scan, fake_list, fake_read, NULL, "nothing", 1) == -1);
}

int main(void)
{
    test_sideways();
    test_not_sideways();
    test_system();
    test_char_and_cartridge();
    test_scan();
    if (failures != 0) {
        printf("%d failure(s)\n", failures);
        return 1;
    }
    printf("romscan tests passed\n");
    return 0;
}
