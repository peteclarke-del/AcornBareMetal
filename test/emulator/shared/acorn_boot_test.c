#include <stdio.h>
#include <string.h>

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

static void test_option(void)
{
    static uint8_t img[512 * 4];
    unsigned i;

    CHECK(acorn_boot_option(NULL, 0, 0) == -1);
    CHECK(acorn_boot_option(img, 256, 0) == -1);
    for (i = 0; i < 4; i++)
    {
        img[256 + 6] = (uint8_t)(0x03u | (i << 4));
        CHECK(acorn_boot_option(img, sizeof img, 0) == (int)i);
    }

    /* Old-map ADFS: the free space sectors carry their check bytes. */
    memset(img, 0, sizeof img);
    img[256 + 0xFD] = 2;
    img[255] = 0;
    img[511] = 0;
    CHECK(acorn_boot_option(img, sizeof img, 1) == -1);
    {
        unsigned total = 255;
        int k;

        for (k = 254; k >= 0; k--)
        {
            if (total > 255u)
            {
                total = (total & 0xFFu) + 1u;
            }
            total += img[k];
        }
        img[255] = (uint8_t)total;
        total = 255;
        for (k = 254; k >= 0; k--)
        {
            if (total > 255u)
            {
                total = (total & 0xFFu) + 1u;
            }
            total += img[256 + k];
        }
        img[511] = (uint8_t)total;
    }
    CHECK(acorn_boot_option(img, sizeof img, 1) == 2);
    img[256 + 0xFD] = 1;
    CHECK(acorn_boot_option(img, sizeof img, 1) == -1);
    CHECK(acorn_boot_reason(ACORN_BOOT_NO_DISC)[0] != '\0');
    CHECK(acorn_boot_reason(ACORN_BOOT_NO_OPTION)[0] != '\0');
}

static int mmb_read(void *ctx, uint64_t offset, uint8_t *buf, size_t len)
{
    memcpy(buf, (const uint8_t *)ctx + offset, len);
    return 0;
}

static void test_mmb_option(void)
{
    enum { DISC = 0x32000, SIZE = 0x2000 + 3 * DISC };
    static uint8_t mmb[SIZE];
    mmc_backing_t b;

    memset(&b, 0, sizeof b);
    b.ctx = mmb;
    b.read = mmb_read;
    b.size = SIZE;
    CHECK(acorn_boot_mmb_option(NULL) == -1);
    mmb[0x2000 + 256 + 6] = 0x30; /* disc 0, option 3 */
    CHECK(acorn_boot_mmb_option(&b) == 3);
    mmb[0] = 2; /* drive 0 mounts disc 2 */
    CHECK(acorn_boot_mmb_option(&b) == 0);
    mmb[0x2000 + 2 * DISC + 256 + 6] = 0x20;
    CHECK(acorn_boot_mmb_option(&b) == 2);
    mmb[0] = 9; /* beyond the container */
    CHECK(acorn_boot_mmb_option(&b) == -1);
    b.size = 1000;
    CHECK(acorn_boot_mmb_option(&b) == -1);
}

int main(void)
{
    test_mmb_option();
    test_option();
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
