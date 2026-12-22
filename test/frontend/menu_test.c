/* Unit tests for the run-time menu, over a made-up SD card. */
#include "bbc_menu.h"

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

static bbc_menu_t menu;

static int screen_has(const char *text)
{
    bbc_menu_render(&menu);
    for (int row = 0; row < BBC_MENU_ROWS; row++) {
        if (strstr(menu.text[row], text) != NULL) {
            return 1;
        }
    }
    return 0;
}

/* The row holding text is drawn selected. */
static int selected(const char *text)
{
    bbc_menu_render(&menu);
    for (int row = 0; row < BBC_MENU_ROWS; row++) {
        if (strstr(menu.text[row], text) != NULL) {
            return menu.cell[row][0] == BBC_MENU_CELL_SELECTED;
        }
    }
    return 0;
}

static bbc_menu_action_t press(int key, int times)
{
    bbc_menu_action_t a = BBC_MENU_NONE;

    while (times-- > 0) {
        a = bbc_menu_key(&menu, key);
    }
    return a;
}

static void open_menu(void)
{
    bbc_config_t config;

    bbc_config_defaults(&config);
    bbc_menu_init(&menu, &config, NULL, NULL);
    bbc_menu_open(&menu, &config);
}

static void test_main_page(void)
{
    open_menu();
    CHECK(screen_has("Menu  -  BBC Model B"));
    CHECK(selected("Resume"));
    CHECK(press(BBC_MENU_KEY_ENTER, 1) == BBC_MENU_RESUME);
    CHECK(press(BBC_MENU_KEY_BACK, 1) == BBC_MENU_RESUME);
    CHECK(press(BBC_MENU_KEY_UP, 3) == BBC_MENU_NONE && selected("Resume"));
    CHECK(press(BBC_MENU_KEY_END, 1) == BBC_MENU_NONE &&
          selected("Save settings"));
    CHECK(press(BBC_MENU_KEY_ENTER, 1) == BBC_MENU_SAVE);
    CHECK(press(BBC_MENU_KEY_UP, 1) == BBC_MENU_NONE &&
          press(BBC_MENU_KEY_ENTER, 1) == BBC_MENU_POWER);
    CHECK(press(BBC_MENU_KEY_UP, 1) == BBC_MENU_NONE &&
          press(BBC_MENU_KEY_ENTER, 1) == BBC_MENU_BREAK);
    CHECK(screen_has("Drive 0          (empty)"));
}

static void test_machine(void)
{
    open_menu();
    press(BBC_MENU_KEY_DOWN, 1);
    CHECK(press(BBC_MENU_KEY_RIGHT, 1) == BBC_MENU_NONE);
    CHECK(screen_has("< BBC Master 128 >"));
    CHECK(screen_has("Menu  -  BBC Model B"));
    CHECK(screen_has("changes waiting"));
    press(BBC_MENU_KEY_LEFT, 1);
    CHECK(!screen_has("changes waiting"));
    press(BBC_MENU_KEY_ENTER, 1);

    press(BBC_MENU_KEY_DOWN, 6);
    CHECK(screen_has("changes waiting"));
    CHECK(press(BBC_MENU_KEY_ENTER, 1) == BBC_MENU_APPLY);
    CHECK(bbc_menu_config(&menu)->machine == BBC_MODEL_MASTER128);
    CHECK(screen_has("Menu  -  BBC Master 128"));
    CHECK(!screen_has("changes waiting"));

    /* Opening again starts from what is running. */
    {
        bbc_config_t running = *bbc_menu_config(&menu);

        running.machine = BBC_MODEL_B;
        bbc_menu_open(&menu, &running);
        CHECK(selected("Resume") && screen_has("< BBC Model B >"));
    }
}

static void test_usb_keys(void)
{
    CHECK(bbc_menu_usb_key(0x04, 0) == 'a');
    CHECK(bbc_menu_usb_key(0x1D, 0x02) == 'Z');
    CHECK(bbc_menu_usb_key(0x27, 0) == '0');
    CHECK(bbc_menu_usb_key(0x28, 0) == BBC_MENU_KEY_ENTER);
    CHECK(bbc_menu_usb_key(0x29, 0) == BBC_MENU_KEY_BACK);
    CHECK(bbc_menu_usb_key(0x52, 0) == BBC_MENU_KEY_UP);
    CHECK(bbc_menu_usb_key(0x4C, 0) == BBC_MENU_KEY_DELETE);
    CHECK(bbc_menu_usb_key(BBC_MENU_USB_HOTKEY, 0) == 0);
}

int main(void)
{
    test_main_page();
    test_machine();
    test_usb_keys();
    if (failures != 0) {
        printf("menu: %d failures\n", failures);
        return 1;
    }
    printf("menu: all tests passed\n");
    return 0;
}
