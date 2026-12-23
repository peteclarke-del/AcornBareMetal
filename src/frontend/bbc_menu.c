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
    M_MMB,
    M_MMB_PROTECT,
    M_PLUS1,
    M_PLUS3,
    M_AP5,
    M_BOARD,
    M_UNRESTRICTED,
    M_ROMS,
    M_APPLY,
    M_BREAK,
    M_POWER,
    M_REMOTE,
    M_FPS,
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
    T_MMB,
    T_SYSTEM,
    T_FONT,
    T_SLOT0
};

#define LIST_ROW 2
#define LIST_ROWS (BBC_MENU_ROWS - LIST_ROW - 3)
#define LABEL_COLS 18

/* The last '/' in a path, or NULL. Circle's C library has no strrchr. */
static char *last_slash(const char *path)
{
    const char *found = NULL;

    for (; *path != '\0'; path++)
    {
        if (*path == '/')
        {
            found = path;
        }
    }
    return (char *)found;
}

/* The whole buffer is written, so configurations compare equal with
 * memcmp when their paths do. */
static void set_text(char *dst, size_t cap, const char *src)
{
    size_t n = strlen(src);

    if (n >= cap)
    {
        n = cap - 1;
    }
    memset(dst, 0, cap);
    memcpy(dst, src, n);
}

static char lower(char c)
{
    return c >= 'A' && c <= 'Z' ? (char)(c + 32) : c;
}

static int compare_nocase(const char *a, const char *b)
{
    for (; *a != '\0' && lower(*a) == lower(*b); a++, b++)
    {
    }
    return (unsigned char)lower(*a) - (unsigned char)lower(*b);
}

static unsigned board_flag(int item)
{
    return item == M_PLUS1   ? ELK_EXP_PLUS1
           : item == M_PLUS3 ? ELK_EXP_PLUS3
                             : ELK_EXP_AP5;
}

static bbc_config_model_t *edit_model(bbc_menu_t *menu)
{
    return &menu->edit.model[menu->edit.machine];
}

static int pending(const bbc_menu_t *menu)
{
    return menu->edit.machine != menu->running.machine ||
           memcmp(&menu->edit.mmb, &menu->running.mmb,
                  sizeof(menu->edit.mmb)) != 0 ||
           memcmp(menu->edit.model, menu->running.model,
                  sizeof(menu->edit.model)) != 0;
}

/* The turbo board choices the menu cycles through. */
enum
{
    BOARD_NONE = 0,
    BOARD_MRB_NORMAL,
    BOARD_MRB_TURBO,
    BOARD_MRB_64K,
    BOARD_OSTC_OFF,
    BOARD_OSTC_ON,
    BOARD_COUNT
};

static int board_choice(const bbc_config_model_t *m)
{
    if (m->board == ELK_BOARD_MRB)
    {
        return BOARD_MRB_NORMAL + m->mrb_mode;
    }
    return m->board == ELK_BOARD_OSTC
               ? (m->ostc_switch != 0 ? BOARD_OSTC_ON : BOARD_OSTC_OFF)
               : BOARD_NONE;
}

static void board_set(bbc_config_model_t *m, int choice)
{
    m->board = choice >= BOARD_OSTC_OFF  ? ELK_BOARD_OSTC
               : choice >= BOARD_MRB_NORMAL ? ELK_BOARD_MRB
                                            : ELK_BOARD_NONE;
    m->mrb_mode = choice >= BOARD_MRB_NORMAL && choice <= BOARD_MRB_64K
                      ? choice - BOARD_MRB_NORMAL
                      : 0;
    m->ostc_switch = choice == BOARD_OSTC_ON;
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

void bbc_menu_set_mmb_fault(bbc_menu_t *menu, const char *text)
{
    set_text(menu->mmb_fault, sizeof(menu->mmb_fault), text);
}

void bbc_menu_set_remote_info(bbc_menu_t *menu, const char *text)
{
    set_text(menu->remote_info, sizeof(menu->remote_info), text);
}

void bbc_menu_set_board_info(bbc_menu_t *menu, const char *text)
{
    set_text(menu->board_info, sizeof(menu->board_info), text);
}

void bbc_menu_set_drive(bbc_menu_t *menu, int drive,
                        const bbc_config_drive_t *now)
{
    if (drive >= 0 && drive < BBC_CONFIG_DRIVES)
    {
        set_text(menu->edit.drive[drive].path, BBC_CONFIG_PATH_MAX,
                 now->path);
        menu->edit.drive[drive].write_protect = now->write_protect;
        menu->running.drive[drive] = menu->edit.drive[drive];
    }
}

void bbc_menu_set_mmb(bbc_menu_t *menu, const bbc_config_mmb_t *now)
{
    set_text(menu->edit.mmb.path, BBC_CONFIG_PATH_MAX, now->path);
    menu->edit.mmb.write_protect = now->write_protect;
    menu->running.mmb = menu->edit.mmb;
}

/* ---- File browser ---- */

static int has_mmb_suffix(const char *name)
{
    size_t n = strlen(name);

    return n > 4 && lower(name[n - 4]) == '.' && lower(name[n - 3]) == 'm' &&
           lower(name[n - 2]) == 'm' && lower(name[n - 1]) == 'b';
}

static void add_entry(void *list, const char *name, int is_dir)
{
    bbc_menu_t *menu = list;
    bbc_menu_entry_t *e;
    bbc_disc_layout_t layout;
    int sides;

    if (name[0] == '.' || strlen(name) >= BBC_CONFIG_PATH_MAX)
    {
        return;
    }
    if (!is_dir && menu->target <= T_DRIVE1 &&
        bbc_config_disc_kind(name, &layout, &sides) != 0)
    {
        return;
    }
    if (!is_dir && menu->target == T_MMB && !has_mmb_suffix(name))
    {
        return;
    }
    if (menu->entry_count == BBC_MENU_ENTRIES)
    {
        menu->truncated = 1;
        return;
    }
    e = &menu->entries[menu->entry_count++];
    set_text(e->name, sizeof(e->name), name);
    e->is_dir = (uint8_t)(is_dir != 0);
}

static int entry_before(const bbc_menu_entry_t *a, const bbc_menu_entry_t *b)
{
    if (strcmp(a->name, "..") == 0)
    {
        return 1;
    }
    if (strcmp(b->name, "..") == 0)
    {
        return 0;
    }
    if (a->is_dir != b->is_dir)
    {
        return a->is_dir > b->is_dir;
    }
    return compare_nocase(a->name, b->name) < 0;
}

static void sort_entries(bbc_menu_t *menu)
{
    for (int i = 1; i < menu->entry_count; i++)
    {
        bbc_menu_entry_t e = menu->entries[i];
        int j = i;

        for (; j > 0 && entry_before(&e, &menu->entries[j - 1]); j--)
        {
            menu->entries[j] = menu->entries[j - 1];
        }
        menu->entries[j] = e;
    }
}

/* List a folder into the browser. -1 if it cannot be read. */
static int load_folder(bbc_menu_t *menu, const char *folder)
{
    char saved[BBC_CONFIG_PATH_MAX];

    if (menu->list == NULL)
    {
        return -1;
    }
    set_text(saved, sizeof(saved), folder);
    menu->entry_count = 0;
    menu->truncated = 0;
    if (saved[0] != '\0')
    {
        set_text(menu->entries[0].name, BBC_CONFIG_PATH_MAX, "..");
        menu->entries[0].is_dir = 1;
        menu->entry_count = 1;
    }
    if (menu->list(menu->list_context, saved, add_entry, menu) != 0)
    {
        menu->entry_count = 0;
        /* Keep showing the folder the browser was in, where it was. */
        if (menu->page == PAGE_BROWSE && strcmp(saved, menu->folder) != 0)
        {
            int cursor = menu->cursor;
            int top = menu->top;

            if (load_folder(menu, menu->folder) == 0)
            {
                menu->top = top;
                move_cursor(menu, cursor);
            }
        }
        return -1;
    }
    sort_entries(menu);
    set_text(menu->folder, sizeof(menu->folder), saved);
    go_page(menu, PAGE_BROWSE, 0);
    if (menu->truncated)
    {
        bbc_menu_set_status(menu, "Too many files to list them all");
    }
    else
    {
        menu->status[0] = '\0';
    }
    return 0;
}

static char *target_path(bbc_menu_t *menu, int target)
{
    bbc_config_model_t *m = edit_model(menu);

    switch (target)
    {
    case T_DRIVE0:
    case T_DRIVE1:
        return menu->edit.drive[target - T_DRIVE0].path;
    case T_MMB:
        return menu->edit.mmb.path;
    case T_SYSTEM:
        return m->system_rom;
    case T_FONT:
        return m->font_rom;
    default:
        return m->slot[target - T_SLOT0].path;
    }
}

/* Start in the folder of the current file, else the last one used. */
static void browse(bbc_menu_t *menu, int target)
{
    char folder[BBC_CONFIG_PATH_MAX];
    const char *path = target_path(menu, target);
    const char *slash = last_slash(path);

    menu->target = target;
    if (path[0] != '\0')
    {
        size_t n = slash != NULL ? (size_t)(slash - path) : 0u;

        memcpy(folder, path, n);
        folder[n] = '\0';
    }
    else
    {
        set_text(folder, sizeof(folder), menu->folder);
    }
    if (load_folder(menu, folder) != 0 && load_folder(menu, "") != 0)
    {
        bbc_menu_set_status(menu, "Cannot read the SD card");
    }
}

static int back_page(const bbc_menu_t *menu)
{
    return menu->target <= T_MMB ? PAGE_MAIN : PAGE_ROMS;
}

static int back_cursor(const bbc_menu_t *menu)
{
    if (menu->target <= T_MMB)
    {
        return menu->target == T_DRIVE0   ? M_DRIVE0
               : menu->target == T_DRIVE1 ? M_DRIVE1
                                          : M_MMB;
    }
    if (menu->target == T_SYSTEM)
    {
        return R_SYSTEM;
    }
    if (menu->target == T_FONT)
    {
        return R_FONT;
    }
    return 2 + (BBC_MACHINE_SLOT_COUNT - 1 - (menu->target - T_SLOT0));
}

static bbc_menu_action_t choose_entry(bbc_menu_t *menu)
{
    const bbc_menu_entry_t *e = &menu->entries[menu->cursor];
    char path[BBC_CONFIG_PATH_MAX];
    int n;

    if (menu->entry_count == 0)
    {
        return BBC_MENU_NONE;
    }
    if (strcmp(e->name, "..") == 0)
    {
        char *slash;

        set_text(path, sizeof(path), menu->folder);
        slash = last_slash(path);
        if (slash != NULL)
        {
            *slash = '\0';
        }
        else
        {
            path[0] = '\0';
        }
        if (load_folder(menu, path) != 0)
        {
            bbc_menu_set_status(menu, "Cannot read that folder");
        }
        return BBC_MENU_NONE;
    }
    n = menu->folder[0] != '\0'
            ? bbc_snprintf(path, sizeof(path), "%s/%s", menu->folder, e->name)
            : bbc_snprintf(path, sizeof(path), "%s", e->name);
    if (n < 0 || (size_t)n >= sizeof(path))
    {
        bbc_menu_set_status(menu, "Path too long");
        return BBC_MENU_NONE;
    }
    if (e->is_dir)
    {
        if (load_folder(menu, path) != 0)
        {
            bbc_menu_set_status(menu, "Cannot read that folder");
        }
        return BBC_MENU_NONE;
    }
    set_text(target_path(menu, menu->target), BBC_CONFIG_PATH_MAX, path);
    go_page(menu, back_page(menu), back_cursor(menu));
    if (menu->target <= T_DRIVE1)
    {
        menu->drive = menu->target - T_DRIVE0;
        menu->running.drive[menu->drive] = menu->edit.drive[menu->drive];
        return BBC_MENU_DRIVE;
    }
    if (menu->target >= T_SLOT0)
    {
        edit_model(menu)->slot[menu->target - T_SLOT0].kind = BBC_SLOT_ROM;
    }
    return BBC_MENU_NONE;
}

static void jump_to_letter(bbc_menu_t *menu, int key)
{
    for (int i = 1; i <= menu->entry_count; i++)
    {
        int at = (menu->cursor + i) % menu->entry_count;

        if (lower(menu->entries[at].name[0]) == lower((char)key))
        {
            move_cursor(menu, at);
            return;
        }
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

/* Step through the machines in the order they were made. */
static void cycle_machine(bbc_menu_t *menu, int step)
{
    static const bbc_model_t order[BBC_CONFIG_MODELS] = {
        BBC_MODEL_B, BBC_MODEL_BPLUS, BBC_MODEL_MASTER128,
        BBC_MODEL_ELECTRON};
    int i = 0;

    while (i < BBC_CONFIG_MODELS - 1 && order[i] != menu->edit.machine)
    {
        i++;
    }
    i = (i + BBC_CONFIG_MODELS + step) % BBC_CONFIG_MODELS;
    menu->edit.machine = order[i];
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
        cycle_machine(menu, key == BBC_MENU_KEY_LEFT ? -1 : 1);
        return BBC_MENU_NONE;
    }
    if (item == M_REMOTE &&
        (key == BBC_MENU_KEY_LEFT || key == BBC_MENU_KEY_RIGHT ||
         key == BBC_MENU_KEY_ENTER))
    {
        menu->edit.net.remote = !menu->edit.net.remote;
        menu->running.net.remote = menu->edit.net.remote;
        return BBC_MENU_REMOTE;
    }
    if (item == M_FPS &&
        (key == BBC_MENU_KEY_LEFT || key == BBC_MENU_KEY_RIGHT ||
         key == BBC_MENU_KEY_ENTER))
    {
        menu->edit.show_fps = !menu->edit.show_fps;
        menu->running.show_fps = menu->edit.show_fps;
        return BBC_MENU_FPS;
    }
    if (key == BBC_MENU_KEY_DELETE && item == M_MMB)
    {
        set_text(menu->edit.mmb.path, BBC_CONFIG_PATH_MAX, "");
        return BBC_MENU_NONE;
    }
    if (key == BBC_MENU_KEY_DELETE &&
        (item == M_DRIVE0 || item == M_DRIVE1) &&
        menu->edit.drive[drive].path[0] != '\0')
    {
        set_text(menu->edit.drive[drive].path, BBC_CONFIG_PATH_MAX, "");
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
        cycle_machine(menu, 1);
        return BBC_MENU_NONE;
    case M_DRIVE0:
    case M_DRIVE1:
        browse(menu, drive == 0 ? T_DRIVE0 : T_DRIVE1);
        return BBC_MENU_NONE;
    case M_PROTECT0:
    case M_PROTECT1:
        menu->edit.drive[drive].write_protect =
            !menu->edit.drive[drive].write_protect;
        return drive_changed(menu, drive);
    case M_MMB:
        browse(menu, T_MMB);
        return BBC_MENU_NONE;
    case M_MMB_PROTECT:
        menu->edit.mmb.write_protect = !menu->edit.mmb.write_protect;
        return BBC_MENU_NONE;
    case M_PLUS1:
    case M_PLUS3:
    case M_AP5:
        if (menu->edit.machine == BBC_MODEL_ELECTRON)
        {
            edit_model(menu)->expansions ^= board_flag(item);
        }
        return BBC_MENU_NONE;
    case M_BOARD:
        if (menu->edit.machine == BBC_MODEL_ELECTRON)
        {
            board_set(edit_model(menu),
                      (board_choice(edit_model(menu)) + 1) % BOARD_COUNT);
        }
        return BBC_MENU_NONE;
    case M_UNRESTRICTED:
        if (menu->edit.machine == BBC_MODEL_ELECTRON)
        {
            edit_model(menu)->unrestricted = !edit_model(menu)->unrestricted;
        }
        return BBC_MENU_NONE;
    case M_ROMS:
        go_page(menu, PAGE_ROMS, 0);
        return BBC_MENU_NONE;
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

static int row_target(int row)
{
    if (row == R_SYSTEM)
    {
        return T_SYSTEM;
    }
    if (row == R_FONT)
    {
        return T_FONT;
    }
    return T_SLOT0 + (BBC_MACHINE_SLOT_COUNT - 1 - (row - 2));
}

static bbc_menu_action_t roms_key(bbc_menu_t *menu, int key)
{
    int target = row_target(menu->cursor);
    bbc_config_model_t *m = edit_model(menu);
    bbc_config_slot_t *slot =
        target >= T_SLOT0 ? &m->slot[target - T_SLOT0] : NULL;

    if (key == BBC_MENU_KEY_BACK)
    {
        go_page(menu, PAGE_MAIN, M_ROMS);
    }
    else if (key == BBC_MENU_KEY_ENTER)
    {
        browse(menu, target);
    }
    else if (key == BBC_MENU_KEY_DELETE)
    {
        char *path = target_path(menu, target);

        memset(path, 0, BBC_CONFIG_PATH_MAX);
        if (slot != NULL)
        {
            slot->kind = BBC_SLOT_EMPTY;
        }
    }
    else if ((key == 'r' || key == 'R') && slot != NULL)
    {
        memset(slot->path, 0, sizeof(slot->path));
        slot->kind = slot->kind == BBC_SLOT_RAM ? BBC_SLOT_EMPTY
                                                : BBC_SLOT_RAM;
    }
    return BBC_MENU_NONE;
}

static bbc_menu_action_t browse_key(bbc_menu_t *menu, int key)
{
    if (key == BBC_MENU_KEY_BACK)
    {
        go_page(menu, back_page(menu), back_cursor(menu));
        menu->status[0] = '\0';
        return BBC_MENU_NONE;
    }
    if (key == BBC_MENU_KEY_ENTER)
    {
        return choose_entry(menu);
    }
    if (key > ' ' && key < 0x7F && menu->entry_count > 0)
    {
        jump_to_letter(menu, key);
    }
    return BBC_MENU_NONE;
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
    switch (menu->page)
    {
    case PAGE_ROMS:
        return roms_key(menu, key);
    case PAGE_BROWSE:
        return browse_key(menu, key);
    default:
        return main_key(menu, key);
    }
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
    const char *slash = last_slash(path);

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
        case M_MMB:
            if (menu->edit.mmb.path[0] != '\0' && menu->mmb_fault[0] != '\0')
            {
                (void)bbc_snprintf(value, sizeof(value), "%s  (%s)",
                                   base_name(menu->edit.mmb.path),
                                   menu->mmb_fault);
                put_item(menu, row, sel, "MMC card", value);
                break;
            }
            put_item(menu, row, sel, "MMC card",
                     menu->edit.mmb.path[0] != '\0'
                         ? base_name(menu->edit.mmb.path)
                         : "(none)");
            break;
        case M_MMB_PROTECT:
            put_item(menu, row, sel, "  Write protect",
                     menu->edit.mmb.write_protect ? "On" : "Off");
            break;
        case M_PLUS1:
        case M_PLUS3:
        case M_AP5:
        {
            unsigned flag = board_flag(i);

            put_item(menu, row, sel, i == M_PLUS1   ? "Electron Plus 1"
                                     : i == M_PLUS3 ? "Electron Plus 3"
                                                    : "Electron AP5",
                     menu->edit.machine != BBC_MODEL_ELECTRON ? "(Electron only)"
                     : (edit_model(menu)->expansions & flag) != 0u ? "On"
                                                                   : "Off");
            break;
        }
        case M_BOARD:
        {
            static const char *const k_names[BOARD_COUNT] = {
                "None", "Slogger RAM board, normal",
                "Slogger RAM board, turbo", "Slogger RAM board, 64K",
                "OSTC, switch off", "OSTC, switch on"};

            put_item(menu, row, sel, "  Turbo board",
                     menu->edit.machine != BBC_MODEL_ELECTRON
                         ? "(Electron only)"
                         : k_names[board_choice(edit_model(menu))]);
            break;
        }
        case M_UNRESTRICTED:
            put_item(menu, row, sel, "  Unrestricted 2 MHz",
                     menu->edit.machine != BBC_MODEL_ELECTRON
                         ? "(Electron only)"
                     : edit_model(menu)->unrestricted != 0
                         ? "On (not real hardware)"
                         : "Off");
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
        case M_REMOTE:
            put_item(menu, row, sel, "Remote display",
                     !menu->edit.net.remote            ? "Off"
                     : menu->remote_info[0] != '\0' ? menu->remote_info
                                                     : "On");
            break;
        case M_FPS:
            put_item(menu, row, sel, "FPS counter",
                     menu->edit.show_fps ? "On" : "Off");
            break;
        default:
            put_item(menu, row, sel, "Save settings", BBC_CONFIG_FILE);
            break;
        }
    }
}

static void draw_roms(bbc_menu_t *menu)
{
    const bbc_config_model_t *m = edit_model(menu);

    for (int i = menu->top; i < R_COUNT && i < menu->top + LIST_ROWS; i++)
    {
        int row = LIST_ROW + i - menu->top;
        int sel = i == menu->cursor;
        int target = row_target(i);
        char label[24];

        if (target == T_SYSTEM)
        {
            put_item(menu, row, sel, "System ROM",
                     m->system_rom[0] != '\0' ? m->system_rom : "(none)");
        }
        else if (target == T_FONT)
        {
            put_item(menu, row, sel, "Character ROM",
                     m->font_rom[0] != '\0' ? m->font_rom : "(none)");
        }
        else
        {
            const bbc_config_slot_t *s = &m->slot[target - T_SLOT0];

            (void)bbc_snprintf(label, sizeof(label), "Slot %d",
                               target - T_SLOT0);
            const char *builtin = bbc_config_slot_builtin(
                menu->edit.machine, target - T_SLOT0);

            put_item(menu, row, sel, label,
                     s->kind == BBC_SLOT_RAM   ? "sideways RAM"
                     : s->kind == BBC_SLOT_ROM ? s->path
                     : builtin != NULL         ? builtin
                                               : "(empty)");
        }
    }
}

static void draw_browse(bbc_menu_t *menu)
{
    char line[BBC_MENU_COLS + 1];
    int visible = visible_rows(menu);

    (void)bbc_snprintf(line, sizeof(line), " Folder: /%s", menu->folder);
    put_row(menu, LIST_ROW, BBC_MENU_CELL_DIM, line);
    if (menu->entry_count == 0)
    {
        put_row(menu, LIST_ROW + 1, BBC_MENU_CELL_TEXT, "  (nothing here)");
    }
    for (int i = menu->top; i < menu->entry_count && i < menu->top + visible;
         i++)
    {
        const bbc_menu_entry_t *e = &menu->entries[i];

        (void)bbc_snprintf(line, sizeof(line), "  %s%s", e->name,
                           e->is_dir ? "/" : "");
        put_row(menu, LIST_ROW + 1 + i - menu->top,
                i == menu->cursor ? BBC_MENU_CELL_SELECTED
                                  : BBC_MENU_CELL_TEXT,
                line);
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
    switch (menu->page)
    {
    case PAGE_ROMS:
        draw_roms(menu);
        break;
    case PAGE_BROWSE:
        draw_browse(menu);
        break;
    default:
        draw_main(menu);
        put_row(menu, BBC_MENU_ROWS - 3, BBC_MENU_CELL_DIM,
                menu->board_info);
        break;
    }
    put_row(menu, BBC_MENU_ROWS - 2, BBC_MENU_CELL_DIM, menu->status);
    put_row(menu, BBC_MENU_ROWS - 1, BBC_MENU_CELL_DIM, help[menu->page]);
}
