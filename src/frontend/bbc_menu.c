#include "bbc_menu.h"

#include "bbc_addon.h"
#include "bbc_canvas.h"
#include "bbc_cost.h"
#include "bbc_romindex.h"
#include "format.h"
#include "tube_cpu.h"

#include <stdlib.h>
#include <string.h>

enum
{
    PAGE_MAIN = 0,
    PAGE_MACHINE,
    PAGE_DRIVES,
    PAGE_MMC,
    PAGE_TAPE,
    PAGE_ROMS,
    PAGE_SLOTS,
    PAGE_RAM,
    PAGE_EXPANSIONS,
    PAGE_RESET,
    PAGE_DISPLAY,
    PAGE_SETTINGS,
    PAGE_BROWSE,
    PAGE_PICK,
    PAGE_INSERT_SLOT,
    PAGE_BOARD_ADD,
    PAGE_BOARD,
    PAGE_NOTICES,
    PAGE_HARDDISC,
    PAGE_JOYSTICKS,
    PAGE_PADKEYS,
    PAGE_SPEED,
    PAGE_UPGRADES,
    PAGE_CARTS,
    PAGE_STORAGE,
    PAGE_TUBE,
    PAGE_BUS,
    PAGE_CLOSE,
    PAGE_COUNT
};

/* What a row does. Rows that open a page have I_OPEN plus the page. */
enum
{
    I_NONE = 0,
    I_RESUME,
    I_KEEP,
    I_DISCARD,
    I_MACHINE,
    I_ATTACH,
    I_DETACH,
    I_PROTECT,
    I_REWIND,
    I_NEWTAPE,
    I_PLUS1,
    I_ELKSD64,
    I_ELKSD128,
    I_PLUS3,
    I_PLUS3_DFS,
    I_AP5,
    I_FIRSTBYTE,
    I_BOARD,
    I_UNRESTRICTED,
    I_APPLY,
    I_BREAK,
    I_POWER,
    I_REMOTE,
    I_CONTROL,
    I_NETWAIT,
    I_AUTOBOOT,
    I_ATTACH_BOOT,
    I_FPS,
    I_CPU_CLOCK,
    I_PICTURE,
    I_SCANLINES,
    I_SHOW_KEYBOARD,
    I_KEY_GHOSTING,
    I_STATUSBAR,
    I_FAN_PIN,
    I_CASE,
    I_FAN_ON,
    I_NOTICE, /* arg is the notice kind */
    I_SAVE,
    I_LOAD,
    I_DEFAULTS,
    I_ROM,
    I_PICK,
    I_PICK_EMPTY,
    I_PICK_RAM,
    I_UNKNOWN,
    I_INSERT,
    I_RAM_SIZE,
    I_BOARD_OPEN,
    I_CART_OPEN,
    I_CART_ADD,
    I_BOARD_ADD,
    I_BOARD_WP,
    I_BOARD_REMOVE,
    I_TUBE,          /* arg is a catalogue index, -1 for none */
    I_TUBE_EXTERNAL,
    I_JIM_SIZE,      /* arg is megabytes, 0 for none */
    I_AP5_NARROW,
    I_HD_ATTACH,     /* arg is the unit */
    I_MUSIC5000,
    I_BEEBSID,
    I_AMX,
    I_JOY_PORT,   /* arg is the port */
    I_JOY_SOURCE,
    I_JOY_DEADZONE,
    I_JOY_INVERT, /* arg is port * 2 + axis */
    I_JOY_FIRE,   /* arg is 0 or 1 */
    I_JOY_KEY,    /* arg is the key's index in bbc_joy_keys_t */
    I_PADKEY,     /* arg is the pad button */
    I_OVERCLOCK,
    I_FASTFWD,
    I_OPEN = 100
};

/* Units of the drives page: disc drives 0 and 1, then the MMC card. */
#define UNIT_MMB 2
#define UNIT_TAPE 3


/* What a file chosen in the browser is for. */
enum
{
    T_DRIVE0 = 0,
    T_DRIVE1,
    T_MMB,
    T_SYSTEM,
    T_FONT,
    T_SLOT0,
    /* The list of ROMs to insert, which then asks for a slot. */
    T_INSERT = T_SLOT0 + BBC_MACHINE_SLOT_COUNT,
    /* The ROM image of the cartridge in socket 0 or 1. */
    T_CART0,
    T_CART1,
    /* The cassette image. */
    T_TAPE,
    /* The client ROM of the second processor. */
    T_TUBE,
    /* ADFS hard disc images, one per unit. */
    T_HD0,
    T_HD_END = T_HD0 + BBC_CONFIG_HD_UNITS
};

static int target_is_slot(int target)
{
    return target >= T_SLOT0 && target < T_INSERT;
}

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
    /* What activating it does, and which of its kind it is. */
    int id;
    int arg;
    char label[BBC_MENU_COLS + 1];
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
    return item == I_PLUS1   ? ELK_EXP_PLUS1
           : item == I_PLUS3     ? ELK_EXP_PLUS3
           : item == I_FIRSTBYTE ? ELK_EXP_FIRSTBYTE
                                 : ELK_EXP_AP5;
}

static bbc_config_model_t *edit_model(bbc_menu_t *menu);
static int edge_index(const bbc_config_model_t *m, const char *id);

/* Whether choosing the row keeps the fitted set legal. A row that the table
 * refuses is greyed, so this holds the line for any other route to it. */
static int row_change_ok(bbc_menu_t *menu, const row_t *r)
{
    const bbc_config_model_t *m = edit_model(menu);
    bbc_item_t item;
    int on;

    switch (r->id)
    {
    case I_PLUS1:
    case I_PLUS3:
    case I_AP5:
    case I_FIRSTBYTE:
        item = r->id == I_PLUS1 ? BBC_ITEM_PLUS1
               : r->id == I_PLUS3 ? BBC_ITEM_PLUS3
               : r->id == I_AP5   ? BBC_ITEM_AP5
                                  : BBC_ITEM_FIRSTBYTE;
        on = (m->expansions & board_flag(r->id)) == 0u;
        break;
    case I_ELKSD64:
    case I_ELKSD128:
        item = r->id == I_ELKSD64 ? BBC_ITEM_ELKSD64 : BBC_ITEM_ELKSD128;
        on = edge_index(m, bbc_item_id(item)) < 0;
        break;
    case I_TUBE:
        item = BBC_ITEM_TUBE;
        on = r->arg >= 0;
        break;
    case I_JIM_SIZE:
        item = BBC_ITEM_JIM;
        on = r->arg > 0;
        break;
    case I_MUSIC5000:
        item = BBC_ITEM_MUSIC5000;
        on = m->music5000 == 0;
        break;
    case I_BEEBSID:
        item = BBC_ITEM_BEEBSID;
        on = m->beebsid == 0;
        break;
    case I_AMX:
        item = BBC_ITEM_AMX;
        on = m->amx_mouse == 0;
        break;
    default:
        return 1;
    }
    return bbc_config_change_check(m, menu->edit.machine, item, on, NULL) ==
           BBC_COMPAT_OK;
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

static const char *const k_boards[BOARD_COUNT] = {
    "None", "Slogger RAM board, normal", "Slogger RAM board, turbo",
    "Slogger RAM board, 64K", "OSTC, switch off", "OSTC, switch on"};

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

static void main_row(const bbc_menu_t *menu, int i, row_t *r);
static void notice_row(const bbc_menu_t *menu, int i, row_t *r);
static void joy_row(const bbc_menu_t *menu, int i, row_t *r);
static void joy_change(bbc_menu_t *menu, const row_t *r);
static void padkey_row(const bbc_menu_t *menu, int i, row_t *r);
static void harddisc_row(const bbc_menu_t *menu, int i, row_t *r);
static void machine_row(const bbc_menu_t *menu, int i, row_t *r);
static void drives_row(const bbc_menu_t *menu, int i, row_t *r);
static void mmc_row(const bbc_menu_t *menu, int i, row_t *r);
static void tape_row(const bbc_menu_t *menu, int i, row_t *r);
static void roms_row(const bbc_menu_t *menu, int i, row_t *r);
static void slots_row(const bbc_menu_t *menu, int i, row_t *r);
static int ram_count(const bbc_menu_t *menu);
static int expansion_rows(const bbc_menu_t *menu);
static void tube_choose(bbc_config_model_t *m, int index);
static void rom_value(const bbc_menu_t *menu, const char *path, row_t *r);
static int board_rows(const bbc_menu_t *menu);
static void fitted_row(const bbc_menu_t *menu, int i, row_t *r);
static void cart_row(const bbc_menu_t *menu, int i, row_t *r);
static bbc_config_board_t *sel_board(bbc_menu_t *menu);
static int boards_offered(const bbc_menu_t *menu, const bbc_board_t **out);
static void ram_row(const bbc_menu_t *menu, int i, row_t *r);
static int main_count(const bbc_menu_t *menu);
static int roms_count(const bbc_menu_t *menu);
static int upgrades_count(const bbc_menu_t *menu);
static void upgrades_row(const bbc_menu_t *menu, int i, row_t *r);
static void expansions_row(const bbc_menu_t *menu, int i, row_t *r);
static void storage_row(const bbc_menu_t *menu, int i, row_t *r);
static int tube_rows(const bbc_menu_t *menu);
static int bus_rows(const bbc_menu_t *menu);
static void tube_row(const bbc_menu_t *menu, int i, row_t *r);
static void bus_row(const bbc_menu_t *menu, int i, row_t *r);
static void edge_toggle(bbc_config_model_t *m, const char *id);
static void small_row(const bbc_menu_t *menu, int i, row_t *r);
static void browse_row(const bbc_menu_t *menu, int i, row_t *r);
static void pick_row(const bbc_menu_t *menu, int i, row_t *r);
static int pick_extra(const bbc_menu_t *menu);
static bbc_slot_rule_t slot_rule(const bbc_menu_t *menu, int slot, int insert,
                                 const char **why);
static int pick_offered(const bbc_menu_t *menu);
static int pick_unknown_rows(const bbc_menu_t *menu);
static void insert_row(const bbc_menu_t *menu, int i, row_t *r);
static int board_page_count(const bbc_menu_t *menu);
static void board_add_row(const bbc_menu_t *menu, int i, row_t *r);
static void board_row(const bbc_menu_t *menu, int i, row_t *r);
static void speed_row(const bbc_menu_t *menu, int i, row_t *r);

/* Most boards the add page can list. */
#define BOARD_OFFER_MAX 32

/* Rows on the pages built from a fixed list. */
enum
{
    MAIN_ROWS = 12,
    MACHINE_ROWS = BBC_CONFIG_MODELS,
    DRIVES_ROWS = 12,
    MMC_ROWS = 4,
    TAPE_ROWS = 5,
    /* The Electron's boards, before the second processor rows. */
    ELK_EXPANSION_ROWS = 8,
    STORAGE_ROWS = 4,
    RESET_ROWS = 3,
    DISPLAY_ROWS = 15,
    SETTINGS_ROWS = 3,
    /* Sources, source type, dead zone, 4 inversions, 2 fire buttons, 6 keys,
     * the pad key list, then one live line per pad. */
    JOY_ROWS = 2 + 2 + 4 + 2 + 6 + 1 + 1 + 2,
    SPEED_ROWS = 2,
    CLOSE_ROWS = 3
};

static int page_count(const bbc_menu_t *menu)
{
    switch (menu->page)
    {
    case PAGE_MACHINE:
        return MACHINE_ROWS;
    case PAGE_DRIVES:
        return DRIVES_ROWS;
    case PAGE_MMC:
        return MMC_ROWS;
    case PAGE_TAPE:
        return TAPE_ROWS;
    case PAGE_ROMS:
        return roms_count(menu);
    case PAGE_SLOTS:
        return 1 + BBC_MACHINE_SLOT_COUNT;
    case PAGE_RAM:
        return ram_count(menu);
    case PAGE_UPGRADES:
        return upgrades_count(menu);
    case PAGE_CARTS:
        return board_rows(menu);
    case PAGE_EXPANSIONS:
        return expansion_rows(menu);
    case PAGE_STORAGE:
        return STORAGE_ROWS;
    case PAGE_TUBE:
        return tube_rows(menu);
    case PAGE_BUS:
        return bus_rows(menu);
    case PAGE_RESET:
        return RESET_ROWS;
    case PAGE_DISPLAY:
        return DISPLAY_ROWS;
    case PAGE_SETTINGS:
        return SETTINGS_ROWS;
    case PAGE_CLOSE:
        return CLOSE_ROWS;
    case PAGE_BROWSE:
        return menu->entry_count;
    case PAGE_PICK:
        return pick_extra(menu) + pick_offered(menu) + pick_unknown_rows(menu);
    case PAGE_INSERT_SLOT:
        return menu->slot_count;
    case PAGE_BOARD_ADD:
    case PAGE_BOARD:
        return board_page_count(menu);
    case PAGE_NOTICES:
        return BBC_NOTICE_KINDS;
    case PAGE_HARDDISC:
        return BBC_CONFIG_HD_UNITS;
    case PAGE_JOYSTICKS:
        return JOY_ROWS;
    case PAGE_PADKEYS:
        return BBC_PAD_BUTTONS;
    case PAGE_SPEED:
        return SPEED_ROWS;
    default:
        return main_count(menu);
    }
}

static void page_row(const bbc_menu_t *menu, int i, row_t *r)
{
    switch (menu->page)
    {
    case PAGE_MACHINE:
        machine_row(menu, i, r);
        break;
    case PAGE_DRIVES:
        drives_row(menu, i, r);
        break;
    case PAGE_MMC:
        mmc_row(menu, i, r);
        break;
    case PAGE_TAPE:
        tape_row(menu, i, r);
        break;
    case PAGE_ROMS:
        roms_row(menu, i, r);
        break;
    case PAGE_SLOTS:
        slots_row(menu, i, r);
        break;
    case PAGE_RAM:
        ram_row(menu, i, r);
        break;
    case PAGE_UPGRADES:
        upgrades_row(menu, i, r);
        break;
    case PAGE_CARTS:
        cart_row(menu, i, r);
        break;
    case PAGE_EXPANSIONS:
        expansions_row(menu, i, r);
        break;
    case PAGE_STORAGE:
        storage_row(menu, i, r);
        break;
    case PAGE_TUBE:
        tube_row(menu, i, r);
        break;
    case PAGE_BUS:
        bus_row(menu, i, r);
        break;
    case PAGE_RESET:
    case PAGE_DISPLAY:
    case PAGE_SETTINGS:
    case PAGE_CLOSE:
        small_row(menu, i, r);
        break;
    case PAGE_BROWSE:
        browse_row(menu, i, r);
        break;
    case PAGE_PICK:
        pick_row(menu, i, r);
        break;
    case PAGE_INSERT_SLOT:
        insert_row(menu, i, r);
        break;
    case PAGE_BOARD_ADD:
        board_add_row(menu, i, r);
        break;
    case PAGE_BOARD:
        board_row(menu, i, r);
        break;
    case PAGE_NOTICES:
        notice_row(menu, i, r);
        break;
    case PAGE_HARDDISC:
        harddisc_row(menu, i, r);
        break;
    case PAGE_JOYSTICKS:
        joy_row(menu, i, r);
        break;
    case PAGE_PADKEYS:
        padkey_row(menu, i, r);
        break;
    case PAGE_SPEED:
        speed_row(menu, i, r);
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

static void step_cursor(bbc_menu_t *menu, int step);

/* Land on a row that can be chosen, not a heading or a gap. */
static void settle_cursor(bbc_menu_t *menu)
{
    if (page_count(menu) > 0 && !selectable(menu, menu->cursor))
    {
        step_cursor(menu, 1);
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

/* The row of a list of choices that is the current one, or 0. */
static int current_choice(const bbc_menu_t *menu)
{
    int count = page_count(menu);

    if (menu->page != PAGE_MACHINE && menu->page != PAGE_PICK)
    {
        return 0;
    }
    for (int i = 0; i < count; i++)
    {
        row_t r;

        page_row(menu, i, &r);
        if (r.kind == ROW_RADIO && r.on && r.enabled)
        {
            return i;
        }
    }
    return 0;
}

/* Open a page with the cursor on cursor, or, when that is the top, on the
 * current choice if the page is a list of them. */
static void go_page(bbc_menu_t *menu, int page, int cursor)
{
    menu->page = page;
    menu->top = 0;
    if (cursor == 0)
    {
        cursor = current_choice(menu);
    }
    move_cursor(menu, cursor);
    settle_cursor(menu);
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
    menu->host = *bbc_host_reference();
    menu->list = list;
    menu->list_context = list_context;
}

void bbc_menu_set_reader(bbc_menu_t *menu, bbc_menu_read_fn read,
                         void *context)
{
    menu->read = read;
    menu->read_context = context;
}

/* Remember the pins chosen for the next start. */
static void keep_for_later(bbc_menu_t *menu)
{
    menu->later = 1;
    menu->later_fan_pin = menu->edit.fan.pin;
    menu->later_case = menu->edit.case_;
}

void bbc_menu_restore_defaults(bbc_menu_t *menu)
{
    bbc_config_net_t net = menu->edit.net;

    menu->later = 0;
    bbc_config_defaults(&menu->edit);
    menu->edit.net = net;
    menu->staged = 0;
    bbc_menu_set_status(menu, "Defaults restored; network settings kept. Apply to use them, Save to keep them.");
}

void bbc_menu_replace_edit(bbc_menu_t *menu, const bbc_config_t *config)
{
    menu->edit = *config;
    menu->staged = 0;
    menu->later = 0;
    bbc_menu_set_status(menu, "Saved settings loaded. Apply to use them.");
}

void bbc_menu_stage(bbc_menu_t *menu, const bbc_config_t *config)
{
    menu->edit = *config;
    menu->staged = 1;
}

void bbc_menu_unstage(bbc_menu_t *menu)
{
    menu->staged = 0;
}

void bbc_menu_set_busy(bbc_menu_t *menu, bbc_menu_busy_fn busy, void *context)
{
    menu->busy = busy;
    menu->busy_context = context;
}

/* Every few files read, tell the host how far the scan is. The scan runs to
 * the end before keys are read again, and keys pressed meanwhile are dropped,
 * so the line says so. */
#define BUSY_EVERY 16
#define BUSY_KEYS "Keys are ignored until it ends"

static void scan_progress(void *context, int reads)
{
    bbc_menu_t *menu = context;
    char line[80];

    if (menu->busy != NULL && reads % BUSY_EVERY == 0)
    {
        bbc_snprintf(line, sizeof(line), "Looking for ROMs: %d files. " BUSY_KEYS,
                     reads);
        menu->busy(menu->busy_context, line);
    }
}

static void release_scan(bbc_menu_t *menu)
{
    if (menu->scan != NULL)
    {
        bbc_romscan_free(menu->scan);
    }
    free(menu->scan);
    free(menu->pick);
    free(menu->unknown);
    menu->scan = NULL;
    menu->pick = NULL;
    menu->unknown = NULL;
    menu->pick_count = 0;
    menu->unknown_count = 0;
    menu->scanned = 0;
}

bbc_menu_action_t bbc_menu_close_request(bbc_menu_t *menu)
{
    if (!pending(menu))
    {
        return BBC_MENU_RESUME;
    }
    if (menu->page == PAGE_CLOSE)
    {
        /* Asked again at the prompt: keep them. */
        menu->keep = 1;
        return BBC_MENU_RESUME;
    }
    menu->depth = 0;
    go_page(menu, PAGE_MAIN, 0);
    push_page(menu, PAGE_CLOSE, 1);
    menu->status[0] = '\0';
    return BBC_MENU_NONE;
}

/* Whether two settings write the same file. */
static int config_same(const bbc_config_t *a, const bbc_config_t *b)
{
    static char ta[8192], tb[8192];
    int na = bbc_config_format(a, ta, sizeof(ta));
    int nb = bbc_config_format(b, tb, sizeof(tb));

    return na > 0 && na == nb && memcmp(ta, tb, (size_t)na) == 0;
}

void bbc_menu_open(bbc_menu_t *menu, const bbc_config_t *running)
{
    bbc_config_t waiting = menu->edit;

    /* A staged change that took effect some other way is nothing to keep. */
    if (menu->staged && config_same(&menu->edit, running))
    {
        menu->staged = 0;
    }
    int keep = menu->keep;

    menu->keep = 0;
    menu->running = *running;
    menu->edit = menu->staged ? waiting : *running;
    if (menu->later && !menu->staged)
    {
        menu->edit.fan.pin = menu->later_fan_pin;
        menu->edit.case_ = menu->later_case;
    }
    if (keep && !menu->staged)
    {
        /* What was kept for later: the changes that need a reset. */
        menu->edit.machine = waiting.machine;
        menu->edit.mmb = waiting.mmb;
        memcpy(menu->edit.model, waiting.model, sizeof(menu->edit.model));
    }
    menu->status[0] = '\0';
    menu->depth = 0;
    release_scan(menu);
    go_page(menu, PAGE_MAIN, 0);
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

void bbc_menu_set_tape(bbc_menu_t *menu, const char *path)
{
    set_text(menu->edit.tape, BBC_CONFIG_PATH_MAX, path);
    set_text(menu->running.tape, BBC_CONFIG_PATH_MAX, path);
}

void bbc_menu_set_tape_note(bbc_menu_t *menu, const char *text)
{
    set_text(menu->tape_note, sizeof(menu->tape_note), text);
}

void bbc_menu_set_mmb_fault(bbc_menu_t *menu, const char *text)
{
    set_text(menu->mmb_fault, sizeof(menu->mmb_fault), text);
}

void bbc_menu_set_control_info(bbc_menu_t *menu, const char *text)
{
    set_text(menu->control_info, sizeof(menu->control_info), text);
}

void bbc_menu_set_clock_source(bbc_menu_t *menu, bbc_clock_source_t source)
{
    menu->clock_source = source;
}

void bbc_menu_set_remote_info(bbc_menu_t *menu, const char *text)
{
    set_text(menu->remote_info, sizeof(menu->remote_info), text);
}

void bbc_menu_set_fastfwd(bbc_menu_t *menu, bbc_fastfwd_t mode)
{
    menu->edit.fastfwd = mode;
    menu->running.fastfwd = mode;
}

void bbc_menu_set_overclock(bbc_menu_t *menu, bbc_model_t machine,
                            bbc_overclock_t rate)
{
    menu->edit.model[machine].overclock = rate;
    menu->running.model[machine].overclock = rate;
}

void bbc_menu_set_host(bbc_menu_t *menu, const bbc_host_t *host)
{
    menu->host = *host;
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

static int has_suffix(const char *name, const char *suffix);
static int has_mmb_suffix(const char *name)
{
    size_t n = strlen(name);

    return n > 4 && lower(name[n - 4]) == '.' && lower(name[n - 3]) == 'm' &&
           lower(name[n - 2]) == 'm' && lower(name[n - 1]) == 'b';
}

/* Tape images: UEF, CSW, WAV recordings and the text capture format. */
static int has_tape_suffix(const char *name)
{
    static const char *const ext[] = {".uef", ".csw", ".wav", ".cass"};
    size_t n = strlen(name);

    for (size_t i = 0; i < sizeof(ext) / sizeof(ext[0]); i++)
    {
        size_t e = strlen(ext[i]);

        if (n > e && compare_nocase(name + n - e, ext[i]) == 0)
        {
            return 1;
        }
    }
    return 0;
}

static int has_suffix(const char *name, const char *suffix)
{
    size_t n = strlen(name);
    size_t k = strlen(suffix);

    if (n <= k)
    {
        return 0;
    }
    for (size_t i = 0; i < k; i++)
    {
        if (lower(name[n - k + i]) != suffix[i])
        {
            return 0;
        }
    }
    return 1;
}

static void add_entry(void *list, const char *name, int is_dir, size_t size)
{
    bbc_menu_t *menu = list;
    bbc_menu_entry_t *e;
    bbc_disc_layout_t layout;
    int sides;

    (void)size;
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
    if (!is_dir && menu->target == T_TAPE && !has_tape_suffix(name))
    {
        return;
    }
    if (!is_dir && menu->target >= T_HD0 && menu->target < T_HD_END &&
        !has_suffix(name, ".dat"))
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

static bbc_menu_action_t tape_changed(bbc_menu_t *menu)
{
    set_text(menu->running.tape, BBC_CONFIG_PATH_MAX, menu->edit.tape);
    return BBC_MENU_TAPE;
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
    case T_TAPE:
        return menu->edit.tape;
    case T_SYSTEM:
        return m->system_rom;
    case T_FONT:
        return m->font_rom;
    case T_CART0:
    case T_CART1:
        return m->cart[target - T_CART0].rom;
    case T_TUBE:
        return m->tube_rom;
    case T_HD0 + 0: case T_HD0 + 1: case T_HD0 + 2: case T_HD0 + 3:
    case T_HD0 + 4: case T_HD0 + 5: case T_HD0 + 6: case T_HD0 + 7:
        return m->hd_image[target - T_HD0];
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
    else if (menu->folder[0] != '\0')
    {
        set_text(folder, sizeof(folder), menu->folder);
    }
    else
    {
        /* The first time: where the card keeps this kind of file. */
        (void)bbc_snprintf(folder, sizeof(folder), "%s/%s",
                           BBC_CONFIG_SOFTWARE_FOLDER,
                           target == T_MMB    ? "mmc"
                           : target >= T_HD0  ? "scsi"
                           : target == T_TAPE ? "tapes"
                                              : "discs");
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
    if (menu->page == PAGE_PICK)
    {
        pop_page(menu);
    }
    if (menu->target == T_TAPE)
    {
        return tape_changed(menu);
    }
    if (menu->target <= T_DRIVE1)
    {
        menu->drive = menu->target - T_DRIVE0;
        menu->running.drive[menu->drive] = menu->edit.drive[menu->drive];
        return menu->boot_after && menu->target == T_DRIVE0
                   ? BBC_MENU_DRIVE_BOOT
                   : BBC_MENU_DRIVE;
    }
    if (target_is_slot(menu->target))
    {
        bbc_config_slot_t *s = &edit_model(menu)->slot[menu->target - T_SLOT0];

        s->kind = BBC_SLOT_ROM;
        s->carrier[0] = '\0';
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
        return (shift ? 'A' : 'a') + (int)(usage - 0x04u);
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

/* The machines in the order they were made. */
static bbc_model_t machine_order(int i)
{
    static const bbc_model_t order[BBC_CONFIG_MODELS] = {
        BBC_MODEL_B, BBC_MODEL_BPLUS, BBC_MODEL_MASTER128,
        BBC_MODEL_ELECTRON};

    return order[i];
}

/* ---- ROM lists ---- */

/* The folder the scan starts in. */
static const char *rom_root(const bbc_menu_t *menu)
{
    return menu->edit.rom_folder[0] != '\0' ? menu->edit.rom_folder
                                             : BBC_CONFIG_ROM_FOLDER;
}

/* Add the ROMs in the folder a configured ROM sits in. */
static void scan_beside(bbc_menu_t *menu, const char *rom)
{
    const char *slash = last_slash(rom);

    if (slash != NULL && slash - rom < BBC_ROMSCAN_PATH)
    {
        char folder[BBC_CONFIG_PATH_MAX];

        memcpy(folder, rom, (size_t)(slash - rom));
        folder[slash - rom] = '\0';
        (void)bbc_romscan_folder(menu->scan, menu->list, menu->read,
                                 menu->read_context, folder, 0);
    }
}

/* Find the ROM images on the card: below the ROM folder, in the root of the
 * card, and beside each ROM the configuration names. Once per opening. */
/* The index of ROMs on the card, or NULL if there is none this version
 * reads. */
static bbc_romscan_t *load_index(bbc_menu_t *menu)
{
    bbc_romscan_t *known = calloc(1, sizeof(*known));
    size_t cap = 1u << 20;
    uint8_t *text = malloc(cap);
    size_t got = 0;
    int ok = 0;

    (void)bbc_snprintf(menu->index_path, sizeof(menu->index_path),
                       "%s/" BBC_ROMINDEX_FILE, rom_root(menu));
    if (known != NULL && text != NULL &&
        menu->read(menu->read_context, menu->index_path, text, cap, &got) == 0)
    {
        ok = bbc_romindex_parse(known, (const char *)text, got) == 0;
    }
    free(text);
    if (!ok && known != NULL)
    {
        bbc_romscan_free(known);
        free(known);
        known = NULL;
    }
    return known;
}

char *bbc_menu_take_index(bbc_menu_t *menu, size_t *len, const char **path)
{
    size_t need;
    char *text;

    if (!menu->index_dirty || menu->scan == NULL)
    {
        return NULL;
    }
    menu->index_dirty = 0;
    need = bbc_romindex_format(menu->scan, NULL, 0);
    text = malloc(need + 1u);
    if (text == NULL)
    {
        return NULL;
    }
    *len = bbc_romindex_format(menu->scan, text, need + 1u);
    *path = menu->index_path;
    return text;
}

static void scan_card(bbc_menu_t *menu)
{
    bbc_romscan_t *known;

    if (menu->scanned)
    {
        return;
    }
    menu->scanned = 1;
    if (menu->list == NULL || menu->read == NULL)
    {
        return;
    }
    menu->scan = calloc(1, sizeof(*menu->scan));
    if (menu->scan == NULL)
    {
        return;
    }
    bbc_romscan_clear(menu->scan);
    known = load_index(menu);
    menu->scan->index = known;
    menu->scan->progress = scan_progress;
    menu->scan->progress_context = menu;
    if (menu->busy != NULL)
    {
        menu->busy(menu->busy_context, "Looking for ROMs. " BUSY_KEYS);
    }
    (void)bbc_romscan_folder(menu->scan, menu->list, menu->read,
                             menu->read_context, rom_root(menu), 2);
    (void)bbc_romscan_folder(menu->scan, menu->list, menu->read,
                             menu->read_context, "", 0);
    for (int i = 0; i < BBC_CONFIG_MODELS; i++)
    {
        const bbc_config_model_t *m = &menu->edit.model[i];

        scan_beside(menu, m->system_rom);
        scan_beside(menu, m->font_rom);
        for (int s = 0; s < BBC_MACHINE_SLOT_COUNT; s++)
        {
            if (m->slot[s].kind == BBC_SLOT_ROM)
            {
                scan_beside(menu, m->slot[s].path);
            }
        }
    }
    bbc_romscan_sort(menu->scan);
    menu->scan->progress = NULL;
    menu->scan->index = NULL;
    /* New ROMs, or ROMs the index lists that are gone, mean a new index. */
    menu->index_dirty = known == NULL ? menu->scan->count > 0
                                      : menu->scan->fresh > 0 ||
                                        menu->scan->count - menu->scan->fresh <
                                            known->count;
    if (known != NULL)
    {
        bbc_romscan_free(known);
        free(known);
    }
    if (menu->busy != NULL)
    {
        menu->busy(menu->busy_context, NULL);
    }
    (void)bbc_snprintf(menu->log, sizeof(menu->log), "card scanned: %d ROMs",
                       menu->scan->count);
    menu->log_pending = 1;
}

/* Whether a system ROM image of this size can run the machine. */
static int system_fits(bbc_model_t machine, size_t size)
{
    return machine == BBC_MODEL_MASTER128 ? size == 0x4000u || size == 0x20000u
                                          : size == 0x4000u || size == 0x8000u;
}

/* The machine as the ROM catalogue names it, and as a short name. */
static unsigned machine_bit(bbc_model_t machine)
{
    return machine == BBC_MODEL_B        ? BBC_ROMSCAN_B
           : machine == BBC_MODEL_BPLUS  ? BBC_ROMSCAN_BPLUS
           : machine == BBC_MODEL_MASTER128 ? BBC_ROMSCAN_MASTER
                                            : BBC_ROMSCAN_ELECTRON;
}

static const char *machine_name(bbc_model_t machine)
{
    return machine == BBC_MODEL_B         ? "Model B"
           : machine == BBC_MODEL_BPLUS   ? "Model B+"
           : machine == BBC_MODEL_MASTER128 ? "Master 128"
                                            : "Electron";
}

/* Whether a ROM is the kind the target takes. */
static int pick_kind(const bbc_menu_t *menu, const bbc_romscan_entry_t *e)
{
    if (menu->target == T_SYSTEM)
    {
        return e->info.kind == BBC_ROMSCAN_SYSTEM &&
               system_fits(menu->edit.machine, e->info.size);
    }
    if (menu->target == T_TUBE)
    {
        const char *id = menu->edit.model[menu->edit.machine].tube;
        const char *family = strcmp(id, "z80") == 0     ? "z80"
                             : strcmp(id, "6809") == 0  ? "6809"
                             : strcmp(id, "80186") == 0 ? "80186"
                             : strcmp(id, "arm2") == 0  ? "arm2"
                                                        : "6502";

        return e->info.kind == BBC_ROMSCAN_TUBE &&
               strcmp(e->info.version, family) == 0;
    }
    return menu->target == T_FONT ? e->info.kind == BBC_ROMSCAN_CHAR
                                  : e->info.kind == BBC_ROMSCAN_SIDEWAYS;
}

/* A ROM is offered only when it is known to work on the machine edited. */
static int pick_wanted(const bbc_menu_t *menu, const bbc_romscan_entry_t *e)
{
    return pick_kind(menu, e) &&
           (e->info.machines & machine_bit(menu->edit.machine)) != 0u;
}

/* The scanned ROM at path, if the scan found it. */
static const bbc_romscan_entry_t *scan_exact(const bbc_menu_t *menu,
                                             const char *path)
{
    for (int i = 0; menu->scan != NULL && i < menu->scan->count; i++)
    {
        if (strcmp(menu->scan->entry[i].path, path) == 0)
        {
            return &menu->scan->entry[i];
        }
    }
    return NULL;
}

/* The path may name the ROM as the other card layout does, with or without
 * the ROM folder in front, as the platform reads it. */
static const bbc_romscan_entry_t *scan_find(const bbc_menu_t *menu,
                                            const char *path)
{
    const char *folder = rom_root(menu);
    size_t n = strlen(folder);
    char other[BBC_CONFIG_PATH_MAX];
    const bbc_romscan_entry_t *e = scan_exact(menu, path);

    if (e != NULL)
    {
        return e;
    }
    if (strncmp(path, folder, n) == 0 && path[n] == '/')
    {
        return scan_exact(menu, path + n + 1);
    }
    if (strchr(path, '/') == NULL)
    {
        (void)bbc_snprintf(other, sizeof(other), "%s/%s", folder, path);
        return scan_exact(menu, other);
    }
    return NULL;
}

/* Why a configured ROM cannot be used on the machine edited: "not a known ROM" or
 * "not for <machine>", or NULL if it can, or the scan did not find it. */
static const char *rom_problem(const bbc_menu_t *menu, const char *path,
                               char *text, size_t cap)
{
    const bbc_romscan_entry_t *e = path[0] != '\0' ? scan_find(menu, path) : NULL;

    if (e == NULL || (e->info.machines & machine_bit(menu->edit.machine)) != 0u)
    {
        return NULL;
    }
    if (e->info.machines == 0u)
    {
        return "not a known ROM";
    }
    (void)bbc_snprintf(text, cap, "not for %s", machine_name(menu->edit.machine));
    return text;
}

/* The first ROM of the machine edited that cannot be used on it, or NULL.
 * text holds the reason, and name the ROM's path. */
static const char *first_bad_rom(const bbc_menu_t *menu, char *text, size_t cap,
                                 const char **name)
{
    const bbc_config_model_t *m = &menu->edit.model[menu->edit.machine];
    const char *why = rom_problem(menu, m->system_rom, text, cap);

    *name = m->system_rom;
    if (why == NULL && menu->edit.machine != BBC_MODEL_ELECTRON)
    {
        *name = m->font_rom;
        why = rom_problem(menu, m->font_rom, text, cap);
    }
    for (int s = 0; why == NULL && s < BBC_MACHINE_SLOT_COUNT; s++)
    {
        if (m->slot[s].kind == BBC_SLOT_ROM)
        {
            *name = m->slot[s].path;
            why = rom_problem(menu, m->slot[s].path, text, cap);
        }
    }
    return why;
}

/* first_bad_rom for Apply. Without a scan of the card from this opening,
 * only the configured ROMs are read: scanning the whole card takes tens of
 * seconds on a large ROM tree. */
static const char *check_roms(bbc_menu_t *menu, char *text, size_t cap,
                              const char **name)
{
    const bbc_config_model_t *m = &menu->edit.model[menu->edit.machine];
    bbc_romscan_t *scan;
    const char *why;

    if (menu->scanned || menu->read == NULL)
    {
        return first_bad_rom(menu, text, cap, name);
    }
    scan = calloc(1, sizeof(*scan));
    if (scan == NULL)
    {
        return NULL;
    }
    bbc_romscan_clear(scan);
    if (m->system_rom[0] != '\0')
    {
        (void)bbc_romscan_add_path(scan, menu->read, menu->read_context,
                                   m->system_rom);
    }
    if (m->font_rom[0] != '\0')
    {
        (void)bbc_romscan_add_path(scan, menu->read, menu->read_context,
                                   m->font_rom);
    }
    for (int s = 0; s < BBC_MACHINE_SLOT_COUNT; s++)
    {
        if (m->slot[s].kind == BBC_SLOT_ROM && m->slot[s].path[0] != '\0')
        {
            (void)bbc_romscan_add_path(scan, menu->read, menu->read_context,
                                       m->slot[s].path);
        }
    }
    menu->scan = scan;
    why = first_bad_rom(menu, text, cap, name);
    /* A reason in text outlives the scan; name points into the config. */
    menu->scan = NULL;
    bbc_romscan_free(scan);
    free(scan);
    return why;
}

/* Describe the ROM list for the log: what is offered and what is unknown. */
static void log_pick(bbc_menu_t *menu)
{
    size_t at;

    at = (size_t)bbc_snprintf(menu->log, sizeof(menu->log),
                              "rom list for %s: %d offered",
                              machine_name(menu->edit.machine),
                              menu->pick_count);
    for (int i = 0; i < menu->pick_count && at + 24u < sizeof(menu->log); i++)
    {
        at += (size_t)bbc_snprintf(
            menu->log + at, sizeof(menu->log) - at, " [%s]",
            base_name(menu->scan->entry[menu->pick[i]].path));
    }
    (void)bbc_snprintf(menu->log + at, sizeof(menu->log) - at,
                       ", %d unknown", menu->unknown_count);
    menu->log_pending = 1;
}

const char *bbc_menu_take_log(bbc_menu_t *menu)
{
    if (!menu->log_pending)
    {
        return NULL;
    }
    menu->log_pending = 0;
    menu->log[sizeof(menu->log) - 1u] = '\0';
    return menu->log;
}

/* Open the list of detected ROMs for what target is a ROM for: the ones that
 * work on the machine, then the ones nothing is known about. */
static void open_pick(bbc_menu_t *menu, int target)
{
    scan_card(menu);
    menu->target = target;
    menu->pick_count = 0;
    menu->unknown_count = 0;
    free(menu->pick);
    free(menu->unknown);
    menu->pick = NULL;
    menu->unknown = NULL;
    if (menu->scan != NULL && menu->scan->count > 0)
    {
        size_t n = (size_t)menu->scan->count;

        menu->pick = malloc(n * sizeof(*menu->pick));
        menu->unknown = malloc(n * sizeof(*menu->unknown));
        if (menu->pick == NULL || menu->unknown == NULL)
        {
            free(menu->pick);
            free(menu->unknown);
            menu->pick = menu->unknown = NULL;
            menu->scan->truncated = 1;
        }
    }
    for (int i = 0; menu->pick != NULL && i < menu->scan->count; i++)
    {
        const bbc_romscan_entry_t *e = &menu->scan->entry[i];

        if (pick_wanted(menu, e))
        {
            menu->pick[menu->pick_count++] = (int16_t)i;
        }
        else if (e->info.machines == 0u && pick_kind(menu, e))
        {
            menu->unknown[menu->unknown_count++] = (int16_t)i;
        }
    }
    push_page(menu, PAGE_PICK, 0);
    log_pick(menu);
    if (menu->scan == NULL && menu->list != NULL)
    {
        bbc_menu_set_status(menu, "Not enough memory to list the ROMs");
    }
    else if (menu->scan != NULL && menu->scan->truncated)
    {
        bbc_menu_set_status(menu, "Not enough memory to list every ROM");
    }
}

static void choose_rom(bbc_menu_t *menu, const char *path)
{
    set_text(target_path(menu, menu->target), BBC_CONFIG_PATH_MAX, path);
    if (target_is_slot(menu->target))
    {
        bbc_config_slot_t *s = &edit_model(menu)->slot[menu->target - T_SLOT0];

        s->kind = path[0] != '\0' ? BBC_SLOT_ROM : BBC_SLOT_EMPTY;
        s->carrier[0] = '\0';
    }
    pop_page(menu);
}

static int unit_target(int unit)
{
    return unit == UNIT_TAPE ? T_TAPE : unit == UNIT_MMB ? T_MMB : T_DRIVE0 + unit;
}

static bbc_menu_action_t detach(bbc_menu_t *menu, int unit)
{
    if (unit == UNIT_TAPE)
    {
        if (menu->edit.tape[0] == '\0')
        {
            return BBC_MENU_NONE;
        }
        set_text(menu->edit.tape, BBC_CONFIG_PATH_MAX, "");
        return tape_changed(menu);
    }
    if (unit == UNIT_MMB)
    {
        set_text(menu->edit.mmb.path, BBC_CONFIG_PATH_MAX, "");
        return BBC_MENU_NONE;
    }
    if (menu->edit.drive[unit].path[0] == '\0')
    {
        return BBC_MENU_NONE;
    }
    set_text(menu->edit.drive[unit].path, BBC_CONFIG_PATH_MAX, "");
    return drive_changed(menu, unit);
}

/* Whether text holds word, ignoring case. */
static int has_word(const char *text, const char *word)
{
    size_t n = strlen(word);

    for (; *text != '\0'; text++)
    {
        size_t i = 0;

        while (i < n && text[i] != '\0' &&
               (text[i] | 0x20) == (word[i] | 0x20))
        {
            i++;
        }
        if (i == n)
        {
            return 1;
        }
    }
    return 0;
}

/* Switching on the Plus 1 or Plus 3 puts its ROM in the bank it uses, 12 and
 * 13, when that bank is empty: found on the card by what the catalogue and
 * the title say it is, so *HELP lists it. */
static void fit_expansion_rom(bbc_menu_t *menu, int item)
{
    bbc_config_model_t *m = edit_model(menu);
    int slot = item == I_PLUS1 ? 12 : 13;
    const char *word = item == I_PLUS1 ? "Plus 1" : "ADFS";
    const char *other = item == I_PLUS1 ? "Plus1" : "Plus 3";
    const bbc_romscan_entry_t *best = NULL;

    if (m->slot[slot].kind != BBC_SLOT_EMPTY ||
        slot_rule(menu, slot, 0, NULL) == BBC_SLOT_RULE_LOCKED)
    {
        return;
    }
    scan_card(menu);
    for (int i = 0; menu->scan != NULL && i < menu->scan->count; i++)
    {
        const bbc_romscan_entry_t *e = &menu->scan->entry[i];

        if (e->info.kind != BBC_ROMSCAN_SIDEWAYS ||
            (e->info.machines & BBC_ROMSCAN_ELECTRON) == 0u ||
            !(has_word(e->info.title, word) || has_word(e->path, word) ||
              has_word(e->info.title, other) || has_word(e->path, other)))
        {
            continue;
        }
        /* The plain image, not a hacked or modified variant. */
        if (best == NULL || (strchr(base_name(best->path), '[') != NULL &&
                             strchr(base_name(e->path), '[') == NULL))
        {
            best = e;
        }
    }
    if (best != NULL)
    {
        m->slot[slot].kind = BBC_SLOT_ROM;
        set_text(m->slot[slot].path, sizeof(m->slot[slot].path), best->path);
        set_text(menu->fitted[item == I_PLUS1 ? 0 : 1],
                 sizeof(menu->fitted[0]), best->path);
    }
}

/* Switching a board off takes out the ROM its switch fitted. */
static void unfit_expansion_rom(bbc_menu_t *menu, int item)
{
    bbc_config_model_t *m = edit_model(menu);
    int slot = item == I_PLUS1 ? 12 : 13;
    char *fitted = menu->fitted[item == I_PLUS1 ? 0 : 1];

    if (fitted[0] != '\0' && m->slot[slot].kind == BBC_SLOT_ROM &&
        strcmp(m->slot[slot].path, fitted) == 0)
    {
        m->slot[slot].kind = BBC_SLOT_EMPTY;
        m->slot[slot].path[0] = '\0';
    }
    fitted[0] = '\0';
}

static bbc_menu_action_t protect(bbc_menu_t *menu, int unit)
{
    if (unit == UNIT_MMB)
    {
        menu->edit.mmb.write_protect = !menu->edit.mmb.write_protect;
        return BBC_MENU_NONE;
    }
    menu->edit.drive[unit].write_protect = !menu->edit.drive[unit].write_protect;
    return drive_changed(menu, unit);
}

/* The size of the system ROM in use, which tells whether the B+ already has
 * BASIC in slot 15. */
static size_t system_rom_size(const bbc_menu_t *menu)
{
    const bbc_romscan_entry_t *e =
        scan_find(menu, menu->edit.model[menu->edit.machine].system_rom);

    return e != NULL ? e->info.size : 0u;
}

/* The ROM being inserted, or NULL. */
static const bbc_romscan_entry_t *insert_image(const bbc_menu_t *menu)
{
    return menu->insert_rom >= 0 && menu->scan != NULL &&
                   menu->insert_rom < menu->scan->count
               ? &menu->scan->entry[menu->insert_rom]
               : NULL;
}

/* The one slot rule, with the system ROM and, when asked, the ROM being
 * inserted. */
static bbc_slot_rule_t slot_rule(const bbc_menu_t *menu, int slot, int insert,
                                 const char **why)
{
    const bbc_romscan_entry_t *image = insert ? insert_image(menu) : NULL;
    bbc_slot_image_t what;

    what.pair32k = image != NULL && image->info.kind == BBC_ROMSCAN_CARTRIDGE32;
    return bbc_config_slot_check(&menu->edit.model[menu->edit.machine],
                                 menu->edit.machine, slot,
                                 image != NULL ? &what : NULL,
                                 system_rom_size(menu), why);
}

/* Why the ROM being inserted cannot go in a slot, or NULL if it can. */
static const char *insert_blocked(const bbc_menu_t *menu, int slot)
{
    const char *why = NULL;

    return slot_rule(menu, slot, 1, &why) == BBC_SLOT_RULE_LOCKED ? why : NULL;
}

/* The slots the hardware has, highest first, as a list to pick from. The ones
 * the chosen ROM cannot go in are listed greyed, by insert_blocked. */
static void open_insert_slots(bbc_menu_t *menu)
{
    menu->slot_count = 0;
    for (int slot = BBC_MACHINE_SLOT_COUNT - 1; slot >= 0; slot--)
    {
        if (bbc_config_slot_rule_for(edit_model(menu), menu->edit.machine,
                                     slot, NULL) != BBC_SLOT_RULE_LOCKED)
        {
            menu->slot_pick[menu->slot_count++] = slot;
        }
    }
    push_page(menu, PAGE_INSERT_SLOT, 0);
}

/* Put the chosen ROM in a slot, and show the sideways page with it there. */
static void insert_rom(bbc_menu_t *menu, int slot)
{
    bbc_config_slot_t *s = &edit_model(menu)->slot[slot];

    set_text(s->path, sizeof(s->path), menu->scan->entry[menu->insert_rom].path);
    s->kind = BBC_SLOT_ROM;
    s->carrier[0] = '\0';
    pop_page(menu);
    pop_page(menu);
    go_page(menu, PAGE_SLOTS, BBC_MACHINE_SLOT_COUNT - slot);
}

/* Carry out a row's action for Enter (and Delete, which empties it). *used
 * says whether the key meant anything here. */
/* The board the display options are judged on. */
static bbc_host_t option_host(const bbc_menu_t *menu)
{
    bbc_host_t host = menu->host;

    if (menu->edit.host != BBC_HOST_UNKNOWN)
    {
        bbc_host_make(&host, menu->edit.host, 0u);
    }
    return host;
}

/* Whether the board holds 50 Hz on the busiest machine, which the automatic
 * clock needs: it lowers the clock only by what the measured field time
 * allows. */
static int cpu_clock_ok(const bbc_menu_t *menu)
{
    bbc_host_t host = option_host(menu);

    return host.budget_k >= BBC_COST_BASE_K;
}

static int picture_ok(const bbc_menu_t *menu, bbc_picture_t picture)
{
    bbc_host_t host = option_host(menu);

    return bbc_cost_fits(&host, picture, BBC_SCANLINES_OFF, BBC_STATUSBAR_OFF);
}

/* The picture in use: what is set, or 4:3 when the board cannot hold it. */
static bbc_picture_t picture_used(const bbc_menu_t *menu)
{
    return picture_ok(menu, menu->edit.picture) ? menu->edit.picture
                                                : BBC_PICTURE_4_3;
}

static int scanlines_ok(const bbc_menu_t *menu, bbc_scanlines_t scanlines)
{
    bbc_host_t host = option_host(menu);

    return bbc_cost_fits(&host, picture_used(menu), scanlines,
                         BBC_STATUSBAR_OFF);
}

static int statusbar_ok(const bbc_menu_t *menu, bbc_statusbar_mode_t bar)
{
    bbc_host_t host = option_host(menu);

    return bbc_cost_fits(&host, picture_used(menu),
                         scanlines_ok(menu, menu->edit.scanlines)
                             ? menu->edit.scanlines
                             : BBC_SCANLINES_OFF,
                         bar);
}

/* The CPU overclock rates this board holds beside the display options in
 * use. */
static int overclock_ok(const bbc_menu_t *menu, bbc_overclock_t rate)
{
    bbc_host_t host = option_host(menu);

    return bbc_cost_overclock_fits(
        &host, menu->edit.machine, rate, picture_used(menu),
        scanlines_ok(menu, menu->edit.scanlines) ? menu->edit.scanlines
                                                 : BBC_SCANLINES_OFF,
        statusbar_ok(menu, menu->edit.statusbar) ? menu->edit.statusbar
                                                 : BBC_STATUSBAR_OFF);
}

/* The rate in use: what is set, or the next one down that the board holds. */
static bbc_overclock_t overclock_used(const bbc_menu_t *menu)
{
    bbc_overclock_t rate = menu->edit.model[menu->edit.machine].overclock;

    while (rate != BBC_OVERCLOCK_OFF && !overclock_ok(menu, rate))
    {
        rate = (bbc_overclock_t)(rate - 1);
    }
    return rate;
}

static const char *fastfwd_title(bbc_fastfwd_t mode)
{
    return mode == BBC_FASTFWD_2X ? "2x" : mode == BBC_FASTFWD_4X ? "4x"
           : mode == BBC_FASTFWD_UNLIMITED ? "Unlimited" : "Off";
}

static const char *overclock_title(bbc_overclock_t rate)
{
    return rate == BBC_OVERCLOCK_MAX ? "Max" : rate == BBC_OVERCLOCK_OFF ? "Off"
                                                : bbc_overclock_name(rate);
}

static const char *picture_name(bbc_picture_t picture)
{
    return picture == BBC_PICTURE_STRETCH ? "Stretch to fill"
           : picture == BBC_PICTURE_WHOLE ? "Whole numbers"
                                          : "4:3";
}

static const char *scanlines_name(bbc_scanlines_t scanlines)
{
    return scanlines == BBC_SCANLINES_LIGHT    ? "Light"
           : scanlines == BBC_SCANLINES_STRONG ? "Strong"
                                               : "Off";
}

static const char *statusbar_name(bbc_statusbar_mode_t bar)
{
    return bar == BBC_STATUSBAR_ON         ? "On"
           : bar == BBC_STATUSBAR_ACTIVITY ? "Only on activity"
                                           : "Off";
}

/* Whether any choice but the current one is open. */
static int picture_has_choice(const bbc_menu_t *menu)
{
    for (int p = 0; p < BBC_PICTURE_COUNT; p++)
    {
        if (p != (int)menu->edit.picture && picture_ok(menu, (bbc_picture_t)p))
        {
            return 1;
        }
    }
    return 0;
}

static int scanlines_has_choice(const bbc_menu_t *menu)
{
    for (int s = 0; s < BBC_SCANLINES_COUNT; s++)
    {
        if (s != (int)menu->edit.scanlines &&
            scanlines_ok(menu, (bbc_scanlines_t)s))
        {
            return 1;
        }
    }
    return 0;
}

/* "4:3", or "4:3 (saved: Stretch to fill)" when the saved choice is more
 * than the board holds. */
static void option_value(char *out, size_t cap, const char *used,
                         const char *saved, int held)
{
    if (held)
    {
        (void)bbc_snprintf(out, cap, "%s", used);
    }
    else
    {
        (void)bbc_snprintf(out, cap, "%s (saved: %s)", used, saved);
    }
}

static bbc_menu_action_t activate(bbc_menu_t *menu, const row_t *r, int key,
                                  int *used)
{
    bbc_config_model_t *m = edit_model(menu);

    *used = 1;
    if (key == BBC_MENU_KEY_DELETE)
    {
        if (r->id == I_ATTACH)
        {
            return detach(menu, r->arg);
        }
        if (r->id == I_HD_ATTACH)
        {
            memset(target_path(menu, T_HD0 + r->arg), 0, BBC_CONFIG_PATH_MAX);
            return BBC_MENU_NONE;
        }
        if (r->id == I_ROM && r->arg != T_INSERT)
        {
            int target = r->arg;

            memset(target_path(menu, target), 0, BBC_CONFIG_PATH_MAX);
            if (target_is_slot(target))
            {
                m->slot[target - T_SLOT0].kind = BBC_SLOT_EMPTY;
            }
            return BBC_MENU_NONE;
        }
        *used = 0;
        return BBC_MENU_NONE;
    }
    if (key != BBC_MENU_KEY_ENTER)
    {
        *used = 0;
        return BBC_MENU_NONE;
    }
    if (r->id >= I_OPEN)
    {
        if (r->id - I_OPEN == PAGE_SLOTS || r->id - I_OPEN == PAGE_ROMS ||
            r->id - I_OPEN == PAGE_EXPANSIONS ||
            r->id - I_OPEN == PAGE_TUBE)
        {
            scan_card(menu);
        }
        push_page(menu, r->id - I_OPEN, 0);
        return BBC_MENU_NONE;
    }
    if (!row_change_ok(menu, r))
    {
        return BBC_MENU_NONE;
    }
    switch (r->id)
    {
    case I_RESUME:
        return bbc_menu_close_request(menu);
    case I_KEEP:
        menu->keep = 1;
        return BBC_MENU_RESUME;
    case I_DISCARD:
        menu->edit = menu->running;
        menu->staged = 0;
        menu->later = 0;
        return BBC_MENU_RESUME;
    case I_MACHINE:
        menu->edit.machine = machine_order(r->arg);
        return BBC_MENU_NONE;
    case I_ATTACH:
    case I_ATTACH_BOOT:
        menu->boot_after = r->id == I_ATTACH_BOOT;
        browse(menu, unit_target(r->arg));
        return BBC_MENU_NONE;
    case I_AUTOBOOT:
        m->autoboot = bbc_config_autoboot(&menu->edit, menu->edit.machine) ? 2 : 1;
        menu->running.model[menu->edit.machine].autoboot = m->autoboot;
        return BBC_MENU_NONE;
    case I_HD_ATTACH:
        browse(menu, T_HD0 + r->arg);
        return BBC_MENU_NONE;
    case I_DETACH:
        return detach(menu, r->arg);
    case I_PROTECT:
        return protect(menu, r->arg);
    case I_REWIND:
        return BBC_MENU_TAPE_REWIND;
    case I_NEWTAPE:
        return BBC_MENU_TAPE_NEW;
    case I_PLUS1:
    case I_PLUS3:
    case I_AP5:
    case I_FIRSTBYTE:
        m->expansions ^= board_flag(r->id);
        if (r->id == I_PLUS1 || r->id == I_PLUS3)
        {
            if ((m->expansions & board_flag(r->id)) != 0u)
            {
                fit_expansion_rom(menu, r->id);
            }
            else
            {
                unfit_expansion_rom(menu, r->id);
            }
        }
        return BBC_MENU_NONE;
    case I_PLUS3_DFS:
        m->plus3_dfs = m->plus3_dfs == 0;
        return BBC_MENU_NONE;
    case I_ELKSD64:
        edge_toggle(m, "elksd64");
        return BBC_MENU_NONE;
    case I_ELKSD128:
        edge_toggle(m, "elksd128");
        return BBC_MENU_NONE;
    case I_BOARD:
        board_set(m, r->arg);
        return BBC_MENU_NONE;
    case I_UNRESTRICTED:
        m->unrestricted = !m->unrestricted;
        return BBC_MENU_NONE;
    case I_TUBE:
        tube_choose(m, r->arg);
        return BBC_MENU_NONE;
    case I_TUBE_EXTERNAL:
        m->tube_external = !m->tube_external;
        return BBC_MENU_NONE;
    case I_JIM_SIZE:
        m->jim_ram_mb = (unsigned)r->arg;
        return BBC_MENU_NONE;
    case I_MUSIC5000:
        m->music5000 = !m->music5000;
        return BBC_MENU_NONE;
    case I_BEEBSID:
        m->beebsid = !m->beebsid;
        return BBC_MENU_NONE;
    case I_AMX:
        m->amx_mouse = !m->amx_mouse;
        return BBC_MENU_NONE;
    case I_AP5_NARROW:
        m->ap5_narrow = !m->ap5_narrow;
        return BBC_MENU_NONE;
    case I_ROM:
        open_pick(menu, r->arg);
        return BBC_MENU_NONE;
    case I_PICK:
        if (menu->target == T_INSERT)
        {
            menu->insert_rom = r->arg;
            open_insert_slots(menu);
            return BBC_MENU_NONE;
        }
        choose_rom(menu, menu->scan->entry[r->arg].path);
        return BBC_MENU_NONE;
    case I_RAM_SIZE:
        bbc_config_set_ram_kb(m, menu->edit.machine, r->arg);
        return BBC_MENU_NONE;
    case I_INSERT:
        insert_rom(menu, r->arg);
        return BBC_MENU_NONE;
    case I_BOARD_OPEN:
    case I_CART_OPEN:
    case I_CART_ADD:
        menu->board_cart = r->id == I_BOARD_OPEN ? 0 : r->arg + 1;
        menu->board_sel = r->arg;
        push_page(menu, r->id == I_CART_ADD ? PAGE_BOARD_ADD : PAGE_BOARD, 0);
        return BBC_MENU_NONE;
    case I_BOARD_ADD:
    {
        const bbc_board_t *offered[BOARD_OFFER_MAX];
        int n = boards_offered(menu, offered);

        if (r->arg < n && menu->board_cart != 0)
        {
            bbc_config_board_t *cart = &m->cart[menu->board_cart - 1];

            memset(cart, 0, sizeof(*cart));
            (void)bbc_snprintf(cart->id, sizeof(cart->id), "%s",
                               offered[r->arg]->id);
        }
        else if (r->arg < n)
        {
            (void)bbc_config_board_add(m, offered[r->arg]->id);
        }
        pop_page(menu);
        return BBC_MENU_NONE;
    }
    case I_BOARD_WP:
        sel_board(menu)->wp = !sel_board(menu)->wp;
        return BBC_MENU_NONE;
    case I_BOARD_REMOVE:
        if (menu->board_cart != 0)
        {
            memset(sel_board(menu), 0, sizeof(*sel_board(menu)));
        }
        else
        {
            bbc_config_board_remove(m, menu->board_sel);
        }
        pop_page(menu);
        return BBC_MENU_NONE;
    case I_PICK_EMPTY:
        choose_rom(menu, "");
        return BBC_MENU_NONE;
    case I_PICK_RAM:
        choose_rom(menu, "");
        edit_model(menu)->slot[menu->target - T_SLOT0].kind = BBC_SLOT_RAM;
        return BBC_MENU_NONE;
    case I_APPLY:
    {
        char buffer[32];
        char text[BBC_MENU_COLS + 1];
        const char *name;
        const char *why;

        why = check_roms(menu, buffer, sizeof(buffer), &name);
        if (why != NULL)
        {
            (void)bbc_snprintf(text, sizeof(text),
                               "Not loaded: %s is %s. Choose another ROM.",
                               base_name(name), why);
            bbc_menu_set_status(menu, text);
            return BBC_MENU_NONE;
        }
        /* A board switched on in a saved configuration with its bank unset
         * gets its ROM now, as if it had been switched on here. */
        if (menu->edit.machine == BBC_MODEL_ELECTRON)
        {
            bbc_config_model_t *em = edit_model(menu);

            if ((em->expansions & ELK_EXP_PLUS1) != 0u)
            {
                fit_expansion_rom(menu, I_PLUS1);
            }
            if ((em->expansions & ELK_EXP_PLUS3) != 0u)
            {
                fit_expansion_rom(menu, I_PLUS3);
            }
        }
        menu->running = menu->edit;
        return BBC_MENU_APPLY;
    }
    case I_BREAK:
        return BBC_MENU_BREAK;
    case I_POWER:
        return BBC_MENU_POWER;
    case I_SAVE:
        return BBC_MENU_SAVE;
    case I_LOAD:
        return BBC_MENU_LOAD;
    case I_DEFAULTS:
        if (!menu->defaults_armed)
        {
            menu->defaults_pending = 1;
            return BBC_MENU_NONE;
        }
        bbc_menu_restore_defaults(menu);
        return BBC_MENU_NONE;
    case I_REMOTE:
        menu->edit.net.remote = !menu->edit.net.remote;
        menu->running.net.remote = menu->edit.net.remote;
        return BBC_MENU_REMOTE;
    case I_NETWAIT:
        menu->edit.net.wait = !menu->edit.net.wait;
        menu->running.net.wait = menu->edit.net.wait;
        return BBC_MENU_NONE;
    case I_CONTROL:
        menu->edit.control.on = !menu->edit.control.on;
        menu->running.control.on = menu->edit.control.on;
        return BBC_MENU_CONTROL;
    case I_FPS:
        menu->edit.show_fps = !menu->edit.show_fps;
        menu->running.show_fps = menu->edit.show_fps;
        return BBC_MENU_FPS;
    case I_CPU_CLOCK:
        if (!cpu_clock_ok(menu))
        {
            return BBC_MENU_NONE;
        }
        menu->edit.cpu_auto = !menu->edit.cpu_auto;
        menu->running.cpu_auto = menu->edit.cpu_auto;
        return BBC_MENU_CPU_CLOCK;
    case I_PICTURE:
    {
        /* A saved choice the board cannot hold shows as 4:3, so cycling
         * starts from 4:3 and leaves the saved key alone until a choice that
         * fits is made. The note names the saved choice then. */
        int held = picture_ok(menu, menu->edit.picture);
        bbc_picture_t from = held ? menu->edit.picture : BBC_PICTURE_4_3;
        int skipped = held ? -1 : (int)menu->edit.picture;

        for (int n = 1; n < BBC_PICTURE_COUNT; n++)
        {
            bbc_picture_t next = (bbc_picture_t)(((int)from + n) %
                                                 (int)BBC_PICTURE_COUNT);

            if (picture_ok(menu, next))
            {
                menu->edit.picture = next;
                break;
            }
            skipped = skipped < 0 ? (int)next : skipped;
        }
        if (skipped >= 0)
        {
            char note[BBC_MENU_COLS + 1];

            (void)bbc_snprintf(note, sizeof(note), "%s needs %s",
                               picture_name((bbc_picture_t)skipped),
                               bbc_cost_needs((bbc_picture_t)skipped,
                                              BBC_SCANLINES_OFF,
                                              BBC_STATUSBAR_OFF));
            bbc_menu_set_status(menu, note);
        }
        menu->running.picture = menu->edit.picture;
        return BBC_MENU_PICTURE;
    }
    case I_NOTICE:
    {
        bbc_notice_level_t level = bbc_notice_level(&menu->edit.notice,
                                                    (bbc_notice_kind_t)r->arg);

        (void)bbc_notice_set(&menu->edit.notice, (bbc_notice_kind_t)r->arg,
                             (bbc_notice_level_t)((level + 1) %
                                                  BBC_NOTICE_LEVELS));
        menu->running.notice = menu->edit.notice;
        return BBC_MENU_NOTICES;
    }
    case I_JOY_PORT:
    case I_JOY_SOURCE:
    case I_JOY_DEADZONE:
    case I_JOY_INVERT:
    case I_JOY_FIRE:
    case I_JOY_KEY:
    case I_PADKEY:
        joy_change(menu, r);
        return BBC_MENU_JOYSTICK;
    case I_KEY_GHOSTING:
        menu->edit.key_ghosting = !menu->edit.key_ghosting;
        menu->running.key_ghosting = menu->edit.key_ghosting;
        return BBC_MENU_KEY_GHOSTING;
    case I_SHOW_KEYBOARD:
        return BBC_MENU_SHOW_KEYBOARD;
    case I_FAN_PIN:
    {
        /* Off, then each pin the board offers, then off again. */
        int pi5 = menu->host.family == BBC_HOST_PI5;
        int count = bbc_fan_menu_pins(pi5);
        int next = 0;

        for (int n = 0; n < count; n++)
        {
            if (bbc_fan_menu_pin(n, pi5) == menu->edit.fan.pin)
            {
                next = n + 1;
            }
        }
        menu->edit.fan.pin = next < count ? bbc_fan_menu_pin(next, pi5)
                                          : BBC_FAN_NO_PIN;
        keep_for_later(menu);
        return BBC_MENU_FAN;
    }
    case I_CASE:
    {
        /* Next preset; the pins come with it and apply at the next start. */
        bbc_case_preset_t next =
            (bbc_case_preset_t)((menu->edit.case_.preset + 1) % BBC_CASE_PRESETS);

        bbc_config_case_select(&menu->edit, next);
        keep_for_later(menu);
        return BBC_MENU_FAN;
    }
    case I_FAN_ON:
        /* The off point keeps its gap below the on point. */
        {
            unsigned gap = menu->edit.fan.on_c - menu->edit.fan.off_c;

            menu->edit.fan.on_c = menu->edit.fan.on_c >= 80
                                      ? 50 : menu->edit.fan.on_c + 5;
            if (gap == 0 || gap >= menu->edit.fan.on_c ||
                !bbc_fan_temps_ok(menu->edit.fan.on_c,
                                  menu->edit.fan.on_c - gap))
            {
                gap = 10;
            }
            menu->edit.fan.off_c = menu->edit.fan.on_c - gap;
        }
        menu->running.fan.on_c = menu->edit.fan.on_c;
        menu->running.fan.off_c = menu->edit.fan.off_c;
        return BBC_MENU_FAN;
    case I_STATUSBAR:
        for (int n = 1; n < BBC_STATUSBAR_COUNT; n++)
        {
            bbc_statusbar_mode_t next = (bbc_statusbar_mode_t)(
                ((int)menu->edit.statusbar + n) % (int)BBC_STATUSBAR_COUNT);

            if (statusbar_ok(menu, next))
            {
                menu->edit.statusbar = next;
                break;
            }
        }
        menu->running.statusbar = menu->edit.statusbar;
        return BBC_MENU_STATUSBAR;
    case I_OVERCLOCK:
    {
        bbc_overclock_t *rate = &edit_model(menu)->overclock;
        int skipped = -1;

        for (int n = 1; n < BBC_OVERCLOCK_COUNT; n++)
        {
            bbc_overclock_t next =
                (bbc_overclock_t)(((int)*rate + n) % (int)BBC_OVERCLOCK_COUNT);

            if (overclock_ok(menu, next))
            {
                *rate = next;
                break;
            }
            skipped = skipped < 0 ? (int)next : skipped;
        }
        if (skipped >= 0)
        {
            char note[BBC_MENU_COLS + 1];

            (void)bbc_snprintf(note, sizeof(note), "%s needs %s",
                               overclock_title((bbc_overclock_t)skipped),
                               bbc_cost_overclock_needs(
                                   menu->edit.machine, (bbc_overclock_t)skipped, picture_used(menu),
                                   menu->edit.scanlines, menu->edit.statusbar));
            bbc_menu_set_status(menu, note);
        }
        menu->running.model[menu->edit.machine].overclock = *rate;
        return BBC_MENU_OVERCLOCK;
    }
    case I_FASTFWD:
        menu->edit.fastfwd =
            (bbc_fastfwd_t)((menu->edit.fastfwd + 1) % BBC_FASTFWD_COUNT);
        menu->running.fastfwd = menu->edit.fastfwd;
        return BBC_MENU_FASTFWD;
    case I_SCANLINES:
    {
        int skipped = -1;

        for (int n = 1; n < BBC_SCANLINES_COUNT; n++)
        {
            bbc_scanlines_t next =
                (bbc_scanlines_t)(((int)menu->edit.scanlines + n) %
                                  (int)BBC_SCANLINES_COUNT);

            if (scanlines_ok(menu, next))
            {
                menu->edit.scanlines = next;
                break;
            }
            skipped = skipped < 0 ? (int)next : skipped;
        }
        if (skipped >= 0)
        {
            char note[BBC_MENU_COLS + 1];

            (void)bbc_snprintf(note, sizeof(note), "Scanlines need %s",
                               bbc_cost_needs(picture_used(menu),
                                              (bbc_scanlines_t)skipped,
                                              BBC_STATUSBAR_OFF));
            bbc_menu_set_status(menu, note);
        }
        menu->running.scanlines = menu->edit.scanlines;
        return BBC_MENU_SCANLINES;
    }
    default:
        return BBC_MENU_NONE;
    }
}

/* R on a slot row turns it into sideways RAM, or back to empty. */
static int ram_key(bbc_menu_t *menu, int key, const row_t *r)
{
    if ((key == 'r' || key == 'R') && r->id == I_ROM && r->enabled &&
        target_is_slot(r->arg) &&
        slot_rule(menu, r->arg - T_SLOT0, 0, NULL) != BBC_SLOT_RULE_ROM_ONLY)
    {
        bbc_config_slot_t *slot =
            &edit_model(menu)->slot[r->arg - T_SLOT0];

        memset(slot->path, 0, sizeof(slot->path));
        slot->kind = slot->kind == BBC_SLOT_RAM ? BBC_SLOT_EMPTY
                                                : BBC_SLOT_RAM;
        return 1;
    }
    return 0;
}

bbc_menu_action_t bbc_menu_key(bbc_menu_t *menu, int key)
{
    int visible = visible_rows(menu);
    int used = 0;
    bbc_menu_action_t action = BBC_MENU_NONE;
    row_t row;

    /* A message box takes the next key. */
    if (menu->status[0] != '\0')
    {
        menu->status[0] = '\0';
        return BBC_MENU_NONE;
    }
    menu->defaults_armed = menu->defaults_pending;
    menu->defaults_pending = 0;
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
        settle_cursor(menu);
        return BBC_MENU_NONE;
    case BBC_MENU_KEY_END:
        move_cursor(menu, page_count(menu) - 1);
        return BBC_MENU_NONE;
    case BBC_MENU_KEY_ESC:
    case BBC_MENU_KEY_BACK:
        if (menu->depth == 0)
        {
            return bbc_menu_close_request(menu);
        }
        pop_page(menu);
        menu->status[0] = '\0';
        return BBC_MENU_NONE;
    default:
        break;
    }
    if (page_count(menu) == 0)
    {
        return BBC_MENU_NONE;
    }
    page_row(menu, menu->cursor, &row);
    /* Left always goes up a page, so it never changes a switch. */
    if (key == BBC_MENU_KEY_RIGHT)
    {
        key = BBC_MENU_KEY_ENTER;
    }
    else if (key == BBC_MENU_KEY_LEFT)
    {
        return bbc_menu_key(menu, BBC_MENU_KEY_BACK);
    }
    if (menu->page == PAGE_BROWSE)
    {
        if (key == BBC_MENU_KEY_ENTER)
        {
            return choose_entry(menu);
        }
    }
    else if (ram_key(menu, key, &row))
    {
        used = 1;
    }
    else if (row.enabled)
    {
        action = activate(menu, &row, key, &used);
    }
    else if (row.id == I_UNKNOWN && key == BBC_MENU_KEY_ENTER)
    {
        bbc_menu_set_status(menu, "Not loaded: nothing is known about that ROM, "
                                  "so it may not work on this machine");
        used = 1;
    }
    if (!used && key > ' ' && key < 0x7F)
    {
        jump_to_letter(menu, key);
    }
    return action;
}

/* ---- Drawing ---- */

static void open_row(row_t *r, const char *label, const char *value,
                     int page, int enabled)
{
    set_row(r, ROW_SUBMENU, label, value);
    r->id = I_OPEN + page;
    r->enabled = enabled;
}

/* The Master 128 has nothing inside its case to upgrade. */
static int has_upgrades(const bbc_menu_t *menu)
{
    return menu->edit.machine != BBC_MODEL_MASTER128;
}

static int main_count(const bbc_menu_t *menu)
{
    return MAIN_ROWS - (has_upgrades(menu) ? 0 : 1);
}

static void main_row(const bbc_menu_t *menu, int i, row_t *r)
{
    if (i >= 5 && !has_upgrades(menu))
    {
        i++;
    }
    switch (i)
    {
    case 0:
        set_row(r, ROW_ITEM, "Resume", "");
        r->id = I_RESUME;
        break;
    case 1:
        set_row(r, ROW_ITEM, "Show keyboard", "");
        r->id = I_SHOW_KEYBOARD;
        break;
    case 2:
        open_row(r, "Machine", bbc_config_model_title(menu->edit.machine),
                 PAGE_MACHINE, 1);
        break;
    case 3:
        open_row(r, "Storage", "", PAGE_STORAGE, 1);
        break;
    case 4:
        open_row(r, "Memory and ROMs", "", PAGE_ROMS, 1);
        break;
    case 5:
        open_row(r, "Internal upgrades", "", PAGE_UPGRADES, 1);
        break;
    case 6:
        open_row(r, "Expansions", "", PAGE_EXPANSIONS, 1);
        break;
    case 7:
        open_row(r, "Reset", pending(menu) ? "(changes waiting)" : "",
                 PAGE_RESET, 1);
        break;
    case 8:
        open_row(r, "Speed", "", PAGE_SPEED, 1);
        break;
    case 9:
        open_row(r, "Display and remote", "", PAGE_DISPLAY, 1);
        break;
    case 10:
        open_row(r, "Joysticks", "", PAGE_JOYSTICKS, 1);
        break;
    default:
        open_row(r, "Settings management", "", PAGE_SETTINGS, 1);
        break;
    }
}

static void machine_row(const bbc_menu_t *menu, int i, row_t *r)
{
    set_row(r, ROW_RADIO, bbc_config_model_title(machine_order(i)), "");
    r->id = I_MACHINE;
    r->arg = i;
    r->on = menu->edit.machine == machine_order(i);
}

static void drives_row(const bbc_menu_t *menu, int i, row_t *r)
{
    /* Drive 0 has two rows more than drive 1: the boot rows sit with it. */
    static const int8_t drive0_k[] = {0, 1, -1, 2, 3, -1, 4};
    int unit = i < 7 ? 0 : 1;
    int k = i < 7 ? drive0_k[i] : i - 7;
    const char *path = menu->edit.drive[unit].path;

    if (i == 2)
    {
        set_row(r, ROW_SUBMENU, "Attach and boot disc", "");
        r->id = I_ATTACH_BOOT;
        r->arg = 0;
        return;
    }
    if (i == 5)
    {
        set_row(r, ROW_TOGGLE, "Auto-boot at power-on", "");
        r->id = I_AUTOBOOT;
        r->on = bbc_config_autoboot(&menu->edit, menu->edit.machine);
        return;
    }
    if (k == 0)
    {
        set_row(r, ROW_HEAD, unit == 0 ? "Disc drive 0" : "Disc drive 1", "");
    }
    else if (k == 1)
    {
        set_row(r, ROW_SUBMENU, "Attach disc image",
                path[0] != '\0' ? base_name(path) : "(none)");
        r->id = I_ATTACH;
    }
    else if (k == 2)
    {
        set_row(r, ROW_ITEM, "Detach", "");
        r->id = I_DETACH;
        r->enabled = path[0] != '\0';
    }
    else if (k == 3)
    {
        set_row(r, ROW_TOGGLE, "Write protect", "");
        r->id = I_PROTECT;
        r->on = menu->edit.drive[unit].write_protect;
    }
    else
    {
        set_row(r, ROW_BLANK, "", "");
    }
    r->arg = unit;
}

/* The MMC card holds a collection of disc images in one container. */
static void mmc_row(const bbc_menu_t *menu, int i, row_t *r)
{
    const char *path = menu->edit.mmb.path;
    char value[BBC_CONFIG_PATH_MAX];

    switch (i)
    {
    case 0:
    {
        const char *name = path[0] != '\0' ? base_name(path) : "(none)";

        if (path[0] != '\0' && menu->mmb_fault[0] != '\0')
        {
            (void)bbc_snprintf(value, sizeof(value), "%s  (%s)", name,
                               menu->mmb_fault);
            name = value;
        }
        set_row(r, ROW_SUBMENU, "Attach MMB container", name);
        r->id = I_ATTACH;
        break;
    }
    case 1:
        set_row(r, ROW_ITEM, "Detach", "");
        r->id = I_DETACH;
        r->enabled = path[0] != '\0';
        break;
    case 2:
        set_row(r, ROW_TOGGLE, "Write protect", "");
        r->id = I_PROTECT;
        r->on = menu->edit.mmb.write_protect;
        break;
    default:
        set_row(r, ROW_BLANK, "", "");
        break;
    }
    r->arg = UNIT_MMB;
}

static void tape_row(const bbc_menu_t *menu, int i, row_t *r)
{
    const char *path = menu->edit.tape;

    switch (i)
    {
    case 0:
        set_row(r, ROW_SUBMENU, "Insert tape image",
                path[0] != '\0' ? base_name(path) : "(none)");
        r->id = I_ATTACH;
        break;
    case 1:
        set_row(r, ROW_ITEM, "Eject", "");
        r->id = I_DETACH;
        r->enabled = path[0] != '\0';
        break;
    case 2:
        set_row(r, ROW_ITEM, "Rewind", path[0] != '\0' ? menu->tape_note : "");
        r->id = I_REWIND;
        r->enabled = path[0] != '\0';
        break;
    case 3:
        set_row(r, ROW_ITEM, "New blank tape", "");
        r->id = I_NEWTAPE;
        break;
    default:
        set_row(r, ROW_BLANK, "", "");
        break;
    }
    r->arg = UNIT_TAPE;
}

/* The board with this id on the Electron's edge connector, or -1. */
static int edge_index(const bbc_config_model_t *m, const char *id)
{
    for (int i = 0; i < BBC_BOARD_MAX; i++)
    {
        if (strcmp(m->fitted[i].id, id) == 0)
        {
            return i;
        }
    }
    return -1;
}

/* Fit or take out an edge board. The row is greyed when it cannot be
 * fitted, so nothing else is taken out. */
static void edge_toggle(bbc_config_model_t *m, const char *id)
{
    int at = edge_index(m, id);

    if (at >= 0)
    {
        bbc_config_board_remove(m, at);
        return;
    }
    (void)bbc_config_board_add(m, id);
}

/* What the fit rule needs to know of the machine being edited. */
static void addon_set(const bbc_menu_t *menu, bbc_addon_set_t *set)
{
    bbc_scanlines_t scan = scanlines_ok(menu, menu->edit.scanlines)
                               ? menu->edit.scanlines
                               : BBC_SCANLINES_OFF;
    bbc_statusbar_mode_t bar = statusbar_ok(menu, menu->edit.statusbar)
                                   ? menu->edit.statusbar
                                   : BBC_STATUSBAR_OFF;

    memset(set, 0, sizeof(*set));
    set->model = menu->edit.machine;
    set->ap5 = (menu->edit.model[BBC_MODEL_ELECTRON].expansions & ELK_EXP_AP5) !=
               0u;
    set->core0_extra_k = bbc_cost_options_k(picture_used(menu), scan, bar) +
                         bbc_cost_overclock_k(menu->edit.machine,
                                                overclock_used(menu));
    set->ram_mb = 1024u;
    set->own_core = option_host(menu).cores > 1u;
}

/* Whether a ROM fitted to the B or B+ carries Tube host code. */
static int menu_tube_host(const bbc_menu_t *menu)
{
    const bbc_config_model_t *m = &menu->edit.model[menu->edit.machine];

    for (int i = 0; i < 16; i++)
    {
        const bbc_romscan_entry_t *e =
            m->slot[i].kind == BBC_SLOT_ROM && m->slot[i].path[0] != '\0'
                ? scan_find(menu, m->slot[i].path)
                : NULL;

        if (e != NULL && e->info.tube_host)
        {
            return 1;
        }
    }
    return 0;
}

/* Whether the machine edited has a way to start a Tube language. */
static int tube_possible(const bbc_menu_t *menu)
{
    return (menu->edit.machine != BBC_MODEL_B &&
            menu->edit.machine != BBC_MODEL_BPLUS) ||
           menu_tube_host(menu);
}

/* The second processors offered: built in, for this machine, and held by the
 * board. Returns how many, as catalogue indexes in out. */
static int tubes_offered(const bbc_menu_t *menu, int *out, int cap)
{
    bbc_host_t host = option_host(menu);
    bbc_addon_set_t set;
    int n = 0;

    addon_set(menu, &set);
    for (int i = 0; i < bbc_addon_count() && n < cap && tube_possible(menu); i++)
    {
        const bbc_addon_t *a = bbc_addon_at(i);
        char cpu[16];
        unsigned mhz;

        if (a->kind != BBC_ADDON_TUBE)
        {
            continue;
        }
        bbc_addon_tube_parts(a, cpu, sizeof(cpu), &mhz);
        if (tube_cpu_find(cpu) != NULL &&
            bbc_addon_fits(&host, &set, a, NULL) == BBC_ADDON_FITS)
        {
            out[n++] = i;
        }
    }
    return n;
}

#define TUBES_MAX 16

static void tube_choose(bbc_config_model_t *m, int index)
{
    const bbc_addon_t *a = index >= 0 ? bbc_addon_at(index) : NULL;
    unsigned mhz = 0;

    m->tube[0] = '\0';
    m->tube_mhz = 0;
    if (a != NULL)
    {
        bbc_addon_tube_parts(a, m->tube, sizeof(m->tube), &mhz);
        m->tube_mhz = mhz;
    }
}

/* Heading, None, each processor offered, then the Master's connector, the
 * client ROM once one is chosen, and the line saying what was left out. */
static int tube_left_out(const bbc_menu_t *menu, char *text, unsigned size)
{
    bbc_host_t host = option_host(menu);
    bbc_addon_set_t set;
    char list[64];

    addon_set(menu, &set);
    if (!tube_possible(menu))
    {
        const char *saved = menu->edit.model[menu->edit.machine].tube;

        (void)bbc_snprintf(text, size,
                           saved[0] != '\0'
                               ? "Tube needs a DNFS or DFS 2.xx ROM (%s kept)"
                               : "Tube needs a DNFS or DFS 2.xx ROM",
                           saved);
        return 1;
    }
    if (menu->edit.machine == BBC_MODEL_ELECTRON && !set.ap5)
    {
        (void)bbc_snprintf(text, size, "Switch the AP5 on to fit a Tube");
        return 1;
    }
    if (menu->edit.machine == BBC_MODEL_ELECTRON &&
        menu->edit.model[BBC_MODEL_ELECTRON].slot[12].kind != BBC_SLOT_ROM)
    {
        (void)bbc_snprintf(text, size,
                           "Electron Tube needs a host ROM in the Plus 1 slot");
        return 1;
    }
    bbc_addon_left_out(&host, &set, list, sizeof(list));
    if (list[0] == '\0')
    {
        return 0;
    }
    (void)bbc_snprintf(text, size, "Left out for this board: %s", list);
    return 1;
}

/* The rows of the Tube group, not counting the line of what was left out. */
static int tube_core_rows(const bbc_menu_t *menu)
{
    int offered[TUBES_MAX];
    const bbc_config_model_t *m = &menu->edit.model[menu->edit.machine];
    int n = 2 + tubes_offered(menu, offered, TUBES_MAX);

    n += menu->edit.machine == BBC_MODEL_MASTER128 ? 1 : 0;
    n += m->tube[0] != '\0' ? 1 : 0;
    return n;
}

/* The 1 MHz bus group: heading, JIM RAM sizes, and the Electron's window. */
static const unsigned k_jim_mb[] = {0, 1, 2, 4, 8, 16};
#define JIM_SIZES ((int)(sizeof(k_jim_mb) / sizeof(k_jim_mb[0])))

/* Whether the board holds the add-on with this catalogue id. */
static int addon_offered(const bbc_menu_t *menu, const char *id)
{
    bbc_host_t host = option_host(menu);
    bbc_addon_set_t set;

    addon_set(menu, &set);
    return bbc_addon_fits(&host, &set, bbc_addon_find(id), NULL) ==
           BBC_ADDON_FITS;
}

static int bus_rows(const bbc_menu_t *menu)
{
    return 1 + JIM_SIZES + addon_offered(menu, "bus.music5000") +
           addon_offered(menu, "bus.beebsid") +
           (menu->edit.machine == BBC_MODEL_ELECTRON ? 1 : 0);
}

static int tube_rows(const bbc_menu_t *menu)
{
    char text[BBC_MENU_COLS + 1];

    return tube_core_rows(menu) + tube_left_out(menu, text, sizeof(text));
}

/* The connector rows: the Electron's edge devices and its Plus 1
 * cartridges, the Master's cartridges, then the Tube and the 1 MHz bus. */
static int expansion_rows(const bbc_menu_t *menu)
{
    return menu->edit.machine == BBC_MODEL_ELECTRON     ? ELK_EXPANSION_ROWS + 2
           : menu->edit.machine == BBC_MODEL_MASTER128 ? 4
                                                        : 3;
}

static void bus_row(const bbc_menu_t *menu, int i, row_t *r)
{
    const bbc_config_model_t *m = &menu->edit.model[menu->edit.machine];

    if (i == 0)
    {
        set_row(r, ROW_HEAD, "1 MHz bus: JIM RAM", "");
    }
    else if (i <= JIM_SIZES)
    {
        unsigned mb = k_jim_mb[i - 1];
        char label[16];

        if (mb == 0u)
        {
            (void)bbc_snprintf(label, sizeof(label), "None");
        }
        else
        {
            (void)bbc_snprintf(label, sizeof(label), "%u MB", mb);
        }
        set_row(r, ROW_RADIO, label, "");
        r->id = I_JIM_SIZE;
        r->arg = (int)mb;
        r->on = m->jim_ram_mb == mb;
    }
    else if (i < JIM_SIZES + 1 + addon_offered(menu, "bus.music5000") +
                     addon_offered(menu, "bus.beebsid"))
    {
        int music = addon_offered(menu, "bus.music5000") &&
                    i == JIM_SIZES + 1;

        set_row(r, ROW_TOGGLE, music ? "Music 5000" : "BeebSID", "");
        r->id = music ? I_MUSIC5000 : I_BEEBSID;
        r->on = (music ? m->music5000 : m->beebsid) != 0;
    }
    else
    {
        set_row(r, ROW_TOGGLE, "AP5 passes the narrow window", "");
        r->id = I_AP5_NARROW;
        r->on = m->ap5_narrow != 0;
    }
    if (i > 0 && menu->edit.machine == BBC_MODEL_ELECTRON &&
        (menu->edit.model[BBC_MODEL_ELECTRON].expansions & ELK_EXP_AP5) == 0u)
    {
        r->enabled = 0;
    }
}

static void tube_row(const bbc_menu_t *menu, int i, row_t *r)
{
    int offered[TUBES_MAX];
    int n = tubes_offered(menu, offered, TUBES_MAX);
    const bbc_config_model_t *m = &menu->edit.model[menu->edit.machine];
    int master = menu->edit.machine == BBC_MODEL_MASTER128;
    char text[BBC_MENU_COLS + 1];

    if (i == 0)
    {
        set_row(r, ROW_HEAD, "Tube coprocessor", "");
    }
    else if (i == 1)
    {
        set_row(r, ROW_RADIO, "None", "");
        r->id = I_TUBE;
        r->arg = -1;
        r->on = m->tube[0] == '\0';
    }
    else if (i - 2 < n)
    {
        const bbc_addon_t *a = bbc_addon_at(offered[i - 2]);
        char cpu[16];
        unsigned mhz;

        bbc_addon_tube_parts(a, cpu, sizeof(cpu), &mhz);
        set_row(r, ROW_RADIO, a->title, "");
        r->id = I_TUBE;
        r->arg = offered[i - 2];
        r->on = strcmp(m->tube, cpu) == 0 && m->tube_mhz == mhz;
    }
    else if (master && i - 2 - n == 0)
    {
        set_row(r, ROW_TOGGLE, "External connector",
                m->tube_external != 0 ? "" : "(internal)");
        r->id = I_TUBE_EXTERNAL;
        r->on = m->tube_external != 0;
    }
    else if (m->tube[0] != '\0' && i - 2 - n - (master ? 1 : 0) == 0)
    {
        set_row(r, ROW_SUBMENU, "Client ROM", "");
        rom_value(menu, m->tube_rom, r);
        r->id = I_ROM;
        r->arg = T_TUBE;
    }
    else if (tube_left_out(menu, text, sizeof(text)))
    {
        set_row(r, ROW_ITEM, text, "");
        r->enabled = 0;
    }
    else
    {
        set_row(r, ROW_BLANK, "", "");
    }
}

/* Greys a toggle that the compatibility rules refuse, with the reason in
 * the value column. A fitted item is refused only while another needs it. */
static void compat_row(const bbc_menu_t *menu, row_t *r, bbc_item_t item,
                       int fitted)
{
    const bbc_config_model_t *m = &menu->edit.model[menu->edit.machine];
    bbc_compat_why_t why;
    char text[BBC_MENU_COLS];
    int ok = bbc_config_change_check(m, menu->edit.machine, item, !fitted,
                                     &why) == BBC_COMPAT_OK;

    r->on = fitted;
    r->enabled = ok;
    if (!ok)
    {
        bbc_compat_text(&why, item, text, sizeof(text));
        (void)bbc_snprintf(r->value, sizeof(r->value), "(%s)", text);
    }
}

/* The row that opens the cartridge sockets: the Plus 1's, or the Master's. */
static void carts_open_row(const bbc_menu_t *menu, row_t *r)
{
    const bbc_config_model_t *m = &menu->edit.model[menu->edit.machine];
    char value[24];
    int n = (m->cart[0].id[0] != '\0') + (m->cart[1].id[0] != '\0');
    int usable = menu->edit.machine != BBC_MODEL_ELECTRON ||
                 (m->expansions & ELK_EXP_PLUS1) != 0u;

    (void)bbc_snprintf(value, sizeof(value), "%d fitted", n);
    open_row(r, menu->edit.machine == BBC_MODEL_ELECTRON ? "Plus 1 cartridges"
                                                          : "Cartridges",
             usable ? value : "(needs the Plus 1)", PAGE_CARTS, usable);
}

/* The Tube and 1 MHz bus rows that open their pages. */
static void ports_open_rows(const bbc_menu_t *menu, int i, row_t *r)
{
    const bbc_config_model_t *m = &menu->edit.model[menu->edit.machine];
    int usable = menu->edit.machine != BBC_MODEL_ELECTRON ||
                 (m->expansions & ELK_EXP_AP5) != 0u;
    const char *need = usable ? "" : "(needs the AP5)";

    if (i == 0)
    {
        open_row(r, "Tube coprocessor",
                 usable ? (m->tube[0] != '\0' ? m->tube : "none") : need,
                 PAGE_TUBE, usable);
    }
    else
    {
        char text[16];
        int n = (m->jim_ram_mb != 0u) + (m->music5000 != 0) +
                (m->beebsid != 0);

        (void)bbc_snprintf(text, sizeof(text), "%d fitted", n);
        open_row(r, "1 MHz bus", usable ? text : need, PAGE_BUS, usable);
    }
}

static void expansions_row(const bbc_menu_t *menu, int i, row_t *r)
{
    const bbc_config_model_t *m = &menu->edit.model[BBC_MODEL_ELECTRON];

    if (menu->edit.machine != BBC_MODEL_ELECTRON)
    {
        if (menu->edit.machine == BBC_MODEL_MASTER128)
        {
            if (i == 0)
            {
                carts_open_row(menu, r);
                return;
            }
            i--;
        }
        if (i == 2)
        {
            set_row(r, ROW_TOGGLE, "AMX mouse on the user port", "");
            r->id = I_AMX;
            compat_row(menu, r, BBC_ITEM_AMX,
                       menu->edit.model[menu->edit.machine].amx_mouse != 0);
            if (r->enabled && !r->on && !addon_offered(menu, "port.amx"))
            {
                r->enabled = 0;
                (void)bbc_snprintf(r->value, sizeof(r->value),
                                   "(board too slow)");
            }
            return;
        }
        ports_open_rows(menu, i, r);
        return;
    }
    if (i >= ELK_EXPANSION_ROWS)
    {
        ports_open_rows(menu, i - ELK_EXPANSION_ROWS, r);
        return;
    }
    if (i < 3)
    {
        static const int k_ids[3] = {I_PLUS1, I_PLUS3, I_AP5};
        static const bbc_item_t k_items[3] = {BBC_ITEM_PLUS1, BBC_ITEM_PLUS3,
                                              BBC_ITEM_AP5};

        set_row(r, ROW_TOGGLE,
                i == 0 ? "Electron Plus 1" : i == 1 ? "Electron Plus 3"
                                                    : "Electron AP5",
                "");
        r->id = k_ids[i];
        compat_row(menu, r, k_items[i],
                   (m->expansions & board_flag(k_ids[i])) != 0u);
    }
    else if (i == 3)
    {
        set_row(r, ROW_TOGGLE, "First Byte joystick", "");
        r->id = I_FIRSTBYTE;
        compat_row(menu, r, BBC_ITEM_FIRSTBYTE,
                   (m->expansions & ELK_EXP_FIRSTBYTE) != 0u);
    }
    else if (i == 4 || i == 5)
    {
        set_row(r, ROW_TOGGLE, i == 4 ? "Ramtop ElkSD64" : "Ramtop ElkSD128",
                "");
        r->id = i == 4 ? I_ELKSD64 : I_ELKSD128;
        compat_row(menu, r, i == 4 ? BBC_ITEM_ELKSD64 : BBC_ITEM_ELKSD128,
                   edge_index(m, i == 4 ? "elksd64" : "elksd128") >= 0);
    }
    else if (i == 6)
    {
        int plus3 = (m->expansions & ELK_EXP_PLUS3) != 0u;
        int bank0 = m->slot[0].kind == BBC_SLOT_EMPTY;

        set_row(r, ROW_TOGGLE, "Plus 3 DFS ROM",
                !plus3 ? "(needs Plus 3)" : !bank0 ? "(bank 0 in use)" : "");
        r->id = I_PLUS3_DFS;
        r->on = m->plus3_dfs != 0;
        r->enabled = plus3 && (bank0 || r->on);
    }
    else
    {
        carts_open_row(menu, r);
    }
}

static void storage_row(const bbc_menu_t *menu, int i, row_t *r)
{
    if (i == 0)
    {
        open_row(r, "Disc drives", "", PAGE_DRIVES, 1);
    }
    else if (i == 1)
    {
        const char *path = menu->edit.mmb.path;

        open_row(r, "MMC card", path[0] != '\0' ? base_name(path) : "(none)",
                 PAGE_MMC, 1);
    }
    else if (i == 2)
    {
        const char *path = menu->edit.tape;

        open_row(r, "Cassette tape", path[0] != '\0' ? base_name(path) : "(none)",
                 PAGE_TAPE, 1);
    }
    else
    {
        const bbc_config_model_t *m = &menu->edit.model[menu->edit.machine];
        char text[16];
        int n = 0;

        for (int u = 0; u < BBC_CONFIG_HD_UNITS; u++)
        {
            n += m->hd_image[u][0] != '\0';
        }
        (void)bbc_snprintf(text, sizeof(text), "%d fitted", n);
        open_row(r, "Hard disc images", text, PAGE_HARDDISC, 1);
    }
}

static void speed_row(const bbc_menu_t *menu, int i, row_t *r)
{
    if (i == 0)
    {
        char value[BBC_MENU_COLS + 1];
        bbc_overclock_t set = menu->edit.model[menu->edit.machine].overclock;
        bbc_overclock_t used = overclock_used(menu);

        option_value(value, sizeof(value), overclock_title(used),
                     overclock_title(set), used == set);
        if (!overclock_ok(menu, BBC_OVERCLOCK_2X))
        {
            char need[BBC_MENU_COLS + 1];

            (void)bbc_snprintf(need, sizeof(need), "(needs %s)",
                               bbc_cost_overclock_needs(
                                   menu->edit.machine, BBC_OVERCLOCK_2X, picture_used(menu),
                                   menu->edit.scanlines, menu->edit.statusbar));
            set_row(r, ROW_ITEM, "CPU overclock", need);
            r->enabled = 0;
        }
        else
        {
            set_row(r, ROW_ITEM, "CPU overclock", value);
        }
        r->id = I_OVERCLOCK;
        return;
    }
    set_row(r, ROW_ITEM, "Fast forward", fastfwd_title(menu->edit.fastfwd));
    r->id = I_FASTFWD;
}

static void small_row(const bbc_menu_t *menu, int i, row_t *r)
{
    if (menu->page == PAGE_RESET)
    {
        set_row(r, ROW_ITEM,
                i == 0 ? "Apply and reset"
                : i == 1 ? "Press BREAK"
                         : "Power off and on",
                i == 0 && pending(menu) ? "(changes waiting)" : "");
        r->id = i == 0 ? I_APPLY : i == 1 ? I_BREAK : I_POWER;
    }
    else if (menu->page == PAGE_CLOSE)
    {
        set_row(r, ROW_ITEM,
                i == 0 ? "Apply and reset"
                : i == 1 ? "Keep for later"
                         : "Discard",
                "");
        r->id = i == 0 ? I_APPLY : i == 1 ? I_KEEP : I_DISCARD;
    }
    else if (menu->page == PAGE_DISPLAY)
    {
        if (i == 2 || i == 4)
        {
            /* The link and its address, across the whole row. */
            set_row(r, ROW_ITEM,
                    i == 2 ? (menu->edit.net.remote ? menu->remote_info : "")
                           : menu->control_info,
                    "");
            r->enabled = 0;
            return;
        }
        if (i == 5)
        {
            char value[BBC_MENU_COLS + 1];
            char need[BBC_MENU_COLS + 1];

            option_value(value, sizeof(value),
                         picture_name(picture_used(menu)),
                         picture_name(menu->edit.picture),
                         picture_used(menu) == menu->edit.picture);
            if (!picture_has_choice(menu))
            {
                (void)bbc_snprintf(need, sizeof(need), "(needs %s)",
                                   bbc_cost_needs(BBC_PICTURE_STRETCH,
                                                  BBC_SCANLINES_OFF,
                                                  BBC_STATUSBAR_OFF));
                set_row(r, ROW_ITEM, "Picture size", need);
                r->enabled = 0;
            }
            else
            {
                set_row(r, ROW_ITEM, "Picture size", value);
            }
            r->id = I_PICTURE;
            return;
        }
        if (i == 8)
        {
            set_row(r, ROW_TOGGLE, "Wait for network at boot", "");
            r->id = I_NETWAIT;
            r->on = menu->edit.net.wait;
            return;
        }
        if (i == 10)
        {
            char value[BBC_MENU_COLS + 1];

            if (menu->edit.fan.pin == BBC_FAN_NO_PIN)
            {
                (void)bbc_snprintf(value, sizeof(value), "Off");
            }
            else
            {
                (void)bbc_snprintf(value, sizeof(value), "GPIO %d%s",
                                   menu->edit.fan.pin,
                                   menu->edit.fan.pin != menu->running.fan.pin
                                       ? " (next start)"
                                       : "");
            }
            set_row(r, ROW_ITEM, "Fan pin", value);
            r->id = I_FAN_PIN;
            return;
        }
        if (i == 14)
        {
            char value[BBC_MENU_COLS + 1];

            (void)bbc_snprintf(value, sizeof(value), "%s%s",
                               bbc_case_preset_name(menu->edit.case_.preset),
                               menu->edit.case_.preset !=
                                       menu->running.case_.preset
                                   ? " (next start)"
                                   : "");
            set_row(r, ROW_ITEM, "Case", value);
            r->id = I_CASE;
            return;
        }
        if (i == 13)
        {
            set_row(r, ROW_ITEM, "Clock source",
                    bbc_clock_source_text(menu->clock_source));
            r->enabled = 0;
            return;
        }
        if (i == 12)
        {
            if (cpu_clock_ok(menu))
            {
                set_row(r, ROW_ITEM, "CPU clock",
                        menu->edit.cpu_auto ? "Automatic" : "Maximum");
            }
            else
            {
                set_row(r, ROW_ITEM, "CPU clock", "(needs a faster board)");
                r->enabled = 0;
            }
            r->id = I_CPU_CLOCK;
            return;
        }
        if (i == 11)
        {
            char value[BBC_MENU_COLS + 1];

            (void)bbc_snprintf(value, sizeof(value), "%u C, off at %u C",
                               menu->edit.fan.on_c, menu->edit.fan.off_c);
            set_row(r, ROW_ITEM, "Fan on at", value);
            r->id = I_FAN_ON;
            r->enabled = menu->edit.fan.pin != BBC_FAN_NO_PIN;
            return;
        }
        if (i == 9)
        {
            char value[BBC_MENU_COLS + 1];
            int held = statusbar_ok(menu, menu->edit.statusbar);

            option_value(value, sizeof(value),
                         statusbar_name(held ? menu->edit.statusbar
                                             : BBC_STATUSBAR_OFF),
                         statusbar_name(menu->edit.statusbar), held);
            if (!statusbar_ok(menu, BBC_STATUSBAR_ON))
            {
                char need[BBC_MENU_COLS + 1];

                (void)bbc_snprintf(need, sizeof(need), "(needs %s)",
                                   bbc_cost_needs(picture_used(menu),
                                                  menu->edit.scanlines,
                                                  BBC_STATUSBAR_ON));
                set_row(r, ROW_ITEM, "Status bar", need);
                r->enabled = 0;
            }
            else
            {
                set_row(r, ROW_ITEM, "Status bar", value);
            }
            r->id = I_STATUSBAR;
            return;
        }
        if (i == 7)
        {
            open_row(r, "Notices", "", PAGE_NOTICES, 1);
            return;
        }
        if (i == 6)
        {
            char value[BBC_MENU_COLS + 1];
            char need[BBC_MENU_COLS + 1];
            int held = scanlines_ok(menu, menu->edit.scanlines);

            option_value(value, sizeof(value),
                         scanlines_name(held ? menu->edit.scanlines
                                             : BBC_SCANLINES_OFF),
                         scanlines_name(menu->edit.scanlines), held);
            if (!scanlines_has_choice(menu))
            {
                (void)bbc_snprintf(need, sizeof(need), "(needs %s)",
                                   bbc_cost_needs(picture_used(menu),
                                                  BBC_SCANLINES_LIGHT,
                                                  BBC_STATUSBAR_OFF));
                set_row(r, ROW_ITEM, "Scanlines", need);
                r->enabled = 0;
            }
            else
            {
                set_row(r, ROW_ITEM, "Scanlines", value);
            }
            r->id = I_SCANLINES;
            return;
        }
        set_row(r, ROW_TOGGLE,
                i == 0 ? "FPS counter" : i == 1 ? "Remote display"
                                                : "Control port",
                "");
        r->id = i == 0 ? I_FPS : i == 1 ? I_REMOTE : I_CONTROL;
        r->on = i == 0   ? menu->edit.show_fps
                : i == 1 ? menu->edit.net.remote
                         : menu->edit.control.on;
    }
    else if (i == 0)
    {
        set_row(r, ROW_ITEM, "Save settings", BBC_CONFIG_FILE);
        r->id = I_SAVE;
    }
    else if (i == 1)
    {
        set_row(r, ROW_ITEM, "Load saved settings", BBC_CONFIG_FILE);
        r->id = I_LOAD;
    }
    else
    {
        set_row(r, ROW_ITEM, "Restore defaults",
                menu->defaults_pending ? "Enter again to confirm; network kept" : "");
        r->id = I_DEFAULTS;
    }
}

/* One row for each kind of notice: what it covers and what happens to it. */
static void harddisc_row(const bbc_menu_t *menu, int i, row_t *r)
{
    const char *path = menu->edit.model[menu->edit.machine].hd_image[i];
    const char *slash = last_slash(path);
    char label[16];

    (void)bbc_snprintf(label, sizeof(label), "Drive %d", i);
    set_row(r, ROW_SUBMENU, label,
            path[0] == '\0' ? "(none)" : slash != NULL ? slash + 1 : path);
    r->id = I_HD_ATTACH;
    r->arg = i;
}

static void notice_row(const bbc_menu_t *menu, int i, row_t *r)
{
    static const char *const k_what[BBC_NOTICE_KINDS] = {
        "Remote viewers",     "Control port clients", "Discs and MMC card",
        "Card and settings",  "Network",              "Menu",
        "Late fields",        "Keyboard and BREAK",   "Machine and sound",
        "Errors"};
    static const char *const k_level[BBC_NOTICE_LEVELS] = {
        "Show", "Log only", "Quiet"};
    bbc_notice_level_t level = bbc_notice_level(&menu->edit.notice,
                                                (bbc_notice_kind_t)i);

    set_row(r, ROW_ITEM, k_what[i],
            i == BBC_NOTICE_ERROR ? "Always shown" : k_level[level]);
    r->id = I_NOTICE;
    r->arg = i;
    /* Errors are always shown, so there is nothing to choose. */
    r->enabled = i != BBC_NOTICE_ERROR;
}

/* How a ROM is named in a list: its title and version, or its file name when
 * it has no title; then the file, so the same ROM reads the same everywhere. */
static void rom_text(char *out, size_t cap, const bbc_romscan_entry_t *e,
                     const char *path)
{
    if (e == NULL || e->info.title[0] == '\0')
    {
        (void)bbc_snprintf(out, cap, "%s", base_name(path));
    }
    else
    {
        (void)bbc_snprintf(out, cap, "%s%s%s  %s%s", e->info.title,
                           e->info.version[0] != '\0' ? " " : "",
                           e->info.version, base_name(path),
                           e->info.carrier != NULL ? "  (carrier)" : "");
    }
}

/* A configured ROM's path for a row, or why it cannot be used. */
static void rom_value(const bbc_menu_t *menu, const char *path, row_t *r)
{
    char text[32];
    const char *why = rom_problem(menu, path, text, sizeof(text));

    if (path[0] == '\0')
    {
        set_text(r->value, sizeof(r->value), "(none)");
    }
    else if (why != NULL)
    {
        (void)bbc_snprintf(r->value, sizeof(r->value), "%s (%s)",
                           base_name(path), why);
    }
    else
    {
        set_text(r->value, sizeof(r->value), path);
    }
}

/* Sideways RAM the model has: slots set to RAM, and the Master's four. */
static int sideways_ram_slots(const bbc_menu_t *menu)
{
    const bbc_config_model_t *m = &menu->edit.model[menu->edit.machine];
    int n = 0;

    for (int slot = 0; slot < BBC_MACHINE_SLOT_COUNT; slot++)
    {
        n += m->slot[slot].kind == BBC_SLOT_RAM ||
             (m->slot[slot].kind == BBC_SLOT_EMPTY &&
              bbc_config_slot_builtin(menu->edit.machine, slot) != NULL &&
              slot >= 4 && slot <= 7);
    }
    return n;
}

/* System ROM, the character ROM (not the Electron's), the sideways slots,
 * and the main RAM where the model has a size to choose. */
static int roms_count(const bbc_menu_t *menu)
{
    return 2 + (menu->edit.machine != BBC_MODEL_ELECTRON ? 1 : 0) +
           (menu->edit.machine == BBC_MODEL_B ||
                    menu->edit.machine == BBC_MODEL_BPLUS
                ? 1
                : 0);
}

static void roms_row(const bbc_menu_t *menu, int i, row_t *r)
{
    const bbc_config_model_t *m = &menu->edit.model[menu->edit.machine];

    if (i >= 1 && menu->edit.machine == BBC_MODEL_ELECTRON)
    {
        i++;
    }
    if (i == 0)
    {
        set_row(r, ROW_SUBMENU, "System ROM", "");
        rom_value(menu, m->system_rom, r);
        r->id = I_ROM;
        r->arg = T_SYSTEM;
    }
    else if (i == 1)
    {
        set_row(r, ROW_SUBMENU, "Character ROM", "");
        rom_value(menu, m->font_rom, r);
        r->id = I_ROM;
        r->arg = T_FONT;
    }
    else if (i == 2)
    {
        char value[24];

        (void)bbc_snprintf(value, sizeof(value), "%d x 16K",
                           sideways_ram_slots(menu));
        open_row(r, "Sideways ROMs/RAM", value, PAGE_SLOTS, 1);
    }
    else
    {
        open_row(r, "Main RAM", "", PAGE_RAM, 1);
    }
}

/* The main RAM sizes a model can be built with. kb is what the machine
 * builds; 0 is the model's only size. */
typedef struct
{
    const char *label;
    int kb;
} ram_size_t;

typedef struct
{
    bbc_model_t model;
    int count;
    ram_size_t size[2];
} ram_sizes_t;

static const ram_sizes_t k_ram_sizes[] = {
    {BBC_MODEL_B, 2, {{"16K", 16}, {"32K", 32}}},
    {BBC_MODEL_BPLUS, 2, {{"64K, with shadow RAM", 64}, {"128K, B+128", 128}}},
    {BBC_MODEL_MASTER128, 1, {{"128K, with shadow RAM", 0}}},
    {BBC_MODEL_ELECTRON, 1, {{"32K", 0}}}};

static const ram_sizes_t *ram_sizes(const bbc_menu_t *menu)
{
    for (size_t i = 0; i < sizeof(k_ram_sizes) / sizeof(k_ram_sizes[0]); i++)
    {
        if (k_ram_sizes[i].model == menu->edit.machine)
        {
            return &k_ram_sizes[i];
        }
    }
    return &k_ram_sizes[0];
}

/* What each turbo board does, for the line under the RAM page's board row. */
static const char *board_note(int choice)
{
    return choice == BOARD_NONE        ? "Plain Electron, 1 MHz"
           : choice == BOARD_MRB_NORMAL ? "RAM &0000-&2FFF, 1 MHz"
           : choice == BOARD_MRB_TURBO  ? "RAM &0000-&2FFF, 2 MHz"
           : choice == BOARD_MRB_64K    ? "64K RAM, 2 MHz"
           : choice == BOARD_OSTC_OFF   ? "Board fitted, switch off"
                                        : "2 MHz with fast RAM";
}

/* Sideways RAM the model has: slots set to RAM, and the Master's four. */
/* The rows of the RAM boards fitted to a Model B or B+: a heading, one per
 * board, and the one that adds another. Other models have none. */
static int board_rows(const bbc_menu_t *menu)
{
    const bbc_config_model_t *m = &menu->edit.model[menu->edit.machine];
    int n = 0;

    if (menu->edit.machine == BBC_MODEL_ELECTRON)
    {
        return (m->expansions & ELK_EXP_PLUS1) != 0u ? 3 : 2;
    }
    if (menu->edit.machine == BBC_MODEL_MASTER128)
    {
        return 3;
    }
    if (menu->edit.machine != BBC_MODEL_B &&
        menu->edit.machine != BBC_MODEL_BPLUS)
    {
        return 0;
    }
    for (int i = 0; i < BBC_BOARD_MAX; i++)
    {
        n += m->fitted[i].id[0] != '\0';
    }
    return 2 + n;
}

/* Where a board puts its RAM: "banks 8-15", or the main RAM it replaces. */
static void board_where(const bbc_board_t *b, char *out, size_t cap)
{
    int lo = -1;
    int hi = -1;

    if (b->kind == BBC_BOARD_MAIN_RAM)
    {
        (void)bbc_snprintf(out, cap, "&3000-&7FFF");
        return;
    }
    if (b->kind == BBC_BOARD_CART)
    {
        (void)bbc_snprintf(out, cap, "%s",
                           b->ram == 0u ? "ROM" : b->ram == 1u ? "16K RAM"
                                                               : "2 x 16K RAM");
        return;
    }
    for (int bank = 0; bank < BBC_MACHINE_SLOT_COUNT; bank++)
    {
        if ((b->ram & (1u << bank)) != 0u)
        {
            lo = lo < 0 ? bank : lo;
            hi = bank;
        }
    }
    if (lo == hi)
    {
        (void)bbc_snprintf(out, cap, "bank %d", lo);
    }
    else
    {
        (void)bbc_snprintf(out, cap, "banks %d-%d", lo, hi);
    }
}

/* The cartridge sockets: the Electron's need the Plus 1, the Master's are
 * built in. */
static void cart_row(const bbc_menu_t *menu, int i, row_t *r)
{
    const bbc_config_model_t *m = &menu->edit.model[menu->edit.machine];
    int socket = i - 1;

    if (i == 0)
    {
        set_row(r, ROW_HEAD, "Cartridges", "");
    }
    else if (menu->edit.machine == BBC_MODEL_ELECTRON &&
             (m->expansions & ELK_EXP_PLUS1) == 0u)
    {
        set_row(r, ROW_ITEM, "Fit the Plus 1 to use cartridges", "");
        r->enabled = 0;
    }
    else
    {
        const bbc_board_t *b = bbc_board_find(m->cart[socket].id);

        static const char *const names[2][2] = {
            {"Cartridge slot 1", "Cartridge slot 2"},
            {"Front cartridge", "Rear cartridge"}};

        open_row(r, names[menu->edit.machine == BBC_MODEL_ELECTRON][socket],
                 b != NULL ? b->title : "empty",
                 b != NULL ? PAGE_BOARD : PAGE_BOARD_ADD, 1);
        r->id = b != NULL ? I_CART_OPEN : I_CART_ADD;
        r->arg = socket;
    }
}

static void fitted_row(const bbc_menu_t *menu, int i, row_t *r)
{
    const bbc_config_model_t *m = &menu->edit.model[menu->edit.machine];
    int at = 0;

    if (i == 0)
    {
        set_row(r, ROW_HEAD, "RAM boards", "");
        return;
    }
    for (int k = 0; k < BBC_BOARD_MAX; k++)
    {
        const bbc_board_t *b = bbc_board_find(m->fitted[k].id);
        char value[40];

        if (b == NULL)
        {
            continue;
        }
        if (++at == i)
        {
            board_where(b, value, sizeof(value));
            open_row(r, b->title, value, PAGE_BOARD, 1);
            r->id = I_BOARD_OPEN;
            r->arg = k;
            return;
        }
    }
    {
        const bbc_board_t *offered[BOARD_OFFER_MAX];

        open_row(r, "Add a board...", "", PAGE_BOARD_ADD,
                 bbc_config_boards_offered(m, menu->edit.machine, offered,
                                           BOARD_OFFER_MAX) > 0);
    }
}

/* The boards or cartridges the add page lists. */
static int boards_offered(const bbc_menu_t *menu, const bbc_board_t **out)
{
    const bbc_config_model_t *m = &menu->edit.model[menu->edit.machine];

    return menu->board_cart != 0
               ? bbc_config_carts_offered(m, menu->edit.machine,
                                          menu->board_cart - 1, out,
                                          BOARD_OFFER_MAX)
               : bbc_config_boards_offered(m, menu->edit.machine, out,
                                           BOARD_OFFER_MAX);
}

/* The fitted board or cartridge the board page is about. */
static bbc_config_board_t *sel_board(bbc_menu_t *menu)
{
    bbc_config_model_t *m = &menu->edit.model[menu->edit.machine];

    return menu->board_cart != 0 ? &m->cart[menu->board_cart - 1]
                                 : &m->fitted[menu->board_sel];
}

/* The boards that fit, to pick one. */
static void board_add_row(const bbc_menu_t *menu, int i, row_t *r)
{
    const bbc_board_t *offered[BOARD_OFFER_MAX];
    int n = boards_offered(menu, offered);
    char value[40];

    if (i >= n)
    {
        set_row(r, ROW_ITEM, "(nothing fits)", "");
        r->enabled = 0;
        return;
    }
    board_where(offered[i], value, sizeof(value));
    set_row(r, ROW_ITEM, offered[i]->title, value);
    r->id = I_BOARD_ADD;
    r->arg = i;
}

/* Whether the cartridge being looked at takes a ROM image from a file. */
static int cart_has_image(const bbc_menu_t *menu, const bbc_board_t *b)
{
    return menu->board_cart != 0 && b != NULL &&
           (strcmp(b->id, "romcart") == 0 || strcmp(b->id, "elksdp1") == 0 ||
            strcmp(b->id, "mastersd") == 0);
}

/* One fitted board: its write-protect link, its ROM image if it has one,
 * and taking it out. */
static int board_page_count(const bbc_menu_t *menu)
{
    const bbc_board_t *offered[BOARD_OFFER_MAX];

    if (menu->page == PAGE_BOARD_ADD)
    {
        int n = boards_offered(menu, offered);

        return n > 0 ? n : 1;
    }
    {
        const bbc_config_model_t *m = &menu->edit.model[menu->edit.machine];
        const bbc_config_board_t *f = menu->board_cart != 0
                                          ? &m->cart[menu->board_cart - 1]
                                          : &m->fitted[menu->board_sel];
        const bbc_board_t *b = bbc_board_find(f->id);

        return 1 + (b != NULL && b->has_wp) + cart_has_image(menu, b);
    }
}

static void board_row(const bbc_menu_t *menu, int i, row_t *r)
{
    const bbc_config_model_t *m = &menu->edit.model[menu->edit.machine];
    const bbc_config_board_t *f = menu->board_cart != 0
                                      ? &m->cart[menu->board_cart - 1]
                                      : &m->fitted[menu->board_sel];
    const bbc_board_t *b = bbc_board_find(f->id);

    if (b != NULL && b->has_wp && i == 0)
    {
        set_row(r, ROW_TOGGLE, "Write-protect link", "");
        r->id = I_BOARD_WP;
        r->on = f->wp;
        return;
    }
    if (cart_has_image(menu, b) && i == (b->has_wp ? 1 : 0))
    {
        set_row(r, ROW_SUBMENU, "ROM image",
                f->rom[0] != '\0' ? base_name(f->rom) : "(none)");
        r->id = I_ROM;
        r->arg = T_CART0 + menu->board_cart - 1;
        return;
    }
    set_row(r, ROW_ITEM, menu->board_cart != 0 ? "Take the cartridge out"
                                                : "Remove the board", "");
    r->id = I_BOARD_REMOVE;
}

/* Heading and the sizes. */
static int ram_count(const bbc_menu_t *menu)
{
    return 1 + ram_sizes(menu)->count;
}

static void ram_row(const bbc_menu_t *menu, int i, row_t *r)
{
    const ram_sizes_t *sizes = ram_sizes(menu);
    const bbc_config_model_t *m = &menu->edit.model[menu->edit.machine];

    if (i == 0)
    {
        set_row(r, ROW_HEAD, "Main RAM", "");
    }
    else if (i <= sizes->count)
    {
        const ram_size_t *size = &sizes->size[i - 1];

        set_row(r, ROW_RADIO, size->label, "");
        r->id = I_RAM_SIZE;
        r->arg = size->kb;
        r->on = size->kb == 0 ||
                size->kb == bbc_config_ram_kb(m, menu->edit.machine);
        if (!r->on)
        {
            /* A size that would take banks from a fitted board is refused. */
            bbc_config_model_t trial = *m;

            bbc_config_set_ram_kb(&trial, menu->edit.machine, size->kb);
            if (bbc_config_drop_unfit(&trial, menu->edit.machine) > 0)
            {
                set_text(r->value, sizeof(r->value),
                         "(a fitted board uses its banks)");
                r->enabled = 0;
            }
        }
    }
}

/* Inside the case: on the Electron the turbo board and the 2 MHz option, on
 * the Model B and B+ the RAM boards. */
static int upgrades_count(const bbc_menu_t *menu)
{
    return menu->edit.machine == BBC_MODEL_ELECTRON ? BOARD_COUNT + 3
                                                     : board_rows(menu);
}

static void upgrades_row(const bbc_menu_t *menu, int i, row_t *r)
{
    const bbc_config_model_t *m = &menu->edit.model[menu->edit.machine];

    if (menu->edit.machine != BBC_MODEL_ELECTRON)
    {
        fitted_row(menu, i, r);
    }
    else if (i == 0)
    {
        set_row(r, ROW_HEAD, "Turbo board", "");
    }
    else if (i <= BOARD_COUNT)
    {
        set_row(r, ROW_RADIO, k_boards[i - 1], "");
        r->id = I_BOARD;
        r->arg = i - 1;
        r->on = board_choice(m) == i - 1;
    }
    else if (i == BOARD_COUNT + 1)
    {
        set_row(r, ROW_ITEM, board_note(board_choice(m)), "");
        r->enabled = 0;
    }
    else
    {
        set_row(r, ROW_TOGGLE, "Unrestricted 2 MHz",
                m->unrestricted != 0 ? "(not real hardware)" : "");
        r->id = I_UNRESTRICTED;
        r->on = m->unrestricted != 0;
    }
}

/* A slot: what the hardware calls it, then what it holds. */
static void slots_row(const bbc_menu_t *menu, int i, row_t *r)
{
    const bbc_config_model_t *m = &menu->edit.model[menu->edit.machine];
    int slot = BBC_MACHINE_SLOT_COUNT - i;
    const bbc_config_slot_t *s;
    const char *hardware = bbc_config_slot_label(menu->edit.machine, slot);
    const char *builtin = bbc_config_slot_builtin(menu->edit.machine, slot);
    const char *locked = NULL;
    bbc_slot_rule_t rule = slot_rule(menu, slot, 0, &locked);
    const bbc_romscan_entry_t *found;
    char label[24];
    char why[32];
    char value[BBC_CONFIG_PATH_MAX];

    if (i == 0)
    {
        set_row(r, ROW_SUBMENU, "Insert a ROM", "");
        r->id = I_ROM;
        r->arg = T_INSERT;
        return;
    }
    s = &m->slot[slot];
    if (hardware != NULL && rule != BBC_SLOT_RULE_LOCKED)
    {
        (void)bbc_snprintf(label, sizeof(label), "Slot %d  %s", slot, hardware);
    }
    else
    {
        (void)bbc_snprintf(label, sizeof(label), "Slot %d", slot);
    }
    if (rule == BBC_SLOT_RULE_LOCKED)
    {
        (void)bbc_snprintf(value, sizeof(value), "(%s)",
                           locked != NULL ? locked : hardware);
    }
    else if (s->kind == BBC_SLOT_RAM)
    {
        (void)bbc_snprintf(value, sizeof(value), "sideways RAM");
    }
    else if (s->kind == BBC_SLOT_ROM)
    {
        found = scan_find(menu, s->path);
        if (rom_problem(menu, s->path, why, sizeof(why)) != NULL)
        {
            (void)bbc_snprintf(value, sizeof(value), "%s (%s)",
                               base_name(s->path), why);
        }
        else if (found != NULL)
        {
            rom_text(value, sizeof(value), found, s->path);
        }
        else
        {
            (void)bbc_snprintf(value, sizeof(value), "%s", s->path);
        }
    }
    else
    {
        (void)bbc_snprintf(value, sizeof(value), "%s",
                           builtin != NULL ? builtin : "(empty)");
    }
    set_row(r, ROW_SUBMENU, label, value);
    r->id = I_ROM;
    r->arg = T_SLOT0 + slot;
    r->enabled = rule != BBC_SLOT_RULE_LOCKED;
}

static int pick_extra(const bbc_menu_t *menu)
{
    if (!target_is_slot(menu->target))
    {
        return 0;
    }
    return slot_rule(menu, menu->target - T_SLOT0, 0, NULL) ==
                   BBC_SLOT_RULE_ROM_ONLY
               ? 1
               : 2;
}

static void insert_row(const bbc_menu_t *menu, int i, row_t *r)
{
    int slot = menu->slot_pick[i];
    const bbc_config_slot_t *s = &menu->edit.model[menu->edit.machine].slot[slot];
    const char *builtin = bbc_config_slot_builtin(menu->edit.machine, slot);
    const char *hardware = bbc_config_slot_label(menu->edit.machine, slot);
    const bbc_romscan_entry_t *found;
    const char *why;
    char label[24];
    char value[BBC_CONFIG_PATH_MAX];

    if (hardware != NULL)
    {
        (void)bbc_snprintf(label, sizeof(label), "Slot %d  %s", slot, hardware);
    }
    else
    {
        (void)bbc_snprintf(label, sizeof(label), "Slot %d", slot);
    }
    if (s->kind == BBC_SLOT_RAM)
    {
        (void)bbc_snprintf(value, sizeof(value), "sideways RAM (replace)");
    }
    else if (s->kind == BBC_SLOT_ROM)
    {
        char name[BBC_CONFIG_PATH_MAX - 16];

        found = scan_find(menu, s->path);
        rom_text(name, sizeof(name), found, s->path);
        (void)bbc_snprintf(value, sizeof(value), "%s (replace)", name);
    }
    else if (builtin != NULL)
    {
        (void)bbc_snprintf(value, sizeof(value), "%s (replace)", builtin);
    }
    else
    {
        (void)bbc_snprintf(value, sizeof(value), "empty");
    }
    why = insert_blocked(menu, slot);
    if (why != NULL)
    {
        (void)bbc_snprintf(value, sizeof(value), "(%s)", why);
    }
    set_row(r, ROW_ITEM, label, value);
    r->id = I_INSERT;
    r->arg = slot;
    r->enabled = why == NULL;
}

/* Rows for the ROMs that work here, or one saying there are none. */
static int pick_offered(const bbc_menu_t *menu)
{
    return menu->pick_count > 0 ? menu->pick_count : 1;
}

/* The heading and rows of the ROMs nothing is known about. */
static int pick_unknown_rows(const bbc_menu_t *menu)
{
    return menu->unknown_count > 0 ? menu->unknown_count + 1 : 0;
}

static void unknown_row(const bbc_menu_t *menu, int i, row_t *r)
{
    if (i == 0)
    {
        set_row(r, ROW_HEAD, "Unknown ROMs", "");
    }
    else
    {
        const bbc_romscan_entry_t *e = &menu->scan->entry[menu->unknown[i - 1]];
        char label[BBC_MENU_COLS + 1];
        char text[BBC_MENU_COLS + 1];

        rom_text(text, sizeof(text), e, e->path);
        (void)bbc_snprintf(label, sizeof(label), "%s  (not known)", text);
        set_row(r, ROW_ITEM, label, "");
        r->id = I_UNKNOWN;
        r->arg = menu->unknown[i - 1];
        r->enabled = 0;
    }
}

static void pick_row(const bbc_menu_t *menu, int i, row_t *r)
{
    const bbc_config_model_t *m = &menu->edit.model[menu->edit.machine];
    int extra = pick_extra(menu);
    const bbc_config_slot_t *slot =
        target_is_slot(menu->target) ? &m->slot[menu->target - T_SLOT0] : NULL;

    if (i < extra)
    {
        set_row(r, ROW_RADIO, i == 0 ? "<empty>" : "<sideways RAM>", "");
        r->id = i == 0 ? I_PICK_EMPTY : I_PICK_RAM;
        r->on = slot->kind == (i == 0 ? BBC_SLOT_EMPTY : BBC_SLOT_RAM);
    }
    else if (i - extra < menu->pick_count)
    {
        const bbc_romscan_entry_t *e = &menu->scan->entry[menu->pick[i - extra]];
        const char *current = menu->target == T_SYSTEM  ? m->system_rom
                              : menu->target == T_FONT ? m->font_rom
                              : slot != NULL           ? slot->path
                              : menu->target == T_TUBE ? m->tube_rom
                              : menu->target >= T_CART0
                                  ? m->cart[menu->target - T_CART0].rom
                                  : "";
        char label[BBC_MENU_COLS + 1];
        char text[BBC_MENU_COLS + 1];

        rom_text(text, sizeof(text), e, e->path);
        (void)bbc_snprintf(label, sizeof(label), "%s  %uK", text,
                           (unsigned)((e->info.size + 1023u) / 1024u));
        set_row(r, ROW_RADIO, label, "");
        r->id = I_PICK;
        r->arg = menu->pick[i - extra];
        r->on = current[0] != '\0' && strcmp(current, e->path) == 0 &&
                (slot == NULL || slot->kind == BBC_SLOT_ROM);
    }
    else if (menu->pick_count == 0 && i - extra == 0)
    {
        char text[48];

        (void)bbc_snprintf(text, sizeof(text), "(no ROMs for the %s found)",
                           machine_name(menu->edit.machine));
        set_row(r, ROW_ITEM, text, "");
        r->enabled = 0;
    }
    else
    {
        unknown_row(menu, i - extra - pick_offered(menu), r);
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
    /* A row with nothing beside its label may use the room for the value. */
    put_at(menu, screen, LABEL_COL, r->label,
           r->value[0] == '\0' && r->kind != ROW_SUBMENU
               ? BBC_MENU_COLS - 1 - LABEL_COL
               : ARROW_COL - LABEL_COL - 1);
    if (r->kind == ROW_SUBMENU)
    {
        menu->text[screen][ARROW_COL] = BBC_GLYPH_ARROW;
    }
    put_value(menu, screen, VALUE_COL, r->value);
}

static const char *const k_joy_port_src[] = {"Auto",  "Off",  "Pad 1",
                                             "Pad 2", "Keys", "Remote"};
static const char *const k_joy_source[] = {"Left stick", "D-pad", "Both"};
static const char *const k_joy_key_what[] = {"Key for up",    "Key for down",
                                             "Key for left",  "Key for right",
                                             "Key for fire 1", "Key for fire 2"};

static uint8_t *joy_key_slot(bbc_config_joy_t *j, int n)
{
    uint8_t *k[6] = {&j->keys.up,   &j->keys.down, &j->keys.left,
                     &j->keys.right, &j->keys.fire, &j->keys.fire2};

    return k[n];
}

/* The key's name, or "none" for no key. */
static void usage_text(char *out, size_t cap, unsigned usage)
{
    char buf[BBC_JOY_NAME_MAX];
    const char *n = usage != 0u ? bbc_joy_usage_name(usage, buf) : NULL;

    set_text(out, cap, n != NULL ? n : "none");
}

static void joy_row(const bbc_menu_t *menu, int i, row_t *r)
{
    static const char *const k_axis[] = {"Invert X of stick 1",
                                         "Invert Y of stick 1",
                                         "Invert X of stick 2",
                                         "Invert Y of stick 2"};
    const bbc_config_joy_t *j = &menu->edit.joy;
    char text[BBC_MENU_COLS + 1];

    if (i < 2)
    {
        (void)bbc_snprintf(text, sizeof(text), "Joystick %d", i + 1);
        set_row(r, ROW_ITEM, text, k_joy_port_src[j->port[i]]);
        r->id = I_JOY_PORT;
        r->arg = i;
    }
    else if (i == 2)
    {
        set_row(r, ROW_ITEM, "Pad stick", k_joy_source[j->map.source]);
        r->id = I_JOY_SOURCE;
    }
    else if (i == 3)
    {
        (void)bbc_snprintf(text, sizeof(text), "%u%%", j->map.deadzone);
        set_row(r, ROW_ITEM, "Dead zone", text);
        r->id = I_JOY_DEADZONE;
    }
    else if (i < 8)
    {
        int n = i - 4;

        set_row(r, ROW_TOGGLE, k_axis[n], "");
        r->id = I_JOY_INVERT;
        r->arg = n;
        r->on = n % 2 == 0 ? j->map.invert_x[n / 2] : j->map.invert_y[n / 2];
    }
    else if (i < 10)
    {
        (void)bbc_snprintf(text, sizeof(text), "Fire %d button", i - 7);
        set_row(r, ROW_ITEM, text,
                bbc_joy_button_name(i == 8 ? j->map.fire1 : j->map.fire2));
        r->id = I_JOY_FIRE;
        r->arg = i - 8;
    }
    else if (i < 16)
    {
        usage_text(text, sizeof(text),
                   *joy_key_slot((bbc_config_joy_t *)j, i - 10));
        set_row(r, ROW_ITEM, k_joy_key_what[i - 10], text);
        r->id = I_JOY_KEY;
        r->arg = i - 10;
    }
    else if (i == 16)
    {
        open_row(r, "Keys on pad buttons", "", PAGE_PADKEYS, 1);
    }
    else if (i == 17)
    {
        set_row(r, ROW_TOGGLE, "Key ghosting", "");
        r->id = I_KEY_GHOSTING;
        r->on = menu->edit.key_ghosting;
    }
    else
    {
        const bbc_pad_t *p = &menu->joy_live.pad[i - 18];

        (void)bbc_snprintf(text, sizeof(text), "Pad %d", i - 17);
        set_row(r, ROW_ITEM, text, "");
        r->enabled = 0;
        if (p->present)
        {
            size_t at;

            (void)bbc_snprintf(r->value, sizeof(r->value),
                               "L %4d %4d  R %4d %4d  ", p->lx / 256,
                               p->ly / 256, p->rx / 256, p->ry / 256);
            at = strlen(r->value);
            for (int b = 0; b < BBC_PAD_BUTTONS && at + 1 < sizeof(r->value);
                 b++)
            {
                const char *n = bbc_joy_button_name(b);

                r->value[at++] = (p->buttons >> b) & 1u ? (char)(n[0] & ~0x20)
                                                       : '-';
            }
            r->value[at] = '\0';
        }
        else
        {
            set_text(r->value, sizeof(r->value), "not plugged in");
        }
    }
}

static void padkey_row(const bbc_menu_t *menu, int i, row_t *r)
{
    char text[BBC_MENU_COLS + 1];
    unsigned usage = 0;

    for (int n = 0; n < menu->edit.joy.padkeys.count; n++)
    {
        if (menu->edit.joy.padkeys.key[n].button == i)
        {
            usage = menu->edit.joy.padkeys.key[n].usage;
        }
    }
    usage_text(text, sizeof(text), usage);
    set_row(r, ROW_ITEM, bbc_joy_button_name(i), text);
    r->id = I_PADKEY;
    r->arg = i;
}

/* Enter on a joystick row steps its value to the next one; the menu has no
 * left and right to adjust with. */
static void joy_change(bbc_menu_t *menu, const row_t *r)
{
    bbc_config_joy_t *j = &menu->edit.joy;

    switch (r->id)
    {
    case I_JOY_PORT:
        j->port[r->arg] = (bbc_joy_port_src_t)((j->port[r->arg] + 1) %
                                               (int)(sizeof(k_joy_port_src) /
                                                     sizeof(k_joy_port_src[0])));
        break;
    case I_JOY_SOURCE:
        j->map.source = (bbc_joy_source_t)((j->map.source + 1) % 3);
        break;
    case I_JOY_DEADZONE:
        j->map.deadzone = j->map.deadzone >= 50u ? 0u : j->map.deadzone + 5u;
        break;
    case I_JOY_INVERT:
        if (r->arg % 2 == 0)
        {
            j->map.invert_x[r->arg / 2] = !j->map.invert_x[r->arg / 2];
        }
        else
        {
            j->map.invert_y[r->arg / 2] = !j->map.invert_y[r->arg / 2];
        }
        break;
    case I_JOY_FIRE:
    {
        int *b = r->arg == 0 ? &j->map.fire1 : &j->map.fire2;

        *b = (*b + 1) % BBC_PAD_BUTTONS;
        break;
    }
    case I_JOY_KEY:
    {
        uint8_t *k = joy_key_slot(j, r->arg);

        *k = (uint8_t)bbc_joy_usage_next(*k);
        break;
    }
    default:
    {
        unsigned usage = 0;

        for (int n = 0; n < j->padkeys.count; n++)
        {
            if (j->padkeys.key[n].button == r->arg)
            {
                usage = j->padkeys.key[n].usage;
            }
        }
        (void)bbc_joy_padkeys_set(&j->padkeys, r->arg,
                                  bbc_joy_usage_next(usage));
        break;
    }
    }
    menu->running.joy = *j;
}

void bbc_menu_set_joy(bbc_menu_t *menu, const bbc_joy_live_t *live)
{
    menu->joy_live = *live;
}

static const char *page_title(const bbc_menu_t *menu)
{
    static const char *const k_titles[PAGE_COUNT] = {
        "main menu",  "machine", "disc drives", "MMC card", "cassette tape", "memory and ROMs",
        "sideways ROMs and RAM", "main RAM", "expansions", "reset",
        "display and remote", "settings", "choose a file", "", "",
        "add a RAM board", "RAM board", "notices", "hard disc images",
        "joysticks", "pad buttons that press keys", "speed",
        "internal upgrades", "cartridges", "storage", "Tube coprocessor",
        "1 MHz bus", "changes are waiting"};

    if (menu->page == PAGE_INSERT_SLOT)
    {
        return "insert into which slot";
    }
    if (menu->page == PAGE_PICK)
    {
        return menu->target == T_INSERT   ? "insert a ROM"
               : menu->target == T_SYSTEM ? "system ROM"
               : menu->target == T_FONT   ? "character ROM"
               : menu->target == T_TUBE   ? "Tube client ROM"
               : menu->target >= T_CART0 ? "cartridge ROM"
                                          : "sideways ROM";
    }
    return k_titles[menu->page];
}

/* Message box: width of its text, and the most lines it holds. */
#define BOX_TEXT 26
#define BOX_LINES 6

/* A framed message with an OK button, centred over the page. */
static void draw_box(bbc_menu_t *menu)
{
    const char *text = menu->status;
    char lines[BOX_LINES][BOX_TEXT + 1];
    int count = 0;
    int width = BOX_TEXT + 4;
    int left = (BBC_MENU_COLS - width) / 2;
    int top;
    int row;

    while (*text != '\0' && count < BOX_LINES)
    {
        size_t n = strlen(text);
        size_t cut;

        if (n > BOX_TEXT)
        {
            cut = BOX_TEXT;
            while (cut > 0 && text[cut] != ' ')
            {
                cut--;
            }
            if (cut == 0)
            {
                cut = BOX_TEXT;
            }
        }
        else
        {
            cut = n;
        }
        memcpy(lines[count], text, cut);
        lines[count++][cut] = '\0';
        text += cut;
        while (*text == ' ')
        {
            text++;
        }
    }
    top = (BBC_MENU_ROWS - (count + 5)) / 2;
    for (row = 0; row < count + 5; row++)
    {
        int y = top + row;
        char edge = row == 0 ? BBC_GLYPH_TL : row == count + 4 ? BBC_GLYPH_BL
                                                               : BBC_GLYPH_VLINE;

        memset(menu->cell[y] + left, BBC_MENU_CELL_TITLE, (size_t)width);
        memset(menu->text[y] + left, ' ', (size_t)width);
        if (row == 0 || row == count + 4)
        {
            memset(menu->text[y] + left, BBC_GLYPH_HLINE, (size_t)width);
        }
        menu->text[y][left] = edge;
        menu->text[y][left + width - 1] =
            row == 0 ? BBC_GLYPH_TR : row == count + 4 ? BBC_GLYPH_BR
                                                       : BBC_GLYPH_VLINE;
        if (row >= 2 && row < count + 2)
        {
            put_at(menu, y, left + 2, lines[row - 2], BOX_TEXT);
        }
    }
    row = top + count + 3;
    memcpy(menu->text[row] + left + (width - 6) / 2, "[ OK ]", 6);
    memset(menu->cell[row] + left + (width - 6) / 2, BBC_MENU_CELL_SELECTED, 6);
}

const char *bbc_menu_title(const bbc_menu_t *menu)
{
    return page_title(menu);
}

int bbc_menu_row_count(const bbc_menu_t *menu)
{
    return page_count(menu);
}

int bbc_menu_cursor(const bbc_menu_t *menu)
{
    return menu->cursor;
}

void bbc_menu_describe(const bbc_menu_t *menu, int first, int max,
                       bbc_menu_row_fn emit, void *context)
{
    int rows = page_count(menu);

    for (int i = first < 0 ? 0 : first; i < rows && max > 0; i++)
    {
        row_t r;
        char flags[8];
        size_t n = 0;

        page_row(menu, i, &r);
        if (r.kind == ROW_BLANK)
        {
            continue;
        }
        max--;
        if (i == menu->cursor)
        {
            flags[n++] = 's';
        }
        if (r.on && (r.kind == ROW_TOGGLE || r.kind == ROW_RADIO))
        {
            flags[n++] = 'o';
        }
        if (!r.enabled)
        {
            flags[n++] = 'd';
        }
        flags[n++] = r.kind == ROW_HEAD     ? 'h'
                     : r.kind == ROW_TOGGLE ? 't'
                     : r.kind == ROW_RADIO  ? 'r'
                     : r.kind == ROW_SUBMENU ? 'm'
                                             : '-';
        flags[n] = '\0';
        emit(context, i, flags, r.label, r.value);
    }
}

int bbc_menu_key_named(const char *name)
{
    static const struct
    {
        const char *name;
        int key;
    } names[] = {{"up", BBC_MENU_KEY_UP},        {"down", BBC_MENU_KEY_DOWN},
                 {"left", BBC_MENU_KEY_LEFT},    {"right", BBC_MENU_KEY_RIGHT},
                 {"enter", BBC_MENU_KEY_ENTER},  {"esc", BBC_MENU_KEY_ESC},
                 {"back", BBC_MENU_KEY_BACK},    {"delete", BBC_MENU_KEY_DELETE},
                 {"pgup", BBC_MENU_KEY_PAGE_UP}, {"pgdn", BBC_MENU_KEY_PAGE_DOWN},
                 {"home", BBC_MENU_KEY_HOME},    {"end", BBC_MENU_KEY_END},
                 {"space", ' '}};

    for (size_t i = 0; i < sizeof(names) / sizeof(names[0]); i++)
    {
        const char *a = names[i].name;
        const char *b = name;

        while (*a != '\0' && (*b | 0x20) == *a)
        {
            a++;
            b++;
        }
        if (*a == '\0' && *b == '\0')
        {
            return names[i].key;
        }
    }
    if (name[0] >= 32 && name[0] < 127 && name[1] == '\0')
    {
        return name[0];
    }
    return 0;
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
    if (menu->status[0] != '\0')
    {
        draw_box(menu);
    }
}
