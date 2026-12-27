#include "ctl_path.h"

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

static void test_listing_name(void)
{
    char longname[100];

    memset(longname, 'a', sizeof longname - 1);
    longname[sizeof longname - 1] = '\0';
    CHECK(strcmp(ctl_path_listing_name("disc.ssd", "DISC~1.SSD"), "disc.ssd") == 0);
    CHECK(strcmp(ctl_path_listing_name(longname, "AAAAAA~1.SSD"), "AAAAAA~1.SSD") == 0);
    CHECK(ctl_path_listing_name(longname, "") == longname);
    CHECK(ctl_path_listing_name(longname, NULL) == longname);
}

static void test_paths(void)
{
    static const char *const good[] = {"a", "config/acorn.ini", "discs/My Disc.ssd",
                                       "a/b/c.d", ".hidden", "x.y.z"};
    static const char *const bad[] = {
        "/etc/passwd", "../x", "a/../b", "a/./b", ".", "..", "a//b", "a/",
        "C:/x", "a\\b", "a:b", "x.", "x ", "dir/x.", "wpa~1.con", "a/~b",
        "name*", "na?me", "a|b", "a\x01b", "x.part", "dir/X.PART", "x.putold", "x.putnew",
        "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"};

    for (unsigned i = 0; i < sizeof good / sizeof good[0]; i++)
    {
        CHECK(ctl_path_check(good[i], 0) == 0);
    }
    for (unsigned i = 0; i < sizeof bad / sizeof bad[0]; i++)
    {
        CHECK(ctl_path_check(bad[i], 0) != 0);
    }
    CHECK(ctl_path_check("", 0) != 0 && ctl_path_check("", 1) == 0);
    CHECK(ctl_path_class("Config/WPA_Supplicant.conf") == CTL_PATH_WIFI);
    CHECK(ctl_path_class("config/acorn.ini") == CTL_PATH_CONFIG);
    CHECK(ctl_path_class("kernel8.img") == CTL_PATH_FIRMWARE);
    CHECK(ctl_path_class("Overlays/x.dtbo") == CTL_PATH_FIRMWARE);
    CHECK(ctl_path_class("config.txt") == CTL_PATH_FIRMWARE);
    CHECK(ctl_path_class("discs/kernel8.img") == CTL_PATH_PLAIN);
    CHECK(ctl_path_class("roms/os.rom") == CTL_PATH_PLAIN);
    CHECK(ctl_path_protected("config/acorn.ini") == 1);
    CHECK(ctl_path_protected("CONFIG") == 1);
    CHECK(ctl_path_protected("config/other.txt") == 0);
    CHECK(ctl_path_protected("configs") == 0);
}

int main(void)
{
    test_paths();
    test_listing_name();
    if (failures != 0)
    {
        printf("%d failures\n", failures);
        return 1;
    }
    printf("ctl path tests passed\n");
    return 0;
}
