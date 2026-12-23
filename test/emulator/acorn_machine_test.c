#include "acorn_machine.h"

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

static void test_bbc(void)
{
    acorn_machine_t *m = acorn_machine_create(ACORN_BBC);
    char text[4096];

    CHECK(m != NULL);
    CHECK(acorn_machine_kind(m) == ACORN_BBC);
    CHECK(acorn_machine_bbc(m) != NULL);
    CHECK(acorn_machine_elk(m) == NULL);
    CHECK(acorn_machine_field_cycles(m) == 40000u);
    acorn_machine_reset(m, BBC_MACHINE_RESET_COLD);
    acorn_machine_run_cycles(m, 1000);
    CHECK(acorn_machine_cycles(m) >= 1000);
    acorn_machine_run_field(m);
    CHECK(acorn_machine_field_count(m) >= 1);
    acorn_machine_text_snapshot(m, text, sizeof text);
    CHECK(acorn_machine_keys_pending(m) == 0);
    acorn_machine_destroy(m);
    acorn_machine_destroy(NULL);
}

static void test_electron(void)
{
    acorn_machine_t *m = acorn_machine_create(ACORN_ELECTRON);

    CHECK(m != NULL);
    CHECK(acorn_machine_kind(m) == ACORN_ELECTRON);
    CHECK(acorn_machine_bbc(m) == NULL);
    CHECK(acorn_machine_elk(m) != NULL);
    CHECK(acorn_machine_field_cycles(m) == 39936u);
    acorn_machine_reset(m, BBC_MACHINE_RESET_COLD);
    acorn_machine_run_field(m);
    CHECK(acorn_machine_field_count(m) == 1);
    CHECK(acorn_machine_cycles(m) >= 39936u);
    CHECK(acorn_machine_key_named(m, "return", 1) == 0);
    CHECK(acorn_machine_key_named(m, "no such key", 1) == -1);
    CHECK(acorn_machine_keys_pending(m) == 1);
    acorn_machine_destroy(m);
}

int main(void)
{
    test_bbc();
    test_electron();
    if (failures != 0)
    {
        printf("%d failure(s)\n", failures);
        return 1;
    }
    printf("acorn machine tests passed\n");
    return 0;
}
