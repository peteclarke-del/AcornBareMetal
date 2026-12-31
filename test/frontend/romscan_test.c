/* Unit tests for telling ROM images apart. */
#include "bbc_romindex.h"
#include "bbc_romscan.h"
#include "../support/forge_crc.h"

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

    /* No version text, no version: the binary version byte is not a
     * release number. */
    memset(image, 0, sizeof(image));
    header(0, 0x82, "DFS", NULL);
    identify(0x4000u, &info);
    CHECK(info.kind == BBC_ROMSCAN_SIDEWAYS);
    CHECK(info.version[0] == '\0');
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

static void test_tube_host(void)
{
    static const uint8_t dnfs[8] = {0xE7, 0x45, 0xE3, 0x48, 0x95, 0x22, 0x5A, 0x66};
    uint8_t other[8];
    bbc_romscan_info_t info;
    FILE *f;

    CHECK(bbc_romscan_hash_tube_host(dnfs) == 1);
    memcpy(other, dnfs, sizeof(other));
    other[7] ^= 1u;
    CHECK(bbc_romscan_hash_tube_host(other) == 0);

    /* Tube register accesses and service compares alone do not make a host. */
    memset(image, 0, sizeof(image));
    header(0, 0x82, "DFS", "2.23");
    for (int i = 0; i < 8; i++)
    {
        image[0x100 + 3 * i] = 0xAD;
        image[0x101 + 3 * i] = (uint8_t)(0xE0 + i);
        image[0x102 + 3 * i] = 0xFE;
    }
    identify(0x4000u, &info);
    CHECK(info.tube_host == 0);

    /* The real DNFS, when the ROM tree is present. */
    f = fopen("roms/BBC B/MAME/bbcb/dnfs120-201666.rom", "rb");
    if (f != NULL)
    {
        size_t n = fread(image, 1, sizeof(image), f);

        fclose(f);
        identify(n, &info);
        CHECK(info.tube_host == 1);
    }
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

/* Whole images of carrier ROMs are one ROM each, found from the first 32K
 * when the file is larger than the 32K the scan reads. */
static void test_carrier_images(void)
{
    uint8_t *big = image;
    bbc_romscan_info_t info;

    memset(image, 0, sizeof(image));
    header(0, 0x82, "Carrier", "1.0");
    forge_crc(big, 0x8000u, 0xA72E2E59u);
    bbc_romscan_identify(big, 0x8000u, 0x8000u, &info);
    CHECK(info.kind == BBC_ROMSCAN_SIDEWAYS && info.carrier != NULL);

    /* Inter-Base 1.0A, 64K: the first 32K is read. */
    forge_crc(big, 0x8000u, 0x62D98590u);
    bbc_romscan_identify(big, 0x8000u, 0x10000u, &info);
    CHECK(info.kind == BBC_ROMSCAN_SIDEWAYS && info.carrier != NULL);
    CHECK(info.carrier != NULL && strcmp(info.carrier, "ccibase") == 0);

    /* SpellMaster 1.69, 128K, is not a Master 128 system image. */
    forge_crc(big, 0x8000u, 0xE2BE50A6u);
    bbc_romscan_identify(big, 0x8000u, 0x20000u, &info);
    CHECK(info.kind == BBC_ROMSCAN_SIDEWAYS && info.carrier != NULL);
    CHECK(info.carrier != NULL && strcmp(info.carrier, "ccispell") == 0);

    /* An unlisted 128K image is still a system image. */
    forge_crc(big, 0x8000u, 0x12345678u);
    bbc_romscan_identify(big, 0x8000u, 0x20000u, &info);
    CHECK(info.kind == BBC_ROMSCAN_SYSTEM);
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
    CHECK(info.carrier == NULL);
    memset(&image[0x4000], 0, 0x4000);
    bbc_romscan_identify(image, 0x8000u, 0x8000u, &info);
    CHECK(info.kind == BBC_ROMSCAN_UNKNOWN);

    /* A 6502 Tube client ROM names itself and ends in a reset vector. */
    memset(image, 0xff, sizeof(image));
    memcpy(&image[0x100], "Acorn TUBE 6502 64K\r", 20);
    image[0xffc] = 0x00;
    image[0xffd] = 0xf8;
    bbc_romscan_identify(image, 0x1000u, 0x1000u, &info);
    CHECK(info.kind == BBC_ROMSCAN_TUBE);
    CHECK(strcmp(info.title, "Acorn TUBE 6502 64K") == 0);
    CHECK(strcmp(info.version, "6502") == 0);
    image[0xffd] = 0x00;
    bbc_romscan_identify(image, 0x1000u, 0x1000u, &info);
    CHECK(info.kind == BBC_ROMSCAN_UNKNOWN);

    /* The Z80 client starts with DI and carries the Acorn copyright. */
    memset(image, 0, sizeof(image));
    image[0] = 0xf3;
    memcpy(&image[0x10], "Copyright Acorn Computers Ltd. 1984", 35);
    bbc_romscan_identify(image, 0x1000u, 0x1000u, &info);
    CHECK(info.kind == BBC_ROMSCAN_TUBE && strcmp(info.version, "z80") == 0);

    /* The 6809 client is a 2 KB image that names itself. */
    memset(image, 0, sizeof(image));
    memcpy(&image[0x14], "X\r6809 TUBE 64K 1.05 \r", 22);
    bbc_romscan_identify(image, 0x800u, 0x800u, &info);
    CHECK(info.kind == BBC_ROMSCAN_TUBE && strcmp(info.version, "6809") == 0);
    CHECK(strcmp(info.title, "Tube 6809 client") == 0);

    /* The 80186 client is a 16 KB image with its banner inside. */
    memset(image, 0, sizeof(image));
    memcpy(&image[0xcd2], "Acorn TUBE 80186 ", 17);
    bbc_romscan_identify(image, 0x4000u, 0x4000u, &info);
    CHECK(info.kind == BBC_ROMSCAN_TUBE && strcmp(info.version, "80186") == 0);

    memset(image, 0, sizeof(image));
    memcpy(&image[0x200], "Acorn ARM Second Processor ", 27);
    bbc_romscan_identify(image, 0x4000u, 0x4000u, &info);
    CHECK(info.kind == BBC_ROMSCAN_TUBE && strcmp(info.version, "arm2") == 0);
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

static int any_read(void *context, const char *path, uint8_t *buf, size_t cap,
                    size_t *len)
{
    (void)context;
    (void)path;
    memset(image, 0, sizeof(image));
    header(0, 0xC2, "Many", "1.0");
    *len = cap < 0x4000u ? cap : 0x4000u;
    memcpy(buf, image, *len);
    return 0;
}

static void test_many(void)
{
    static bbc_romscan_t scan;

    for (int i = 0; i < 1500; i++) {
        char path[32];

        snprintf(path, sizeof(path), "roms/R%d.rom", i);
        CHECK(bbc_romscan_add_path(&scan, any_read, NULL, path) == 0);
    }
    CHECK(scan.count == 1500 && !scan.truncated);
    CHECK(strcmp(scan.entry[1499].path, "roms/R1499.rom") == 0);
    bbc_romscan_clear(&scan);
    CHECK(scan.count == 0 && scan.capacity >= 1500);
    bbc_romscan_free(&scan);
}

static int counted_reads;

static int counting_read(void *context, const char *path, uint8_t *buf,
                         size_t cap, size_t *len)
{
    counted_reads++;
    return fake_read(context, path, buf, cap, len);
}

static void test_index(void)
{
    static bbc_romscan_t scan;
    static bbc_romscan_t known;
    static char text[8192];
    size_t n;

    bbc_romscan_clear(&scan);
    CHECK(bbc_romscan_folder(&scan, fake_list, fake_read, NULL, "roms", 2) == 0);
    n = bbc_romindex_format(&scan, text, sizeof(text));
    CHECK(n > 0 && n < sizeof(text));
    CHECK(strncmp(text, "ACORN ROM INDEX 2\n", 18) == 0);
    /* It reads back as the same ROMs. */
    CHECK(bbc_romindex_parse(&known, text, n) == 0 && known.count == scan.count);
    for (int i = 0; i < scan.count; i++) {
        CHECK(strcmp(known.entry[i].path, scan.entry[i].path) == 0);
        CHECK(known.entry[i].info.kind == scan.entry[i].info.kind);
        CHECK(known.entry[i].info.size == scan.entry[i].info.size);
        CHECK(known.entry[i].info.machines == scan.entry[i].info.machines);
        CHECK(known.entry[i].info.basis == scan.entry[i].info.basis);
        CHECK(known.entry[i].info.lang == scan.entry[i].info.lang);
        CHECK(strcmp(known.entry[i].info.title, scan.entry[i].info.title) == 0);
        CHECK(strcmp(known.entry[i].info.version,
                     scan.entry[i].info.version) == 0);
    }
    /* A scan with the index reads only what it does not hold. */
    bbc_romscan_clear(&scan);
    scan.index = &known;
    counted_reads = 0;
    CHECK(bbc_romscan_folder(&scan, fake_list, counting_read, NULL, "roms", 2) == 0);
    CHECK(scan.count == known.count && scan.fresh == 0);
    CHECK(counted_reads <= 2); /* the files that are not ROMs */
    /* An entry that has gone is dropped, a changed size is read again, and a
     * new file is read. */
    known.count--;
    known.entry[0].info.size = 0x8000u;
    bbc_romscan_clear(&scan);
    counted_reads = 0;
    CHECK(bbc_romscan_folder(&scan, fake_list, counting_read, NULL, "roms", 2) == 0);
    CHECK(scan.count == 5 && scan.fresh == 2);
    /* Not an index, or one of another version. */
    CHECK(bbc_romindex_parse(&known, "nonsense\n", 9) == -1 && known.count == 0);
    CHECK(bbc_romindex_parse(&known, "ACORN ROM INDEX 3\nx\n", 21) == -1);
    /* Bad lines are skipped. */
    snprintf(text, sizeof(text), "ACORN ROM INDEX 2\nshort\tline\n"
             "a.rom\t16384\t3\t1\t1\t3\tT\tV\n"
             "b.rom\t16384\t9\t1\t1\t3\tT\tV\n");
    CHECK(bbc_romindex_parse(&known, text, strlen(text)) == 0 && known.count == 1);
    CHECK(known.entry[0].info.lang && known.entry[0].info.service);
    /* It says how much room it needs. */
    CHECK(bbc_romindex_format(&scan, text, 10) > 10);
    bbc_romscan_free(&known);
    bbc_romscan_free(&scan);
}

static int progress_calls;
static int progress_last;

static void note_progress(void *context, int reads)
{
    (void)context;
    progress_calls++;
    progress_last = reads;
}

static void test_progress(void)
{
    static bbc_romscan_t scan;

    bbc_romscan_clear(&scan);
    scan.progress = note_progress;
    CHECK(bbc_romscan_folder(&scan, fake_list, fake_read, NULL, "roms", 2) == 0);
    CHECK(progress_calls >= scan.count && progress_last == scan.reads);
}

static unsigned folder_of(const char *path)
{
    bbc_romscan_info_t info;

    memset(&info, 0, sizeof(info));
    memset(image, 0x55, sizeof(image));
    bbc_romscan_classify(path, image, sizeof(image), &info);
    return info.machines;
}

static void test_folder_rule(void)
{
    const unsigned all = BBC_ROMSCAN_B | BBC_ROMSCAN_BPLUS |
                         BBC_ROMSCAN_MASTER;
    bbc_romscan_info_t info;

    CHECK(folder_of("roms/BBC B/x.rom") == BBC_ROMSCAN_B);
    CHECK(folder_of("roms/BBC B+/x.rom") == BBC_ROMSCAN_BPLUS);
    CHECK(folder_of("roms/BBC Master/x.rom") == BBC_ROMSCAN_MASTER);
    CHECK(folder_of("roms/BBC Master Compact/x.rom") == BBC_ROMSCAN_COMPACT);
    CHECK(folder_of("roms/Electron/x.rom") == BBC_ROMSCAN_ELECTRON);
    CHECK(folder_of("roms/BBC B+ and Master/x.rom") ==
          (BBC_ROMSCAN_BPLUS | BBC_ROMSCAN_MASTER));
    CHECK(folder_of("roms/BBC Shared/x.rom") == all);
    CHECK(folder_of("roms/ALL/x.rom") == (all | BBC_ROMSCAN_ELECTRON |
                                          BBC_ROMSCAN_COMPACT));
    CHECK(folder_of("roms/Atom/x.rom") == BBC_ROMSCAN_ATOM);
    /* Names match whole folders, in any case, at any depth. */
    CHECK(folder_of("roms/electron/Games/x.rom") == BBC_ROMSCAN_ELECTRON);
    CHECK(folder_of("roms/BBC Bx/x.rom") == 0u);
    CHECK(folder_of("roms/Electronics/x.rom") == 0u);
    /* The file name is not a folder. */
    CHECK(folder_of("roms/Electron") == 0u);
    CHECK(folder_of("x.rom") == 0u);
    /* Not in a known folder and not in the catalogue: unknown. */
    memset(&info, 0, sizeof(info));
    bbc_romscan_classify("roms/stuff/x.rom", image, sizeof(image), &info);
    CHECK(info.machines == 0u && info.basis == BBC_ROMSCAN_NOT_KNOWN);
    bbc_romscan_classify("roms/ALL/x.rom", image, sizeof(image), &info);
    CHECK(info.basis == BBC_ROMSCAN_BY_FOLDER);
}

static void test_catalogue(void)
{
    size_t count = bbc_romscan_catalogue_count();
    bbc_romscan_info_t info;
    uint8_t machines;
    uint8_t hash[32];
    const uint8_t *first;

    CHECK(count > 0u);
    /* Sorted by hash, with machines set, so the search is sound. */
    for (size_t i = 0; i < count; i++)
    {
        const uint8_t *h = bbc_romscan_catalogue_hash(i, &machines);

        CHECK(machines != 0u);
        CHECK(bbc_romscan_hash_machines(h) == machines);
        if (i > 0u)
        {
            uint8_t before;

            CHECK(memcmp(bbc_romscan_catalogue_hash(i - 1u, &before), h,
                         BBC_ROMSCAN_HASH) < 0);
        }
    }
    memset(hash, 0xA5, sizeof(hash));
    CHECK(bbc_romscan_hash_machines(hash) == 0u);
    /* An image in the catalogue is decided by its hash, whatever folder it is
     * in; one not in it falls back to the folder. */
    first = bbc_romscan_catalogue_hash(0, &machines);
    memset(hash, 0, sizeof(hash));
    memcpy(hash, first, BBC_ROMSCAN_HASH);
    CHECK(bbc_romscan_hash_machines(hash) == machines);
    memset(&info, 0, sizeof(info));
    memset(image, 0x55, sizeof(image));
    bbc_romscan_classify("roms/Electron/x.rom", image, sizeof(image), &info);
    CHECK(info.basis == BBC_ROMSCAN_BY_FOLDER);
}

int main(void)
{
    test_sideways();
    test_tube_host();
    test_not_sideways();
    test_system();
    test_char_and_cartridge();
    test_carrier_images();
    test_scan();
    test_progress();
    test_index();
    test_many();
    test_folder_rule();
    test_catalogue();
    if (failures != 0) {
        printf("%d failure(s)\n", failures);
        return 1;
    }
    printf("romscan tests passed\n");
    return 0;
}
