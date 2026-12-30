#ifndef BBC_MENU_H
#define BBC_MENU_H

/* The run-time menu: a text screen drawn over the paused machine.
 *
 * The menu edits a copy of the configuration. Disc changes take effect at
 * once; the machine, its ROMs and the MMC card are held as pending until
 * "Apply and reset". Each key press may return an action for the host to
 * carry out, after which the host reads the configuration back from the
 * menu. The menu reads folders on the SD card through the host's list function. */

#include "bbc_hotkey.h"

#include <stddef.h>
#include <stdint.h>

#include "bbc_config.h"
#include "bbc_romscan.h"

#define BBC_MENU_COLS 80
#define BBC_MENU_ROWS 32
#define BBC_MENU_ENTRIES 1000
/* How many pages deep the menu goes. */
#define BBC_MENU_DEPTH 8

/* Keys: printable ASCII as itself, and these. Esc and Back go up one
 * page, and Esc closes the menu from the main page. */
enum
{
    BBC_MENU_KEY_UP = 0x100,
    BBC_MENU_KEY_DOWN,
    BBC_MENU_KEY_LEFT,
    BBC_MENU_KEY_RIGHT,
    BBC_MENU_KEY_ENTER,
    BBC_MENU_KEY_BACK,
    BBC_MENU_KEY_DELETE,
    BBC_MENU_KEY_PAGE_UP,
    BBC_MENU_KEY_PAGE_DOWN,
    BBC_MENU_KEY_HOME,
    BBC_MENU_KEY_END,
    BBC_MENU_KEY_ESC
};

/* F11 on a USB keyboard opens and closes the menu. */
#define BBC_MENU_USB_HOTKEY BBC_HOTKEY_MENU_USAGE

/* The menu key for a USB usage pressed with these modifiers, or 0. */
int bbc_menu_usb_key(uint8_t usage, uint8_t modifiers);

typedef enum
{
    BBC_MENU_NONE = 0,
    /* Close the menu and carry on. */
    BBC_MENU_RESUME,
    /* Rebuild the machine from bbc_menu_config(), power it on, close. */
    BBC_MENU_APPLY,
    /* Press BREAK, close. */
    BBC_MENU_BREAK,
    /* Power the machine off and on as it is, close. */
    BBC_MENU_POWER,
    /* Put the configured image in drive bbc_menu_drive(), or take it out
     * if the configuration has none. Also used for write protect. */
    BBC_MENU_DRIVE,
    /* The same, then boot the disc in drive 0 (SHIFT+BREAK). */
    BBC_MENU_DRIVE_BOOT,
    /* Start or stop the remote display as bbc_menu_config()->net.remote
     * says. It applies at once, so the running configuration follows. */
    BBC_MENU_REMOTE,
    /* Open or close the control port as bbc_menu_config()->control.on
     * says. It applies at once. */
    BBC_MENU_CONTROL,
    /* Show or hide the frame rate counter as bbc_menu_config()->show_fps
     * says. It applies at once, so the running configuration follows. */
    BBC_MENU_FPS,
    /* Key ghosting changed: bbc_menu_config()->key_ghosting. It applies at
     * once, so the running configuration follows. */
    BBC_MENU_KEY_GHOSTING,
    /* The clock mode changed: bbc_menu_config()->cpu_auto. It applies at
     * once. */
    BBC_MENU_CPU_CLOCK,
    /* The picture size changed: bbc_menu_config()->picture. It applies at
     * once, so the running configuration follows. */
    BBC_MENU_PICTURE,
    /* The scanline level changed: bbc_menu_config()->scanlines. It applies
     * at once. */
    BBC_MENU_SCANLINES,
    /* A notice level changed: bbc_menu_config()->notice. It applies at
     * once. */
    BBC_MENU_NOTICES,
    /* Show the keyboard overlay: close the menu and draw it. */
    BBC_MENU_SHOW_KEYBOARD,
    /* The status bar setting changed: bbc_menu_config()->statusbar. It
     * applies at once. */
    BBC_MENU_STATUSBAR,
    /* The CPU overclock of the edited machine changed:
     * bbc_menu_config()->model[machine].overclock. It applies at once. */
    BBC_MENU_OVERCLOCK,
    /* The fast forward mode changed: bbc_menu_config()->fastfwd. It applies
     * at once. */
    BBC_MENU_FASTFWD,
    /* The fan settings changed: bbc_menu_config()->fan. The temperatures
     * apply at once, the pin at the next start. */
    BBC_MENU_FAN,
    /* The tape in the deck changed (or was ejected): bbc_menu_config()->tape. */
    BBC_MENU_TAPE,
    /* Wind the tape back to its start. */
    BBC_MENU_TAPE_REWIND,
    /* Make an empty tape and put it in the deck. */
    BBC_MENU_TAPE_NEW,
    /* A joystick setting changed: bbc_menu_config()->joy. It applies at
     * once. */
    BBC_MENU_JOYSTICK,
    /* Write bbc_menu_config() to the card. */
    BBC_MENU_SAVE,
    /* Read the saved settings and give them to bbc_menu_replace_edit(). */
    BBC_MENU_LOAD
} bbc_menu_action_t;

/* Cell attributes: ink in bits 0-2 (white, grey, green, red, black) and
 * paper in bits 3-4 (black, blue, white). */
typedef enum
{
    BBC_MENU_CELL_TEXT = 0,
    BBC_MENU_CELL_DIM = 1,
    BBC_MENU_CELL_ON = 2,
    BBC_MENU_CELL_OFF = 3,
    BBC_MENU_CELL_SELECTED = 1 << 3,
    BBC_MENU_CELL_SELECTED_ON = (1 << 3) | 2,
    BBC_MENU_CELL_SELECTED_OFF = (1 << 3) | 3,
    BBC_MENU_CELL_SELECTED_DIM = (1 << 3) | 1,
    BBC_MENU_CELL_TITLE = (2 << 3) | 4,
    BBC_MENU_CELL_HEAD = BBC_MENU_CELL_TITLE,
    BBC_MENU_CELL_DISABLED = BBC_MENU_CELL_DIM
} bbc_menu_cell_t;

/* Folder listing: call add for each entry (with its size) and return 0, or -1
 * if the folder cannot be read. Reading a file's first bytes lets the menu
 * tell ROM images apart; see bbc_romscan.h. */
typedef bbc_romscan_add_fn bbc_menu_add_fn;
typedef bbc_romscan_list_fn bbc_menu_list_fn;
typedef bbc_romscan_read_fn bbc_menu_read_fn;

/* Called during slow work, such as reading the ROMs on the card, with a line
 * saying how far it has got, and with NULL when that work is done. The host
 * draws the line and may yield. */
typedef void (*bbc_menu_busy_fn)(void *context, const char *text);

typedef struct
{
    char name[BBC_CONFIG_PATH_MAX];
    uint8_t is_dir;
} bbc_menu_entry_t;

/* The pads as last read, for the Joysticks page's live lines. */
typedef struct
{
    bbc_pad_t pad[2];
} bbc_joy_live_t;

typedef struct
{
    bbc_config_t running;
    bbc_config_t edit;
    int page;
    int cursor;
    int top;
    /* The pages above this one, to come back to. */
    int depth;
    struct
    {
        int page;
        int cursor;
        int top;
    } parent[BBC_MENU_DEPTH];
    int drive;

    /* The file browser: what the chosen file is for, and the folder. */
    int target;
    int boot_after; /* the chosen disc is to be booted once it is in */
    char folder[BBC_CONFIG_PATH_MAX];
    bbc_menu_entry_t entries[BBC_MENU_ENTRIES];
    int entry_count;
    int truncated;

    char status[BBC_MENU_COLS + 1];
    /* Restore defaults was chosen once: the next Enter on it does it. */
    int defaults_pending, defaults_armed;
    /* Machine changes were kept for later: the next open restores them. */
    int keep;
    /* Settings set from outside the menu, waiting for Apply: kept when the
     * menu reopens. */
    int staged;
    /* The fan pin and case chosen for the next start: kept when the menu
     * reopens, so a later Save still writes them. */
    int later;
    int later_fan_pin;
    bbc_case_settings_t later_case;
    /* The ROM the Plus 1 and Plus 3 switches last fitted, so switching off
     * takes out that one and no other. */
    char fitted[2][BBC_CONFIG_PATH_MAX];
    char mmb_fault[BBC_MENU_COLS + 1];
    char tape_note[BBC_MENU_COLS + 1];
    char remote_info[BBC_MENU_COLS + 1];
    char control_info[BBC_MENU_COLS + 1];
    bbc_clock_source_t clock_source; /* shown on the Display and remote page */
    char board_info[BBC_MENU_COLS + 1];
    bbc_joy_live_t joy_live;
    bbc_host_t host;
    bbc_menu_list_fn list;
    void *list_context;
    bbc_menu_read_fn read;
    void *read_context;

    /* ROM images found on the card, and the ones a ROM list shows. */
    /* Allocated by the first scan and freed when the menu opens again. */
    bbc_romscan_t *scan;
    int scanned;
    /* The ROM index on the card has changed and is to be written back. */
    int index_dirty;
    char index_path[BBC_CONFIG_PATH_MAX];
    bbc_menu_busy_fn busy;
    void *busy_context;
    /* Indexes into the scan, allocated when a ROM list opens. */
    int16_t *pick;
    int pick_count;
    /* ROMs of the right kind that nothing is known about, shown greyed. */
    int16_t *unknown;
    int unknown_count;
    /* A line describing the ROM list last opened, for the log. */
    char log[140];
    int log_pending;
    /* "Insert a ROM": the scan entry chosen, and the slots that can take it. */
    int insert_rom;
    int slot_pick[BBC_MACHINE_SLOT_COUNT];
    int slot_count;
    /* The fitted RAM board the board page is about. */
    int board_sel;
    /* 0 when the board pages are about RAM boards, else the cartridge socket
     * plus 1. */
    int board_cart;

    char text[BBC_MENU_ROWS][BBC_MENU_COLS + 1];
    uint8_t cell[BBC_MENU_ROWS][BBC_MENU_COLS];
} bbc_menu_t;

void bbc_menu_init(bbc_menu_t *menu, const bbc_config_t *config,
                   bbc_menu_list_fn list, void *list_context);
/* Let the menu read ROM images, so it can list the ones on the card. */
void bbc_menu_set_reader(bbc_menu_t *menu, bbc_menu_read_fn read,
                         void *context);
void bbc_menu_set_busy(bbc_menu_t *menu, bbc_menu_busy_fn busy, void *context);
/* If the last scan found ROMs the card's index does not hold, or some it
 * lists are gone, the index as it should now read, in memory from malloc, and
 * its path; the host writes it back and frees it. Otherwise NULL. */
char *bbc_menu_take_index(bbc_menu_t *menu, size_t *len, const char **path);
/* Make config the settings being edited, as when the saved ones are loaded.
 * They take effect on Apply. */
void bbc_menu_replace_edit(bbc_menu_t *menu, const bbc_config_t *config);

/* The Restore defaults row once confirmed: the edit copy becomes the
 * defaults, the network settings kept. */
void bbc_menu_restore_defaults(bbc_menu_t *menu);
/* Make config the settings being edited without a status line, and keep them
 * across a close and reopen until Apply or Discard. */
void bbc_menu_stage(bbc_menu_t *menu, const bbc_config_t *config);
/* Drop the staged mark; the next open starts from the running settings. */
void bbc_menu_unstage(bbc_menu_t *menu);
/* Open on the main page with the running machine's configuration. */
void bbc_menu_open(bbc_menu_t *menu, const bbc_config_t *running);

/* The menu is to close (Escape or Resume on the main page, F11 anywhere).
 * Returns BBC_MENU_RESUME when nothing is waiting. With a machine change
 * waiting it opens the prompt page (Apply and reset, Keep for later,
 * Discard) and returns BBC_MENU_NONE. Keep and the next bbc_menu_open() put
 * the waiting changes back. */
bbc_menu_action_t bbc_menu_close_request(bbc_menu_t *menu);
bbc_menu_action_t bbc_menu_key(bbc_menu_t *menu, int key);

/* The configuration as edited, with the disc changes. */
const bbc_config_t *bbc_menu_config(const bbc_menu_t *menu);
int bbc_menu_drive(const bbc_menu_t *menu);
/* A message to show in a box over the page, such as an error from the host.
 * The next key dismisses it. */
void bbc_menu_set_status(bbc_menu_t *menu, const char *text);
/* The line describing the ROM list just opened, once, or NULL. */
const char *bbc_menu_take_log(bbc_menu_t *menu);
/* What the Remote display row shows while it is on, such as
 * "On  10.0.2.15:5900" or "On  waiting for network". It is kept until
 * changed. */
void bbc_menu_set_remote_info(bbc_menu_t *menu, const char *text);
/* The pads' state, shown live while the Joysticks page is open. */
void bbc_menu_set_joy(bbc_menu_t *menu, const bbc_joy_live_t *live);
/* The control port's state line, shown under its switch. */
/* Where the Master 128 clock came from. */
void bbc_menu_set_clock_source(bbc_menu_t *menu, bbc_clock_source_t source);
void bbc_menu_set_control_info(bbc_menu_t *menu, const char *text);
/* A line about the host board for the foot of the main page, such as
 * "Board  Raspberry Pi 4 Model B  4096 MB  ARM 1800 MHz". Kept until
 * changed; empty shows nothing. */
void bbc_menu_set_board_info(bbc_menu_t *menu, const char *text);
/* The board the display options are judged against. Until told, a Pi 4. A
 * `host` setting in the configuration takes precedence. */
void bbc_menu_set_host(bbc_menu_t *menu, const bbc_host_t *host);

/* A machine's overclock was changed from outside the menu. */
void bbc_menu_set_overclock(bbc_menu_t *menu, bbc_model_t machine,
                            bbc_overclock_t rate);

/* The fast forward mode was changed from outside the menu. */
void bbc_menu_set_fastfwd(bbc_menu_t *menu, bbc_fastfwd_t mode);
/* What drive d really holds, as when the host could not make the change
 * the menu asked for. */
void bbc_menu_set_drive(bbc_menu_t *menu, int drive,
                        const bbc_config_drive_t *now);
/* Show a tape that was changed from outside the menu. */
void bbc_menu_set_tape(bbc_menu_t *menu, const char *path);

/* What the MMC card really holds, as when the host could not open the file
 * the menu asked for. */
void bbc_menu_set_mmb(bbc_menu_t *menu, const bbc_config_mmb_t *now);

/* A short problem to show beside the MMC card, such as "NOT SAVED"; empty
 * for none. It is kept until changed. */
void bbc_menu_set_mmb_fault(bbc_menu_t *menu, const char *text);

/* Where the tape is, such as "01:20  block 3 of 9", shown on the Rewind row;
 * empty for none. */
void bbc_menu_set_tape_note(bbc_menu_t *menu, const char *text);

/* The key a name stands for: up down left right enter esc back delete pgup
 * pgdn home end space, or one printable character. 0 for any other name. */
int bbc_menu_key_named(const char *name);

/* The page on show as text: its title, how many rows it has, and the row
 * the cursor is on. */
const char *bbc_menu_title(const bbc_menu_t *menu);
int bbc_menu_row_count(const bbc_menu_t *menu);
int bbc_menu_cursor(const bbc_menu_t *menu);

/* Calls emit for up to max rows of the page from row first, blanks skipped.
 * flags is a string of letters: s cursor is here, o on, d disabled, h
 * heading, t toggle, r radio choice, m opens a page. Works whether or not
 * the page has been rendered. */
typedef void (*bbc_menu_row_fn)(void *context, int index, const char *flags,
                                const char *label, const char *value);
void bbc_menu_describe(const bbc_menu_t *menu, int first, int max,
                       bbc_menu_row_fn emit, void *context);

/* Fill text and cell with the current page. */
void bbc_menu_render(bbc_menu_t *menu);

#endif
