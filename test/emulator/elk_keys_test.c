#include "elk_keys.h"

#include <stdio.h>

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

static int key(char ch, int *shift)
{
    return elk_key_by_char(ch, shift);
}

int main(void)
{
    int shift;
    int seen[ELK_KEY_COUNT] = {0};

    /* Column = address line, row = data line. */
    CHECK(key('A', &shift) == 4 * 12 + 2 && shift == 0);
    CHECK(key('Z', &shift) == 4 * 12 + 3);
    CHECK(key('Q', &shift) == 4 * 12 + 1);
    CHECK(key('1', &shift) == 4 * 12 + 0 && shift == 0);
    CHECK(key('!', &shift) == 4 * 12 + 0 && shift == 1);
    CHECK(key('"', &shift) == 4 * 11 && shift == 1);
    CHECK(key('*', &shift) == 4 * 2 + 2 && shift == 1);
    CHECK(key(':', &shift) == 4 * 2 + 2 && shift == 0);
    CHECK(key(';', &shift) == 4 * 3 + 2 && shift == 0);
    CHECK(key('+', &shift) == 4 * 3 + 2 && shift == 1);
    CHECK(key('=', &shift) == 4 * 2 && shift == 1);
    CHECK(key('@', &shift) == 4 * 3 && shift == 1);
    CHECK(key(' ', &shift) == ELK_KEY_SPACE);
    CHECK(key('\r', &shift) == ELK_KEY_RETURN);
    CHECK(key('`', &shift) == ELK_KEY_NONE);

    CHECK(elk_key_by_name("SHIFT") == 4 * 13 + 3);
    CHECK(elk_key_by_name("ctrl") == 4 * 13 + 2);
    CHECK(elk_key_by_name("escape") == 4 * 13 + 0);
    CHECK(elk_key_by_name("caps") == 4 * 13 + 1);
    CHECK(elk_key_by_name("break") == ELK_KEY_BREAK);
    CHECK(elk_key_by_name("x") == 4 * 11 + 3);
    CHECK(elk_key_by_name("nothing") == ELK_KEY_NONE);
    CHECK(elk_key_by_name("an-overlong-key-name") == ELK_KEY_NONE);

    CHECK(elk_key_from_bbc_ikn(0x41) == 4 * 12 + 2);
    CHECK(elk_key_from_bbc_ikn(0x00) == ELK_KEY_SHIFT);
    CHECK(elk_key_from_bbc_ikn(0x49) == ELK_KEY_RETURN);
    CHECK(elk_key_from_bbc_ikn(0x100) == ELK_KEY_BREAK);
    CHECK(elk_key_from_bbc_ikn(0x47) == ELK_KEY_NONE);

    /* Every printable character maps to a distinct cell. */
    for (int c = 32; c < 127; c++)
    {
        int k = key((char)c, &shift);

        if (k >= 0)
        {
            CHECK(k < ELK_KEY_COUNT);
            seen[k]++;
        }
    }
    for (int k = 0; k < ELK_KEY_COUNT; k++)
    {
        CHECK(seen[k] <= 2);
    }
    if (failures != 0)
    {
        printf("%d failure(s)\n", failures);
        return 1;
    }
    printf("elk key tests passed\n");
    return 0;
}
