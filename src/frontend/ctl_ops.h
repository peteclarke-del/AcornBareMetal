#ifndef CTL_OPS_H
#define CTL_OPS_H

/* What the control protocol asks of the machine and the card. The firmware
 * fills it from the live loop; the host tests fill it from a scenario
 * machine. Every call runs with the machine at rest and must not block.
 * Calls that can fail return 0 or a CTL_E_* number from ctl_proto.h. */

#include <stddef.h>
#include <stdint.h>

#include "acorn_debug.h"
#include "acorn_hw.h"
#include "acorn_space.h"
#include "joy.h"

typedef struct
{
    const char *machine; /* the name `machine NAME` takes, or "none" */
    const char *cpu;     /* "6502" or "65c02" */
    const char *fw;      /* firmware version text, no spaces */
    const char *build;   /* build id, no spaces */
    const char *caps;    /* comma separated, no spaces */
    int paused;
    uint32_t fields;
} ctl_info_t;

/* The figures the live loop gathers every 5 seconds. Times are in
 * microseconds. */
typedef struct
{
    uint32_t fields;
    uint32_t busiest_us;
    uint32_t late_us;
    uint32_t resyncs;
    uint32_t underruns;
    uint32_t clock_mhz;
    uint32_t temp_c;
    uint32_t throttled;
    uint32_t free_kb;
    uint32_t uptime_s;
    uint32_t changed_fields; /* fields of the window whose picture changed */
    uint32_t window; /* counts the 5-second windows, so a reader can tell new figures */
    /* Display pages, since the live loop started. */
    uint32_t pages;       /* 2 when swapped in blanking, 1 otherwise */
    uint32_t vsync;       /* 1 when the display's sync paces the loop */
    uint32_t swaps;
    uint32_t shown_twice; /* syncs that repeated the last field on purpose */
    uint32_t dropped;     /* fields not ready for their sync */
    uint32_t vsync_period_us;
    uint32_t swap_latency_max_us; /* swap request to the sync that took it */
} ctl_health_t;

typedef struct
{
    uint16_t pc;
    uint8_t a;
    uint8_t x;
    uint8_t y;
    uint8_t s;
    uint8_t p;
    uint64_t cycles;
    int rom; /* sideways slot paged at &8000 */
} ctl_regs_t;

typedef struct
{
    uint16_t addr;
    uint16_t pc;
    uint8_t value;
} ctl_watch_hit_t;

#define CTL_WATCH_HITS 8

typedef enum
{
    CTL_RUN_RESUME,
    CTL_RUN_STEP, /* count instructions */
    CTL_RUN_OVER,
    CTL_RUN_OUT
} ctl_run_t;

typedef struct
{
    char name[64];
    uint32_t size;
    uint8_t is_dir;
} ctl_dirent_t;

/* Return nonzero to stop the listing. */
typedef int (*ctl_dir_emit_t)(void *ctx, const ctl_dirent_t *entry);

/* The card, as the file commands see it. Paths are relative to the card root
 * and have passed ctl_path_check. Calls return 0 or a CTL_E_* number; read
 * returns the bytes read, or 0 or less on failure. One write is open at a
 * time. */
typedef struct ctl_card_ops
{
    int firmware_ok; /* firmware files may be changed */
    int (*list)(void *user, const char *path, ctl_dir_emit_t emit, void *ctx);
    int (*stat)(void *user, const char *path, ctl_dirent_t *out);
    int (*read)(void *user, const char *path, uint64_t offset, void *buf,
                size_t len);
    /* Starts a file under a temporary name; write_close with commit set
     * puts it in place of the old one, without it removes the temporary. */
    int (*write_open)(void *user, const char *path, uint64_t size);
    int (*write)(void *user, const void *data, size_t len);
    int (*write_close)(void *user, int commit);
    int (*remove)(void *user, const char *path);
    int (*rename)(void *user, const char *from, const char *to);
    int (*make_dir)(void *user, const char *path);
    int (*free_space)(void *user, uint64_t *bytes);
    /* NULL, or text saying why the machine holds the path. */
    const char *(*held)(void *user, const char *path);
    /* Bring the card up to date with the running machine before a read. */
    void (*flush)(void *user, const char *path);
    int (*sync)(void *user);
    /* Restart the board once pending card writes are done; NULL where the
     * host cannot. Allowed only with firmware_ok. */
    void (*reboot)(void *user);
} ctl_card_ops_t;

typedef enum
{
    CTL_RESET_BREAK, /* soft BREAK */
    CTL_RESET_POWER, /* power on: RAM cleared */
    CTL_RESET_CTRL,  /* CTRL held across BREAK */
    CTL_RESET_SHIFT  /* SHIFT held across BREAK: boot the disc */
} ctl_reset_t;

/* Machine control. Every call returns 0 or a CTL_E_* number; the firmware
 * returns CTL_E_BUSY while its menu is open. NULL in ctl_ops_t means the
 * commands are not offered. */
typedef enum
{
    CTL_TAPE_INSERT,
    CTL_TAPE_EJECT,
    CTL_TAPE_REWIND
} ctl_tape_t;

/* Receives one key and value of the machine description. */
typedef void (*ctl_describe_emit_t)(void *ctx, const char *key,
                                    const char *value);

/* What the speed command reads and writes. */
typedef enum
{
    CTL_SPEED_OVERCLOCK,
    CTL_SPEED_FASTFWD
} ctl_speed_t;

typedef struct
{
    unsigned overclock; /* CPU ticks per hardware cycle in effect */
    unsigned fastfwd;   /* a bbc_fastfwd_t */
    unsigned pct;       /* emulated fields per second, as a percentage */
} ctl_speed_info_t;
/* Receives one problem as a line: level, source, code, file, line number and
 * text, separated by tabs. */
typedef void (*ctl_problem_emit_t)(void *ctx, const char *line);

typedef struct ctl_media_ops
{
    int (*reset)(void *user, ctl_reset_t kind);
    /* The drives: the machine's own rules apply (drive count, formats it can
     * read). On failure why may hold a reason of up to cap bytes, else it is
     * left empty. */
    int (*disc_insert)(void *user, int drive, const char *path, int protect,
                       char *why, size_t cap);
    int (*disc_eject)(void *user, int drive, char *why, size_t cap);
    int (*disc_protect)(void *user, int drive, int on, char *why, size_t cap);
    /* Insert the tape capture at path, or take it out, or wind it back. */
    int (*tape)(void *user, ctl_tape_t what, const char *path, char *why,
                size_t cap);
    /* The machine, its drives, tape and options as key and value pairs.
     * Works while the menu is open. */
    int (*describe)(void *user, ctl_describe_emit_t emit, void *ctx);
    /* The CPU overclock and fast forward in force, and the speed cell. */
    int (*speed_get)(void *user, ctl_speed_info_t *out);
    /* Set the overclock (a bbc_overclock_t) or the fast forward mode (a
     * bbc_fastfwd_t). The board refuses a rate it cannot hold: why then says
     * so. */
    int (*speed_set)(void *user, ctl_speed_t what, int value, char *why,
                     size_t cap);
    /* Per-core idle shares, wake counts and the temperature, clock and idle
     * history, as key and value pairs added to the `health` reply. Optional. */
    int (*health)(void *user, ctl_describe_emit_t emit, void *ctx);
    /* The problems found at start-up. Works with the menu open and with no
     * machine. */
    int (*problems)(void *user, ctl_problem_emit_t emit, void *ctx);
    /* Reset with SHIFT held, as SHIFT+BREAK does, so the disc in drive 0
     * boots. Refused with CTL_E_REFUSED and a reason in why when it cannot. */
    int (*boot)(void *user, char *why, size_t cap);
    /* Press or release a case input (BBC_CASE_IN_POWER or BBC_CASE_IN_RESET)
     * as if its pin changed. On the Pi time passes in real time; the host
     * test server simulates ms milliseconds. Optional. */
    int (*case_input)(void *user, unsigned input, int down, unsigned ms);
} ctl_media_ops_t;

/* Held copies of the screen for a capture, up to CTL_SCREEN_SLOTS at once.
 * begin takes the copy into a slot and gives its size, or returns a CTL_E_*
 * number (CTL_E_BUSY when the slot is in use or there is no room); row writes
 * the RGB bytes of row y of a slot; end releases it. field tags a burst. */
#define CTL_SCREEN_SLOTS 16u

typedef enum
{
    CTL_SCREEN_FRAME,  /* the emulated picture */
    CTL_SCREEN_DISPLAY /* the composed output with overlays and menu */
} ctl_screen_t;

typedef struct ctl_screen_ops
{
    int (*begin)(void *user, ctl_screen_t which, unsigned slot,
                 unsigned *width, unsigned *height);
    void (*row)(void *user, unsigned slot, unsigned y, uint8_t *rgb);
    void (*end)(void *user, unsigned slot);
    unsigned (*field)(void *user); /* fields run so far; NULL if unknown */
} ctl_screen_ops_t;

/* The kernel's log and the crash record. tail writes the last `lines` lines
 * that fit in cap and returns their length (never more than cap - 1), or a
 * negative CTL_E_* number. crash writes the record left by the last panic and
 * returns its length, 0 when there is none; with clear set it deletes the
 * record afterwards. */
typedef struct ctl_log_ops
{
    int (*tail)(void *user, unsigned lines, char *out, size_t cap);
    int (*crash)(void *user, char *out, size_t cap, int clear);
} ctl_log_ops_t;

/* The menu as text. state describes the page on show: fills info, then calls
 * emit for up to max rows from row first (-1: a window round the cursor,
 * and info->first says where it began). Flags are letters: s cursor, o on,
 * d disabled, h heading, t toggle, r radio, m opens a page. open, close and
 * key do what the F11 key and the keyboard do; key takes a name such as
 * "down", "enter", "esc" or one character. */
typedef struct
{
    int open;
    int cursor;
    int rows;
    int first;
    char title[48];
} ctl_menu_info_t;

typedef void (*ctl_menu_row_fn)(void *ctx, int index, const char *flags,
                                const char *label, const char *value);

typedef struct ctl_menu_ops
{
    int (*state)(void *user, ctl_menu_info_t *info, int first, int max,
                 ctl_menu_row_fn emit, void *ctx);
    int (*open)(void *user);
    int (*close)(void *user);
    int (*key)(void *user, const char *name);
} ctl_menu_ops_t;

/* The settings a test may read and write (see ctl_config.h for the keys).
 * set takes effect as the menu's change would; a change of machine, ROMs or
 * boards waits for apply. why holds a short reason when set or apply fails. */
typedef struct ctl_config_ops
{
    int (*get)(void *user, const char *key, char *out, size_t cap);
    int (*set)(void *user, const char *key, const char *value, char *why,
               size_t cap);
    int (*apply)(void *user, char *why, size_t cap);
    int (*list)(void *user, ctl_describe_emit_t emit, void *ctx);
    /* The menu's Save, Load saved settings and Restore defaults rows. Each
     * may be NULL. save queues the write; the card finishes it a moment
     * later. */
    int (*save)(void *user, char *why, size_t cap);
    int (*load)(void *user, char *why, size_t cap);
    int (*defaults)(void *user, char *why, size_t cap);
} ctl_config_ops_t;

typedef struct ctl_ops
{
    void (*info)(void *user, ctl_info_t *out);
    int (*regs)(void *user, ctl_regs_t *out);
    /* The last 5-second figures; NULL where the host has none. */
    int (*health)(void *user, ctl_health_t *out);
    /* Write a register: A X Y S P PC. Only while stopped. */
    int (*set_reg)(void *user, int reg, uint16_t value);
    int (*peek)(void *user, acorn_space_t space, int bank, uint32_t addr,
                uint8_t *out, size_t len);
    int (*poke)(void *user, acorn_space_t space, int bank, uint32_t addr,
                const uint8_t *in, size_t len);
    /* Press or release a key by name (lower case: "a", "return", "shift"). */
    int (*key)(void *user, const char *name, int down);
    /* Drive joystick port 0 or 1 with a stick, or with release set give the
     * port back to its configured source. */
    int (*joy)(void *user, int port, int release, const joy_stick_t *stick);
    /* The AMX mouse: move it by dx and dy counts, or press (down) or release
     * button 1 (left), 2 (middle) or 3 (right). CTL_E_UNSUPPORTED when no
     * mouse is fitted. */
    int (*mouse_move)(void *user, int dx, int dy);
    int (*mouse_button)(void *user, int button, int down);
    /* The clock: f is year, month, day, hour, minute, second. Fails on a
     * machine without one. */
    int (*rtc_get)(void *user, unsigned f[6]);
    int (*rtc_set)(void *user, const unsigned f[6]);
    /* Where the clock came from: "network", "hand" or "default". NULL: not
     * reported. */
    const char *(*clock_source)(void *user);
    /* The Elkulator watch: replace every watch with one over addr, len bytes;
     * rom counts only writes made by code at &8000 and above. */
    int (*watch_set)(void *user, uint16_t addr, uint16_t len, int rom);
    /* The last CTL_WATCH_HITS hits, oldest first; total counts all since the
     * watch was set. Returns how many were written. */
    int (*watched)(void *user, ctl_watch_hit_t *out, uint32_t *total);
    /* Ask the machine to stop at the next instruction. The stop itself is
     * reported later, by the code that runs the machine, to the hub. */
    int (*pause)(void *user);
    /* Release a stopped machine. CTL_E_NOT_PAUSED when it is running. */
    int (*run)(void *user, ctl_run_t how, uint32_t count);
    /* Why the machine last stopped and where its registers stood. */
    int (*stop_info)(void *user, acorn_stop_t *stop, ctl_regs_t *regs);
    /* The breakpoint and watchpoint tables, or NULL without a machine. */
    acorn_debug_t *(*debug)(void *user);
    /* Arm (on) or disarm the device event trace for DEVTRACE_ sources. */
    int (*devtrace)(void *user, unsigned sources, int on);
    uint32_t (*now_ms)(void *user);
    /* Type text as key presses: CR is Return. Queues; does not wait. */
    int (*type_text)(void *user, const char *text);
    /* Non-zero while typed keys are still queued. */
    int (*keys_pending)(void *user);
    /* Write the screen as a BMP to a card path. */
    int (*shot)(void *user, const char *path);
    /* Screen capture, or NULL. */
    const ctl_screen_ops_t *screen;
    /* The menu, or NULL. */
    const ctl_menu_ops_t *menu;
    /* The settings, or NULL. */
    const ctl_config_ops_t *config;
    /* The log and the crash record, or NULL. */
    const ctl_log_ops_t *log;
    /* The characters on the screen as lines with trailing spaces trimmed. */
    int (*screen_text)(void *user, char *out, size_t cap);
    /* Hardware registers of one group ("via", "crtc", "ula", "paging"), or
     * all when group is NULL. Returns the count, or a negative error. */
    int (*hw_state)(void *user, const char *group, acorn_hw_reg_t *out);
    /* The card, or NULL when the file commands are not offered. */
    const ctl_card_ops_t *card;
    /* Reset, discs and tape, or NULL. */
    const ctl_media_ops_t *media;
} ctl_ops_t;

#endif
