#include "inflate.h"
#include "tape_file.h"
#include "tape_src.h"
#include "tape_write.h"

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

static int same(const tape_writer_t *w, const uint8_t *want, size_t n)
{
    size_t len;
    const uint8_t *got = tape_writer_chunks(w, &len);

    return got != NULL && len == n && memcmp(got, want, n) == 0;
}

static void test_runs(void)
{
    static const uint8_t want[] = {
        0x17, 0x01, 2, 0, 0, 0, 0xB0, 0x04,       /* 1200 baud */
        0x10, 0x01, 2, 0, 0, 0, 20, 0,            /* 10 cells = 20 cycles */
        0x00, 0x01, 3, 0, 0, 0, '*', 'A', 'B',    /* three frames */
        0x10, 0x01, 2, 0, 0, 0, 4, 0};            /* 2 cells */
    tape_writer_t w;

    tape_writer_init(&w);
    tape_writer_idle(&w, 4);
    tape_writer_idle(&w, 6);
    tape_writer_frame(&w, '*', 8, 0, 1);
    tape_writer_frame(&w, 'A', 8, 0, 1);
    tape_writer_frame(&w, 'B', 8, 0, 1);
    tape_writer_idle(&w, 2);
    size_t n;
    CHECK(tape_writer_chunks(&w, &n) == NULL); /* still open */
    tape_writer_stop(&w);
    CHECK(same(&w, want, sizeof(want)));
    tape_writer_free(&w);
}

static void test_formats_and_baud(void)
{
    static const uint8_t want[] = {
        0x17, 0x01, 2, 0, 0, 0, 0x2C, 0x01,         /* 300 baud */
        0x10, 0x01, 2, 0, 0, 0, 16, 0,              /* 2 cells = 16 cycles */
        0x04, 0x01, 5, 0, 0, 0, 7, 'O', 2, 0x41, 0x42,
        0x17, 0x01, 2, 0, 0, 0, 0xB0, 0x04,         /* back to 1200 */
        0x00, 0x01, 1, 0, 0, 0, 0x55};
    tape_writer_t w;

    tape_writer_init(&w);
    tape_writer_baud(&w, 300);
    tape_writer_idle(&w, 2);
    tape_writer_frame(&w, 0x41, 7, 2, 2);
    tape_writer_frame(&w, 0x42, 7, 2, 2);
    tape_writer_baud(&w, 1200);
    tape_writer_frame(&w, 0x55, 8, 0, 1);
    tape_writer_stop(&w);
    CHECK(same(&w, want, sizeof(want)));

    /* Cleared, the next recording states its baud again. */
    tape_writer_clear(&w);
    tape_writer_frame(&w, 0x55, 8, 0, 1);
    tape_writer_stop(&w);
    CHECK(same(&w, want + sizeof(want) - 15, 15));
    tape_writer_free(&w);
}

static void test_carrier_only_and_long(void)
{
    tape_writer_t w;
    size_t n;

    tape_writer_init(&w);
    tape_writer_idle(&w, 100);
    tape_writer_stop(&w);
    CHECK(tape_writer_chunks(&w, &n) == NULL);

    /* More than 65535 cycles splits; 70000 cells make 140000 cycles. */
    tape_writer_idle(&w, 70000);
    tape_writer_frame(&w, 1, 8, 0, 1);
    tape_writer_stop(&w);
    CHECK(tape_writer_chunks(&w, &n) != NULL);
    CHECK(n == 8 + 3 * 8 + 7);
    tape_writer_free(&w);
}

/* Chunks joined to a file read back as the same edges. */
static void test_append(void)
{
    tape_writer_t w;
    uint8_t *blank;
    uint8_t *out;
    uint8_t *plain;
    uint8_t *gz;
    size_t blank_len;
    size_t out_len;
    size_t plain_len;
    size_t gz_len;
    size_t n;
    const uint8_t *chunks;
    tape_src_t *s;
    uint64_t e;
    uint64_t last = 0;
    size_t edges = 0;

    tape_writer_init(&w);
    tape_writer_idle(&w, 10);
    tape_writer_frame(&w, 0xFF, 8, 0, 1);
    tape_writer_stop(&w);
    chunks = tape_writer_chunks(&w, &n);
    CHECK(chunks != NULL);

    CHECK(tape_file_blank(&blank, &blank_len) == TAPE_FILE_OK);
    CHECK(tape_file_append(blank, blank_len, chunks, n, &out, &out_len) ==
          TAPE_FILE_OK);
    s = tape_src_open(out, out_len, NULL, 0);
    CHECK(s != NULL);
    while (tape_src_peek(s, &e))
    {
        tape_src_advance(s);
        last = e;
        edges++;
    }
    tape_src_close(s);
    /* 20 carrier cycles (40 edges) and the 0xFF frame (38) at 4 q each. */
    CHECK(edges == 78);
    CHECK(last == (uint64_t)(20 * 2 + 40) * 10000u / 3u);

    /* Appending again, with a damaged chunk header left at the end. */
    plain = (uint8_t *)malloc(out_len + 3);
    memcpy(plain, out, out_len);
    memcpy(plain + out_len, "\x00\x01\xFF", 3);
    plain_len = out_len + 3;
    free(out);
    CHECK(tape_file_append(plain, plain_len, chunks, n, &out, &out_len) ==
          TAPE_FILE_OK);
    CHECK(out_len == plain_len - 3 + n);
    free(out);

    /* A gzip tape stays gzip. */
    gz = inflate_gzip_stored(blank, blank_len, &gz_len);
    CHECK(gz != NULL);
    CHECK(tape_file_append(gz, gz_len, chunks, n, &out, &out_len) ==
          TAPE_FILE_OK);
    CHECK(inflate_is_gzip(out, out_len));
    {
        uint8_t *back;
        size_t back_len;

        CHECK(inflate_gzip(out, out_len, &back, &back_len, 1 << 20) == 0);
        CHECK(back_len == blank_len + n);
        free(back);
    }
    free(out);
    free(gz);

    /* Other formats are read only. */
    CHECK(tape_file_append((const uint8_t *)"100 1\n", 6, chunks, n, &out,
                           &out_len) == TAPE_FILE_NOT_UEF);
    CHECK(tape_file_append(chunks, n, chunks, n, &out, &out_len) ==
          TAPE_FILE_NOT_UEF);
    free(plain);
    free(blank);
    tape_writer_free(&w);
}

int main(void)
{
    test_runs();
    test_formats_and_baud();
    test_carrier_only_and_long();
    test_append();
    if (failures != 0)
    {
        printf("%d failure(s)\n", failures);
        return 1;
    }
    puts("tape_write_test: ok");
    return 0;
}
