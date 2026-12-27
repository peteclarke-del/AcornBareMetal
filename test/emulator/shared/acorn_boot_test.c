#include <stdio.h>

#include "acorn_boot.h"

static int failures;

#define CHECK(c)                                                              \
    do                                                                        \
    {                                                                         \
        if (!(c))                                                             \
        {                                                                     \
            printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c);               \
            failures++;                                                       \
        }                                                                     \
    } while (0)

static void test_release_after_command(void)
{
    acorn_boot_t b = {0};
    unsigned n;

    CHECK(acorn_boot_begin(&b, 0, 0) == 1);
    CHECK(acorn_boot_active(&b));
    for (n = 0; n < 10; n++)
    {
        CHECK(acorn_boot_step(&b, 0) == 0);
    }
    CHECK(acorn_boot_step(&b, 1) == 0);
    for (n = 1; n < ACORN_BOOT_GRACE_FIELDS; n++)
    {
        CHECK(acorn_boot_step(&b, 1) == 0);
    }
    CHECK(acorn_boot_step(&b, 1) == 1);
    CHECK(!acorn_boot_active(&b));
    CHECK(acorn_boot_step(&b, 2) == 0);
}

static void test_ceiling(void)
{
    acorn_boot_t b = {0};
    unsigned n;
    int released = 0;

    acorn_boot_begin(&b, 0, 5);
    for (n = 0; n < ACORN_BOOT_CEILING_FIELDS - 1u; n++)
    {
        released |= acorn_boot_step(&b, 5);
    }
    CHECK(released == 0 && acorn_boot_active(&b));
    CHECK(acorn_boot_step(&b, 5) == 1);
    CHECK(!acorn_boot_active(&b));
}

static void test_user_shift_is_not_released(void)
{
    acorn_boot_t b = {0};
    int released = 0;
    unsigned n;

    acorn_boot_begin(&b, 0, 0);
    acorn_boot_user_shift(&b);
    for (n = 0; n < ACORN_BOOT_CEILING_FIELDS; n++)
    {
        released |= acorn_boot_step(&b, 0);
    }
    CHECK(released == 0);
    CHECK(!acorn_boot_active(&b));
}

static void test_shift_held_before(void)
{
    acorn_boot_t b = {0};
    int released = 0;
    unsigned n;

    CHECK(acorn_boot_begin(&b, 1, 0) == 0);
    for (n = 0; n < ACORN_BOOT_CEILING_FIELDS; n++)
    {
        released |= acorn_boot_step(&b, 1);
    }
    CHECK(released == 0);
    CHECK(!acorn_boot_active(&b));
}

static void test_abort(void)
{
    acorn_boot_t b = {0};

    CHECK(acorn_boot_abort(&b) == 0);
    acorn_boot_begin(&b, 0, 0);
    acorn_boot_step(&b, 0);
    CHECK(acorn_boot_abort(&b) == 1);
    CHECK(!acorn_boot_active(&b));
    CHECK(acorn_boot_abort(&b) == 0);

    acorn_boot_begin(&b, 1, 0);
    CHECK(acorn_boot_abort(&b) == 0);
}

int main(void)
{
    test_release_after_command();
    test_ceiling();
    test_user_shift_is_not_released();
    test_shift_held_before();
    test_abort();
    if (failures != 0)
    {
        printf("acorn_boot: %d failures\n", failures);
        return 1;
    }
    printf("acorn_boot: all tests passed\n");
    return 0;
}
