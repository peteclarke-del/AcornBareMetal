/* Unit tests for the run-time menu, over a made-up SD card. */
#include "bbc_canvas.h"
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

typedef struct {
    const char *folder;
    const char *name;
    int is_dir;
} fake_entry_t;

static const fake_entry_t k_card[] = {
    {"", "discs", 1},          {"", "OS12.ROM", 0},
    {"", "BASIC2.ROM", 0},     {"", "README.TXT", 0},
    {"", "game.ssd", 0},       {"", "Zed.dsd", 0},
    {"", ".hidden", 1},        {"", "many", 1},
    {"", "broken", 1},         {"discs", "games", 1},
    {"", "BEEB.MMB", 0},       {"discs", "spare.mmb", 0},
    {"discs", "elite.ssd", 0}, {"discs", "b.adl", 0},
    {"discs/games", "chuckie.ssd", 0},
};

static int lists;

static int fake_list(void *context, const char *folder, bbc_menu_add_fn add,
                     void *list)
{
    (void)context;
    lists++;
    if (strstr(folder, "broken") != NULL) {
        return -1;
    }
    if (strcmp(folder, "many") == 0) {
        for (int i = 0; i < 450; i++) {
            char name[16];

            snprintf(name, sizeof(name), "d%03d.ssd", i);
            add(list, name, 0);
        }
        return 0;
    }
    for (size_t i = 0; i < sizeof(k_card) / sizeof(k_card[0]); i++) {
        if (strcmp(k_card[i].folder, folder) == 0) {
            add(list, k_card[i].name, k_card[i].is_dir);
        }
    }
    return 0;
}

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

/* The row holding label also holds value. */
static int has_row(const char *label, const char *value)
{
    bbc_menu_render(&menu);
    for (int row = 0; row < BBC_MENU_ROWS; row++) {
        if (strstr(menu.text[row], label) != NULL) {
            return strstr(menu.text[row], value) != NULL;
        }
    }
    return 0;
}

/* The row holding label shows a tick. */
static int ticked(const char *label)
{
    bbc_menu_render(&menu);
    for (int row = 0; row < BBC_MENU_ROWS; row++) {
        if (strstr(menu.text[row], label) != NULL) {
            return menu.text[row][1] == BBC_GLYPH_TICK;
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
            return menu.cell[row][0] == BBC_MENU_CELL_SELECTED ||
                   menu.cell[row][0] == BBC_MENU_CELL_SELECTED_DIM;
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
    bbc_menu_init(&menu, &config, fake_list, NULL);
    bbc_menu_open(&menu, &config);
}

static void test_main_page(void)
{
    open_menu();
    CHECK(screen_has("Acorn BBC Model B - main menu"));
    CHECK(selected("Resume"));
    CHECK(press(BBC_MENU_KEY_ENTER, 1) == BBC_MENU_RESUME);
    CHECK(press(BBC_MENU_KEY_BACK, 1) == BBC_MENU_RESUME);
    /* Up from the top wraps to the bottom. */
    CHECK(press(BBC_MENU_KEY_UP, 3) == BBC_MENU_NONE &&
          selected("Remote display"));
    CHECK(press(BBC_MENU_KEY_DOWN, 3) == BBC_MENU_NONE && selected("Resume"));
    CHECK(press(BBC_MENU_KEY_END, 1) == BBC_MENU_NONE &&
          selected("Save settings"));
    CHECK(press(BBC_MENU_KEY_ENTER, 1) == BBC_MENU_SAVE);
    CHECK(press(BBC_MENU_KEY_UP, 1) == BBC_MENU_NONE &&
          selected("FPS counter"));
    CHECK(press(BBC_MENU_KEY_UP, 1) == BBC_MENU_NONE &&
          selected("Remote display"));
    CHECK(press(BBC_MENU_KEY_UP, 1) == BBC_MENU_NONE &&
          press(BBC_MENU_KEY_ENTER, 1) == BBC_MENU_POWER);
    CHECK(press(BBC_MENU_KEY_UP, 1) == BBC_MENU_NONE &&
          press(BBC_MENU_KEY_ENTER, 1) == BBC_MENU_BREAK);
    CHECK(has_row("Drive 0", "(empty)"));
}

static void test_fps(void)
{
    open_menu();
    press(BBC_MENU_KEY_END, 1);
    press(BBC_MENU_KEY_UP, 1);
    CHECK(selected("FPS counter") && !ticked("FPS counter"));
    CHECK(bbc_menu_config(&menu)->show_fps == 0);
    CHECK(press(BBC_MENU_KEY_ENTER, 1) == BBC_MENU_FPS);
    CHECK(bbc_menu_config(&menu)->show_fps == 1 && menu.running.show_fps == 1);
    CHECK(ticked("FPS counter"));
    CHECK(!screen_has("changes waiting"));
    CHECK(press(BBC_MENU_KEY_LEFT, 1) == BBC_MENU_FPS);
    CHECK(bbc_menu_config(&menu)->show_fps == 0);
    CHECK(press(BBC_MENU_KEY_RIGHT, 1) == BBC_MENU_FPS);
    CHECK(bbc_menu_config(&menu)->show_fps == 1);
    /* Opening the menu again shows the running setting. */
    bbc_menu_open(&menu, &menu.running);
    CHECK(bbc_menu_config(&menu)->show_fps == 1);
}

static void test_board_info(void)
{
    open_menu();
    CHECK(!screen_has("Board"));
    bbc_menu_set_board_info(&menu, "Board  Raspberry Pi 4 Model B  4096 MB");
    CHECK(screen_has("Board  Raspberry Pi 4 Model B  4096 MB"));
    /* It is only on the main page, and stays when the menu opens again. */
    CHECK(press(BBC_MENU_KEY_DOWN, 13) == BBC_MENU_NONE &&
          selected("ROMs and RAM"));
    CHECK(press(BBC_MENU_KEY_ENTER, 1) == BBC_MENU_NONE);
    CHECK(!screen_has("Board  Raspberry"));
    CHECK(press(BBC_MENU_KEY_BACK, 1) == BBC_MENU_NONE);
    bbc_menu_open(&menu, &menu.running);
    CHECK(screen_has("Board  Raspberry Pi 4 Model B"));
}

static void test_remote(void)
{
    open_menu();
    press(BBC_MENU_KEY_END, 1);
    press(BBC_MENU_KEY_UP, 2);
    CHECK(selected("Remote display") && !ticked("Remote display"));
    CHECK(press(BBC_MENU_KEY_ENTER, 1) == BBC_MENU_REMOTE);
    CHECK(bbc_menu_config(&menu)->net.remote == 1);
    CHECK(menu.running.net.remote == 1);
    CHECK(ticked("Remote display"));
    CHECK(!screen_has("changes waiting"));
    bbc_menu_set_remote_info(&menu, "On  10.0.2.15:5900");
    CHECK(ticked("Remote display") &&
          has_row("Remote display", "10.0.2.15:5900"));
    CHECK(press(BBC_MENU_KEY_LEFT, 1) == BBC_MENU_REMOTE);
    CHECK(bbc_menu_config(&menu)->net.remote == 0);
    CHECK(!ticked("Remote display") && !screen_has("10.0.2.15"));
    CHECK(press(BBC_MENU_KEY_RIGHT, 1) == BBC_MENU_REMOTE);
    CHECK(bbc_menu_config(&menu)->net.remote == 1);
    CHECK(screen_has("10.0.2.15:5900"));
    /* A machine change still counts as waiting, with the remote on. */
    press(BBC_MENU_KEY_HOME, 1);
    press(BBC_MENU_KEY_DOWN, 1);
    press(BBC_MENU_KEY_RIGHT, 1);
    CHECK(screen_has("changes waiting"));
}

static void test_disc_browse(void)
{
    open_menu();
    press(BBC_MENU_KEY_DOWN, 2);
    CHECK(selected("Drive 0"));
    CHECK(press(BBC_MENU_KEY_ENTER, 1) == BBC_MENU_NONE);
    CHECK(screen_has("Folder: /"));
    CHECK(menu.entry_count == 5);
    CHECK(strcmp(menu.entries[0].name, "broken") == 0);
    CHECK(strcmp(menu.entries[2].name, "many") == 0);
    CHECK(strcmp(menu.entries[3].name, "game.ssd") == 0);
    CHECK(strcmp(menu.entries[4].name, "Zed.dsd") == 0);
    CHECK(!screen_has("README") && !screen_has("hidden") &&
          !screen_has("OS12"));
    /* d jumps to discs, the first entry after the cursor. */
    press('d', 1);
    CHECK(selected("discs/"));
    press(BBC_MENU_KEY_ENTER, 1);
    CHECK(screen_has("Folder: /discs"));
    CHECK(strcmp(menu.entries[0].name, "..") == 0);
    CHECK(strcmp(menu.entries[1].name, "games") == 0);
    CHECK(strcmp(menu.entries[2].name, "b.adl") == 0);
    press('E', 1);
    CHECK(selected("elite.ssd"));
    CHECK(press(BBC_MENU_KEY_ENTER, 1) == BBC_MENU_DRIVE);
    CHECK(bbc_menu_drive(&menu) == 0);
    CHECK(strcmp(bbc_menu_config(&menu)->drive[0].path, "discs/elite.ssd") ==
          0);
    CHECK(selected("Drive 0") && has_row("Drive 0", "elite.ssd"));

    /* Browsing again starts in the disc's folder; .. goes up. */
    press(BBC_MENU_KEY_ENTER, 1);
    CHECK(screen_has("Folder: /discs"));
    press(BBC_MENU_KEY_DOWN, 1);
    press(BBC_MENU_KEY_ENTER, 1);
    CHECK(screen_has("Folder: /discs/games") && screen_has("chuckie.ssd"));
    press(BBC_MENU_KEY_HOME, 1);
    press(BBC_MENU_KEY_ENTER, 1);
    CHECK(screen_has("Folder: /discs") && !screen_has("Folder: /discs/"));
    CHECK(press(BBC_MENU_KEY_BACK, 1) == BBC_MENU_NONE);
    CHECK(selected("Drive 0"));
    CHECK(strcmp(bbc_menu_config(&menu)->drive[0].path, "discs/elite.ssd") ==
          0);

    press(BBC_MENU_KEY_DOWN, 1);
    CHECK(press(BBC_MENU_KEY_ENTER, 1) == BBC_MENU_DRIVE);
    CHECK(bbc_menu_config(&menu)->drive[0].write_protect == 1);
    CHECK(ticked("Write protect"));
    press(BBC_MENU_KEY_UP, 1);
    CHECK(press(BBC_MENU_KEY_DELETE, 1) == BBC_MENU_DRIVE);
    CHECK(bbc_menu_config(&menu)->drive[0].path[0] == '\0');
    CHECK(press(BBC_MENU_KEY_DELETE, 1) == BBC_MENU_NONE);
    /* Disc changes are not pending: they are already in the machine. */
    CHECK(!screen_has("changes waiting"));

    /* The host could not change the disc, so the old one stays. */
    {
        bbc_config_drive_t now = {"discs/elite.ssd", 1};

        bbc_menu_set_drive(&menu, 0, &now);
        CHECK(has_row("Drive 0", "elite.ssd"));
        CHECK(ticked("Write protect"));
        CHECK(bbc_menu_config(&menu)->drive[0].write_protect == 1);
    }
}

static void test_bad_folders(void)
{
    bbc_config_t config;

    bbc_config_defaults(&config);
    strcpy(config.drive[1].path, "broken/x.ssd");
    bbc_menu_init(&menu, &config, fake_list, NULL);
    bbc_menu_open(&menu, &config);
    press(BBC_MENU_KEY_DOWN, 4);
    CHECK(selected("Drive 1") && has_row("Drive 1", "x.ssd"));
    press(BBC_MENU_KEY_ENTER, 1);
    CHECK(screen_has("Folder: /") && menu.folder[0] == '\0');
    /* A folder that fails to list leaves the browser where it was. */
    press(BBC_MENU_KEY_ENTER, 1);
    CHECK(screen_has("Cannot read that folder"));
    CHECK(menu.folder[0] == '\0' && menu.entry_count == 5);

    press(BBC_MENU_KEY_DOWN, 2);
    press(BBC_MENU_KEY_ENTER, 1);
    CHECK(screen_has("Folder: /many"));
    CHECK(menu.entry_count == BBC_MENU_ENTRIES);
    CHECK(screen_has("Too many files"));
    /* A list longer than the screen shows which way it scrolls. */
    CHECK(menu.text[BBC_MENU_ROWS - 1][BBC_MENU_COLS - 2] == BBC_GLYPH_DOWN);
    CHECK(menu.text[1][BBC_MENU_COLS - 2] == ' ');
    /* A failed folder open keeps the place in the list. */
    press(BBC_MENU_KEY_DOWN, 30);
    {
        int cursor = menu.cursor;
        int top = menu.top;

        menu.entries[cursor].is_dir = 1;
        snprintf(menu.entries[cursor].name, BBC_CONFIG_PATH_MAX, "broken");
        press(BBC_MENU_KEY_ENTER, 1);
        CHECK(screen_has("Cannot read that folder"));
        CHECK(menu.cursor == cursor && menu.top == top);
        CHECK(screen_has("Folder: /many"));
    }
    press(BBC_MENU_KEY_PAGE_DOWN, 3);
    CHECK(menu.cursor > menu.top && menu.top > 0);
    CHECK(selected(menu.entries[menu.cursor].name));
    press(BBC_MENU_KEY_END, 1);
    CHECK(selected("d398.ssd"));
    CHECK(menu.text[1][BBC_MENU_COLS - 2] == BBC_GLYPH_UP);
    CHECK(menu.text[BBC_MENU_ROWS - 1][BBC_MENU_COLS - 2] == ' ');
}

static void test_machine_and_roms(void)
{
    const bbc_config_model_t *m;

    open_menu();
    press(BBC_MENU_KEY_DOWN, 1);
    CHECK(press(BBC_MENU_KEY_RIGHT, 1) == BBC_MENU_NONE);
    CHECK(screen_has("< BBC B+ 64K >"));
    press(BBC_MENU_KEY_RIGHT, 1);
    CHECK(screen_has("< BBC Master 128 >"));
    CHECK(screen_has("BBC Model B - main menu *"));
    CHECK(screen_has("changes waiting"));
    press(BBC_MENU_KEY_RIGHT, 1);
    CHECK(screen_has("< Acorn Electron >"));
    press(BBC_MENU_KEY_RIGHT, 1);
    CHECK(!screen_has("changes waiting"));
    press(BBC_MENU_KEY_LEFT, 1);
    CHECK(screen_has("< Acorn Electron >"));
    press(BBC_MENU_KEY_LEFT, 1);
    CHECK(screen_has("< BBC Master 128 >"));
    press(BBC_MENU_KEY_LEFT, 2);
    CHECK(!screen_has("changes waiting"));
    press(BBC_MENU_KEY_ENTER, 2);

    /* Choosing a longer name and then the same one again leaves nothing
     * waiting. */
    press(BBC_MENU_KEY_DOWN, 12);
    press(BBC_MENU_KEY_ENTER, 1);
    press(BBC_MENU_KEY_DOWN, 2);
    press(BBC_MENU_KEY_ENTER, 1);
    press('r', 1);
    press(BBC_MENU_KEY_ENTER, 1);
    CHECK(selected("Slot 15") && has_row("Slot 15", "README.TXT"));
    press(BBC_MENU_KEY_ENTER, 1);
    press('o', 1);
    press(BBC_MENU_KEY_ENTER, 1);
    CHECK(has_row("Slot 15", "OS12.ROM"));
    press(BBC_MENU_KEY_DELETE, 1);
    press(BBC_MENU_KEY_BACK, 1);
    press(BBC_MENU_KEY_UP, 12);
    press(BBC_MENU_KEY_RIGHT, 2);
    CHECK(!screen_has("changes waiting"));
    press(BBC_MENU_KEY_LEFT, 2);
    press(BBC_MENU_KEY_DOWN, 12);
    CHECK(selected("ROMs and RAM"));
    press(BBC_MENU_KEY_ENTER, 1);
    CHECK(screen_has("BBC Model B - ROMs and RAM"));
    CHECK(selected("System ROM") && has_row("System ROM", "MOS320.ROM"));
    CHECK(has_row("Slot 4", "sideways RAM"));
    press(BBC_MENU_KEY_DOWN, 2);
    CHECK(selected("Slot 15") && has_row("Slot 15", "(system ROM)"));
    press('r', 1);
    CHECK(has_row("Slot 15", "sideways RAM"));
    press(BBC_MENU_KEY_ENTER, 1);
    CHECK(screen_has("OS12.ROM") && screen_has("README.TXT"));
    press('b', 1);
    CHECK(selected("BASIC2.ROM"));
    CHECK(press(BBC_MENU_KEY_ENTER, 1) == BBC_MENU_NONE);
    CHECK(has_row("Slot 15", "BASIC2.ROM"));
    CHECK(has_row("Slot 14", "(system ROM)"));
    CHECK(has_row("Slot 8", "(empty)"));
    press(BBC_MENU_KEY_DOWN, 1);
    press(BBC_MENU_KEY_DELETE, 1);
    m = &bbc_menu_config(&menu)->model[BBC_MODEL_MASTER128];
    CHECK(m->slot[15].kind == BBC_SLOT_ROM &&
          strcmp(m->slot[15].path, "BASIC2.ROM") == 0);
    CHECK(m->slot[14].kind == BBC_SLOT_EMPTY);
    press(BBC_MENU_KEY_BACK, 1);
    CHECK(selected("ROMs and RAM"));
    CHECK(screen_has("changes waiting"));

    press(BBC_MENU_KEY_DOWN, 1);
    CHECK(press(BBC_MENU_KEY_ENTER, 1) == BBC_MENU_APPLY);
    CHECK(bbc_menu_config(&menu)->machine == BBC_MODEL_MASTER128);
    CHECK(screen_has("BBC Master 128 - main menu"));
    CHECK(!screen_has("changes waiting"));

    /* Opening again starts from what is running. */
    {
        bbc_config_t running = *bbc_menu_config(&menu);

        running.machine = BBC_MODEL_B;
        bbc_menu_open(&menu, &running);
        CHECK(selected("Resume") && screen_has("< BBC Model B >"));
    }
}

static void test_mmb(void)
{
    const bbc_config_t *c;

    open_menu();
    CHECK(has_row("MMC card", "(none)"));
    press(BBC_MENU_KEY_DOWN, 6);
    CHECK(selected("MMC card"));
    CHECK(press(BBC_MENU_KEY_ENTER, 1) == BBC_MENU_NONE);
    /* Only .MMB files, in any case, and folders are listed. */
    CHECK(screen_has("BEEB.MMB") && !screen_has("game.ssd") &&
          !screen_has("OS12.ROM") && screen_has("discs"));
    press('b', 1);
    CHECK(selected("BEEB.MMB"));
    CHECK(press(BBC_MENU_KEY_ENTER, 1) == BBC_MENU_NONE);
    c = bbc_menu_config(&menu);
    CHECK(strcmp(c->mmb.path, "BEEB.MMB") == 0);
    CHECK(selected("MMC card") && has_row("MMC card", "BEEB.MMB"));
    CHECK(screen_has("(changes waiting)"));
    press(BBC_MENU_KEY_DOWN, 1);
    CHECK(press(BBC_MENU_KEY_ENTER, 1) == BBC_MENU_NONE);
    CHECK(c->mmb.write_protect == 1);
    /* Applying makes the card part of the running configuration. */
    press(BBC_MENU_KEY_END, 1);
    press(BBC_MENU_KEY_UP, 5);
    CHECK(selected("Apply and reset"));
    CHECK(press(BBC_MENU_KEY_ENTER, 1) == BBC_MENU_APPLY);
    CHECK(strcmp(menu.running.mmb.path, "BEEB.MMB") == 0);
    CHECK(!screen_has("changes waiting"));
    press(BBC_MENU_KEY_HOME, 1);
    press(BBC_MENU_KEY_DOWN, 6);
    CHECK(press(BBC_MENU_KEY_DELETE, 1) == BBC_MENU_NONE);
    CHECK(c->mmb.path[0] == '\0' && screen_has("changes waiting"));
}

static void test_mmb_fault(void)
{
    bbc_config_mmb_t card;

    open_menu();
    memset(&card, 0, sizeof(card));
    snprintf(card.path, sizeof(card.path), "%s", "discs/BEEB.MMB");
    bbc_menu_set_mmb(&menu, &card);
    bbc_menu_set_mmb_fault(&menu, "NOT SAVED");
    CHECK(has_row("MMC card", "BEEB.MMB  (NOT SAVED)"));
    bbc_menu_set_mmb_fault(&menu, "");
    CHECK(has_row("MMC card", "BEEB.MMB") && !screen_has("NOT SAVED"));
}

static void test_usb_keys(void)
{
    CHECK(bbc_menu_usb_key(0x04, 0) == 'a');
    CHECK(bbc_menu_usb_key(0x1D, 0x02) == 'Z');
    CHECK(bbc_menu_usb_key(0x27, 0) == '0');
    CHECK(bbc_menu_usb_key(0x28, 0) == BBC_MENU_KEY_ENTER);
    CHECK(bbc_menu_usb_key(0x29, 0) == BBC_MENU_KEY_ESC);
    CHECK(bbc_menu_usb_key(0x2A, 0) == BBC_MENU_KEY_BACK);
    CHECK(bbc_menu_usb_key(0x52, 0) == BBC_MENU_KEY_UP);
    CHECK(bbc_menu_usb_key(0x4C, 0) == BBC_MENU_KEY_DELETE);
    CHECK(bbc_menu_usb_key(BBC_MENU_USB_HOTKEY, 0) == 0);
}

static void test_electron_boards(void)
{
    open_menu();
    press(BBC_MENU_KEY_DOWN, 8);
    CHECK(selected("Electron Plus 1"));
    CHECK(screen_has("(Electron only)"));
    press(BBC_MENU_KEY_UP, 7);
    press(BBC_MENU_KEY_RIGHT, 3);
    CHECK(screen_has("< Acorn Electron >"));
    press(BBC_MENU_KEY_DOWN, 7);
    press(BBC_MENU_KEY_ENTER, 1);
    CHECK(menu.edit.model[BBC_MODEL_ELECTRON].expansions == ELK_EXP_PLUS1);
    press(BBC_MENU_KEY_DOWN, 2);
    CHECK(selected("Electron AP5"));
    press(BBC_MENU_KEY_ENTER, 1);
    CHECK(menu.edit.model[BBC_MODEL_ELECTRON].expansions ==
          (ELK_EXP_PLUS1 | ELK_EXP_AP5));
    press(BBC_MENU_KEY_DOWN, 1);
    CHECK(screen_has("Turbo board"));
    press(BBC_MENU_KEY_ENTER, 3);
    CHECK(screen_has("Slogger RAM board, 64K"));
    press(BBC_MENU_KEY_ENTER, 2);
    CHECK(screen_has("OSTC, switch on"));
    press(BBC_MENU_KEY_DOWN, 1);
    press(BBC_MENU_KEY_ENTER, 1);
    CHECK(has_row("Unrestricted", "(not real hardware)"));
    CHECK(menu.edit.model[BBC_MODEL_ELECTRON].board == ELK_BOARD_OSTC);
    CHECK(menu.edit.model[BBC_MODEL_ELECTRON].ostc_switch == 1);
}

static void test_navigation(void)
{
    open_menu();
    /* Letters jump to the next row that starts with one. */
    press('p', 1);
    CHECK(selected("Press BREAK"));
    press('p', 1);
    CHECK(selected("Power off and on"));
    press('p', 1);
    CHECK(selected("Press BREAK"));
    /* Esc closes the menu from any page; Back goes up one. */
    press(BBC_MENU_KEY_HOME, 1);
    press(BBC_MENU_KEY_DOWN, 13);
    press(BBC_MENU_KEY_ENTER, 1);
    CHECK(screen_has("BBC Model B - ROMs and RAM") && menu.depth == 1);
    press(BBC_MENU_KEY_ENTER, 1);
    CHECK(menu.depth == 2 && screen_has("Folder: /"));
    CHECK(press(BBC_MENU_KEY_ESC, 1) == BBC_MENU_RESUME);
    CHECK(press(BBC_MENU_KEY_BACK, 1) == BBC_MENU_NONE && menu.depth == 1);
    CHECK(press(BBC_MENU_KEY_LEFT, 1) == BBC_MENU_NONE && menu.depth == 0);
    CHECK(selected("ROMs and RAM"));
    CHECK(press(BBC_MENU_KEY_BACK, 1) == BBC_MENU_RESUME);
    /* Right enters a submenu as Enter does. */
    press(BBC_MENU_KEY_RIGHT, 1);
    CHECK(menu.depth == 1);
    /* A row that opens a page shows an arrow. */
    press(BBC_MENU_KEY_BACK, 1);
    bbc_menu_render(&menu);
    CHECK(menu.text[menu.cursor + 2][24] == BBC_GLYPH_ARROW);
    CHECK(menu.text[1][BBC_MENU_COLS - 2] == ' ');
    CHECK(menu.cell[0][0] == BBC_MENU_CELL_TITLE &&
          menu.cell[menu.cursor - menu.top + 2][BBC_MENU_COLS - 1] ==
              BBC_MENU_CELL_SELECTED);
}

int main(void)
{
    test_main_page();
    test_fps();
    test_board_info();
    test_remote();
    test_disc_browse();
    test_bad_folders();
    test_machine_and_roms();
    test_mmb();
    test_mmb_fault();
    test_electron_boards();
    test_usb_keys();
    test_navigation();
    if (failures != 0) {
        printf("menu: %d failures\n", failures);
        return 1;
    }
    printf("menu: all tests passed\n");
    return 0;
}
