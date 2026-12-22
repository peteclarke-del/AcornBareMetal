#include "bbc_menu.h"

#include "format.h"

#include <string.h>

enum
{
    PAGE_MAIN = 0,
    PAGE_ROMS,
    PAGE_BROWSE
};

enum
{
    M_RESUME = 0,
    M_MACHINE,
    M_DRIVE0,
    M_PROTECT0,
    M_DRIVE1,
    M_PROTECT1,
    M_ROMS,
    M_APPLY,
    M_BREAK,
    M_POWER,
    M_SAVE,
    M_COUNT
};

/* ROM page rows: system ROM, character ROM, then slots 15 down to 0. */
#define R_SYSTEM 0
#define R_FONT 1
#define R_COUNT (2 + BBC_MACHINE_SLOT_COUNT)

/* What a file chosen in the browser is for. */
enum
{
    T_DRIVE0 = 0,
    T_DRIVE1,
    T_SYSTEM,
    T_FONT,
    T_SLOT0
};

#define LIST_ROW 2
#define LIST_ROWS (BBC_MENU_ROWS - LIST_ROW - 3)
#define LABEL_COLS 18

static void set_text(char *dst, size_t cap, const char *src)
{
    size_t n = strlen(src);

    if (n >= cap)
    {
        n = cap - 1;
    }
    memcpy(dst, src, n);
    dst[n] = '\0';
}

static int pending(const bbc_menu_t *menu)
{
    return menu->edit.machine != menu->running.machine ||
           memcmp(menu->edit.model, menu->running.model,
                  sizeof(menu->edit.model)) != 0;
}

static int page_rows(const bbc_menu_t *menu)
{
    switch (menu->page)
    {
    case PAGE_ROMS:
        return R_COUNT;
    case PAGE_BROWSE:
        return menu->entry_count;
    default:
        return M_COUNT;
    }
}

static int visible_rows(const bbc_menu_t *menu)
{
    return menu->page == PAGE_BROWSE ? LIST_ROWS - 1 : LIST_ROWS;
}

static void move_cursor(bbc_menu_t *menu, int cursor)
{
    int rows = page_rows(menu);
    int visible = visible_rows(menu);

    if (cursor >= rows)
    {
        cursor = rows - 1;
    }
    if (cursor < 0)
    {
        cursor = 0;
    }
    menu->cursor = cursor;
    if (menu->top > cursor)
    {
        menu->top = cursor;
    }
    if (cursor >= menu->top + visible)
    {
        menu->top = cursor - visible + 1;
    }
}

static void go_page(bbc_menu_t *menu, int page, int cursor)
{
    menu->page = page;
    menu->top = 0;
    move_cursor(menu, cursor);
}

void bbc_menu_init(bbc_menu_t *menu, const bbc_config_t *config,
                   bbc_menu_list_fn list, void *list_context)
{
    memset(menu, 0, sizeof(*menu));
    menu->running = *config;
    menu->edit = *config;
    menu->list = list;
    menu->list_context = list_context;
}

void bbc_menu_open(bbc_menu_t *menu, const bbc_config_t *running)
{
    menu->running = *running;
    menu->edit = *running;
    menu->status[0] = '\0';
    go_page(menu, PAGE_MAIN, M_RESUME);
}

const bbc_config_t *bbc_menu_config(const bbc_menu_t *menu)
{
    return &menu->edit;
}

int bbc_menu_drive(const bbc_menu_t *menu)
{
    return menu->drive;
}

void bbc_menu_set_status(bbc_menu_t *menu, const char *text)
{
    set_text(menu->status, sizeof(menu->status), text);
}

void bbc_menu_clear_drive(bbc_menu_t *menu, int drive)
{
    if (drive >= 0 && drive < BBC_CONFIG_DRIVES)
    {
        menu->edit.drive[drive].path[0] = '\0';
        menu->running.drive[drive].path[0] = '\0';
    }
}

int bbc_menu_usb_key(uint8_t usage, uint8_t modifiers)
{
    static const char digits[] = "1234567890";
    int shift = (modifiers & 0x22u) != 0;

    if (usage >= 0x04u && usage <= 0x1Du)
    {
        return (shift ? 'A' : 'a') + (usage - 0x04u);
    }
    if (usage >= 0x1Eu && usage <= 0x27u)
    {
        return digits[usage - 0x1Eu];
    }
    switch (usage)
    {
    case 0x28u:
    case 0x58u:
        return BBC_MENU_KEY_ENTER;
    case 0x29u:
    case 0x2Au:
        return BBC_MENU_KEY_BACK;
    case 0x4Cu:
        return BBC_MENU_KEY_DELETE;
    case 0x4Au:
        return BBC_MENU_KEY_HOME;
    case 0x4Bu:
        return BBC_MENU_KEY_PAGE_UP;
    case 0x4Du:
        return BBC_MENU_KEY_END;
    case 0x4Eu:
        return BBC_MENU_KEY_PAGE_DOWN;
    case 0x4Fu:
        return BBC_MENU_KEY_RIGHT;
    case 0x50u:
        return BBC_MENU_KEY_LEFT;
    case 0x51u:
        return BBC_MENU_KEY_DOWN;
    case 0x52u:
        return BBC_MENU_KEY_UP;
    default:
        return 0;
    }
}

/* ---- Pages ---- */

static bbc_menu_action_t drive_changed(bbc_menu_t *menu, int drive)
{
    menu->drive = drive;
    menu->running.drive[drive] = menu->edit.drive[drive];
    return BBC_MENU_DRIVE;
}

static void cycle_machine(bbc_menu_t *menu)
{
    menu->edit.machine = menu->edit.machine == BBC_MODEL_B
                             ? BBC_MODEL_MASTER128
                             : BBC_MODEL_B;
}

static bbc_menu_action_t main_key(bbc_menu_t *menu, int key)
{
    int item = menu->cursor;
    int drive = item == M_DRIVE1 || item == M_PROTECT1 ? 1 : 0;

    if (key == BBC_MENU_KEY_BACK)
    {
        return BBC_MENU_RESUME;
    }
    if (item == M_MACHINE &&
        (key == BBC_MENU_KEY_LEFT || key == BBC_MENU_KEY_RIGHT))
    {
        cycle_machine(menu);
        return BBC_MENU_NONE;
    }
    if (key == BBC_MENU_KEY_DELETE &&
        (item == M_DRIVE0 || item == M_DRIVE1) &&
        menu->edit.drive[drive].path[0] != '\0')
    {
        menu->edit.drive[drive].path[0] = '\0';
        return drive_changed(menu, drive);
    }
    if (key != BBC_MENU_KEY_ENTER)
    {
        return BBC_MENU_NONE;
    }
    switch (item)
    {
    case M_RESUME:
        return BBC_MENU_RESUME;
    case M_MACHINE:
        cycle_machine(menu);
        return BBC_MENU_NONE;
    case M_PROTECT0:
    case M_PROTECT1:
        menu->edit.drive[drive].write_protect =
            !menu->edit.drive[drive].write_protect;
        return drive_changed(menu, drive);
    case M_APPLY:
        menu->running = menu->edit;
        return BBC_MENU_APPLY;
    case M_BREAK:
        return BBC_MENU_BREAK;
    case M_POWER:
        return BBC_MENU_POWER;
    case M_SAVE:
        return BBC_MENU_SAVE;
    default:
        return BBC_MENU_NONE;
    }
}

bbc_menu_action_t bbc_menu_key(bbc_menu_t *menu, int key)
{
    int visible = visible_rows(menu);

    switch (key)
    {
    case BBC_MENU_KEY_UP:
        move_cursor(menu, menu->cursor - 1);
        return BBC_MENU_NONE;
    case BBC_MENU_KEY_DOWN:
        move_cursor(menu, menu->cursor + 1);
        return BBC_MENU_NONE;
    case BBC_MENU_KEY_PAGE_UP:
        move_cursor(menu, menu->cursor - visible);
        return BBC_MENU_NONE;
    case BBC_MENU_KEY_PAGE_DOWN:
        move_cursor(menu, menu->cursor + visible);
        return BBC_MENU_NONE;
    case BBC_MENU_KEY_HOME:
        move_cursor(menu, 0);
        return BBC_MENU_NONE;
    case BBC_MENU_KEY_END:
        move_cursor(menu, page_rows(menu) - 1);
        return BBC_MENU_NONE;
    default:
        break;
    }
    return main_key(menu, key);
}

/* ---- Drawing ---- */

static void put_row(bbc_menu_t *menu, int row, bbc_menu_cell_t cell,
                    const char *text)
{
    size_t n = strlen(text);

    if (row < 0 || row >= BBC_MENU_ROWS)
    {
        return;
    }
    if (n > BBC_MENU_COLS)
    {
        n = BBC_MENU_COLS;
    }
    memset(menu->text[row], ' ', BBC_MENU_COLS);
    memcpy(menu->text[row], text, n);
    menu->text[row][BBC_MENU_COLS] = '\0';
    memset(menu->cell[row], cell, BBC_MENU_COLS);
}

/* "label    value", with a long value cut from the left so its end shows. */
static void put_item(bbc_menu_t *menu, int row, int selected,
                     const char *label, const char *value)
{
    char line[BBC_MENU_COLS + 1];
    size_t room = BBC_MENU_COLS - 1 - LABEL_COLS;
    size_t n = strlen(value);

    if (n > room)
    {
        value += n - room + 3;
        (void)bbc_snprintf(line, sizeof(line), " %-17s...%s", label, value);
    }
    else
    {
        (void)bbc_snprintf(line, sizeof(line), " %-17s%s", label, value);
    }
    put_row(menu, row, selected ? BBC_MENU_CELL_SELECTED : BBC_MENU_CELL_TEXT,
            line);
}

static const char *base_name(const char *path)
{
    const char *slash = strrchr(path, '/');

    return slash != NULL ? slash + 1 : path;
}

static void draw_main(bbc_menu_t *menu)
{
    for (int i = menu->top; i < M_COUNT && i < menu->top + LIST_ROWS; i++)
    {
        int row = LIST_ROW + i - menu->top;
        int sel = i == menu->cursor;
        char value[64];
        int d = i == M_DRIVE1 || i == M_PROTECT1 ? 1 : 0;

        switch (i)
        {
        case M_RESUME:
            put_item(menu, row, sel, "Resume", "");
            break;
        case M_MACHINE:
            (void)bbc_snprintf(value, sizeof(value), "< %s >",
                               bbc_config_model_title(menu->edit.machine));
            put_item(menu, row, sel, "Machine", value);
            break;
        case M_DRIVE0:
        case M_DRIVE1:
            put_item(menu, row, sel, d == 0 ? "Drive 0" : "Drive 1",
                     menu->edit.drive[d].path[0] != '\0'
                         ? base_name(menu->edit.drive[d].path)
                         : "(empty)");
            break;
        case M_PROTECT0:
        case M_PROTECT1:
            put_item(menu, row, sel, "  Write protect",
                     menu->edit.drive[d].write_protect ? "On" : "Off");
            break;
        case M_ROMS:
            put_item(menu, row, sel, "ROMs and RAM",
                     bbc_config_model_title(menu->edit.machine));
            break;
        case M_APPLY:
            put_item(menu, row, sel, "Apply and reset",
                     pending(menu) ? "(changes waiting)" : "");
            break;
        case M_BREAK:
            put_item(menu, row, sel, "Press BREAK", "");
            break;
        case M_POWER:
            put_item(menu, row, sel, "Power off and on", "");
            break;
        default:
            put_item(menu, row, sel, "Save settings", BBC_CONFIG_FILE);
            break;
        }
    }
}

void bbc_menu_render(bbc_menu_t *menu)
{
    static const char *const help[] = {
        " Enter choose  Esc resume  Del eject  Left/Right change",
        " Enter choose a file  Del clear  R sideways RAM  Esc back",
        " Enter open  Esc back  A-Z jump",
    };
    static const char *const titles[] = {
        " Menu",
        " ROMs and RAM",
        " Choose a file",
    };
    char title[BBC_MENU_COLS + 1];

    for (int row = 0; row < BBC_MENU_ROWS; row++)
    {
        put_row(menu, row, BBC_MENU_CELL_TEXT, "");
    }
    (void)bbc_snprintf(title, sizeof(title), "%s  -  %s", titles[menu->page],
                       bbc_config_model_title(menu->running.machine));
    put_row(menu, 0, BBC_MENU_CELL_TITLE, title);
    draw_main(menu);
    put_row(menu, BBC_MENU_ROWS - 2, BBC_MENU_CELL_DIM, menu->status);
    put_row(menu, BBC_MENU_ROWS - 1, BBC_MENU_CELL_DIM, help[menu->page]);
}
