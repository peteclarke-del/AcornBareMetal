/* Unit tests for the run-time menu, over a made-up SD card. */
#include "bbc_canvas.h"
#include "bbc_cost.h"
#include "bbc_menu.h"
#include "ctl_config.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int failures;

#define CHECK(cond)                                                       \
    do {                                                                  \
        if (!(cond)) {                                                    \
            printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);        \
            failures++;                                                   \
        }                                                                 \
    } while (0)

enum { IMG_NONE = 0, IMG_BASIC, IMG_DFS, IMG_VIEW, IMG_OS12, IMG_MOS320,
       IMG_ELKOS, IMG_FONT, IMG_PLUS3, IMG_MYSTERY };

typedef struct {
    const char *folder;
    const char *name;
    int is_dir;
    size_t size;
    int image;
} fake_entry_t;

static const fake_entry_t k_card[] = {
    {"", "discs", 1, 0, 0},          {"", "README.TXT", 0, 0, 0},
    {"", "game.ssd", 0, 0, 0},       {"", "Zed.dsd", 0, 0, 0},
    {"", ".hidden", 1, 0, 0},        {"", "many", 1, 0, 0},
    {"", "broken", 1, 0, 0},         {"discs", "games", 1, 0, 0},
    {"", "BEEB.MMB", 0, 0, 0},       {"discs", "spare.mmb", 0, 0, 0},
    {"discs", "elite.ssd", 0, 0, 0}, {"discs", "b.adl", 0, 0, 0},
    {"discs/games", "chuckie.ssd", 0, 0, 0},
    {"", "roms", 1, 0, 0},
    {"roms", "notes.txt", 0, 100, 0},
    {"roms", "BBC B", 1, 0, 0},
    {"roms", "BBC Master", 1, 0, 0},
    {"roms", "BBC Shared", 1, 0, 0},
    {"roms", "Electron", 1, 0, 0},
    {"roms", "misc", 1, 0, 0},
    {"roms/BBC B", "OS12.ROM", 0, 16384, IMG_OS12},
    {"roms/BBC Master", "MOS320.ROM", 0, 16384, IMG_MOS320},
    {"roms/BBC Shared", "BASIC2.ROM", 0, 16384, IMG_BASIC},
    {"roms/BBC Shared", "DFS226.ROM", 0, 16384, IMG_DFS},
    {"roms/BBC Shared", "SAA5050.ROM", 0, 960, IMG_FONT},
    {"roms/Electron", "ELKOS.ROM", 0, 16384, IMG_ELKOS},
    {"roms/Electron", "VIEW.ROM", 0, 8192, IMG_VIEW},
    {"roms/Electron", "PLUS3.ROM", 0, 16384, IMG_PLUS3},
    {"roms/misc", "MYSTERY.ROM", 0, 16384, IMG_MYSTERY},
};

static int lists;
static int software_folders;

static int fake_list(void *context, const char *folder, bbc_menu_add_fn add,
                     void *list)
{
    int found = 0;

    (void)context;
    lists++;
    if (software_folders && strcmp(folder, "software/tapes") == 0) {
        add(list, "x.uef", 0, 0);
        add(list, "Side2.CSW", 0, 0);
        add(list, "old.cass", 0, 0);
        add(list, "notes.txt", 0, 0);
        add(list, "x.ssd", 0, 0);
        return 0;
    }
    if (software_folders && strncmp(folder, "software/", 9) == 0) {
        add(list, "x.ssd", 0, 0);
        return 0;
    }
    if (strstr(folder, "broken") != NULL) {
        return -1;
    }
    if (strcmp(folder, "many") == 0) {
        for (int i = 0; i < BBC_MENU_ENTRIES + 50; i++) {
            char name[16];

            snprintf(name, sizeof(name), "d%04d.ssd", i);
            add(list, name, 0, 0);
        }
        return 0;
    }
    for (size_t i = 0; i < sizeof(k_card) / sizeof(k_card[0]); i++) {
        if (strcmp(k_card[i].folder, folder) == 0) {
            add(list, k_card[i].name, k_card[i].is_dir, k_card[i].size);
            found = 1;
        }
    }
    return found || folder[0] == '\0' ? 0 : -1;
}

/* A sideways ROM header, and an operating system, as the scan knows them. */
static void fake_image(int image, uint8_t *buf, size_t cap)
{
    const char *title = image == IMG_BASIC     ? "BASIC"
                        : image == IMG_DFS     ? "DFS"
                        : image == IMG_PLUS3   ? "Plus 3"
                        : image == IMG_MYSTERY ? "Mystery"
                                               : "View";
    const char *version = image == IMG_BASIC ? "2.00" : "2.26";
    size_t at = 9;

    memset(buf, 0, cap);
    if (image == IMG_FONT) {
        memset(buf + 330, 0x18, 10);
    } else if (image == IMG_BASIC || image == IMG_DFS || image == IMG_VIEW ||
               image == IMG_PLUS3 || image == IMG_MYSTERY) {
        buf[6] = image == IMG_BASIC ? 0xC2 : 0x82;
        memcpy(buf + at, title, strlen(title) + 1);
        at += strlen(title) + 1;
        memcpy(buf + at, version, strlen(version) + 1);
        at += strlen(version) + 1;
        buf[7] = (uint8_t)(at - 1);
        memcpy(buf + at, "(C)Acorn", 8);
    } else if (image != IMG_NONE) {
        const char *banner = image == IMG_ELKOS ? "Acorn Electron"
                             : image == IMG_MOS320 ? "Acorn MOS" : "Acorn OS";
        const char *os = image == IMG_MOS320 ? "OS 3.20"
                         : image == IMG_ELKOS ? "OS 1.00" : "OS 1.20";

        memcpy(buf + 0x100, banner, strlen(banner));
        memcpy(buf + 0x200, os, strlen(os));
        for (size_t v = 0x3FFC; v < 0x4000; v += 2) {
            buf[v + 1] = 0xD9;
        }
    }
}

/* The ROM index the card holds, if any, and how many files were read. */
static char *index_file;
static size_t index_size;
static int image_reads;

static int fake_read(void *context, const char *path, uint8_t *buf,
                     size_t cap, size_t *len)
{
    (void)context;
    if (strcmp(path, "roms/INDEX.TXT") == 0) {
        if (index_file == NULL) {
            return -1;
        }
        *len = index_size < cap ? index_size : cap;
        memcpy(buf, index_file, *len);
        return 0;
    }
    image_reads++;
    for (size_t i = 0; i < sizeof(k_card) / sizeof(k_card[0]); i++) {
        char full[128];

        snprintf(full, sizeof(full), "%s%s%s", k_card[i].folder,
                 k_card[i].folder[0] != '\0' ? "/" : "", k_card[i].name);
        if (strcmp(full, path) == 0 && k_card[i].image != IMG_NONE) {
            fake_image(k_card[i].image, buf, cap);
            *len = k_card[i].size < cap ? k_card[i].size : cap;
            return 0;
        }
    }
    return -1;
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

/* line holds label in its label column, not in a reason further along. */
static int in_label(const char *line, const char *label)
{
    const char *at = strstr(line, label);

    return at != NULL && at - line < 25;
}

/* The row holding label also holds value. */
static int has_row(const char *label, const char *value)
{
    bbc_menu_render(&menu);
    for (int row = 1; row < BBC_MENU_ROWS; row++) {
        if (in_label(menu.text[row], label)) {
            return strstr(menu.text[row], value) != NULL;
        }
    }
    return 0;
}

/* The row holding label shows a tick. */
static int ticked(const char *label)
{
    bbc_menu_render(&menu);
    for (int row = 1; row < BBC_MENU_ROWS; row++) {
        if (in_label(menu.text[row], label)) {
            return menu.text[row][1] == BBC_GLYPH_TICK;
        }
    }
    return 0;
}

/* The text of the row under the cursor. */
static const char *cursor_row(void)
{
    bbc_menu_render(&menu);
    return menu.text[menu.cursor - menu.top + 2 +
              (strstr(menu.text[2], "Folder: /") != NULL ? 1 : 0)];
}

/* The row under the cursor holds text. */
static int on_row(const char *text)
{
    return strstr(cursor_row(), text) != NULL;
}

/* The marker column of the row under the cursor. */
static char cursor_mark(void)
{
    return cursor_row()[1];
}

/* The row holding text is drawn selected. */
static int selected(const char *text)
{
    bbc_menu_render(&menu);
    for (int row = 1; row < BBC_MENU_ROWS; row++) {
        if (in_label(menu.text[row], text)) {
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
    strcpy(config.model[BBC_MODEL_B].system_rom, "roms/BBC B/OS12.ROM");
    strcpy(config.model[BBC_MODEL_B].font_rom, "roms/BBC Shared/SAA5050.ROM");
    strcpy(config.model[BBC_MODEL_B].slot[15].path, "roms/BBC Shared/BASIC2.ROM");
    strcpy(config.model[BBC_MODEL_MASTER128].system_rom,
           "roms/BBC Master/MOS320.ROM");
    strcpy(config.model[BBC_MODEL_MASTER128].font_rom,
           "roms/BBC Shared/SAA5050.ROM");
    bbc_menu_init(&menu, &config, fake_list, NULL);
    bbc_menu_set_reader(&menu, fake_read, NULL);
    bbc_menu_open(&menu, &config);
}

/* Move the cursor to the nth row (from 1) holding label, from the top. */
static int go_nth(const char *label, int nth)
{
    press(BBC_MENU_KEY_HOME, 1);
    for (int i = 0; i < 60; i++) {
        if (in_label(cursor_row(), label) && --nth == 0) {
            return 1;
        }
        press(BBC_MENU_KEY_DOWN, 1);
    }
    return 0;
}

static int go(const char *label)
{
    return go_nth(label, 1);
}

/* Move to a row and press Enter on it. */
static bbc_menu_action_t choose(const char *label)
{
    if (!go(label)) {
        printf("FAIL: no row %s\n", label);
        failures++;
        return BBC_MENU_NONE;
    }
    return press(BBC_MENU_KEY_ENTER, 1);
}



static void test_disc_boot(void)
{
    open_menu();
    choose("Storage");
    choose("Disc drives");
    CHECK(!ticked("Auto-boot at power-on"));
    CHECK(choose("Auto-boot at power-on") == BBC_MENU_NONE);
    CHECK(ticked("Auto-boot at power-on"));
    CHECK(bbc_config_autoboot(bbc_menu_config(&menu), BBC_MODEL_B));
    CHECK(!bbc_config_autoboot(bbc_menu_config(&menu), BBC_MODEL_MASTER128));
    CHECK(choose("Auto-boot at power-on") == BBC_MENU_NONE);
    CHECK(!ticked("Auto-boot at power-on"));

    /* The boot rows sit with drive 0, straight after its attach row. */
    open_menu();
    choose("Storage");
    choose("Disc drives");
    CHECK(selected("Attach disc image"));
    (void)press(BBC_MENU_KEY_DOWN, 1);
    CHECK(selected("Attach and boot disc"));

    /* Choosing a file through the boot row asks for the boot as well. */
    CHECK(choose("Attach and boot disc") == BBC_MENU_NONE);
    CHECK(screen_has("Folder: /"));
    CHECK(go("game.ssd"));
    CHECK(press(BBC_MENU_KEY_ENTER, 1) == BBC_MENU_DRIVE_BOOT);
    CHECK(bbc_menu_drive(&menu) == 0);
    CHECK(strcmp(bbc_menu_config(&menu)->drive[0].path, "game.ssd") == 0);

    /* The plain attach row does not. */
    CHECK(choose("Attach disc image") == BBC_MENU_NONE);
    CHECK(go("Zed.dsd"));
    CHECK(press(BBC_MENU_KEY_ENTER, 1) == BBC_MENU_DRIVE);
}

static void test_main_page(void)
{
    open_menu();
    CHECK(screen_has("Acorn BBC Model B - main menu"));
    CHECK(selected("Resume"));
    CHECK(has_row("Machine", "BBC Model B"));
    CHECK(has_row("Expansions", "") && !has_row("Expansions", "Electron only"));
    CHECK(press(BBC_MENU_KEY_ENTER, 1) == BBC_MENU_RESUME);
    CHECK(press(BBC_MENU_KEY_BACK, 1) == BBC_MENU_RESUME);
    CHECK(press(BBC_MENU_KEY_ESC, 1) == BBC_MENU_RESUME);
    /* Up from the top wraps to the bottom, Down from it to the top. */
    CHECK(press(BBC_MENU_KEY_UP, 1) == BBC_MENU_NONE &&
          selected("Settings management"));
    CHECK(press(BBC_MENU_KEY_DOWN, 1) == BBC_MENU_NONE && selected("Resume"));
    CHECK(press(BBC_MENU_KEY_END, 1) == BBC_MENU_NONE &&
          selected("Settings management"));
    CHECK(press(BBC_MENU_KEY_HOME, 1) == BBC_MENU_NONE && selected("Resume"));
}

static void pick_master(void)
{
    choose("Machine");
    go("BBC Master 128");
    press(BBC_MENU_KEY_ENTER, 1);
    press(BBC_MENU_KEY_BACK, 1);
}

/* The Expansions page offers the second processors the machine and the board
 * can hold, and says what it left out. */
static void test_tube_page(void)
{
    bbc_host_t host;

    /* The Model B offers a Tube only with a filing system ROM that has the
     * host code. */
    open_menu();
    choose("Expansions");
    choose("Tube coprocessor");
    CHECK(screen_has("Tube needs a DNFS") && !screen_has("65C02 3 MHz"));
    CHECK(!screen_has("kept)"));
    open_menu();
    strcpy(menu.edit.model[BBC_MODEL_B].tube, "65c02");
    choose("Expansions");
    choose("Tube coprocessor");
    CHECK(screen_has("Tube needs a DNFS") && screen_has("65c02 kept)"));
    open_menu();
    strcpy(menu.edit.model[BBC_MODEL_B].slot[14].path,
           "roms/BBC Shared/DFS226.ROM");
    /* The scan flags only images it knows by hash; mark the fake one. */
    choose("Expansions");
    press(BBC_MENU_KEY_BACK, 1);
    for (int i = 0; menu.scan != NULL && i < menu.scan->count; i++) {
        if (strstr(menu.scan->entry[i].path, "DFS226.ROM") != NULL) {
            menu.scan->entry[i].info.tube_host = 1;
        }
    }
    choose("Expansions");
    choose("Tube coprocessor");
    CHECK(screen_has("65C02 3 MHz") && !screen_has("Tube needs a DNFS"));

    open_menu();
    pick_master();
    choose("Expansions");
    choose("Tube coprocessor");
    CHECK(screen_has("Tube coprocessor") && ticked("None"));
    CHECK(screen_has("65C02 3 MHz") && screen_has("65C02 8 MHz"));
    CHECK(!screen_has("Client ROM"));
    go("65C02 3 MHz");
    CHECK(press(BBC_MENU_KEY_ENTER, 1) == BBC_MENU_NONE);
    CHECK(strcmp(bbc_menu_config(&menu)->model[BBC_MODEL_MASTER128].tube, "65c02") == 0);
    CHECK(ticked("65C02 3 MHz") && !ticked("None") && screen_has("Client ROM"));
    go("65C02 8 MHz");
    press(BBC_MENU_KEY_ENTER, 1);
    CHECK(bbc_menu_config(&menu)->model[BBC_MODEL_MASTER128].tube_mhz == 8u);
    go("None");
    press(BBC_MENU_KEY_ENTER, 1);
    CHECK(bbc_menu_config(&menu)->model[BBC_MODEL_MASTER128].tube[0] == '\0');

    /* JIM RAM sizes are radios; the AP5 window is the Electron's alone. */
    press(BBC_MENU_KEY_BACK, 1);
    choose("1 MHz bus");
    CHECK(screen_has("1 MHz bus: JIM RAM") && go("4 MB"));
    CHECK(!screen_has("narrow window"));
    choose("4 MB");
    CHECK(bbc_menu_config(&menu)->model[BBC_MODEL_MASTER128].jim_ram_mb == 4u);
    CHECK(ticked("4 MB") && !ticked("8 MB"));
    choose("16 MB");
    CHECK(bbc_menu_config(&menu)->model[BBC_MODEL_MASTER128].jim_ram_mb == 16u);

    /* The Master takes the 65C102 and a connector choice. */
    open_menu();
    choose("Machine");
    go("BBC Master 128");
    press(BBC_MENU_KEY_ENTER, 1);
    press(BBC_MENU_KEY_BACK, 1);
    choose("Expansions");
    choose("Tube coprocessor");
    CHECK(screen_has("65C102 4 MHz") && screen_has("External connector"));
    go("External connector");
    press(BBC_MENU_KEY_ENTER, 1);
    CHECK(bbc_menu_config(&menu)->model[BBC_MODEL_MASTER128].tube_external == 1);

    /* A Zero 2 W holds none and lists what it left out. */
    open_menu();
    pick_master();
    bbc_host_make(&host, BBC_HOST_ZERO2W, 0);
    bbc_menu_set_host(&menu, &host);
    choose("Expansions");
    choose("Tube coprocessor");
    CHECK(has_row("Left out for this board", "65C02 3 MHz"));
    CHECK(!has_row("65C02 3 MHz", "Tube coprocessor"));

    /* The B+ in the same state, with no host ROM in its slots. */
    open_menu();
    choose("Machine");
    go("BBC B+ 64K");
    press(BBC_MENU_KEY_ENTER, 1);
    press(BBC_MENU_KEY_BACK, 1);
    choose("Expansions");
    choose("Tube coprocessor");
    CHECK(screen_has("Tube needs a DNFS") && !screen_has("65C02 3 MHz"));

    /* The Electron needs the AP5 for a Tube. */
    open_menu();
    choose("Machine");
    go("Electron");
    press(BBC_MENU_KEY_ENTER, 1);
    press(BBC_MENU_KEY_BACK, 1);
    choose("Expansions");
    CHECK(screen_has("Electron AP5") &&
          has_row("Tube coprocessor", "(needs the AP5)") &&
          has_row("1 MHz bus", "(needs the AP5)"));
    {
        int depth = menu.depth;

        press(BBC_MENU_KEY_END, 1);
        go("Tube coprocessor");
        press(BBC_MENU_KEY_ENTER, 1);
        CHECK(menu.depth == depth);
    }

    /* The Music 5000 is a switch on the bus group. */
    open_menu();
    choose("Expansions");
    choose("1 MHz bus");
    go("Music 5000");
    press(BBC_MENU_KEY_ENTER, 1);
    CHECK(bbc_menu_config(&menu)->model[menu.edit.machine].music5000 == 1);

    go("BeebSID");
    press(BBC_MENU_KEY_ENTER, 1);
    CHECK(bbc_menu_config(&menu)->model[menu.edit.machine].beebsid == 1);

    /* The hard disc page names the image chosen for a drive. */
    open_menu();
    choose("Storage");
    go("Hard disc images");
    press(BBC_MENU_KEY_ENTER, 1);
    CHECK(screen_has("Drive 0") && screen_has("Drive 7") &&
          has_row("Drive 3", "(none)"));
    strcpy(menu.edit.model[menu.edit.machine].hd_image[3], "scsi/a/hd3.dat");
    CHECK(has_row("Drive 3", "hd3.dat"));
}

static void test_reset(void)
{
    open_menu();
    CHECK(choose("Reset") == BBC_MENU_NONE);
    CHECK(screen_has("Acorn BBC Model B - reset"));
    CHECK(selected("Apply and reset"));
    CHECK(press(BBC_MENU_KEY_ENTER, 1) == BBC_MENU_APPLY);
    CHECK(press(BBC_MENU_KEY_DOWN, 1) == BBC_MENU_NONE &&
          press(BBC_MENU_KEY_ENTER, 1) == BBC_MENU_BREAK);
    CHECK(press(BBC_MENU_KEY_DOWN, 1) == BBC_MENU_NONE &&
          press(BBC_MENU_KEY_ENTER, 1) == BBC_MENU_POWER);
}

static void test_settings(void)
{
    open_menu();
    choose("Settings management");
    CHECK(has_row("Save settings", "config/acorn.ini"));
    CHECK(press(BBC_MENU_KEY_ENTER, 1) == BBC_MENU_SAVE);
    CHECK(press(BBC_MENU_KEY_BACK, 1) == BBC_MENU_NONE &&
          selected("Settings management"));
}

static void test_picture(void)
{
    open_menu();
    choose("Display and remote");
    CHECK(go("Picture size"));
    CHECK(bbc_menu_config(&menu)->picture == BBC_PICTURE_4_3);
    CHECK(press(BBC_MENU_KEY_ENTER, 1) == BBC_MENU_PICTURE);
    CHECK(bbc_menu_config(&menu)->picture == BBC_PICTURE_STRETCH);
    CHECK(menu.running.picture == BBC_PICTURE_STRETCH);
    CHECK(press(BBC_MENU_KEY_RIGHT, 1) == BBC_MENU_PICTURE);
    CHECK(bbc_menu_config(&menu)->picture == BBC_PICTURE_WHOLE);
    CHECK(press(BBC_MENU_KEY_ENTER, 1) == BBC_MENU_PICTURE);
    CHECK(bbc_menu_config(&menu)->picture == BBC_PICTURE_4_3);
}

static void test_display_type(void)
{
    open_menu();
    choose("Display and remote");
    CHECK(go("Display type") && has_row("Display type", "Generic RGB"));
    CHECK(press(BBC_MENU_KEY_ENTER, 1) == BBC_MENU_DISPLAY);
    CHECK(bbc_menu_config(&menu)->display == BBC_DISPLAY_RGB_LIGHT);
    CHECK(has_row("Display type", "RGB monitor, light scanlines"));
    CHECK(press(BBC_MENU_KEY_RIGHT, 1) == BBC_MENU_DISPLAY);
    CHECK(menu.running.display == BBC_DISPLAY_RGB_STRONG);
    CHECK(has_row("Display type", "RGB monitor, strong scanlines"));
    CHECK(press(BBC_MENU_KEY_ENTER, 1) == BBC_MENU_DISPLAY);
    CHECK(bbc_menu_config(&menu)->display == BBC_DISPLAY_MONO_GREEN);
    CHECK(has_row("Display type", "Monochrome, green (P1)"));
    CHECK(press(BBC_MENU_KEY_ENTER, 1) == BBC_MENU_DISPLAY);
    CHECK(press(BBC_MENU_KEY_ENTER, 1) == BBC_MENU_DISPLAY);
    CHECK(bbc_menu_config(&menu)->display == BBC_DISPLAY_MONO_WHITE);
    CHECK(press(BBC_MENU_KEY_ENTER, 1) == BBC_MENU_DISPLAY);
    CHECK(bbc_menu_config(&menu)->display == BBC_DISPLAY_GENERIC);
}

static void test_host_gate(void)
{
    bbc_host_t host;

    /* A Zero 2 W holds neither the picture sizes (grey, with the reason) nor
     * the scanline types. */
    open_menu();
    bbc_host_make(&host, BBC_HOST_ZERO2W, 0);
    bbc_menu_set_host(&menu, &host);
    choose("Display and remote");
    CHECK(go("Picture size") && has_row("Picture size", "(needs a Pi 3 or later)"));
    CHECK(press(BBC_MENU_KEY_ENTER, 1) == BBC_MENU_NONE);
    CHECK(bbc_menu_config(&menu)->picture == BBC_PICTURE_4_3);
    /* Monochrome costs nothing, so it is offered; the scanline looks are not. */
    CHECK(go("Display type") && has_row("Display type", "Generic RGB"));
    CHECK(press(BBC_MENU_KEY_ENTER, 1) == BBC_MENU_DISPLAY);
    CHECK(bbc_menu_config(&menu)->display == BBC_DISPLAY_MONO_GREEN);

    /* A Pi 3B at 1.2 GHz holds neither; a 3B+ at 1.4 GHz holds both. */
    open_menu();
    bbc_host_make(&host, BBC_HOST_PI3, 1200);
    bbc_menu_set_host(&menu, &host);
    choose("Display and remote");
    CHECK(go("Picture size") && has_row("Picture size", "(needs a Pi 3 or later)"));
    open_menu();
    bbc_host_make(&host, BBC_HOST_PI3, 0);
    bbc_menu_set_host(&menu, &host);
    choose("Display and remote");
    CHECK(go("Picture size") && has_row("Picture size", "4:3"));
    CHECK(go("Display type") && has_row("Display type", "Generic RGB"));
    CHECK(press(BBC_MENU_KEY_ENTER, 1) == BBC_MENU_DISPLAY);
    CHECK(bbc_menu_config(&menu)->display == BBC_DISPLAY_RGB_LIGHT);

    /* A saved choice the board cannot hold shows as such, the stored value
     * stays until the user changes it, and the row cycles to what fits. */
    open_menu();
    bbc_host_make(&host, BBC_HOST_ZERO2W, 0);
    bbc_menu_set_host(&menu, &host);
    menu.edit.picture = BBC_PICTURE_STRETCH;
    choose("Display and remote");
    CHECK(go("Picture size") &&
          has_row("Picture size", "4:3 (saved: Stretch to fill)"));
    CHECK(bbc_menu_config(&menu)->picture == BBC_PICTURE_STRETCH);
    CHECK(press(BBC_MENU_KEY_ENTER, 1) == BBC_MENU_PICTURE);
    CHECK(bbc_menu_config(&menu)->picture == BBC_PICTURE_STRETCH);
    CHECK(screen_has("Stretch to fill needs"));

    /* The longest held-back row is not cut off by the edge of the screen. */
    menu.edit.display = BBC_DISPLAY_RGB_STRONG;
    CHECK(go("Display type") &&
          has_row("Display type",
                  "Generic RGB (saved: RGB monitor, strong scanlines)"));

    /* The test setting in the configuration overrides the board. */
    open_menu();
    bbc_host_make(&host, BBC_HOST_ZERO2W, 0);
    bbc_menu_set_host(&menu, &host);
    menu.edit.host = BBC_HOST_PI4;
    choose("Display and remote");
    CHECK(go("Picture size") && has_row("Picture size", "4:3"));
    CHECK(press(BBC_MENU_KEY_ENTER, 1) == BBC_MENU_PICTURE);
    CHECK(bbc_menu_config(&menu)->picture == BBC_PICTURE_STRETCH);
}

static void test_speed_page(void)
{
    bbc_host_t host;
    bbc_overclock_t seen[BBC_OVERCLOCK_COUNT];
    int n = 0;

    /* A Pi 5 holds the rates up to its limit: Enter steps through them in
     * order, then max, then back to off. */
    open_menu();
    bbc_host_make(&host, BBC_HOST_PI5, 0);
    bbc_menu_set_host(&menu, &host);
    choose("Speed");
    CHECK(go("CPU overclock") && has_row("CPU overclock", "Off"));
    for (int tries = 0; tries < 2 * BBC_OVERCLOCK_COUNT; tries++) {
        /* A step the board refuses leaves a note; its next key only clears it. */
        if (press(BBC_MENU_KEY_ENTER, 1) != BBC_MENU_OVERCLOCK) {
            continue;
        }
        seen[n++] = bbc_menu_config(&menu)->model[bbc_menu_config(&menu)->machine].overclock;
        if (seen[n - 1] == BBC_OVERCLOCK_MAX) {
            /* 32x was skipped on the way: the note names what it needs. */
            CHECK(strstr(menu.status, "32x needs a faster board") != NULL);
        }
        if (seen[n - 1] == BBC_OVERCLOCK_OFF) {
            break;
        }
    }
    /* Model B on a Pi 5: 2x to 16x, then max; 32x and 64x are refused. */
    CHECK(n == 6 && seen[0] == BBC_OVERCLOCK_2X && seen[1] == BBC_OVERCLOCK_4X &&
          seen[2] == BBC_OVERCLOCK_8X && seen[3] == BBC_OVERCLOCK_16X &&
          seen[4] == BBC_OVERCLOCK_MAX && seen[5] == BBC_OVERCLOCK_OFF);
    for (int i = 1; i < n - 2; i++) {
        CHECK(seen[i] > seen[i - 1]);
    }
    CHECK(menu.running.model[menu.edit.machine].overclock == BBC_OVERCLOCK_OFF);

    /* Fast forward cycles off, 2x, 4x, unlimited. */
    CHECK(go("Fast forward") && has_row("Fast forward", "Off"));
    CHECK(press(BBC_MENU_KEY_ENTER, 1) == BBC_MENU_FASTFWD);
    CHECK(bbc_menu_config(&menu)->fastfwd == BBC_FASTFWD_2X);
    CHECK(has_row("Fast forward", "2x"));
    CHECK(press(BBC_MENU_KEY_ENTER, 1) == BBC_MENU_FASTFWD);
    CHECK(press(BBC_MENU_KEY_ENTER, 1) == BBC_MENU_FASTFWD);
    CHECK(has_row("Fast forward", "Unlimited"));
    CHECK(menu.running.fastfwd == BBC_FASTFWD_UNLIMITED);

    /* A Zero 2 W holds none: the row is grey with the reason (a Pi 3 holds 2x at 4:3). */
    open_menu();
    bbc_host_make(&host, BBC_HOST_ZERO2W, 0);
    bbc_menu_set_host(&menu, &host);
    choose("Speed");
    CHECK(go("CPU overclock") && has_row("CPU overclock", "(needs a Pi 3 or later)"));
    CHECK(press(BBC_MENU_KEY_ENTER, 1) == BBC_MENU_NONE);
    CHECK(bbc_menu_config(&menu)->model[bbc_menu_config(&menu)->machine].overclock ==
          BBC_OVERCLOCK_OFF);

    /* A saved rate the board cannot hold shows what runs instead. */
    open_menu();
    bbc_host_make(&host, BBC_HOST_PI4, 0);
    bbc_menu_set_host(&menu, &host);
    menu.edit.model[menu.edit.machine].overclock = BBC_OVERCLOCK_8X;
    choose("Speed");
    CHECK(go("CPU overclock") && has_row("CPU overclock", "4x (saved: 8x)"));
}

static void test_clock_source_row(void)
{
    open_menu();
    choose("Display and remote");
    CHECK(go("Clock source") && has_row("Clock source", "default"));
    bbc_menu_set_clock_source(&menu, BBC_CLOCK_NETWORK);
    CHECK(has_row("Clock source", "network"));
    bbc_menu_set_clock_source(&menu, BBC_CLOCK_HAND);
    CHECK(has_row("Clock source", "set by hand"));
    bbc_menu_set_clock_source(&menu, BBC_CLOCK_DEFAULT);
}

static void test_net_wait_row(void)
{
    open_menu();
    choose("Display and remote");
    CHECK(go("Wait for network at boot") && !bbc_menu_config(&menu)->net.wait);
    CHECK(press(BBC_MENU_KEY_ENTER, 1) == BBC_MENU_NONE);
    CHECK(bbc_menu_config(&menu)->net.wait == 1);
    CHECK(menu.running.net.wait == 1);
    CHECK(press(BBC_MENU_KEY_ENTER, 1) == BBC_MENU_NONE);
    CHECK(bbc_menu_config(&menu)->net.wait == 0);
}

static void test_statusbar_row(void)
{
    open_menu();
    choose("Display and remote");
    CHECK(go("Status bar") && has_row("Status bar", "On"));
    CHECK(bbc_menu_config(&menu)->statusbar == BBC_STATUSBAR_ON);
    CHECK(press(BBC_MENU_KEY_ENTER, 1) == BBC_MENU_STATUSBAR);
    CHECK(bbc_menu_config(&menu)->statusbar == BBC_STATUSBAR_ACTIVITY);
    CHECK(has_row("Status bar", "Only on activity"));
    CHECK(press(BBC_MENU_KEY_RIGHT, 1) == BBC_MENU_STATUSBAR);
    CHECK(bbc_menu_config(&menu)->statusbar == BBC_STATUSBAR_OFF);
    CHECK(menu.running.statusbar == BBC_STATUSBAR_OFF);
    CHECK(press(BBC_MENU_KEY_ENTER, 1) == BBC_MENU_STATUSBAR);
    CHECK(bbc_menu_config(&menu)->statusbar == BBC_STATUSBAR_ON);
    CHECK(menu.running.statusbar == BBC_STATUSBAR_ON);
    CHECK(has_row("Status bar", "On"));
}

static void test_fan_rows(void)
{
    bbc_host_t host;

    open_menu();
    choose("Display and remote");
    CHECK(go("Fan pin") && has_row("Fan pin", "Off"));
    CHECK(go("Fan on at") && has_row("Fan on at", "60 C, off at 50 C"));
    CHECK(press(BBC_MENU_KEY_ENTER, 1) == BBC_MENU_NONE);
    CHECK(go("Fan pin"));
    CHECK(press(BBC_MENU_KEY_ENTER, 1) == BBC_MENU_FAN);
    CHECK(bbc_menu_config(&menu)->fan.pin == 4);
    CHECK(has_row("Fan pin", "GPIO 4 (next start)"));
    CHECK(menu.running.fan.pin == BBC_FAN_NO_PIN);
    CHECK(go("Fan on at") && press(BBC_MENU_KEY_ENTER, 1) == BBC_MENU_FAN);
    CHECK(bbc_menu_config(&menu)->fan.on_c == 65 &&
          bbc_menu_config(&menu)->fan.off_c == 55);
    CHECK(menu.running.fan.on_c == 65 && has_row("Fan on at", "65 C, off at 55 C"));
    for (int i = 0; i < 4; i++) {
        CHECK(press(BBC_MENU_KEY_ENTER, 1) == BBC_MENU_FAN);
    }
    CHECK(bbc_menu_config(&menu)->fan.on_c == 50 &&
          bbc_menu_config(&menu)->fan.off_c == 40);
    /* Round the pins and back to none. */
    CHECK(go("Fan pin"));
    for (int i = 0; i < 17; i++) {
        CHECK(press(BBC_MENU_KEY_ENTER, 1) == BBC_MENU_FAN);
    }
    CHECK(bbc_menu_config(&menu)->fan.pin == 27);
    CHECK(press(BBC_MENU_KEY_ENTER, 1) == BBC_MENU_FAN);
    CHECK(bbc_menu_config(&menu)->fan.pin == BBC_FAN_NO_PIN);
    /* The Pi 5 offers its fan header only. */
    bbc_host_make(&host, BBC_HOST_PI5, 0);
    bbc_menu_set_host(&menu, &host);
    CHECK(press(BBC_MENU_KEY_ENTER, 1) == BBC_MENU_FAN);
    CHECK(bbc_menu_config(&menu)->fan.pin == 45);
}

static void test_case_row(void)
{
    open_menu();
    choose("Display and remote");
    CHECK(go("Case") && has_row("Case", "none"));
    CHECK(press(BBC_MENU_KEY_ENTER, 1) == BBC_MENU_FAN);
    CHECK(bbc_menu_config(&menu)->case_.preset == BBC_CASE_RETROFLAG);
    CHECK(menu.running.case_.preset == BBC_CASE_NONE);
    CHECK(has_row("Case", "retroflag (next start)"));
    CHECK(bbc_menu_config(&menu)->case_.power.pin == 3);
    /* The choice is still there when the menu is opened again. */
    bbc_menu_open(&menu, &menu.running);
    CHECK(bbc_menu_config(&menu)->case_.preset == BBC_CASE_RETROFLAG);
    choose("Display and remote");
    CHECK(go("Case") && has_row("Case", "retroflag (next start)"));
    /* Round the list back to none. */
    for (int i = 1; i < BBC_CASE_PRESETS; i++) {
        CHECK(press(BBC_MENU_KEY_ENTER, 1) == BBC_MENU_FAN);
    }
    CHECK(bbc_menu_config(&menu)->case_.preset == BBC_CASE_NONE);
    CHECK(has_row("Case", "none"));
}

static void test_statusbar_held_back(void)
{
    bbc_host_t host;

    open_menu();
    bbc_host_make(&host, BBC_HOST_ZERO2W, 0);
    host.budget_k = BBC_COST_BASE_K;
    bbc_menu_set_host(&menu, &host);
    choose("Display and remote");
    CHECK(go("Status bar") &&
          has_row("Status bar", "(needs a Pi 3 or later)"));
    CHECK(press(BBC_MENU_KEY_ENTER, 1) == BBC_MENU_NONE);
    CHECK(bbc_menu_config(&menu)->statusbar == BBC_STATUSBAR_ON);
}

static void test_keyboard_row(void)
{
    open_menu();
    CHECK(go("Show keyboard"));
    CHECK(press(BBC_MENU_KEY_ENTER, 1) == BBC_MENU_SHOW_KEYBOARD);
    open_menu();
    choose("Display and remote");
    CHECK(!has_row("Keyboard overlay", ""));
}

/* A machine change waiting when the menu closes. */
static void make_waiting(void)
{
    open_menu();
    choose("Machine");
    CHECK(go("BBC Model B+") || go("BBC Master 128"));
    press(BBC_MENU_KEY_ENTER, 1);
    press(BBC_MENU_KEY_BACK, 1);
    CHECK(menu.edit.machine != menu.running.machine);
}

static void test_close_prompt(void)
{
    bbc_config_t run;

    /* Nothing waiting: Escape closes from the main page. */
    open_menu();
    CHECK(press(BBC_MENU_KEY_ESC, 1) == BBC_MENU_RESUME);
    CHECK(bbc_menu_close_request(&menu) == BBC_MENU_RESUME);

    /* Waiting: Escape from a page goes back, then asks. */
    make_waiting();
    CHECK(menu.depth == 0);
    CHECK(press(BBC_MENU_KEY_ESC, 1) == BBC_MENU_NONE);
    CHECK(screen_has("changes are waiting") && screen_has("Keep for later"));
    CHECK(selected("Keep for later"));
    /* Escape from the prompt is back to the main menu, changes still there. */
    CHECK(press(BBC_MENU_KEY_ESC, 1) == BBC_MENU_NONE && menu.depth == 0);
    CHECK(screen_has("main menu") && menu.edit.machine != menu.running.machine);
    /* F11 anywhere asks too. */
    choose("Display and remote");
    CHECK(bbc_menu_close_request(&menu) == BBC_MENU_NONE &&
          screen_has("Discard"));

    /* Apply and reset. */
    CHECK(go("Apply and reset"));
    CHECK(press(BBC_MENU_KEY_ENTER, 1) == BBC_MENU_APPLY);

    /* Keep: the next open still has the change, and the main menu says so. */
    make_waiting();
    run = menu.running;
    CHECK(bbc_menu_close_request(&menu) == BBC_MENU_NONE);
    CHECK(go("Keep for later"));
    CHECK(press(BBC_MENU_KEY_ENTER, 1) == BBC_MENU_RESUME);
    bbc_menu_open(&menu, &run);
    CHECK(menu.edit.machine != menu.running.machine);
    CHECK(has_row("Reset", "(changes waiting)"));
    /* Settings applied at once since are not undone by the kept copy. */
    run.show_fps = !run.show_fps;
    bbc_menu_open(&menu, &run);
    CHECK(menu.edit.show_fps == run.show_fps);
    CHECK(menu.edit.machine == menu.running.machine);

    /* Discard drops it. */
    make_waiting();
    CHECK(bbc_menu_close_request(&menu) == BBC_MENU_NONE);
    CHECK(go("Discard"));
    CHECK(press(BBC_MENU_KEY_ENTER, 1) == BBC_MENU_RESUME);
    CHECK(menu.edit.machine == menu.running.machine);
    run = menu.running;
    bbc_menu_open(&menu, &run);
    CHECK(menu.edit.machine == menu.running.machine);
}

static void test_notices(void)
{
    open_menu();
    choose("Display and remote");
    CHECK(go("Notices"));
    CHECK(press(BBC_MENU_KEY_ENTER, 1) == BBC_MENU_NONE && menu.depth == 2);
    CHECK(has_row("Remote viewers", "Show"));
    CHECK(has_row("Late fields", "Log only"));
    CHECK(has_row("Errors", "Always shown"));
    CHECK(go("Remote viewers"));
    CHECK(press(BBC_MENU_KEY_ENTER, 1) == BBC_MENU_NOTICES);
    CHECK(has_row("Remote viewers", "Log only"));
    CHECK(bbc_menu_config(&menu)->notice.level[BBC_NOTICE_VIEWER] ==
          BBC_NOTICE_LOG);
    CHECK(press(BBC_MENU_KEY_RIGHT, 1) == BBC_MENU_NOTICES);
    CHECK(has_row("Remote viewers", "Quiet"));
    CHECK(menu.running.notice.level[BBC_NOTICE_VIEWER] == BBC_NOTICE_QUIET);
    CHECK(press(BBC_MENU_KEY_ENTER, 1) == BBC_MENU_NOTICES);
    CHECK(has_row("Remote viewers", "Show"));
    /* A quiet kind turns up again after a log only one. */
    CHECK(go("Late fields"));
    CHECK(press(BBC_MENU_KEY_ENTER, 1) == BBC_MENU_NOTICES);
    CHECK(has_row("Late fields", "Quiet"));
    CHECK(press(BBC_MENU_KEY_ENTER, 1) == BBC_MENU_NOTICES);
    CHECK(has_row("Late fields", "Show"));
    /* The error row cannot be changed. */
    CHECK(go("Errors"));
    CHECK(press(BBC_MENU_KEY_ENTER, 1) == BBC_MENU_NONE);
    CHECK(bbc_menu_config(&menu)->notice.level[BBC_NOTICE_ERROR] ==
          BBC_NOTICE_SHOW);
}

static void test_fps(void)
{
    open_menu();
    choose("Display and remote");
    CHECK(selected("FPS counter") && !ticked("FPS counter"));
    CHECK(bbc_menu_config(&menu)->show_fps == 0);
    CHECK(press(BBC_MENU_KEY_ENTER, 1) == BBC_MENU_FPS);
    CHECK(bbc_menu_config(&menu)->show_fps == 1 && menu.running.show_fps == 1);
    CHECK(ticked("FPS counter"));
    CHECK(press(BBC_MENU_KEY_RIGHT, 1) == BBC_MENU_FPS);
    CHECK(bbc_menu_config(&menu)->show_fps == 0);
    CHECK(press(BBC_MENU_KEY_ENTER, 1) == BBC_MENU_FPS);
    CHECK(bbc_menu_config(&menu)->show_fps == 1);
    /* Left goes back a page and leaves the switch alone. */
    CHECK(press(BBC_MENU_KEY_LEFT, 1) == BBC_MENU_NONE && menu.depth == 0);
    CHECK(bbc_menu_config(&menu)->show_fps == 1);
    choose("Display and remote");
    /* Opening the menu again shows the running setting. */
    bbc_menu_open(&menu, &menu.running);
    CHECK(bbc_menu_config(&menu)->show_fps == 1);
    choose("Display and remote");
    CHECK(ticked("FPS counter"));
}

static void test_cpu_clock(void)
{
    bbc_host_t host;

    open_menu();
    bbc_host_make(&host, BBC_HOST_PI4, 0);
    bbc_menu_set_host(&menu, &host);
    choose("Display and remote");
    CHECK(go("CPU clock") && has_row("CPU clock", "Maximum"));
    CHECK(press(BBC_MENU_KEY_ENTER, 1) == BBC_MENU_CPU_CLOCK);
    CHECK(bbc_menu_config(&menu)->cpu_auto == 1 && menu.running.cpu_auto == 1);
    CHECK(has_row("CPU clock", "Automatic"));
    CHECK(press(BBC_MENU_KEY_ENTER, 1) == BBC_MENU_CPU_CLOCK);
    CHECK(bbc_menu_config(&menu)->cpu_auto == 0);

    /* A board that cannot hold 50 Hz on the busiest machine keeps the
     * maximum clock and the row is grey. */
    open_menu();
    host.budget_k = 1000;
    bbc_menu_set_host(&menu, &host);
    choose("Display and remote");
    CHECK(go("CPU clock") && has_row("CPU clock", "(needs a faster board)"));
    CHECK(press(BBC_MENU_KEY_ENTER, 1) == BBC_MENU_NONE);
    CHECK(bbc_menu_config(&menu)->cpu_auto == 0);
}

static void test_board_info(void)
{
    open_menu();
    CHECK(!screen_has("Board"));
    bbc_menu_set_board_info(&menu, "Board  Raspberry Pi 4 Model B  4096 MB");
    CHECK(screen_has("Board  Raspberry Pi 4 Model B  4096 MB"));
    /* It is only on the main page, and stays when the menu opens again. */
    choose("Memory and ROMs");
    CHECK(!screen_has("Board  Raspberry"));
    CHECK(press(BBC_MENU_KEY_BACK, 1) == BBC_MENU_NONE);
    CHECK(screen_has("Board  Raspberry Pi 4 Model B"));
    bbc_menu_open(&menu, &menu.running);
    CHECK(screen_has("Board  Raspberry Pi 4 Model B"));
}

static void test_remote(void)
{
    open_menu();
    choose("Display and remote");
    go("Remote display");
    CHECK(ticked("Remote display"));
    bbc_menu_set_remote_info(&menu, "Ethernet 10.0.2.15:5900");
    CHECK(has_row("Ethernet", "10.0.2.15:5900"));
    /* The longest line the link text can make still shows whole. */
    bbc_menu_set_remote_info(
        &menu, "Ethernet 255.255.255.255:5900, viewer connected");
    CHECK(screen_has("Ethernet 255.255.255.255:5900, viewer connected"));
    bbc_menu_set_remote_info(&menu, "Wi-Fi, getting an address");
    CHECK(screen_has("Wi-Fi, getting an address"));
    bbc_menu_set_remote_info(&menu, "Wi-Fi 192.168.1.5:5900");
    CHECK(press(BBC_MENU_KEY_ENTER, 1) == BBC_MENU_REMOTE);
    CHECK(bbc_menu_config(&menu)->net.remote == 0);
    CHECK(menu.running.net.remote == 0);
    CHECK(!ticked("Remote display") && !screen_has("192.168.1.5"));
    CHECK(!screen_has("changes waiting"));
    CHECK(press(BBC_MENU_KEY_RIGHT, 1) == BBC_MENU_REMOTE);
    CHECK(bbc_menu_config(&menu)->net.remote == 1);
    bbc_menu_set_remote_info(&menu, "Ethernet 10.0.2.15:5900");
    CHECK(ticked("Remote display") && screen_has("10.0.2.15:5900"));
    CHECK(press(BBC_MENU_KEY_LEFT, 1) == BBC_MENU_NONE && menu.depth == 0);
    CHECK(bbc_menu_config(&menu)->net.remote == 1);
    choose("Display and remote");
    go("Remote display");
    CHECK(press(BBC_MENU_KEY_ENTER, 1) == BBC_MENU_REMOTE);
    CHECK(bbc_menu_config(&menu)->net.remote == 0);
    CHECK(press(BBC_MENU_KEY_RIGHT, 1) == BBC_MENU_REMOTE);
    CHECK(bbc_menu_config(&menu)->net.remote == 1);
    /* The control port is a switch of its own, off until chosen. */
    go("Control port");
    CHECK(!ticked("Control port"));
    bbc_menu_set_control_info(&menu, "control: set a password");
    CHECK(screen_has("control: set a password"));
    CHECK(press(BBC_MENU_KEY_ENTER, 1) == BBC_MENU_CONTROL);
    CHECK(bbc_menu_config(&menu)->control.on == 1 && ticked("Control port"));
    CHECK(press(BBC_MENU_KEY_ENTER, 1) == BBC_MENU_CONTROL);
    CHECK(bbc_menu_config(&menu)->control.on == 0);
    go("Remote display");
    /* A machine change still counts as waiting, with the remote on. */
    press(BBC_MENU_KEY_BACK, 1);
    choose("Machine");
    press(BBC_MENU_KEY_DOWN, 1);
    press(BBC_MENU_KEY_ENTER, 1);
    press(BBC_MENU_KEY_BACK, 1);
    CHECK(has_row("Reset", "(changes waiting)"));
}

static void test_disc_browse(void)
{
    open_menu();
    choose("Storage");
    choose("Disc drives");
    CHECK(screen_has("Acorn BBC Model B - disc drives"));
    CHECK(screen_has("Disc drive 0") && screen_has("Disc drive 1"));
    CHECK(selected("Attach disc image") &&
          has_row("Attach disc image", "(none)"));
    CHECK(press(BBC_MENU_KEY_ENTER, 1) == BBC_MENU_NONE);
    CHECK(screen_has("Folder: /"));
    CHECK(menu.entry_count == 6);
    CHECK(strcmp(menu.entries[0].name, "broken") == 0);
    CHECK(strcmp(menu.entries[2].name, "many") == 0);
    CHECK(strcmp(menu.entries[4].name, "game.ssd") == 0);
    CHECK(strcmp(menu.entries[5].name, "Zed.dsd") == 0);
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
    CHECK(selected("Attach disc image") &&
          has_row("Attach disc image", "elite.ssd"));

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
    CHECK(selected("Attach disc image"));
    CHECK(strcmp(bbc_menu_config(&menu)->drive[0].path, "discs/elite.ssd") ==
          0);

    CHECK(go_nth("Write protect", 1));
    CHECK(press(BBC_MENU_KEY_ENTER, 1) == BBC_MENU_DRIVE);
    CHECK(bbc_menu_config(&menu)->drive[0].write_protect == 1);
    CHECK(ticked("Write protect"));
    /* Detach and Delete on the attach row both eject. */
    CHECK(choose("Detach") == BBC_MENU_DRIVE);
    CHECK(bbc_menu_config(&menu)->drive[0].path[0] == '\0');
    CHECK(press(BBC_MENU_KEY_ENTER, 1) == BBC_MENU_NONE);
    go("Attach disc image");
    CHECK(press(BBC_MENU_KEY_DELETE, 1) == BBC_MENU_NONE);
    press(BBC_MENU_KEY_ESC, 1);
    open_menu();
    {
        bbc_config_t config;

        bbc_config_defaults(&config);
        strcpy(config.drive[0].path, "discs/elite.ssd");
        bbc_menu_open(&menu, &config);
        choose("Storage");
        choose("Disc drives");
        go("Attach disc image");
        CHECK(press(BBC_MENU_KEY_DELETE, 1) == BBC_MENU_DRIVE);
        CHECK(bbc_menu_config(&menu)->drive[0].path[0] == '\0');
        /* Disc changes are not pending: they are already in the machine. */
        press(BBC_MENU_KEY_BACK, 2);
        CHECK(!screen_has("changes waiting"));
        choose("Storage");
        choose("Disc drives");
    }

    /* The host could not change the disc, so the old one stays. */
    {
        bbc_config_drive_t now = {"discs/elite.ssd", 1};

        bbc_menu_set_drive(&menu, 0, &now);
        CHECK(has_row("Attach disc image", "elite.ssd"));
        CHECK(ticked("Write protect"));
        CHECK(bbc_menu_config(&menu)->drive[0].write_protect == 1);
    }

    /* The second drive is separate. */
    CHECK(go_nth("Attach disc image", 2));
    CHECK(on_row("(none)"));
    CHECK(go_nth("Write protect", 2) && cursor_mark() == BBC_GLYPH_BOX);
}

static void test_software_folder(void)
{
    /* With a software folder on the card, the browser opens there. */
    open_menu();
    software_folders = 1;
    choose("Storage");
    choose("Disc drives");
    press(BBC_MENU_KEY_ENTER, 1);
    CHECK(screen_has("Folder: /software/discs"));
    software_folders = 0;
}

static void test_tape(void)
{
    open_menu();
    software_folders = 1;
    choose("Storage");
    CHECK(has_row("MMC card", "(none)") && has_row("Cassette tape", "(none)"));
    choose("Cassette tape");
    CHECK(screen_has("Acorn BBC Model B - cassette tape"));
    CHECK(go("Insert tape image") && has_row("Insert tape image", "(none)"));
    /* Nothing to rewind or eject yet. */
    CHECK(choose("Rewind") == BBC_MENU_NONE);
    CHECK(choose("Eject") == BBC_MENU_NONE);
    CHECK(go("Insert tape image"));
    CHECK(press(BBC_MENU_KEY_ENTER, 1) == BBC_MENU_NONE);
    CHECK(screen_has("Folder: /software/tapes"));
    /* Only tape images are listed. */
    CHECK(screen_has("x.uef") && screen_has("Side2.CSW") &&
          screen_has("old.cass"));
    CHECK(!screen_has("notes.txt") && !screen_has("x.ssd"));
    press('x', 1);
    CHECK(press(BBC_MENU_KEY_ENTER, 1) == BBC_MENU_TAPE);
    CHECK(strcmp(bbc_menu_config(&menu)->tape, "software/tapes/x.uef") == 0);
    CHECK(strcmp(menu.running.tape, "software/tapes/x.uef") == 0);
    CHECK(has_row("Insert tape image", "x.uef"));
    bbc_menu_set_tape_note(&menu, "01:20  block 3 of 9");
    CHECK(has_row("Rewind", "01:20  block 3 of 9"));
    CHECK(choose("Rewind") == BBC_MENU_TAPE_REWIND);
    CHECK(choose("Eject") == BBC_MENU_TAPE);
    CHECK(bbc_menu_config(&menu)->tape[0] == '\0');
    CHECK(has_row("Insert tape image", "(none)"));
    CHECK(choose("New blank tape") == BBC_MENU_TAPE_NEW);
    /* Delete on the insert row ejects too. */
    CHECK(go("Insert tape image") && press(BBC_MENU_KEY_ENTER, 1) == BBC_MENU_NONE);
    press('x', 1);
    CHECK(press(BBC_MENU_KEY_ENTER, 1) == BBC_MENU_TAPE);
    CHECK(go("Insert tape image"));
    CHECK(press(BBC_MENU_KEY_DELETE, 1) == BBC_MENU_TAPE);
    CHECK(bbc_menu_config(&menu)->tape[0] == '\0');
    software_folders = 0;
}

static void test_bad_folders(void)
{
    bbc_config_t config;

    bbc_config_defaults(&config);
    strcpy(config.drive[1].path, "broken/x.ssd");
    bbc_menu_init(&menu, &config, fake_list, NULL);
    bbc_menu_open(&menu, &config);
    choose("Storage");
    choose("Disc drives");
    CHECK(go_nth("Attach disc image", 2));
    CHECK(on_row("x.ssd"));
    press(BBC_MENU_KEY_ENTER, 1);
    CHECK(screen_has("Folder: /") && menu.folder[0] == '\0');
    /* A folder that fails to list leaves the browser where it was. */
    press(BBC_MENU_KEY_ENTER, 1);
    CHECK(screen_has("Cannot read that folder"));
    press(BBC_MENU_KEY_ENTER, 1);
    CHECK(!screen_has("Cannot read") && screen_has("Folder: /"));
    CHECK(menu.folder[0] == '\0' && menu.entry_count == 6);

    press(BBC_MENU_KEY_DOWN, 2);
    press(BBC_MENU_KEY_ENTER, 1);
    CHECK(screen_has("Folder: /many"));
    CHECK(menu.entry_count == BBC_MENU_ENTRIES);
    CHECK(screen_has("Too many files"));
    press(BBC_MENU_KEY_ENTER, 1);
    CHECK(!screen_has("Too many files"));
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
        press(BBC_MENU_KEY_ENTER, 1);
        CHECK(menu.cursor == cursor && menu.top == top);
        CHECK(screen_has("Folder: /many"));
    }
    press(BBC_MENU_KEY_PAGE_DOWN, 3);
    CHECK(menu.cursor > menu.top && menu.top > 0);
    CHECK(selected(menu.entries[menu.cursor].name));
    press(BBC_MENU_KEY_END, 1);
    CHECK(selected("d0998.ssd"));
    CHECK(menu.text[1][BBC_MENU_COLS - 2] == BBC_GLYPH_UP);
    CHECK(menu.text[BBC_MENU_ROWS - 1][BBC_MENU_COLS - 2] == ' ');
}

static void test_machine_and_roms(void)
{
    const bbc_config_model_t *m;

    open_menu();
    choose("Machine");
    CHECK(screen_has("Acorn BBC Model B - machine"));
    CHECK(ticked("BBC Model B") && !ticked("BBC B+ 64K"));
    CHECK(press(BBC_MENU_KEY_DOWN, 1) == BBC_MENU_NONE);
    CHECK(press(BBC_MENU_KEY_ENTER, 1) == BBC_MENU_NONE);
    CHECK(ticked("BBC B+ 64K") && !ticked("BBC Model B"));
    CHECK(screen_has("BBC Model B - machine *"));
    CHECK(press(BBC_MENU_KEY_DOWN, 1) == BBC_MENU_NONE);
    press(BBC_MENU_KEY_ENTER, 1);
    CHECK(ticked("BBC Master 128"));
    press(BBC_MENU_KEY_BACK, 1);
    CHECK(has_row("Machine", "BBC Master 128"));
    CHECK(has_row("Reset", "(changes waiting)"));
    /* Choosing the running machine again leaves nothing waiting. */
    choose("Machine");
    go("BBC Model B");
    press(BBC_MENU_KEY_ENTER, 1);
    press(BBC_MENU_KEY_BACK, 1);
    CHECK(!has_row("Reset", "(changes waiting)"));
    choose("Machine");
    go("BBC Master 128");
    press(BBC_MENU_KEY_ENTER, 1);
    press(BBC_MENU_KEY_BACK, 1);

    /* The Master's ROMs: slots 9 to 15 are the system's until changed. */
    choose("Memory and ROMs");
    CHECK(screen_has("BBC Model B - memory and ROMs *"));
    CHECK(selected("System ROM") && has_row("System ROM", "MOS320.ROM"));
    choose("Sideways ROMs/RAM");
    CHECK(screen_has("sideways ROMs and RAM"));
    CHECK(has_row("Slot 4", "sideways RAM"));
    go("Slot 15");
    CHECK(has_row("Slot 15", "(system ROM)"));
    press('r', 1);
    CHECK(has_row("Slot 15", "sideways RAM"));
    press(BBC_MENU_KEY_ENTER, 1);
    /* The slot's list: empty, RAM (ticked), and the sideways ROMs found. */
    CHECK(screen_has("Acorn BBC Model B - sideways ROM"));
    CHECK(ticked("<sideways RAM>") && !ticked("<empty>"));
    CHECK(has_row("BASIC 2.00", "BASIC2.ROM  16K"));
    CHECK(has_row("DFS 2.26", "DFS226.ROM  16K"));
    CHECK(!screen_has("View 2.26") && !screen_has("Plus 3"));
    CHECK(!screen_has("MOS 3.20") && !screen_has("Teletext"));
    press('b', 1);
    CHECK(selected("BASIC 2.00"));
    CHECK(press(BBC_MENU_KEY_ENTER, 1) == BBC_MENU_NONE);
    CHECK(selected("Slot 15") && has_row("Slot 15", "BASIC 2.00  BASIC2.ROM"));
    CHECK(has_row("Slot 14", "(system ROM)"));
    CHECK(has_row("Slot 8", "(empty)"));
    go("Slot 14");
    press(BBC_MENU_KEY_DELETE, 1);
    m = &bbc_menu_config(&menu)->model[BBC_MODEL_MASTER128];
    CHECK(m->slot[15].kind == BBC_SLOT_ROM &&
          strcmp(m->slot[15].path, "roms/BBC Shared/BASIC2.ROM") == 0);
    CHECK(m->slot[14].kind == BBC_SLOT_EMPTY);
    /* Another ROM for the same slot, then back to RAM, then empty. */
    go("Slot 15");
    press(BBC_MENU_KEY_ENTER, 1);
    CHECK(ticked("BASIC 2.00"));
    press('d', 1);
    press(BBC_MENU_KEY_ENTER, 1);
    CHECK(has_row("Slot 15", "DFS 2.26  DFS226.ROM"));
    CHECK(strcmp(m->slot[15].path, "roms/BBC Shared/DFS226.ROM") == 0);
    press(BBC_MENU_KEY_ENTER, 1);
    go("<sideways RAM>");
    press(BBC_MENU_KEY_ENTER, 1);
    CHECK(m->slot[15].kind == BBC_SLOT_RAM && has_row("Slot 15", "sideways RAM"));
    press(BBC_MENU_KEY_ENTER, 1);
    press(BBC_MENU_KEY_HOME, 1);
    press(BBC_MENU_KEY_ENTER, 1);
    CHECK(m->slot[15].kind == BBC_SLOT_EMPTY && m->slot[15].path[0] == '\0');
    CHECK(selected("Slot 15"));
    press(BBC_MENU_KEY_BACK, 1);
    CHECK(selected("Sideways ROMs/RAM"));
    press(BBC_MENU_KEY_BACK, 1);
    CHECK(selected("Memory and ROMs"));

    choose("Reset");
    CHECK(press(BBC_MENU_KEY_ENTER, 1) == BBC_MENU_APPLY);
    CHECK(bbc_menu_config(&menu)->machine == BBC_MODEL_MASTER128);
    CHECK(screen_has("BBC Master 128 - reset"));
    CHECK(!screen_has("changes waiting"));

    /* Opening again starts from what is running. */
    {
        bbc_config_t running = *bbc_menu_config(&menu);

        running.machine = BBC_MODEL_B;
        bbc_menu_open(&menu, &running);
        CHECK(selected("Resume") && has_row("Machine", "BBC Model B"));
    }
}

static void test_rom_pickers(void)
{
    const bbc_config_model_t *m;

    open_menu();
    choose("Memory and ROMs");
    /* Only the operating system of a Model B is offered, ticked as in use;
     * the Master's and the Electron's are the same size but not for it. */
    CHECK(selected("System ROM") && has_row("System ROM", "OS12.ROM"));
    press(BBC_MENU_KEY_ENTER, 1);
    CHECK(screen_has("Acorn BBC Model B - system ROM"));
    CHECK(has_row("OS 1.20", "OS12.ROM  16K"));
    CHECK(!screen_has("MOS 3.20") && !screen_has("Electron OS"));
    CHECK(!screen_has("DFS") && !screen_has("Teletext"));
    CHECK(!screen_has("<browse card...>") && !screen_has("Unknown ROMs"));
    CHECK(ticked("OS 1.20"));
    press(BBC_MENU_KEY_ENTER, 1);
    m = &bbc_menu_config(&menu)->model[BBC_MODEL_B];
    CHECK(strcmp(m->system_rom, "roms/BBC B/OS12.ROM") == 0);
    CHECK(menu.depth == 1 && selected("System ROM"));

    /* The character ROM list holds the font only. */
    go("Character ROM");
    press(BBC_MENU_KEY_ENTER, 1);
    CHECK(screen_has("character ROM") && has_row("Teletext font", "SAA5050.ROM"));
    CHECK(!screen_has("<browse card...>"));
    CHECK(!screen_has("OS 1.20") && !screen_has("DFS"));
    press(BBC_MENU_KEY_BACK, 1);
    CHECK(selected("Character ROM"));
}

static void test_mmb(void)
{
    const bbc_config_t *c;

    open_menu();
    choose("Storage");
    choose("MMC card");
    CHECK(go("Attach MMB container") && has_row("Attach MMB", "(none)"));
    CHECK(press(BBC_MENU_KEY_ENTER, 1) == BBC_MENU_NONE);
    /* Only .MMB files, in any case, and folders are listed. */
    CHECK(screen_has("BEEB.MMB") && !screen_has("game.ssd") &&
          !screen_has("OS12.ROM") && screen_has("discs"));
    press('b', 1);
    CHECK(selected("BEEB.MMB"));
    CHECK(press(BBC_MENU_KEY_ENTER, 1) == BBC_MENU_NONE);
    c = bbc_menu_config(&menu);
    CHECK(strcmp(c->mmb.path, "BEEB.MMB") == 0);
    CHECK(selected("Attach MMB container") &&
          has_row("Attach MMB container", "BEEB.MMB"));
    press(BBC_MENU_KEY_BACK, 2);
    CHECK(has_row("Reset", "(changes waiting)"));
    choose("Storage");
    choose("MMC card");
    CHECK(go("Write protect"));
    CHECK(press(BBC_MENU_KEY_ENTER, 1) == BBC_MENU_NONE);
    CHECK(c->mmb.write_protect == 1 &&
          cursor_mark() == BBC_GLYPH_TICK);
    /* Applying makes the card part of the running configuration. */
    press(BBC_MENU_KEY_BACK, 2);
    choose("Reset");
    CHECK(press(BBC_MENU_KEY_ENTER, 1) == BBC_MENU_APPLY);
    CHECK(strcmp(menu.running.mmb.path, "BEEB.MMB") == 0);
    CHECK(!screen_has("changes waiting"));
    press(BBC_MENU_KEY_BACK, 1);
    choose("Storage");
    choose("MMC card");
    go("Attach MMB container");
    CHECK(press(BBC_MENU_KEY_DELETE, 1) == BBC_MENU_NONE);
    CHECK(c->mmb.path[0] == '\0');
    press(BBC_MENU_KEY_BACK, 2);
    CHECK(has_row("Reset", "(changes waiting)"));
    choose("Storage");
    choose("MMC card");
    CHECK(go("Detach"));
}

static void test_mmb_fault(void)
{
    bbc_config_mmb_t card;

    open_menu();
    choose("Storage");
    choose("MMC card");
    memset(&card, 0, sizeof(card));
    snprintf(card.path, sizeof(card.path), "%s", "discs/BEEB.MMB");
    bbc_menu_set_mmb(&menu, &card);
    bbc_menu_set_mmb_fault(&menu, "NOT SAVED");
    CHECK(has_row("Attach MMB container", "BEEB.MMB  (NOT SAVED)"));
    bbc_menu_set_mmb_fault(&menu, "");
    CHECK(has_row("Attach MMB container", "BEEB.MMB") &&
          !screen_has("NOT SAVED"));
}

static void test_message_box(void)
{
    open_menu();
    bbc_menu_set_status(&menu, "Could not save the settings");
    CHECK(screen_has("Could not save the") && screen_has("settings"));
    CHECK(screen_has("[ OK ]"));
    /* The box is framed and drawn light on dark, over the page. */
    for (int row = 0; row < BBC_MENU_ROWS; row++) {
        if (strstr(menu.text[row], "[ OK ]") != NULL) {
            const char *at = strstr(menu.text[row], "[ OK ]");
            CHECK(menu.cell[row][at - menu.text[row]] == BBC_MENU_CELL_SELECTED);
            CHECK(menu.cell[row][at - menu.text[row] - 3] == BBC_MENU_CELL_TITLE);
        }
        CHECK(strchr(menu.text[row], BBC_GLYPH_TL) == NULL ||
              strchr(menu.text[row], BBC_GLYPH_TR) != NULL);
    }
    CHECK(screen_has("Resume"));
    /* Esc closes the box, not the menu; then the keys work again. */
    CHECK(press(BBC_MENU_KEY_ESC, 1) == BBC_MENU_NONE);
    CHECK(!screen_has("[ OK ]") && screen_has("Resume"));
    CHECK(press(BBC_MENU_KEY_ESC, 1) == BBC_MENU_RESUME);
    /* A long message wraps inside the box. */
    bbc_menu_set_status(&menu, "Cannot read the SD card: it was removed");
    CHECK(screen_has("Cannot read the SD card:") && screen_has("it was removed"));
    CHECK(press(BBC_MENU_KEY_ENTER, 1) == BBC_MENU_NONE);
    CHECK(!screen_has("it was removed"));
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

/* The AMX mouse toggles on the BBC machines and is not offered on the
 * Electron. */
static void test_amx_row(void)
{
    const bbc_config_model_t *m;

    open_menu();
    choose("Expansions");
    m = &menu.edit.model[BBC_MODEL_B];
    CHECK(has_row("AMX mouse on the user port", ""));
    CHECK(!ticked("AMX mouse on the user port"));
    choose("AMX mouse on the user port");
    CHECK(m->amx_mouse == 1 && ticked("AMX mouse on the user port"));
    choose("AMX mouse on the user port");
    CHECK(m->amx_mouse == 0);
    open_menu();
    pick_master();
    choose("Expansions");
    choose("AMX mouse on the user port");
    CHECK(menu.edit.model[BBC_MODEL_MASTER128].amx_mouse == 1);
    open_menu();
    choose("Machine");
    go("Acorn Electron");
    press(BBC_MENU_KEY_ENTER, 1);
    press(BBC_MENU_KEY_BACK, 1);
    choose("Expansions");
    CHECK(!has_row("AMX mouse on the user port", ""));

    /* A board too slow for the sliced field does not offer it. */
    open_menu();
    {
        bbc_host_t host;

        bbc_host_make(&host, BBC_HOST_ZERO2W, 0);
        bbc_menu_set_host(&menu, &host);
    }
    choose("Expansions");
    CHECK(has_row("AMX mouse", "(board too slow)"));
    CHECK(!ticked("AMX mouse"));
}

static void test_electron_expansions(void)
{
    const bbc_config_model_t *m;

    open_menu();
    choose("Machine");
    go("Acorn Electron");
    press(BBC_MENU_KEY_ENTER, 1);
    press(BBC_MENU_KEY_BACK, 1);
    CHECK(has_row("Expansions", "") && !has_row("Expansions", "Electron only"));
    choose("Expansions");
    m = &menu.edit.model[BBC_MODEL_ELECTRON];
    CHECK(selected("Electron Plus 1") && !ticked("Electron Plus 1"));
    /* The AP5 plugs into a cartridge slot, which the Plus 1 provides. */
    CHECK(has_row("Electron AP5", "(needs a cartridge slot)"));
    press(BBC_MENU_KEY_ENTER, 1);
    CHECK(ticked("Electron Plus 1") && m->expansions == ELK_EXP_PLUS1);
    CHECK(!has_row("Electron AP5", "(needs a cartridge slot)"));
    go("Electron AP5");
    press(BBC_MENU_KEY_ENTER, 1);
    CHECK(m->expansions == (ELK_EXP_PLUS1 | ELK_EXP_AP5));
    /* The Plus 1 stays while the AP5 sits in its slot. */
    CHECK(has_row("Electron Plus 1", "(remove the AP5 first)"));
    press(BBC_MENU_KEY_ENTER, 1);
    CHECK(m->expansions == ELK_EXP_PLUS1);
    /* The bus page is closed until the AP5 is fitted. */
    CHECK(has_row("1 MHz bus", "(needs the AP5)"));
    go("Electron AP5");
    press(BBC_MENU_KEY_ENTER, 1);
    choose("1 MHz bus");
    choose("AP5 passes the narrow window");
    CHECK(m->ap5_narrow == 1);
    choose("2 MB");
    CHECK(m->jim_ram_mb == 2u);
    press(BBC_MENU_KEY_BACK, 1);
    /* The AP5 stays while a device on it is fitted. */
    CHECK(has_row("Electron AP5", "(remove the JIM RAM first)"));
    go("Electron AP5");
    press(BBC_MENU_KEY_ENTER, 1);
    CHECK(m->expansions == (ELK_EXP_PLUS1 | ELK_EXP_AP5));
    choose("1 MHz bus");
    CHECK(go_nth("None", 1));
    press(BBC_MENU_KEY_ENTER, 1);
    CHECK(m->jim_ram_mb == 0u);
    press(BBC_MENU_KEY_BACK, 1);
    go("Electron AP5");
    press(BBC_MENU_KEY_ENTER, 1);
    CHECK(m->expansions == ELK_EXP_PLUS1);
    /* The turbo boards are radios under a heading, on their own page. */
    CHECK(!screen_has("Turbo board") && !screen_has("Unrestricted"));
    press(BBC_MENU_KEY_BACK, 1);
    choose("Internal upgrades");
    CHECK(screen_has("Turbo board") && ticked("None"));
    choose("Slogger RAM board, 64K");
    CHECK(ticked("Slogger RAM board, 64K") && !ticked("None"));
    CHECK(m->board == ELK_BOARD_MRB && m->mrb_mode == 2);
    choose("OSTC, switch on");
    CHECK(m->board == ELK_BOARD_OSTC && m->ostc_switch == 1);
    CHECK(!ticked("Slogger RAM board, 64K"));
    choose("Unrestricted 2 MHz");
    CHECK(has_row("Unrestricted", "(not real hardware)") && ticked("Unrestricted"));
    CHECK(m->unrestricted == 1);
    /* Nothing from the edge connector is on it. */
    CHECK(!screen_has("Plus 1") && !screen_has("ElkSD"));
    press(BBC_MENU_KEY_BACK, 1);
    choose("Expansions");
    /* A heading is skipped by the cursor. */
    go("First Byte joystick");
    CHECK(selected("First Byte joystick"));
    press(BBC_MENU_KEY_ENTER, 1);
    CHECK(ticked("First Byte joystick") &&
          (m->expansions & ELK_EXP_FIRSTBYTE) != 0u);
    /* The Ramtop cards plug straight into the edge: not with the Plus 1 or
     * the First Byte interface. */
    CHECK(has_row("Ramtop ElkSD64",
                  "(uses the expansion edge: remove the Plus 1)"));
    go("Electron Plus 1");
    press(BBC_MENU_KEY_ENTER, 1);
    CHECK(!ticked("Electron Plus 1"));
    CHECK(has_row("Ramtop ElkSD64",
                  "(uses the expansion edge: remove the First Byte)"));
    choose("First Byte joystick");
    CHECK(!ticked("First Byte joystick"));
    choose("Ramtop ElkSD64");
    CHECK(ticked("Ramtop ElkSD64") && strcmp(m->fitted[0].id, "elksd64") == 0);
    /* The Plus 1 cannot be put back while it is there. */
    CHECK(has_row("Electron Plus 1",
                  "(uses the expansion edge: remove the ElkSD64)"));
    choose("Electron Plus 1");
    CHECK(!ticked("Electron Plus 1") && (m->expansions & ELK_EXP_PLUS1) == 0u);
    /* The other SD card is refused, not swapped in. */
    CHECK(has_row("Ramtop ElkSD128",
                  "(uses the expansion edge: remove the ElkSD64)"));
    choose("Ramtop ElkSD128");
    CHECK(ticked("Ramtop ElkSD64") && !ticked("Ramtop ElkSD128") &&
          strcmp(m->fitted[0].id, "elksd64") == 0 &&
          m->fitted[1].id[0] == '\0');
    choose("Ramtop ElkSD64");
    CHECK(!ticked("Ramtop ElkSD64") && m->fitted[0].id[0] == '\0');
    /* The ElkSD128 answers the joystick port the First Byte interface uses. */
    choose("First Byte joystick");
    CHECK(has_row("Ramtop ElkSD128",
                  "(uses the expansion edge: remove the First Byte)"));
    choose("First Byte joystick");
    CHECK(!ticked("First Byte joystick"));
    choose("Ramtop ElkSD128");
    CHECK(ticked("Ramtop ElkSD128") &&
          strcmp(m->fitted[0].id, "elksd128") == 0 &&
          m->fitted[1].id[0] == '\0');
    CHECK(has_row("First Byte joystick",
                  "(uses the expansion edge: remove the ElkSD128)") &&
          !ticked("First Byte joystick"));
}

static void test_electron_slots(void)
{
    const bbc_config_model_t *m;

    open_menu();
    choose("Machine");
    go("Acorn Electron");
    press(BBC_MENU_KEY_ENTER, 1);
    press(BBC_MENU_KEY_BACK, 1);
    choose("Memory and ROMs");
    /* The Electron has no character ROM. */
    CHECK(!screen_has("Character ROM"));
    choose("Sideways ROMs/RAM");
    m = &menu.edit.model[BBC_MODEL_ELECTRON];
    CHECK(has_row("Slot 12", "Plus 1"));
    CHECK(has_row("Slot 10", "BASIC") && has_row("Slot 8", "keyboard and ULA"));
    /* Slots 8 and 9 take nothing. */
    go("Slot 9");
    CHECK(menu.cell[menu.cursor - menu.top + 2][3] == BBC_MENU_CELL_SELECTED_DIM);
    press(BBC_MENU_KEY_ENTER, 1);
    CHECK(menu.depth == 2);
    press('r', 1);
    CHECK(m->slot[9].kind == BBC_SLOT_EMPTY);
    /* Slots 10 and 11 take a ROM, not RAM. */
    go("Slot 10");
    press('r', 1);
    CHECK(m->slot[10].kind == BBC_SLOT_EMPTY);
    press(BBC_MENU_KEY_ENTER, 1);
    CHECK(screen_has("<empty>") && !screen_has("<sideways RAM>"));
    CHECK(screen_has("View 2.26"));
    press(BBC_MENU_KEY_BACK, 1);
    /* Other slots take either. */
    go("Slot 13");
    press('r', 1);
    CHECK(m->slot[13].kind == BBC_SLOT_RAM);
    press(BBC_MENU_KEY_ENTER, 1);
    CHECK(screen_has("<sideways RAM>"));
}

static void test_insert_rom(void)
{
    const bbc_config_model_t *m;

    open_menu();
    m = &menu.edit.model[BBC_MODEL_B];
    choose("Memory and ROMs");
    choose("Sideways ROMs/RAM");
    CHECK(selected("Insert a ROM"));
    press(BBC_MENU_KEY_ENTER, 1);
    /* The sideways ROMs found, and nothing else: not a list for a slot. */
    CHECK(screen_has("Acorn BBC Model B - insert a ROM"));
    CHECK(has_row("BASIC 2.00", "BASIC2.ROM") && has_row("DFS 2.26", "DFS226.ROM"));
    CHECK(!screen_has("View 2.26") && !screen_has("Plus 3"));
    CHECK(!screen_has("<empty>") && !screen_has("<browse") &&
          !screen_has("MOS 3.20"));
    /* Choosing one asks which slot; the rows say what they would replace. */
    go("DFS 2.26");
    press(BBC_MENU_KEY_ENTER, 1);
    CHECK(screen_has("insert into which slot"));
    CHECK(has_row("Slot 15", "BASIC 2.00  BASIC2.ROM (replace)"));
    CHECK(has_row("Slot 4", "empty") && !has_row("Slot 4", "replace"));
    CHECK(menu.slot_count == BBC_MACHINE_SLOT_COUNT);
    /* Back cancels without changing a slot. */
    press(BBC_MENU_KEY_BACK, 1);
    CHECK(screen_has("insert a ROM") && m->slot[4].kind == BBC_SLOT_EMPTY);
    press(BBC_MENU_KEY_ENTER, 1);
    CHECK(go("Slot 4"));
    CHECK(press(BBC_MENU_KEY_ENTER, 1) == BBC_MENU_NONE);
    /* It lands in the slot, and the slot page shows it. */
    CHECK(m->slot[4].kind == BBC_SLOT_ROM &&
          strcmp(m->slot[4].path, "roms/BBC Shared/DFS226.ROM") == 0);
    CHECK(screen_has("sideways ROMs and RAM") && menu.depth == 2);
    CHECK(selected("Slot 4") && has_row("Slot 4", "DFS 2.26  DFS226.ROM"));
    /* A slot with a ROM or RAM is replaced. */
    go("Insert a ROM");
    press(BBC_MENU_KEY_ENTER, 1);
    go("BASIC 2.00");
    press(BBC_MENU_KEY_ENTER, 1);
    CHECK(has_row("Slot 4", "DFS 2.26  DFS226.ROM (replace)"));
    go("Slot 4");
    press(BBC_MENU_KEY_ENTER, 1);
    CHECK(strcmp(m->slot[4].path, "roms/BBC Shared/BASIC2.ROM") == 0);
    CHECK(has_row("Slot 4", "BASIC 2.00  BASIC2.ROM"));

    /* On the Electron slots 8 and 9 are not offered. */
    open_menu();
    choose("Machine");
    go("Acorn Electron");
    press(BBC_MENU_KEY_ENTER, 1);
    press(BBC_MENU_KEY_BACK, 1);
    choose("Memory and ROMs");
    choose("Sideways ROMs/RAM");
    press(BBC_MENU_KEY_ENTER, 1);
    press(BBC_MENU_KEY_ENTER, 1);
    /* Nor are 0 to 3, which only a cartridge provides. */
    CHECK(menu.slot_count == BBC_MACHINE_SLOT_COUNT - 6);
    CHECK(!screen_has("Slot 9") && !screen_has("Slot 8") &&
          !screen_has("Slot 3"));
    CHECK(has_row("Slot 12", "Plus 1") && has_row("Slot 10", "BASIC"));
}

/* ROMs are offered only for the machines they work on. */
/* The B+'s BASIC lives in its 32 KB system ROM, and a 32 KB image needs a
 * pair of slots. */
static void test_slot_image_rules(void)
{
    bbc_romscan_entry_t *os = NULL;
    bbc_romscan_entry_t *dfs = NULL;

    open_menu();
    choose("Memory and ROMs");
    press(BBC_MENU_KEY_BACK, 1);
    for (int i = 0; menu.scan != NULL && i < menu.scan->count; i++) {
        bbc_romscan_entry_t *e = &menu.scan->entry[i];

        if (strstr(e->path, "OS12.ROM") != NULL) {
            os = e;
        } else if (strstr(e->path, "DFS226.ROM") != NULL) {
            dfs = e;
        }
    }
    CHECK(os != NULL && dfs != NULL);
    if (os == NULL || dfs == NULL) {
        return;
    }
    menu.edit.machine = BBC_MODEL_BPLUS;
    strcpy(menu.edit.model[BBC_MODEL_BPLUS].system_rom, os->path);
    os->info.size = 0x8000u;
    choose("Memory and ROMs");
    choose("Sideways ROMs/RAM");
    CHECK(has_row("Slot 15", "(BASIC is in the system ROM)"));
    go("Insert a ROM");
    press(BBC_MENU_KEY_ENTER, 1);
    go("DFS 2.26");
    press(BBC_MENU_KEY_ENTER, 1);
    CHECK(has_row("Slot 15", "in the system ROM"));

    /* A 32 KB cartridge image goes only in the lower slot of a pair. */
    open_menu();
    choose("Memory and ROMs");
    choose("Sideways ROMs/RAM");
    go("Insert a ROM");
    press(BBC_MENU_KEY_ENTER, 1);
    go("DFS 2.26");
    press(BBC_MENU_KEY_ENTER, 1);
    CHECK(menu.insert_rom >= 0);
    menu.scan->entry[menu.insert_rom].info.kind = BBC_ROMSCAN_CARTRIDGE32;
    CHECK(has_row("Slot 5", "lower slot of a pair"));
    CHECK(has_row("Slot 4", "empty"));
    /* A ROM with no title shows its file name. */
    CHECK(has_row("Slot 14", "DNFS.ROM (replace)"));
}

static void test_compatibility(void)
{
    const bbc_config_model_t *m;

    open_menu();
    m = &menu.edit.model[BBC_MODEL_B];
    choose("Memory and ROMs");
    choose("Sideways ROMs/RAM");
    press(BBC_MENU_KEY_ENTER, 1);
    /* A Model B is offered the shared ROMs, not the Electron's. */
    CHECK(has_row("BASIC 2.00", "BASIC2.ROM") && has_row("DFS 2.26", "DFS226.ROM"));
    CHECK(!screen_has("View 2.26") && !screen_has("Plus 3"));
    {
        const char *note = bbc_menu_take_log(&menu);

        CHECK(note != NULL && strstr(note, "Model B: 2 offered") != NULL &&
              strstr(note, "[DFS226.ROM]") != NULL &&
              strstr(note, "VIEW.ROM") == NULL &&
              strstr(note, "1 unknown") != NULL);
        CHECK(bbc_menu_take_log(&menu) == NULL);
    }
    /* A ROM in no known folder is listed below, greyed, and not loaded. */
    CHECK(go("Mystery"));
    CHECK(screen_has("Unknown ROMs") &&
          has_row("Mystery", "(not known)"));
    press(BBC_MENU_KEY_ENTER, 1);
    CHECK(screen_has("Not loaded"));
    press(BBC_MENU_KEY_ENTER, 1);
    CHECK(menu.depth == 3 && !screen_has("Not loaded"));
    press(BBC_MENU_KEY_BACK, 1);
    CHECK(m->slot[4].kind == BBC_SLOT_EMPTY);
    press(BBC_MENU_KEY_BACK, 1);
    press(BBC_MENU_KEY_BACK, 1);

    /* The Electron is offered its own ROMs and the shared one not at all. */
    choose("Machine");
    go("Acorn Electron");
    press(BBC_MENU_KEY_ENTER, 1);
    press(BBC_MENU_KEY_BACK, 1);
    choose("Memory and ROMs");
    choose("Sideways ROMs/RAM");
    press(BBC_MENU_KEY_ENTER, 1);
    CHECK(has_row("View 2.26", "VIEW.ROM") && has_row("Plus 3", "PLUS3.ROM"));
    CHECK(!screen_has("BASIC 2.00") && !screen_has("DFS 2.26"));
    press(BBC_MENU_KEY_BACK, 1);
    press(BBC_MENU_KEY_BACK, 1);
    /* Its system ROM list holds the Electron's operating system only. */
    go("System ROM");
    press(BBC_MENU_KEY_ENTER, 1);
    CHECK(has_row("Electron OS 1.00", "ELKOS.ROM") && !screen_has("OS 1.20") &&
          !screen_has("MOS 3.20"));
}

/* A ROM chosen for one machine is flagged on another, and Apply refuses it. */
/* Apply straight from the main menu reads only the configured ROMs: it
 * lists no folder, yet still refuses one that does not suit the machine. */
static void test_apply_without_scan(void)
{
    int before;

    open_menu();
    strcpy(menu.edit.model[BBC_MODEL_MASTER128].system_rom, "roms/BBC B/OS12.ROM");
    choose("Machine");
    go("BBC Master 128");
    press(BBC_MENU_KEY_ENTER, 1);
    press(BBC_MENU_KEY_BACK, 1);
    before = lists;
    choose("Reset");
    CHECK(press(BBC_MENU_KEY_ENTER, 1) == BBC_MENU_NONE);
    CHECK(screen_has("Not loaded") && screen_has("not for Master"));
    CHECK(lists == before);
    press(BBC_MENU_KEY_ENTER, 1);
    strcpy(menu.edit.model[BBC_MODEL_MASTER128].system_rom,
           "roms/BBC Master/MOS320.ROM");
    CHECK(press(BBC_MENU_KEY_ENTER, 1) == BBC_MENU_APPLY && lists == before);
}

static void test_incompatible_configured(void)
{
    open_menu();
    /* The Model B's ROM set shown for the Master: the Master's own ROM is
     * fine, but a Model B operating system set on it is not. */
    strcpy(menu.edit.model[BBC_MODEL_MASTER128].system_rom, "roms/BBC B/OS12.ROM");
    choose("Machine");
    go("BBC Master 128");
    press(BBC_MENU_KEY_ENTER, 1);
    press(BBC_MENU_KEY_BACK, 1);
    choose("Memory and ROMs");
    CHECK(has_row("System ROM", "OS12.ROM (not for Master 128)"));
    press(BBC_MENU_KEY_BACK, 1);
    choose("Reset");
    CHECK(press(BBC_MENU_KEY_ENTER, 1) == BBC_MENU_NONE);
    CHECK(screen_has("Not loaded") && screen_has("not for Master"));
    CHECK(strcmp(menu.running.model[BBC_MODEL_MASTER128].system_rom,
                 "roms/BBC B/OS12.ROM") != 0);
    press(BBC_MENU_KEY_ENTER, 1);
    CHECK(!screen_has("Not loaded"));
    /* A ROM nothing is known about is refused too, with that reason. */
    strcpy(menu.edit.model[BBC_MODEL_MASTER128].system_rom,
           "roms/misc/MYSTERY.ROM");
    press(BBC_MENU_KEY_ENTER, 1);
    CHECK(screen_has("Not loaded") && screen_has("MYSTERY.ROM is"));
    CHECK(screen_has("not a known ROM"));
    press(BBC_MENU_KEY_ENTER, 1);
    CHECK(!screen_has("Not loaded"));
}

static int busy_calls;
static int busy_done;
static char busy_first[BBC_MENU_COLS + 1];

static void note_busy(void *context, const char *text)
{
    (void)context;
    busy_done += text == NULL;
    if (text != NULL && busy_calls++ == 0)
    {
        snprintf(busy_first, sizeof(busy_first), "%s", text);
    }
}

static void test_cursor_on_choice(void)
{
    open_menu();
    choose("Machine");
    CHECK(selected("BBC Model B"));
    go("BBC Master 128");
    press(BBC_MENU_KEY_ENTER, 1);
    press(BBC_MENU_KEY_BACK, 1);
    /* The page opens on what is running, or chosen, not at the top. */
    choose("Machine");
    CHECK(selected("BBC Master 128"));
}

static void test_settings_management(void)
{
    bbc_config_t saved;

    open_menu();
    choose("Machine");
    go("BBC Master 128");
    press(BBC_MENU_KEY_ENTER, 1);
    press(BBC_MENU_KEY_BACK, 1);
    CHECK(has_row("Machine", "BBC Master 128"));
    choose("Settings management");
    CHECK(screen_has("Save settings") && screen_has("Load saved settings") &&
          screen_has("Restore defaults"));
    go("Restore defaults");
    menu.staged = 1;
    snprintf(menu.edit.net.hostname, sizeof(menu.edit.net.hostname), "kept");
    snprintf(menu.edit.net.password, sizeof(menu.edit.net.password), "secret");
    CHECK(press(BBC_MENU_KEY_ENTER, 1) == BBC_MENU_NONE);
    CHECK(screen_has("Enter again to confirm"));
    press(BBC_MENU_KEY_DOWN, 1);
    press(BBC_MENU_KEY_UP, 1);
    press(BBC_MENU_KEY_ENTER, 1);
    CHECK(screen_has("Enter again to confirm"));
    press(BBC_MENU_KEY_ENTER, 1);
    CHECK(strcmp(menu.edit.net.hostname, "kept") == 0 &&
          strcmp(menu.edit.net.password, "secret") == 0);
    CHECK(!menu.staged);
    press(BBC_MENU_KEY_ENTER, 1);
    press(BBC_MENU_KEY_BACK, 1);
    CHECK(has_row("Machine", "BBC Model B"));
    choose("Settings management");
    go("Load saved settings");
    CHECK(press(BBC_MENU_KEY_ENTER, 1) == BBC_MENU_LOAD);
    bbc_config_defaults(&saved);
    saved.machine = BBC_MODEL_BPLUS;
    bbc_menu_replace_edit(&menu, &saved);
    press(BBC_MENU_KEY_ENTER, 1);
    press(BBC_MENU_KEY_BACK, 1);
    CHECK(has_row("Machine", "BBC B+ 64K"));
}

/* A change made from outside the menu and not applied is still there when
 * the menu is closed and opened again, so Save writes it, until Apply ends it. */
static void test_staged_change(void)
{
    bbc_config_t staged;
    bbc_config_t running;
    char text[8192];

    open_menu();
    running = menu.running;
    staged = *bbc_menu_config(&menu);
    staged.model[BBC_MODEL_ELECTRON].expansions |= ELK_EXP_PLUS1;
    bbc_menu_stage(&menu, &staged);
    bbc_menu_open(&menu, &running);
    CHECK(bbc_config_format(bbc_menu_config(&menu), text, sizeof(text)) > 0);
    CHECK(strstr(text, "plus1 = on") != NULL);

    bbc_menu_unstage(&menu);
    bbc_menu_open(&menu, &running);
    CHECK(bbc_config_format(bbc_menu_config(&menu), text, sizeof(text)) > 0);
    CHECK(strstr(text, "plus1 = on") == NULL);

    /* Load and Defaults replace the edit, so nothing stays staged. */
    bbc_menu_stage(&menu, &staged);
    bbc_menu_replace_edit(&menu, &running);
    bbc_menu_open(&menu, &running);
    CHECK(bbc_config_format(bbc_menu_config(&menu), text, sizeof(text)) > 0);
    CHECK(strstr(text, "plus1 = on") == NULL);

    /* A staged copy that matches the running settings is dropped. */
    bbc_menu_stage(&menu, &running);
    bbc_menu_open(&menu, &running);
    CHECK(!menu.staged);
}

/* The control port's config set stages through the menu, so Save writes it. */
static void test_staged_set(void)
{
    static bbc_config_t scratch;
    bbc_config_t running;
    bbc_menu_action_t action = BBC_MENU_NONE;
    char text[8192], why[96] = "";
    int drive = 0;

    open_menu();
    running = menu.running;
    CHECK(ctl_config_stage_set(&menu, &scratch, "electron.plus1", "on", &action,
                               &drive, why, sizeof why) == 0);
    bbc_menu_open(&menu, &running);
    CHECK(bbc_config_format(bbc_menu_config(&menu), text, sizeof(text)) > 0);
    CHECK(strstr(text, "plus1 = on") != NULL);

    CHECK(ctl_config_stage_set(&menu, &scratch, "no.such.key", "on", &action,
                               &drive, why, sizeof why) != 0);
    CHECK(menu.staged);
    bbc_menu_unstage(&menu);
    bbc_menu_open(&menu, &running);
    CHECK(bbc_config_format(bbc_menu_config(&menu), text, sizeof(text)) > 0);
    CHECK(strstr(text, "plus1 = on") == NULL);

    /* A path that names a protected file is cleared and staged. */
    scratch = running;
    strcpy(scratch.tape, "config/acorn.ini");
    bbc_menu_stage(&menu, &scratch);
    CHECK(ctl_config_stage_scrub(&menu, &scratch) == 1);
    CHECK(menu.staged && bbc_menu_config(&menu)->tape[0] == '\0');
    bbc_menu_unstage(&menu);
    CHECK(ctl_config_stage_scrub(&menu, &scratch) == 0 && !menu.staged);
}

static void test_expansion_rom(void)
{
    const bbc_config_model_t *m;

    open_menu();
    choose("Machine");
    go("Electron");
    press(BBC_MENU_KEY_ENTER, 1);
    press(BBC_MENU_KEY_BACK, 1);
    choose("Expansions");
    m = &menu.edit.model[BBC_MODEL_ELECTRON];
    CHECK(m->slot[13].kind == BBC_SLOT_EMPTY);
    go("Electron Plus 1");
    press(BBC_MENU_KEY_ENTER, 1);
    go("Electron Plus 3");
    press(BBC_MENU_KEY_ENTER, 1);
    /* The Plus 3's ROM is found on the card and put in its bank. */
    CHECK(m->slot[13].kind == BBC_SLOT_ROM &&
          strstr(m->slot[13].path, "PLUS3.ROM") != NULL);
    /* Switching the board off takes that ROM out again. */
    press(BBC_MENU_KEY_ENTER, 1);
    CHECK(m->slot[13].kind == BBC_SLOT_EMPTY);
    /* A board already on with its bank unset is fitted when applied. */
    press(BBC_MENU_KEY_BACK, 1);
    menu.edit.model[BBC_MODEL_ELECTRON].expansions |= ELK_EXP_PLUS3;
    choose("Reset");
    CHECK(press(BBC_MENU_KEY_ENTER, 1) == BBC_MENU_APPLY);
    CHECK(menu.running.model[BBC_MODEL_ELECTRON].slot[13].kind ==
          BBC_SLOT_ROM);
}

/* The DFS ROM row needs the Plus 3 and toggles the setting. */
static void test_plus3_dfs_row(void)
{
    bbc_config_model_t *m;

    open_menu();
    choose("Machine");
    go("Electron");
    press(BBC_MENU_KEY_ENTER, 1);
    press(BBC_MENU_KEY_BACK, 1);
    choose("Expansions");
    m = &menu.edit.model[BBC_MODEL_ELECTRON];
    m->expansions &= ~(unsigned)ELK_EXP_PLUS3;
    go("Plus 3 DFS ROM");
    press(BBC_MENU_KEY_ENTER, 1);
    CHECK(m->plus3_dfs == 0);
    m->expansions |= ELK_EXP_PLUS3;
    go("Plus 3 DFS ROM");
    press(BBC_MENU_KEY_ENTER, 1);
    CHECK(m->plus3_dfs == 1);
    press(BBC_MENU_KEY_ENTER, 1);
    CHECK(m->plus3_dfs == 0);

    /* Bank 0 in use: the row cannot be switched on. */
    m->slot[0].kind = BBC_SLOT_RAM;
    go("Plus 3 DFS ROM");
    press(BBC_MENU_KEY_ENTER, 1);
    CHECK(m->plus3_dfs == 0);
    m->slot[0].kind = BBC_SLOT_EMPTY;
}

static void test_busy(void)
{
    open_menu();
    bbc_menu_set_busy(&menu, note_busy, NULL);
    choose("Memory and ROMs");
    choose("Sideways ROMs/RAM");
    choose("Insert a ROM");
    CHECK(busy_calls >= 1);
    CHECK(strncmp(busy_first, "Looking for ROMs", 16) == 0);
    CHECK(strstr(busy_first, "Keys are ignored until it ends") != NULL);
    CHECK(strlen(busy_first) <= BBC_MENU_COLS);
    CHECK(busy_done == 1);
}

static void test_rom_index(void)
{
    char *text;
    size_t len = 0;
    const char *path = NULL;
    int first;

    /* With no index, the scan reads the ROMs and asks for one to be written. */
    open_menu();
    image_reads = 0;
    choose("Memory and ROMs");
    choose("Sideways ROMs/RAM");
    choose("Insert a ROM");
    first = image_reads;
    CHECK(first > 0);
    text = bbc_menu_take_index(&menu, &len, &path);
    CHECK(text != NULL && len > 20 && strcmp(path, "roms/INDEX.TXT") == 0);
    CHECK(strncmp(text, "ACORN ROM INDEX 2\n", 18) == 0);
    CHECK(bbc_menu_take_index(&menu, &len, &path) == NULL);
    /* With the index on the card, only what it does not hold is read, and
     * nothing is written. */
    index_file = text;
    index_size = len;
    open_menu();
    image_reads = 0;
    choose("Memory and ROMs");
    choose("Sideways ROMs/RAM");
    choose("Insert a ROM");
    CHECK(image_reads < first);
    CHECK(has_row("DFS 2.26", "DFS226.ROM"));
    CHECK(bbc_menu_take_index(&menu, &len, &path) == NULL);
    index_file = NULL;
    free(text);
}

/* Every page opened from the main page takes the same keys: Enter and Right
 * open it, Left, Backspace and Esc go back. */
static void test_joysticks(void)
{
    bbc_joy_live_t live;

    open_menu();
    choose("Joysticks");
    CHECK(screen_has("joysticks"));
    CHECK(go("Joystick 1") && has_row("Joystick 1", "Auto"));
    CHECK(press(BBC_MENU_KEY_ENTER, 1) == BBC_MENU_JOYSTICK);
    CHECK(has_row("Joystick 1", "Off"));
    CHECK(bbc_menu_config(&menu)->joy.port[0] == BBC_JOY_PORT_OFF);
    CHECK(menu.running.joy.port[0] == BBC_JOY_PORT_OFF);
    /* The sources cycle round to where they began. */
    press(BBC_MENU_KEY_ENTER, 6);
    CHECK(has_row("Joystick 1", "Off"));
    CHECK(go("Dead zone") && has_row("Dead zone", "15%"));
    CHECK(press(BBC_MENU_KEY_ENTER, 1) == BBC_MENU_JOYSTICK);
    CHECK(has_row("Dead zone", "20%"));
    press(BBC_MENU_KEY_ENTER, 6);
    CHECK(has_row("Dead zone", "0%"));
    CHECK(go("Invert Y of stick 2"));
    CHECK(press(BBC_MENU_KEY_ENTER, 1) == BBC_MENU_JOYSTICK);
    CHECK(bbc_menu_config(&menu)->joy.map.invert_y[1] == 1);
    CHECK(go("Fire 2 button") && bbc_menu_config(&menu)->joy.map.fire2 == BBC_PAD_B);
    press(BBC_MENU_KEY_ENTER, 1);
    CHECK(has_row("Fire 2 button", "x"));
    CHECK(go("Pad stick") && has_row("Pad stick", "Both"));
    CHECK(go("Key for up") && has_row("Key for up", "up"));
    press(BBC_MENU_KEY_ENTER, 1);
    CHECK(bbc_menu_config(&menu)->joy.keys.up != BBC_MENU_NONE);

    /* Key ghosting is off, and applies at once when switched on. */
    /* tools/qa/qemu_menu.py steps down to this row (JOY_GHOST_ROW). */
    CHECK(go("Key ghosting") && bbc_menu_cursor(&menu) == 17);
    CHECK(!ticked("Key ghosting"));
    CHECK(press(BBC_MENU_KEY_ENTER, 1) == BBC_MENU_KEY_GHOSTING);
    CHECK(ticked("Key ghosting") && bbc_menu_config(&menu)->key_ghosting == 1 &&
          menu.running.key_ghosting == 1);
    CHECK(press(BBC_MENU_KEY_ENTER, 1) == BBC_MENU_KEY_GHOSTING);
    CHECK(!ticked("Key ghosting") && menu.running.key_ghosting == 0);

    CHECK(has_row("Pad 1", "not plugged in"));
    memset(&live, 0, sizeof(live));
    live.pad[0].present = 1;
    live.pad[0].lx = 12800;
    live.pad[0].buttons = 1u << BBC_PAD_A;
    bbc_menu_set_joy(&menu, &live);
    CHECK(has_row("Pad 1", "L   50    0  R    0    0  A-----------"));

    CHECK(go("Keys on pad buttons"));
    press(BBC_MENU_KEY_ENTER, 1);
    CHECK(screen_has("pad buttons that press keys"));
    CHECK(go("start") && has_row("start", "none"));
    CHECK(press(BBC_MENU_KEY_ENTER, 1) == BBC_MENU_JOYSTICK);
    CHECK(bbc_menu_config(&menu)->joy.padkeys.count == 1 &&
          bbc_menu_config(&menu)->joy.padkeys.key[0].button == BBC_PAD_START);
    CHECK(press(BBC_MENU_KEY_BACK, 1) == BBC_MENU_NONE && menu.depth == 1);
}

static void test_every_page_keys(void)
{
    static const char *const k_pages[] = {
        "Machine", "Storage", "Memory and ROMs", "Reset",
        "Speed", "Display and remote", "Joysticks", "Settings management"};

    for (size_t i = 0; i < sizeof(k_pages) / sizeof(k_pages[0]); i++) {
        open_menu();
        CHECK(go(k_pages[i]));
        CHECK(press(BBC_MENU_KEY_ENTER, 1) == BBC_MENU_NONE && menu.depth == 1);
        CHECK(press(BBC_MENU_KEY_LEFT, 1) == BBC_MENU_NONE && menu.depth == 0);
        CHECK(selected(k_pages[i]));
        CHECK(press(BBC_MENU_KEY_RIGHT, 1) == BBC_MENU_NONE && menu.depth == 1);
        CHECK(press(BBC_MENU_KEY_BACK, 1) == BBC_MENU_NONE && menu.depth == 0);
        CHECK(selected(k_pages[i]));
        press(BBC_MENU_KEY_ENTER, 1);
        CHECK(press(BBC_MENU_KEY_ESC, 1) == BBC_MENU_NONE && menu.depth == 0);
        CHECK(press(BBC_MENU_KEY_ESC, 1) == BBC_MENU_RESUME);
        if (failures != 0) {
            fprintf(stderr, "page %s\n", k_pages[i]);
        }
    }
}

/* Every row is drawn in a known style, the title row is the title style, and
 * exactly one row is selected: the one under the cursor. */
static int page_styled(void)
{
    int selected_rows = 0;

    bbc_menu_render(&menu);
    if (menu.cell[0][0] != BBC_MENU_CELL_TITLE) {
        fprintf(stderr, "title style %d: %s\n", menu.cell[0][0], menu.text[0]);
        return 0;
    }
    for (int row = 1; row < BBC_MENU_ROWS; row++) {
        for (int col = 0; col < BBC_MENU_COLS; col++) {
            int c = menu.cell[row][col];

            if (c != BBC_MENU_CELL_TEXT && c != BBC_MENU_CELL_DIM &&
                c != BBC_MENU_CELL_ON && c != BBC_MENU_CELL_OFF &&
                c != BBC_MENU_CELL_SELECTED &&
                c != BBC_MENU_CELL_SELECTED_ON &&
                c != BBC_MENU_CELL_SELECTED_OFF &&
                c != BBC_MENU_CELL_SELECTED_DIM &&
                c != BBC_MENU_CELL_HEAD) {
                fprintf(stderr, "style %d at %d,%d in %s\n", c, row, col,
                        menu.text[0]);
                return 0;
            }
        }
        if ((menu.cell[row][0] & BBC_MENU_CELL_SELECTED) != 0) {
            selected_rows++;
            if (menu.text[row] != cursor_row()) {
                fprintf(stderr, "selected row %d is not the cursor row in %s\n",
                        row, menu.text[0]);
                return 0;
            }
        }
    }
    if (selected_rows != 1) {
        fprintf(stderr, "%d selected rows in %s\n", selected_rows,
                menu.text[0]);
    }
    return selected_rows == 1;
}

/* Put the cursor on a screen row of the current page. */
static int cursor_to(int row)
{
    press(BBC_MENU_KEY_HOME, 1);
    for (int step = 0; step < 80; step++) {
        if (cursor_row() == menu.text[row]) {
            return 1;
        }
        press(BBC_MENU_KEY_DOWN, 1);
    }
    return 0;
}

/* Controls that must be on one page only, and how often a walk met each. */
static const char *const k_once[] = {
    "Electron Plus 1", "Electron Plus 3", "Plus 3 DFS ROM", "Electron AP5", "First Byte joystick",
    "Ramtop ElkSD64", "Ramtop ElkSD128", "Music 5000", "BeebSID",
    "External connector", "Unrestricted 2 MHz", "Hard disc images",
    "Disc drives", "Tube coprocessor", "1 MHz bus", "Plus 1 cartridges",
    "Cartridges", "Turbo board", "Internal upgrades", "Storage", "MMC card",
    "Cassette tape"};
#define ONCE_COUNT ((int)(sizeof(k_once) / sizeof(k_once[0])))
static int once_seen[ONCE_COUNT];

/* Count the controls on this page: a toggle or a row that opens a page. */
static void note_controls(void)
{
    bbc_menu_render(&menu);
    for (int row = 1; row < BBC_MENU_ROWS; row++) {
        const char *t = menu.text[row];

        if (t[1] != BBC_GLYPH_TICK && t[1] != BBC_GLYPH_BOX &&
            strchr(t, BBC_GLYPH_ARROW) == NULL) {
            continue;
        }
        for (int i = 0; i < ONCE_COUNT; i++) {
            if (in_label(t, k_once[i])) {
                once_seen[i]++;
            }
        }
    }
}

#define WALK_MAX 96
#define WALK_DEPTH 4

static struct {
    int depth;
    int row[WALK_DEPTH];
} walked[WALK_MAX];
static int walked_count;

/* Visit every page that a row with an arrow opens, below the current one.
 * Enter goes in, Left and Backspace come back to the same row, and every
 * page is styled alike. path holds the screen rows taken to get here. */
static void walk_pages(int depth, const int *path)
{
    int rows[BBC_MENU_ROWS], count = 0;

    CHECK(page_styled());
    note_controls();
    if (walked_count < WALK_MAX) {
        walked[walked_count].depth = depth;
        memcpy(walked[walked_count].row, path, sizeof(int) * (size_t)depth);
        walked_count++;
    }
    if (depth >= WALK_DEPTH) {
        return;
    }
    bbc_menu_render(&menu);
    for (int row = 1; row < BBC_MENU_ROWS; row++) {
        if (strchr(menu.text[row], BBC_GLYPH_ARROW) != NULL &&
            menu.cell[row][BBC_MENU_COLS - 1] != BBC_MENU_CELL_DISABLED &&
            menu.cell[row][BBC_MENU_COLS - 1] != BBC_MENU_CELL_SELECTED_DIM) {
            rows[count++] = row;
        }
    }
    for (int i = 0; i < count; i++) {
        int next[WALK_DEPTH];

        memcpy(next, path, sizeof(int) * (size_t)depth);
        next[depth] = rows[i];
        if (!cursor_to(rows[i])) {
            continue;
        }
        press(BBC_MENU_KEY_ENTER, 1);
        if (menu.depth != depth + 1) {
            continue;
        }
        walk_pages(depth + 1, next);
        CHECK(press(BBC_MENU_KEY_BACK, 1) == BBC_MENU_NONE &&
              menu.depth == depth);
        CHECK(cursor_row() == menu.text[rows[i]]);
        press(BBC_MENU_KEY_RIGHT, 1);
        CHECK(menu.depth == depth + 1);
        CHECK(press(BBC_MENU_KEY_LEFT, 1) == BBC_MENU_NONE &&
              menu.depth == depth);
        CHECK(cursor_row() == menu.text[rows[i]]);
    }
}

/* Every page reached by arrows, on each machine, is styled alike and takes
 * the same keys, and Esc goes back from each of them. */
static void test_every_page_walk(void)
{
    static const char *const k_machines[] = {"BBC Model B", "Electron",
                                             "BBC Master 128"};

    for (size_t m = 0; m < sizeof(k_machines) / sizeof(k_machines[0]); m++) {
        int start[1] = {0};

        open_menu();
        choose("Machine");
        go(k_machines[m]);
        press(BBC_MENU_KEY_ENTER, 1);
        press(BBC_MENU_KEY_BACK, 1);
        walked_count = 0;
        memset(once_seen, 0, sizeof(once_seen));
        walk_pages(0, start);
        CHECK(walked_count >= 10);
        for (int i = 0; i < ONCE_COUNT; i++) {
            if (once_seen[i] > 1) {
                fprintf(stderr, "%s: %s on %d pages\n", k_machines[m],
                        k_once[i], once_seen[i]);
            }
            CHECK(once_seen[i] <= 1);
        }
        CHECK(once_seen[ONCE_COUNT - 1] == 1);
        for (int i = 0; i < walked_count; i++) {
            int ok = 1;

            press(BBC_MENU_KEY_HOME, 1);
            while (menu.depth > 0) {
                press(BBC_MENU_KEY_BACK, 1);
            }
            for (int d = 0; d < walked[i].depth && ok; d++) {
                ok = cursor_to(walked[i].row[d]);
                press(BBC_MENU_KEY_ENTER, 1);
            }
            CHECK(ok && menu.depth == walked[i].depth);
            /* Escape goes up a level at a time, then closes or asks. */
            for (int d = walked[i].depth; d > 0; d--) {
                CHECK(press(BBC_MENU_KEY_ESC, 1) == BBC_MENU_NONE &&
                      menu.depth == d - 1);
            }
            CHECK(press(BBC_MENU_KEY_ESC, 1) ==
                  (menu.page != 0 ? BBC_MENU_NONE : BBC_MENU_RESUME));
            open_menu();
            choose("Machine");
            go(k_machines[m]);
            press(BBC_MENU_KEY_ENTER, 1);
            press(BBC_MENU_KEY_BACK, 1);
        }
    }
}

static void test_navigation(void)
{
    open_menu();
    /* Letters jump to the next row that starts with one. */
    press('r', 1);
    CHECK(selected("Reset"));
    press('r', 1);
    CHECK(selected("Resume"));
    press('r', 1);
    CHECK(selected("Reset"));
    press('m', 1);
    CHECK(selected("Machine"));
    press('m', 1);
    CHECK(selected("Memory and ROMs"));
    /* Esc and Back go up one page, and close the menu from the main one. */
    press(BBC_MENU_KEY_ENTER, 1);
    CHECK(screen_has("BBC Model B - memory and ROMs") && menu.depth == 1);
    press(BBC_MENU_KEY_ENTER, 1);
    CHECK(menu.depth == 2 && screen_has("system ROM"));
    CHECK(press(BBC_MENU_KEY_ESC, 1) == BBC_MENU_NONE && menu.depth == 1);
    CHECK(press(BBC_MENU_KEY_BACK, 1) == BBC_MENU_NONE && menu.depth == 0);
    press(BBC_MENU_KEY_ENTER, 1);
    CHECK(press(BBC_MENU_KEY_LEFT, 1) == BBC_MENU_NONE && menu.depth == 0);
    CHECK(selected("Memory and ROMs"));
    CHECK(press(BBC_MENU_KEY_BACK, 1) == BBC_MENU_RESUME);
    /* Right enters a submenu as Enter does. */
    press(BBC_MENU_KEY_RIGHT, 1);
    CHECK(menu.depth == 1);
    press(BBC_MENU_KEY_BACK, 1);
    /* A row that opens a page shows an arrow. */
    bbc_menu_render(&menu);
    CHECK(menu.text[menu.cursor + 2][24] == BBC_GLYPH_ARROW);
    CHECK(menu.cell[0][0] == BBC_MENU_CELL_TITLE &&
          menu.cell[menu.cursor + 2][BBC_MENU_COLS - 1] ==
              BBC_MENU_CELL_SELECTED);
}

typedef struct
{
    int count;
    char first[96];
    char cursor[96];
} described_t;

static void describe_row(void *context, int index, const char *flags,
                         const char *label, const char *value)
{
    described_t *d = context;

    if (d->count++ == 0)
    {
        snprintf(d->first, sizeof d->first, "%d %s %s %s", index, flags, label,
                 value);
    }
    if (strchr(flags, 's') != NULL)
    {
        snprintf(d->cursor, sizeof d->cursor, "%d %s %s %s", index, flags,
                 label, value);
    }
}

static void test_describe(void)
{
    described_t d;

    open_menu();
    memset(&d, 0, sizeof d);
    bbc_menu_describe(&menu, 0, 100, describe_row, &d);
    CHECK(d.count > 3 && d.count == bbc_menu_row_count(&menu));
    CHECK(strstr(d.cursor, "s") != NULL &&
          bbc_menu_cursor(&menu) == atoi(d.cursor));
    CHECK(strcmp(bbc_menu_title(&menu), "main menu") == 0);
    memset(&d, 0, sizeof d);
    bbc_menu_describe(&menu, 1, 2, describe_row, &d);
    CHECK(d.count == 2 && d.first[0] == '1');
    memset(&d, 0, sizeof d);
    bbc_menu_describe(&menu, 500, 2, describe_row, &d);
    CHECK(d.count == 0);

    CHECK(bbc_menu_key_named("up") == BBC_MENU_KEY_UP);
    CHECK(bbc_menu_key_named("ENTER") == BBC_MENU_KEY_ENTER);
    CHECK(bbc_menu_key_named("pgdn") == BBC_MENU_KEY_PAGE_DOWN);
    CHECK(bbc_menu_key_named("space") == ' ');
    CHECK(bbc_menu_key_named("r") == 'r');
    CHECK(bbc_menu_key_named("") == 0);
    CHECK(bbc_menu_key_named("upx") == 0);
    CHECK(bbc_menu_key_named("up ") == 0);
    CHECK(bbc_menu_key_named("rr") == 0);
    CHECK(bbc_menu_key_named("enterx") == 0);
}

static void test_main_ram(void)
{
    open_menu();
    choose("Memory and ROMs");
    choose("Main RAM");
    CHECK(screen_has("Acorn BBC Model B - main RAM"));
    CHECK(!ticked("16K") && ticked("32K"));
    go("16K");
    press(BBC_MENU_KEY_ENTER, 1);
    CHECK(ticked("16K") && !ticked("32K"));
    go("32K");
    press(BBC_MENU_KEY_ENTER, 1);
    CHECK(!ticked("16K") && ticked("32K"));
    press(BBC_MENU_KEY_BACK, 1);
    CHECK(has_row("Sideways ROMs/RAM", "0 x 16K"));
    CHECK(!screen_has("Turbo board"));
    choose("Sideways ROMs/RAM");
    CHECK(screen_has("sideways ROMs and RAM"));
    press(BBC_MENU_KEY_BACK, 1);

    /* The Master: 128K, and its four built-in sideways RAM slots. */
    open_menu();
    choose("Machine");
    go("BBC Master 128");
    press(BBC_MENU_KEY_ENTER, 1);
    press(BBC_MENU_KEY_BACK, 1);
    choose("Memory and ROMs");
    /* One size, so no page to choose it on. */
    CHECK(!screen_has("Main RAM"));
    CHECK(has_row("Sideways ROMs/RAM", "4 x 16K"));

    /* The B+ can be 64K or the B+128. */
    open_menu();
    choose("Machine");
    go("BBC B+ 64K");
    press(BBC_MENU_KEY_ENTER, 1);
    press(BBC_MENU_KEY_BACK, 1);
    choose("Memory and ROMs");
    choose("Main RAM");
    CHECK(ticked("64K") && !ticked("128K, B+128"));
    go("128K, B+128");
    press(BBC_MENU_KEY_ENTER, 1);
    CHECK(!ticked("64K") && ticked("128K, B+128"));

    /* The Electron: no size to choose and no character ROM; the turbo board
     * is an internal upgrade, with what it does. */
    open_menu();
    choose("Machine");
    go("Acorn Electron");
    press(BBC_MENU_KEY_ENTER, 1);
    press(BBC_MENU_KEY_BACK, 1);
    choose("Memory and ROMs");
    CHECK(!screen_has("Main RAM") && !screen_has("Character ROM"));
    press(BBC_MENU_KEY_BACK, 1);
    choose("Internal upgrades");
    CHECK(screen_has("Turbo board") && ticked("None"));
    CHECK(screen_has("Plain Electron, 1 MHz"));
    go("Slogger RAM board, turbo");
    press(BBC_MENU_KEY_ENTER, 1);
    CHECK(screen_has("RAM &0000-&2FFF, 2 MHz"));
    CHECK(!screen_has("Ramtop"));
}

static void test_ram_boards(void)
{
    open_menu();
    choose("Internal upgrades");
    CHECK(screen_has("RAM boards"));
    choose("Add a board...");
    CHECK(screen_has("add a RAM board"));
    CHECK(has_row("Solidisk SWR 128K", "banks 8-15"));
    CHECK(has_row("Aries B20", "&3000-&7FFF"));
    choose("Solidisk SWR 128K");
    CHECK(screen_has("internal upgrades"));
    CHECK(has_row("Solidisk SWR 128K", "banks 8-15"));

    /* Boards over the same banks are no longer offered. */
    choose("Add a board...");
    CHECK(!screen_has("Ramamp"));
    CHECK(!screen_has("Solidisk SWR 64K"));
    CHECK(screen_has("Aries B20"));
    press(BBC_MENU_KEY_BACK, 1);

    choose("Solidisk SWR 128K");
    CHECK(screen_has("RAM board"));
    CHECK(!screen_has("Write-protect link"));
    choose("Remove the board");
    CHECK(!has_row("Solidisk SWR 128K", "banks 8-15"));

    choose("Add a board...");
    choose("Ramamp");
    choose("Ramamp");
    CHECK(screen_has("Write-protect link"));
    choose("Write-protect link");
    CHECK(ticked("Write-protect link"));
}

/* A main RAM size that would take banks from a fitted board is refused. */
static void test_ram_size_refused(void)
{
    open_menu();
    menu.edit.machine = BBC_MODEL_BPLUS;
    choose("Memory and ROMs");
    choose("Main RAM");
    choose("64K, with shadow RAM");
    press(BBC_MENU_KEY_BACK, 2);
    choose("Internal upgrades");
    choose("Add a board...");
    choose("Solidisk SWR 64K");
    CHECK(strcmp(menu.edit.model[BBC_MODEL_BPLUS].fitted[0].id, "swr64") == 0);
    press(BBC_MENU_KEY_BACK, 1);
    choose("Memory and ROMs");
    choose("Main RAM");
    CHECK(has_row("128K, B+128", "(a fitted board uses its banks)"));
    choose("128K, B+128");
    CHECK(!ticked("128K, B+128") && ticked("64K, with shadow RAM"));
    CHECK(strcmp(menu.edit.model[BBC_MODEL_BPLUS].fitted[0].id, "swr64") == 0);
}

/* Cartridges are for the Electron with its Plus 1. */
static void test_cartridges(void)
{
    open_menu();
    choose("Machine");
    go("Acorn Electron");
    press(BBC_MENU_KEY_ENTER, 1);
    press(BBC_MENU_KEY_BACK, 1);
    choose("Expansions");
    CHECK(has_row("Plus 1 cartridges", "(needs the Plus 1)"));
    choose("Plus 1 cartridges");
    CHECK(!screen_has("Front cartridge"));
    press(BBC_MENU_KEY_BACK, 1);
    choose("Expansions");
    go("Electron Plus 1");
    press(BBC_MENU_KEY_ENTER, 1);
    CHECK(has_row("Plus 1 cartridges", "0 fitted"));
    choose("Plus 1 cartridges");
    CHECK(has_row("Front cartridge", "empty"));
    choose("Front cartridge");
    CHECK(has_row("Retro Hardware ABR", "2 x 16K RAM"));
    CHECK(has_row("ROM cartridge", "ROM"));
    CHECK(!screen_has("Solidisk"));
    choose("Retro Hardware ABR");
    CHECK(has_row("Front cartridge", "Retro Hardware ABR"));
    /* The Plus 1 stays while a cartridge is in it. */
    press(BBC_MENU_KEY_BACK, 1);
    CHECK(has_row("Electron Plus 1", "(remove the Retro Hardware ABR first)"));
    choose("Electron Plus 1");
    CHECK(ticked("Electron Plus 1"));
    choose("Plus 1 cartridges");
    choose("Front cartridge");
    CHECK(screen_has("Write-protect link"));
    choose("Take the cartridge out");
    CHECK(has_row("Front cartridge", "empty"));
    /* A ROM cartridge takes its image from a file. */
    choose("Front cartridge");
    choose("ROM cartridge");
    choose("Front cartridge");
    CHECK(has_row("ROM image", "(none)"));
    choose("ROM image");
    choose("View 2.26");
    CHECK(strcmp(menu.edit.model[BBC_MODEL_ELECTRON].cart[0].rom,
                 "roms/Electron/VIEW.ROM") == 0);
    CHECK(has_row("ROM image", "VIEW.ROM"));
    choose("Take the cartridge out");
    CHECK(menu.edit.model[BBC_MODEL_ELECTRON].cart[0].rom[0] == '\0');
    press(BBC_MENU_KEY_BACK, 2);
    choose("Machine");
    go("BBC Master 128");
    press(BBC_MENU_KEY_ENTER, 1);
    press(BBC_MENU_KEY_BACK, 1);
    choose("Expansions");
    choose("Cartridges");
    CHECK(has_row("Cartridge slot 1", "empty"));
    CHECK(has_row("Cartridge slot 2", "empty"));
    choose("Cartridge slot 2");
    CHECK(has_row("Ramtop EMRAM32", "2 x 16K RAM"));
    CHECK(has_row("Ramtop MasterSD (R2)", "16K RAM"));
    CHECK(!screen_has("ElkSD"));
    CHECK(!screen_has("Solidisk"));
}

int main(void)
{
    test_describe();
    test_cartridges();
    test_ram_size_refused();
    test_ram_boards();
    test_main_ram();
    test_main_page();
    test_reset();
    test_settings();
    test_fps();
    test_cpu_clock();
    test_picture();
    test_display_type();
    test_host_gate();
    test_keyboard_row();
    test_close_prompt();
    test_net_wait_row();
    test_clock_source_row();
    test_speed_page();
    test_statusbar_row();
    test_statusbar_held_back();
    test_fan_rows();
    test_case_row();
    test_notices();
    test_board_info();
    test_remote();
    test_disc_browse();
    test_disc_boot();
    test_tape();
    test_bad_folders();
    test_machine_and_roms();
    test_rom_pickers();
    test_mmb();
    test_mmb_fault();
    test_amx_row();
    test_electron_expansions();
    test_electron_slots();
    test_insert_rom();
    test_compatibility();
    test_apply_without_scan();
    test_software_folder();
    test_every_page_keys();
    test_joysticks();
    test_tube_page();
    test_every_page_walk();
    test_slot_image_rules();
    test_cursor_on_choice();
    test_staged_change();
    test_staged_set();
    test_expansion_rom();
    test_settings_management();
    test_plus3_dfs_row();
    test_busy();
    test_rom_index();
    test_incompatible_configured();
    test_message_box();
    test_usb_keys();
    test_navigation();
    if (failures != 0) {
        printf("menu: %d failures\n", failures);
        return 1;
    }
    printf("menu: all tests passed\n");
    return 0;
}
