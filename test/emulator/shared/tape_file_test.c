#include "inflate.h"
#include "tape_file.h"
#include "tape_uef.h"

#include <stdio.h>
#include <stdlib.h>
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

/* One carrier-tone chunk (&0110) of 'cycles' cycles. */
static const uint8_t carrier[] = {0x10, 0x01, 2, 0, 0, 0, 0x40, 0x01};

static void test_blank(void)
{
    uint8_t *b = NULL;
    size_t n = 0;
    tape_uef_t t;

    CHECK(tape_file_blank(&b, &n) == TAPE_FILE_OK);
    CHECK(b != NULL && n > 12);
    CHECK(memcmp(b, "UEF File!\0", 10) == 0);
    CHECK(tape_uef_init(&t, b, n) == 0);
    CHECK(t.end == n);
    free(b);
}

static void test_append_plain(void)
{
    uint8_t *b, *c = NULL;
    size_t n, cn = 0;

    CHECK(tape_file_blank(&b, &n) == TAPE_FILE_OK);
    CHECK(tape_file_append(b, n, carrier, sizeof(carrier), &c, &cn) ==
          TAPE_FILE_OK);
    CHECK(cn == n + sizeof(carrier));
    CHECK(memcmp(c, b, n) == 0);
    CHECK(memcmp(c + n, carrier, sizeof(carrier)) == 0);
    free(c);
    free(b);
}

static void test_append_drops_partial_trailing_chunk(void)
{
    uint8_t *b, *dirty, *c = NULL;
    size_t n, cn = 0;

    CHECK(tape_file_blank(&b, &n) == TAPE_FILE_OK);
    dirty = malloc(n + 4);
    memcpy(dirty, b, n);
    memcpy(dirty + n, "\x10\x01\x09\x00", 4); /* header claims 9 bytes, none follow */
    CHECK(tape_file_append(dirty, n + 4, carrier, sizeof(carrier), &c, &cn) ==
          TAPE_FILE_OK);
    CHECK(cn == n + sizeof(carrier));
    free(c);
    free(dirty);
    free(b);
}

static void test_append_gzip_stays_gzip(void)
{
    uint8_t *b, *gz, *c = NULL, *plain = NULL;
    size_t n, gn = 0, cn = 0, pn = 0;

    CHECK(tape_file_blank(&b, &n) == TAPE_FILE_OK);
    gz = inflate_gzip_stored(b, n, &gn);
    CHECK(gz != NULL);
    CHECK(tape_file_append(gz, gn, carrier, sizeof(carrier), &c, &cn) ==
          TAPE_FILE_OK);
    CHECK(inflate_is_gzip(c, cn));
    CHECK(inflate_gzip(c, cn, &plain, &pn, 1u << 20) == INFLATE_OK);
    CHECK(pn == n + sizeof(carrier));
    CHECK(memcmp(plain + n, carrier, sizeof(carrier)) == 0);
    free(plain);
    free(c);
    free(gz);
    free(b);
}

static void test_rejects(void)
{
    static const uint8_t junk[] = "this is not a tape";
    uint8_t *b, *gz, *c = (uint8_t *)1;
    size_t n, gn = 0, cn = 0;

    CHECK(tape_file_append(junk, sizeof(junk), carrier, sizeof(carrier), &c,
                           &cn) == TAPE_FILE_NOT_UEF);

    /* A gzip file whose payload is not a UEF. */
    gz = inflate_gzip_stored(junk, sizeof(junk), &gn);
    CHECK(tape_file_append(gz, gn, carrier, sizeof(carrier), &c, &cn) ==
          TAPE_FILE_NOT_UEF);
    /* A damaged gzip file. */
    gz[gn - 1] ^= 0xFF;
    CHECK(tape_file_append(gz, gn, carrier, sizeof(carrier), &c, &cn) ==
          TAPE_FILE_NOT_UEF);
    free(gz);

    /* Appending would pass the 64 MiB limit; the chunks are never read. */
    CHECK(tape_file_blank(&b, &n) == TAPE_FILE_OK);
    CHECK(tape_file_append(b, n, carrier, 65u * 1024u * 1024u, &c, &cn) ==
          TAPE_FILE_TOO_BIG);
    free(b);
}

int main(void)
{
    test_blank();
    test_append_plain();
    test_append_drops_partial_trailing_chunk();
    test_append_gzip_stays_gzip();
    test_rejects();
    if (failures != 0)
    {
        printf("%d failures\n", failures);
        return 1;
    }
    printf("tape file tests passed\n");
    return 0;
}
