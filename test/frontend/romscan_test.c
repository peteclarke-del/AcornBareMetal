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

int main(void)
{
    test_sideways();
    test_not_sideways();
    if (failures != 0) {
        printf("%d failure(s)\n", failures);
        return 1;
    }
    printf("romscan tests passed\n");
    return 0;
}
