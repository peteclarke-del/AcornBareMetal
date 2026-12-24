#include "basic_tok.h"

#include <stdio.h>
#include <string.h>

static int failures;

#define CHECK(cond)                                                     \
    do                                                                  \
    {                                                                   \
        if (!(cond))                                                    \
        {                                                               \
            printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);      \
            failures++;                                                 \
        }                                                               \
    } while (0)

static void test_keywords(void)
{
    /* every table entry is its own token and the table has no repeats */
    int i, j;

    for (i = 0; i < basic_keyword_count; i++)
    {
        const basic_keyword_t *k = &basic_keywords[i];

        CHECK(k->token >= 0x80);
        CHECK(k->name[0] != 0);
        for (j = i + 1; j < basic_keyword_count; j++)
            CHECK(strcmp(k->name, basic_keywords[j].name) != 0);
    }
    CHECK(basic_keyword_count == 123);
    CHECK(strcmp(basic_token_name(BASIC_II, 0xF1), "PRINT") == 0);
    CHECK(strcmp(basic_token_name(BASIC_II, 0xD0), "PAGE") == 0);
    CHECK(basic_token_name(BASIC_II, 0xCE) == 0);
    CHECK(strcmp(basic_token_name(BASIC_IV, 0xCE), "EDIT") == 0);
}

int main(void)
{
    test_keywords();
    if (failures)
        printf("%d failures\n", failures);
    else
        printf("basic_tok: all passed\n");
    return failures != 0;
}
