#include "bbc_menu.h"

#include "bbc_canvas.h"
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
#define LIST_ROWS (BBC_MENU_ROWS - LIST_ROW - 2)

/* Screen columns of a row: marker, label, submenu arrow, value. */
#define MARK_COL 1
#define LABEL_COL 3
#define ARROW_COL 24
#define VALUE_COL 26

typedef enum
{
    ROW_ITEM = 0,
    ROW_SUBMENU,
    ROW_TOGGLE,
    ROW_RADIO,
    ROW_HEAD,
    ROW_BLANK
} row_kind_t;

/* One row of the page on show, built on demand. */
typedef struct
{
    row_kind_t kind;
    /* Toggle state, or the chosen radio. */
    int on;
    int enabled;
    /* Left changes the value as Right does. */
    int cycle;
    char label[40];
    char value[BBC_CONFIG_PATH_MAX];
} row_t;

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

static const char *base_name(const char *path);

static void set_row(row_t *r, row_kind_t kind, const char *label,
                    const char *value)
{
    memset(r, 0, sizeof(*r));
    r->kind = kind;
    r->enabled = 1;
    set_text(r->label, sizeof(r->label), label);
    set_text(r->value, sizeof(r->value), value);
}

static void roms_row(const bbc_menu_t *menu, int i, row_t *r);
static void main_row(const bbc_menu_t *menu, int i, row_t *r);
static void browse_row(const bbc_menu_t *menu, int i, row_t *r);

static int page_count(const bbc_menu_t *menu)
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

static void page_row(const bbc_menu_t *menu, int i, row_t *r)
{
    switch (menu->page)
    {
    case PAGE_ROMS:
        roms_row(menu, i, r);
        break;
    case PAGE_BROWSE:
        browse_row(menu, i, r);
        break;
    default:
        main_row(menu, i, r);
        break;
    }
}

static int selectable(const bbc_menu_t *menu, int i)
{
    row_t r;

    page_row(menu, i, &r);
    return r.kind != ROW_HEAD && r.kind != ROW_BLANK;
}

/* The browser's folder line takes the top row of its list. */
static int visible_rows(const bbc_menu_t *menu)
{
    return menu->page == PAGE_BROWSE ? LIST_ROWS - 1 : LIST_ROWS;
}

static void move_cursor(bbc_menu_t *menu, int cursor)
{
    int rows = page_count(menu);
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

/* Move one row up or down, past headings, wrapping round the ends. */
static void step_cursor(bbc_menu_t *menu, int step)
{
    int rows = page_count(menu);
    int at = menu->cursor;

    for (int n = 0; n < rows; n++)
    {
        at = (at + step + rows) % rows;
        if (selectable(menu, at))
        {
            move_cursor(menu, at);
            return;
        }
    }
}

static void go_page(bbc_menu_t *menu, int page, int cursor)
{
    menu->page = page;
    menu->top = 0;
    move_cursor(menu, cursor);
}

/* Enter a page below this one; pop_page comes back to where it was. */
static void push_page(bbc_menu_t *menu, int page, int cursor)
{
    if (menu->depth < BBC_MENU_DEPTH)
    {
        menu->parent[menu->depth].page = menu->page;
        menu->parent[menu->depth].cursor = menu->cursor;
        menu->parent[menu->depth].top = menu->top;
        menu->depth++;
    }
    go_page(menu, page, cursor);
}

static void pop_page(bbc_menu_t *menu)
{
    if (menu->depth > 0)
    {
        menu->depth--;
        menu->page = menu->parent[menu->depth].page;
        menu->cursor = menu->parent[menu->depth].cursor;
        menu->top = menu->parent[menu->depth].top;
    }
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
    menu->depth = 0;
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
    if (menu->page == PAGE_BROWSE)
    {
        go_page(menu, PAGE_BROWSE, 0);
    }
    else
    {
        push_page(menu, PAGE_BROWSE, 0);
    }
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
    pop_page(menu);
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

/* Move to the next row after the cursor whose label starts with key. */
static void jump_to_letter(bbc_menu_t *menu, int key)
{
    int rows = page_count(menu);

    for (int i = 1; i <= rows; i++)
    {
        int at = (menu->cursor + i) % rows;
        row_t r;
        const char *label;

        page_row(menu, at, &r);
        label = r.label;
        while (*label == ' ')
        {
            label++;
        }
        if (r.kind != ROW_HEAD && r.kind != ROW_BLANK &&
            lower(label[0]) == lower((char)key))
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
        return BBC_MENU_KEY_ESC;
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

static bbc_menu_action_t main_key(bbc_menu_t *menu, int key, int *used)
{
    int item = menu->cursor;
    int drive = item == M_DRIVE1 || item == M_PROTECT1 ? 1 : 0;

    *used = 1;
    if (item == M_MACHINE && (key == BBC_MENU_KEY_LEFT || key == BBC_MENU_KEY_ENTER))
    {
        cycle_machine(menu, key == BBC_MENU_KEY_LEFT ? -1 : 1);
        return BBC_MENU_NONE;
    }
    if (item == M_REMOTE && key == BBC_MENU_KEY_ENTER)
    {
        menu->edit.net.remote = !menu->edit.net.remote;
        menu->running.net.remote = menu->edit.net.remote;
        return BBC_MENU_REMOTE;
    }
    if (item == M_FPS && key == BBC_MENU_KEY_ENTER)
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
        *used = 0;
        return BBC_MENU_NONE;
    }
    switch (item)
    {
    case M_RESUME:
        return BBC_MENU_RESUME;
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
        push_page(menu, PAGE_ROMS, 0);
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

static bbc_menu_action_t roms_key(bbc_menu_t *menu, int key, int *used)
{
    int target = row_target(menu->cursor);
    bbc_config_model_t *m = edit_model(menu);
    bbc_config_slot_t *slot =
        target >= T_SLOT0 ? &m->slot[target - T_SLOT0] : NULL;

    *used = 1;
    if (key == BBC_MENU_KEY_ENTER)
    {
        browse(menu, target);
    }
    else if (key == BBC_MENU_KEY_DELETE)
    {
        memset(target_path(menu, target), 0, BBC_CONFIG_PATH_MAX);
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
    else
    {
        *used = 0;
    }
    return BBC_MENU_NONE;
}

bbc_menu_action_t bbc_menu_key(bbc_menu_t *menu, int key)
{
    int visible = visible_rows(menu);
    int used = 0;
    bbc_menu_action_t action = BBC_MENU_NONE;
    row_t row;

    switch (key)
    {
    case BBC_MENU_KEY_UP:
        step_cursor(menu, -1);
        return BBC_MENU_NONE;
    case BBC_MENU_KEY_DOWN:
        step_cursor(menu, 1);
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
        move_cursor(menu, page_count(menu) - 1);
        return BBC_MENU_NONE;
    case BBC_MENU_KEY_ESC:
        return BBC_MENU_RESUME;
    case BBC_MENU_KEY_BACK:
        if (menu->depth == 0)
        {
            return BBC_MENU_RESUME;
        }
        pop_page(menu);
        menu->status[0] = '\0';
        return BBC_MENU_NONE;
    default:
        break;
    }
    page_row(menu, menu->cursor, &row);
    if (key == BBC_MENU_KEY_RIGHT || (key == BBC_MENU_KEY_LEFT && row.kind == ROW_TOGGLE))
    {
        key = BBC_MENU_KEY_ENTER;
    }
    else if (key == BBC_MENU_KEY_LEFT && !row.cycle)
    {
        return bbc_menu_key(menu, BBC_MENU_KEY_BACK);
    }
    if (page_count(menu) == 0)
    {
        return BBC_MENU_NONE;
    }
    if (row.enabled || key == BBC_MENU_KEY_DELETE)
    {
        switch (menu->page)
        {
        case PAGE_ROMS:
            action = roms_key(menu, key, &used);
            break;
        case PAGE_BROWSE:
            if (key == BBC_MENU_KEY_ENTER)
            {
                action = choose_entry(menu);
                used = 1;
            }
            break;
        default:
            action = main_key(menu, key, &used);
            break;
        }
    }
    if (!used && key > ' ' && key < 0x7F)
    {
        jump_to_letter(menu, key);
    }
    return action;
}

/* ---- Drawing ---- */

static void main_row(const bbc_menu_t *menu, int i, row_t *r)
{
    int d = i == M_DRIVE1 || i == M_PROTECT1 ? 1 : 0;
    const bbc_config_model_t *m = &menu->edit.model[menu->edit.machine];
    int elk = menu->edit.machine == BBC_MODEL_ELECTRON;
    char value[BBC_CONFIG_PATH_MAX];

    switch (i)
    {
    case M_RESUME:
        set_row(r, ROW_ITEM, "Resume", "");
        break;
    case M_MACHINE:
        (void)bbc_snprintf(value, sizeof(value), "< %s >",
                           bbc_config_model_title(menu->edit.machine));
        set_row(r, ROW_ITEM, "Machine", value);
        r->cycle = 1;
        break;
    case M_DRIVE0:
    case M_DRIVE1:
        set_row(r, ROW_SUBMENU, d == 0 ? "Drive 0" : "Drive 1",
                menu->edit.drive[d].path[0] != '\0'
                    ? base_name(menu->edit.drive[d].path)
                    : "(empty)");
        break;
    case M_PROTECT0:
    case M_PROTECT1:
        set_row(r, ROW_TOGGLE, "  Write protect", "");
        r->on = menu->edit.drive[d].write_protect;
        break;
    case M_MMB:
        if (menu->edit.mmb.path[0] != '\0' && menu->mmb_fault[0] != '\0')
        {
            (void)bbc_snprintf(value, sizeof(value), "%s  (%s)",
                               base_name(menu->edit.mmb.path),
                               menu->mmb_fault);
            set_row(r, ROW_SUBMENU, "MMC card", value);
            break;
        }
        set_row(r, ROW_SUBMENU, "MMC card",
                menu->edit.mmb.path[0] != '\0' ? base_name(menu->edit.mmb.path)
                                               : "(none)");
        break;
    case M_MMB_PROTECT:
        set_row(r, ROW_TOGGLE, "  Write protect", "");
        r->on = menu->edit.mmb.write_protect;
        break;
    case M_PLUS1:
    case M_PLUS3:
    case M_AP5:
        set_row(r, ROW_TOGGLE,
                i == M_PLUS1 ? "Electron Plus 1"
                : i == M_PLUS3 ? "Electron Plus 3"
                               : "Electron AP5",
                elk ? "" : "(Electron only)");
        r->on = elk && (m->expansions & board_flag(i)) != 0u;
        r->enabled = elk;
        break;
    case M_BOARD:
    {
        static const char *const k_names[BOARD_COUNT] = {
            "None", "Slogger RAM board, normal", "Slogger RAM board, turbo",
            "Slogger RAM board, 64K", "OSTC, switch off", "OSTC, switch on"};

        set_row(r, ROW_ITEM, "  Turbo board",
                elk ? k_names[board_choice(m)] : "(Electron only)");
        r->enabled = elk;
        break;
    }
    case M_UNRESTRICTED:
        set_row(r, ROW_TOGGLE, "  Unrestricted 2 MHz",
                !elk ? "(Electron only)"
                     : m->unrestricted != 0 ? "(not real hardware)" : "");
        r->on = elk && m->unrestricted != 0;
        r->enabled = elk;
        break;
    case M_ROMS:
        set_row(r, ROW_SUBMENU, "ROMs and RAM", "");
        break;
    case M_APPLY:
        set_row(r, ROW_ITEM, "Apply and reset",
                pending(menu) ? "(changes waiting)" : "");
        break;
    case M_BREAK:
        set_row(r, ROW_ITEM, "Press BREAK", "");
        break;
    case M_POWER:
        set_row(r, ROW_ITEM, "Power off and on", "");
        break;
    case M_REMOTE:
        set_row(r, ROW_TOGGLE, "Remote display",
                menu->edit.net.remote && menu->remote_info[0] != '\0'
                    ? menu->remote_info
                    : "");
        r->on = menu->edit.net.remote;
        break;
    case M_FPS:
        set_row(r, ROW_TOGGLE, "FPS counter", "");
        r->on = menu->edit.show_fps;
        break;
    default:
        set_row(r, ROW_ITEM, "Save settings", BBC_CONFIG_FILE);
        break;
    }
}

static void roms_row(const bbc_menu_t *menu, int i, row_t *r)
{
    const bbc_config_model_t *m = &menu->edit.model[menu->edit.machine];
    int target = row_target(i);
    char label[24];

    if (target == T_SYSTEM)
    {
        set_row(r, ROW_SUBMENU, "System ROM",
                m->system_rom[0] != '\0' ? m->system_rom : "(none)");
    }
    else if (target == T_FONT)
    {
        set_row(r, ROW_SUBMENU, "Character ROM",
                m->font_rom[0] != '\0' ? m->font_rom : "(none)");
    }
    else
    {
        int slot = target - T_SLOT0;
        const bbc_config_slot_t *s = &m->slot[slot];
        const char *builtin = bbc_config_slot_builtin(menu->edit.machine, slot);

        (void)bbc_snprintf(label, sizeof(label), "Slot %d", slot);
        set_row(r, ROW_SUBMENU, label,
                s->kind == BBC_SLOT_RAM   ? "sideways RAM"
                : s->kind == BBC_SLOT_ROM ? s->path
                : builtin != NULL         ? builtin
                                          : "(empty)");
    }
}

static void browse_row(const bbc_menu_t *menu, int i, row_t *r)
{
    const bbc_menu_entry_t *e = &menu->entries[i];
    char name[BBC_CONFIG_PATH_MAX + 2];

    (void)bbc_snprintf(name, sizeof(name), "%s%s", e->name,
                       e->is_dir ? "/" : "");
    set_row(r, ROW_ITEM, name, "");
}

static const char *base_name(const char *path)
{
    const char *slash = last_slash(path);

    return slash != NULL ? slash + 1 : path;
}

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

/* Put text at col, cut to the width left on the row. */
static void put_at(bbc_menu_t *menu, int row, int col, const char *text,
                   size_t room)
{
    size_t n = strlen(text);

    if (n > room)
    {
        n = room;
    }
    memcpy(&menu->text[row][col], text, n);
}

/* A value too long for its room shows its end, after "...". */
static void put_value(bbc_menu_t *menu, int row, int col, const char *value)
{
    size_t room = (size_t)(BBC_MENU_COLS - 1 - col);
    size_t n = strlen(value);

    if (n > room)
    {
        put_at(menu, row, col, "...", 3);
        put_at(menu, row, col + 3, value + n - (room - 3), room - 3);
    }
    else
    {
        put_at(menu, row, col, value, room);
    }
}

static void draw_row(bbc_menu_t *menu, int screen, const row_t *r, int selected)
{
    bbc_menu_cell_t cell = selected ? BBC_MENU_CELL_SELECTED
                                    : BBC_MENU_CELL_TEXT;
    bbc_menu_cell_t mark;

    if (r->kind == ROW_BLANK)
    {
        return;
    }
    if (r->kind == ROW_HEAD)
    {
        size_t n = strlen(r->label);

        put_row(menu, screen, BBC_MENU_CELL_HEAD, "");
        put_at(menu, screen, (int)(BBC_MENU_COLS - n) / 2, r->label, n);
        return;
    }
    if (!r->enabled)
    {
        cell = selected ? BBC_MENU_CELL_SELECTED_DIM : BBC_MENU_CELL_DISABLED;
    }
    put_row(menu, screen, cell, "");
    mark = r->on ? (selected ? BBC_MENU_CELL_SELECTED_ON : BBC_MENU_CELL_ON)
                 : (selected ? BBC_MENU_CELL_SELECTED_OFF : BBC_MENU_CELL_OFF);
    if (r->kind == ROW_TOGGLE)
    {
        menu->text[screen][MARK_COL] = r->on ? BBC_GLYPH_TICK : BBC_GLYPH_BOX;
        menu->cell[screen][MARK_COL] = (uint8_t)mark;
    }
    else if (r->kind == ROW_RADIO && r->on)
    {
        menu->text[screen][MARK_COL] = BBC_GLYPH_TICK;
        menu->cell[screen][MARK_COL] = (uint8_t)mark;
    }
    put_at(menu, screen, LABEL_COL, r->label, ARROW_COL - LABEL_COL - 1);
    if (r->kind == ROW_SUBMENU)
    {
        menu->text[screen][ARROW_COL] = BBC_GLYPH_ARROW;
    }
    put_value(menu, screen, VALUE_COL, r->value);
}

static const char *page_title(const bbc_menu_t *menu)
{
    return menu->page == PAGE_ROMS     ? "ROMs and RAM"
           : menu->page == PAGE_BROWSE ? "choose a file"
                                       : "main menu";
}

void bbc_menu_render(bbc_menu_t *menu)
{
    char line[BBC_MENU_COLS + 1];
    const char *machine = bbc_config_model_title(menu->running.machine);
    int visible = visible_rows(menu);
    int first = LIST_ROW;
    int rows = page_count(menu);

    for (int row = 0; row < BBC_MENU_ROWS; row++)
    {
        put_row(menu, row, BBC_MENU_CELL_TEXT, "");
    }
    (void)bbc_snprintf(line, sizeof(line), " %s%s - %s%s",
                       strncmp(machine, "Acorn", 5) == 0 ? "" : "Acorn ",
                       machine, page_title(menu), pending(menu) ? " *" : "");
    put_row(menu, 0, BBC_MENU_CELL_TITLE, line);
    if (menu->page == PAGE_BROWSE)
    {
        (void)bbc_snprintf(line, sizeof(line), " Folder: /%s", menu->folder);
        put_row(menu, first++, BBC_MENU_CELL_DIM, line);
    }
    for (int i = menu->top; i < rows && i < menu->top + visible; i++)
    {
        row_t r;

        page_row(menu, i, &r);
        draw_row(menu, first + i - menu->top, &r, i == menu->cursor);
    }
    if (rows == 0 && menu->page == PAGE_BROWSE)
    {
        put_row(menu, first, BBC_MENU_CELL_TEXT, "  (nothing here)");
    }
    if (menu->top > 0)
    {
        menu->text[1][BBC_MENU_COLS - 2] = BBC_GLYPH_UP;
    }
    if (menu->top + visible < rows)
    {
        menu->text[BBC_MENU_ROWS - 1][BBC_MENU_COLS - 2] = BBC_GLYPH_DOWN;
    }
    if (menu->page == PAGE_MAIN)
    {
        put_row(menu, BBC_MENU_ROWS - 2, BBC_MENU_CELL_DIM, menu->board_info);
    }
    put_at(menu, BBC_MENU_ROWS - 1, 1, menu->status, BBC_MENU_COLS - 4);
    menu->cell[BBC_MENU_ROWS - 1][0] = BBC_MENU_CELL_DIM;
}
