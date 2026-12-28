/* The words the compatibility rules give for each result. */
#include "bbc_compat.h"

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

static const char *text_for(bbc_compat_result_t r, bbc_item_t item,
                            bbc_item_t other)
{
    static char buf[96];
    bbc_compat_why_t why = {r, other};

    bbc_compat_text(&why, item, buf, sizeof buf);
    return buf;
}

int main(void)
{
    CHECK(strcmp(text_for(BBC_COMPAT_OK, BBC_ITEM_PLUS1, BBC_ITEM_PLUS1), "") == 0);
    CHECK(strcmp(text_for(BBC_COMPAT_NOT_FOR_MODEL, BBC_ITEM_PLUS1, BBC_ITEM_PLUS1),
                 "not for this machine") == 0);
    CHECK(strcmp(text_for(BBC_COMPAT_ALREADY, BBC_ITEM_PLUS1, BBC_ITEM_PLUS1),
                 "already fitted") == 0);
    CHECK(strcmp(text_for(BBC_COMPAT_SOCKETS, BBC_ITEM_ROMCART, BBC_ITEM_ROMCART),
                 "both sockets are in use") == 0);
    CHECK(strncmp(text_for(BBC_COMPAT_NEEDS, BBC_ITEM_ELKSD64, BBC_ITEM_PLUS1),
                  "needs the ", 10) == 0);
    CHECK(strncmp(text_for(BBC_COMPAT_NEEDED_BY, BBC_ITEM_PLUS1, BBC_ITEM_ELKSD64),
                  "remove the ", 11) == 0);
    CHECK(strstr(text_for(BBC_COMPAT_NEEDED_BY, BBC_ITEM_PLUS1, BBC_ITEM_ELKSD64),
                 " first") != NULL);

    /* A clash names the other item; the wording depends on where each plugs in. */
    CHECK(bbc_item_conn(BBC_ITEM_PLUS1) == BBC_CONN_EDGE &&
          bbc_item_conn(BBC_ITEM_AP5) == BBC_CONN_EDGE);
    CHECK(strncmp(text_for(BBC_COMPAT_CLASH, BBC_ITEM_PLUS1, BBC_ITEM_AP5),
                  "uses the expansion edge: remove the ", 36) == 0);
    CHECK(bbc_item_conn(BBC_ITEM_SLOGGER) == BBC_CONN_INTERNAL ||
          bbc_item_conn(BBC_ITEM_EMRAM32) == BBC_CONN_INTERNAL);
    for (int i = 0; i < BBC_ITEM_COUNT; i++) {
        if (bbc_item_conn((bbc_item_t)i) == BBC_CONN_INTERNAL) {
            CHECK(strncmp(text_for(BBC_COMPAT_CLASH, (bbc_item_t)i, BBC_ITEM_PLUS1),
                          "one board at a time: remove the ", 32) == 0);
        }
        if (bbc_item_conn((bbc_item_t)i) == BBC_CONN_BUS) {
            CHECK(strncmp(text_for(BBC_COMPAT_CLASH, (bbc_item_t)i, BBC_ITEM_PLUS1),
                          "cannot be used with the ", 24) == 0);
        }
    }

    /* A small buffer is cut, never overrun; a zero size writes nothing. */
    {
        char tiny[6] = "xxxxx";
        bbc_compat_why_t why = {BBC_COMPAT_ALREADY, BBC_ITEM_PLUS1};

        bbc_compat_text(&why, BBC_ITEM_PLUS1, tiny, sizeof tiny);
        CHECK(strcmp(tiny, "alrea") == 0);
        strcpy(tiny, "keep");
        bbc_compat_text(&why, BBC_ITEM_PLUS1, tiny, 0);
        CHECK(strcmp(tiny, "keep") == 0);
        why.result = BBC_COMPAT_OK;
        bbc_compat_text(&why, BBC_ITEM_PLUS1, tiny, 0);
        CHECK(strcmp(tiny, "keep") == 0);
    }

    /* Every item has an id that finds it again, and a title. */
    for (int i = 0; i < BBC_ITEM_COUNT; i++) {
        CHECK(bbc_item_find(bbc_item_id((bbc_item_t)i)) == (bbc_item_t)i);
        CHECK(bbc_item_title((bbc_item_t)i)[0] != '\0');
    }
    CHECK(bbc_item_find("nothing") == BBC_ITEM_COUNT);

    if (failures != 0) {
        printf("%d failures\n", failures);
        return 1;
    }
    printf("compat text tests passed\n");
    return 0;
}
