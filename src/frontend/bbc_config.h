#ifndef BBC_CONFIG_H
#define BBC_CONFIG_H

/* The machine as hardware, saved on the SD card as /config/acorn.ini:
 *
 *   machine = modelb
 *   drive0 = discs/welcome.ssd
 *   drive0_protect = 1
 *   mmb = BEEB.MMB
 *   mmb_protect = 0
 *   fps = on
 *   statusbar = on      (the default; or off, activity)
 *   fastfwd = 4x        (fast forward: 2x, 4x or unlimited; off if left out)
 *   rom_folder = roms
 *   remote = on        (the default)
 *   remote_password = secret
 *   control = off       (on opens the control port, 6500)
 *   control_password = at-least-8
 *   control_open = off  (on accepts no password)
 *   control_firmware = off
 *   control_evict_seconds = 30  (5 to 3600)
 *   fan_pin = off       (or a BCM GPIO number: 4 5 6 12 13 14 16 17 20 to 27,
 *                        45 on a Pi 5; 14 takes over the serial log)
 *   fan_on = 60         (degrees C, the fan starts at or above)
 *   fan_off = 50        (degrees C, the fan stops at or below; under fan_on)
 *   fan_active = high   (or low: the level that runs the fan)
 *   case = none        (or retroflag, retroflag-gpi, geekworm-xc1,
 *                        argon-one, pi5, fan, custom; aliases megapi, nespi4,
 *                        superpi, gpi, naspi, argon)
 *   case_power_pin = off  (a BCM GPIO number 0 to 27)
 *   case_power_active = low  (or high: the level of a press)
 *   case_power_mode = auto   (or momentary, latching)
 *   case_reset_pin, case_reset_active, case_hold_pin, case_hold_active,
 *   case_hold2_pin, case_hold2_active, case_led_pin, case_led_active
 *   case_reset_short = break (or none)
 *   case_reset_long = reset  (or none)
 *   hostname = acorn
 *   link = auto        (or ethernet, wifi)
 *   ip = 192.168.0.7
 *   netmask = 255.255.255.0
 *   gateway = 192.168.0.1
 *   dns = 192.168.0.1
 *   ntp = on            (off leaves the clock alone; left out, the clock is set
 *                        when the network is on and a failure passes quietly)
 *   ntp_server = pool.ntp.org  (a name or dotted quad, with :port if not 123)
 *   timezone = 0        (minutes east of UTC, -720 to 840, or uk for GMT and
 *                        British Summer Time; the Master 128 clock holds local time)
 *   net_wait = off      (on holds the start until the network is up)
 *   net_wait_timeout = 20  (seconds, 1 to 120)
 *
 *   [modelb]
 *   system_rom = OS12.ROM
 *   font_rom = SAA5050.ROM
 *   slot15 = BASIC2.ROM
 *   slot4 = ram
 *   board1 = swr64
 *   board2 = ramamp,wp
 *   overclock = 4x       (the CPU at 2x up to 64x, or max; off if left out)
 *   tube = 65c02         (a second processor; none, or a CPU id)
 *   tube_clock = 8       (MHz; leave out for the part's own)
 *   tube_fit = external  (Master 128 only; internal is the default)
 *   tube_rom = roms/Tube/6502.rom
 *   bus_jim_ram_mb = 16  (JIM RAM on the 1 MHz bus; leave out for none)
 *   bus_harddisc_image0 = scsi/hd0.dat  (ADFS hard disc images 0 to 7, with a
 *                         .dsc geometry file beside each if there is one)
 *   bus_music5000 = on   (the Music 5000 synth in JIM pages &30 to &3F)
 *   music5000_gain = 5   (output gain, 1 to 256; 5 if left out)
 *   bus_beebsid = on     (a SID chip at &FC20 to &FC3F)
 *   user_port = amx_mouse (an AMX mouse on the BBC user port; none)
 *   ap5_bus = narrow     (Electron only: the AP5 passes wide, the default, or
 *                         narrow, a few ranges of the 1 MHz bus)
 *
 * boardN names a RAM board from the catalogue in bbc_board.c, with ,wp for
 * its write-protect link; cart1 and cart2 (and cartN_rom for a ROM
 * cartridge) are the cartridge sockets of the Electron and the Master.
 *
 * Each model keeps its own ROM set, so switching machine and back loses
 * nothing. The disc drives belong to the whole configuration. Paths are
 * relative to the root of the card. Lines starting '#' or ';' are
 * comments. */

#include "bbc_clock.h"
#include "bbc_joy.h"
#include "bbc_fan.h"
#include "bbc_case.h"
#include "bbc_problems.h"
#include "bbc_host.h"
#include "bbc_notice.h"
#include "bbc_display.h"
#include "bbc_scale.h"
#include "bbc_speed.h"
#include "bbc_statusbar.h"
#include <stddef.h>
#include <stdint.h>

#include "acorn_machine.h"
#include "bbc_board.h"
#include "bbc_machine.h"
#include "bus_scsi.h"
#include "elk_exp.h"

#define BBC_CONFIG_FILE "config/acorn.ini"
#define BBC_CONFIG_PATH_MAX 256
#define BBC_CONFIG_HD_UNITS BUS_SCSI_LUNS
#define BBC_CONFIG_MODELS 4
#define BBC_CONFIG_DRIVES 2
#define BBC_CONFIG_ROM_FOLDER "roms"
/* Where the browser starts for discs ("discs"), tapes and the MMB ("mmc"). */
#define BBC_CONFIG_SOFTWARE_FOLDER "software"

typedef enum
{
    BBC_SLOT_EMPTY = 0,
    BBC_SLOT_ROM,
    BBC_SLOT_RAM
} bbc_slot_kind_t;

#define BBC_CONFIG_CARRIER_MAX 12

typedef struct
{
    bbc_slot_kind_t kind;
    char path[BBC_CONFIG_PATH_MAX];
    /* The ROM carrier board the image sits on (an id from bbc_carrier.h), or
     * empty to find it from the image. */
    char carrier[BBC_CONFIG_CARRIER_MAX];
} bbc_config_slot_t;

#define BBC_CONFIG_BOARD_ID_MAX 16
#define BBC_CONFIG_CARTS 2

/* A fitted board or cartridge: an id from the board catalogue, whether its
 * write-protect link is on, and for a cartridge with ROM sockets the image
 * in them. */
typedef struct
{
    char id[BBC_CONFIG_BOARD_ID_MAX];
    int wp;
    char rom[BBC_CONFIG_PATH_MAX];
} bbc_config_board_t;

typedef struct
{
    char system_rom[BBC_CONFIG_PATH_MAX];
    char font_rom[BBC_CONFIG_PATH_MAX];
    bbc_config_slot_t slot[BBC_MACHINE_SLOT_COUNT];
    /* Electron expansion boards fitted (ELK_EXP_* flags). */
    unsigned expansions;
    /* The Plus 3 also carries the DFS ROM (Electron only). */
    int plus3_dfs;
    /* Main RAM in KB: 16 or 32 on the Model B, 64 or 128 on the B+; 0 is the
     * model's usual size. */
    int ram_kb;
    /* Boards in the machine or on its edge connector, and the cartridges in
     * its two sockets (the Electron's front and rear, the Master's 1 and
     * 2). An empty id is nothing fitted. */
    bbc_config_board_t fitted[BBC_BOARD_MAX];
    bbc_config_board_t cart[BBC_CONFIG_CARTS];
    /* Electron turbo board: elk_board_t, the Slogger board's mode (0 normal,
     * 1 turbo, 2 64K), the OSTC's switch, and the unrestricted 2 MHz option
     * that real hardware cannot do. */
    int board;
    int mrb_mode;
    int ostc_switch;
    int unrestricted;
    /* CPU overclock of this machine: the 6502 runs 2, 4 or 8 ticks for each
     * hardware cycle, or as many as the board holds. */
    bbc_overclock_t overclock;
    /* The second processor: its CPU id ("65c02"), empty for none, its clock
     * in MHz (0 for the part's own), whether a Master's is on the external
     * connector, and the client ROM it boots. */
    char tube[16];
    unsigned tube_mhz;
    int tube_external;
    char tube_rom[BBC_CONFIG_PATH_MAX];
    /* 1 MHz bus: megabytes of JIM RAM (0 for none), and whether the AP5 passes
     * only the narrow window. */
    unsigned jim_ram_mb;
    int ap5_narrow;
    /* The Music 5000, and its output gain (0 for the default). */
    int music5000;
    unsigned music5000_gain;
    /* BeebSID, a SID chip on the 1 MHz bus. */
    int beebsid;
    /* An AMX mouse on the BBC user port. */
    int amx_mouse;
    /* Boot the disc in drive 0 at power-on: 0 follows the global setting,
     * 1 on, 2 off. */
    int autoboot;
    /* ADFS hard disc images on the SCSI adapter, one per logical unit. */
    char hd_image[BBC_CONFIG_HD_UNITS][BBC_CONFIG_PATH_MAX];
} bbc_config_model_t;

typedef struct
{
    char path[BBC_CONFIG_PATH_MAX];
    int write_protect;
} bbc_config_drive_t;

/* The MMC card for MMFS: a BEEB.MMB container on the SD card, empty for no
 * card. */
typedef struct
{
    char path[BBC_CONFIG_PATH_MAX];
    int write_protect;
} bbc_config_mmb_t;

#define BBC_CONFIG_PASSWORD_MAX 8
#define BBC_CONFIG_HOSTNAME_MAX 31
#define BBC_CONFIG_NET_WAIT_MIN 1u
#define BBC_CONFIG_NET_WAIT_MAX 120u
#define BBC_CONFIG_NET_WAIT_DEFAULT 20u

/* The SNTP server: a host name or dotted quad, with an optional :port. */
#define BBC_CONFIG_NTP_SERVER_MAX 63
#define BBC_CONFIG_NTP_SERVER_DEFAULT "pool.ntp.org"

/* Setting the clock from the network. AUTO is on when the network is on, and
 * a failure is not reported as a problem; ON was asked for and is. */
typedef enum
{
    BBC_NTP_AUTO,
    BBC_NTP_ON,
    BBC_NTP_OFF
} bbc_ntp_t;

/* Which network the remote display uses. Auto means Wi-Fi when a network
 * is configured on the card, else Ethernet. */
typedef enum
{
    BBC_LINK_AUTO,
    BBC_LINK_ETHERNET,
    BBC_LINK_WIFI
} bbc_link_t;

/* The remote display. Addresses are dotted quads; all four empty means
 * DHCP. */
typedef struct
{
    int remote;
    bbc_link_t link;
    char password[BBC_CONFIG_PASSWORD_MAX + 1];
    char ip[16];
    char netmask[16];
    char gateway[16];
    char dns[16];
    char hostname[BBC_CONFIG_HOSTNAME_MAX + 1];
    int wait;              /* hold the start until the network is up */
    unsigned wait_timeout; /* seconds, BBC_CONFIG_NET_WAIT_MIN..MAX */
    bbc_ntp_t ntp;
    char ntp_server[BBC_CONFIG_NTP_SERVER_MAX + 1];
    bbc_clock_tz_t tz;
} bbc_config_net_t;

/* The control port: remote debugging and file access. Off by default; it
 * does not open without a password unless open is set. */
#define BBC_CONFIG_CONTROL_PASSWORD_MAX 32

/* With every slot held, a new client may make the connection quiet longest
 * leave once it has been quiet this many seconds. */
#define BBC_CONFIG_CONTROL_EVICT_MIN 5u
#define BBC_CONFIG_CONTROL_EVICT_MAX 3600u
#define BBC_CONFIG_CONTROL_EVICT_DEFAULT 30u

typedef struct
{
    int on;
    int open;     /* accept clients without a password */
    int firmware; /* allow access to firmware files on the card */
    unsigned evict_seconds; /* BBC_CONFIG_CONTROL_EVICT_MIN..MAX */
    char password[BBC_CONFIG_CONTROL_PASSWORD_MAX + 1];
} bbc_config_control_t;

/* Where a joystick port gets its stick. AUTO takes the control port's
 * `joy` command when one has driven it, else the pads in plug order. */
typedef enum
{
    BBC_JOY_PORT_AUTO,
    BBC_JOY_PORT_OFF,
    BBC_JOY_PORT_PAD1,
    BBC_JOY_PORT_PAD2,
    BBC_JOY_PORT_KEYS,
    BBC_JOY_PORT_REMOTE
} bbc_joy_port_src_t;

/* The [joystick] section. */
typedef struct
{
    bbc_joy_port_src_t port[2];
    bbc_joy_config_t map;
    bbc_joy_keys_t keys;
    bbc_joy_padkeys_t padkeys;
} bbc_config_joy_t;

typedef struct
{
    bbc_model_t machine;
    /* Show the frame rate over the picture. */
    int show_fps;
    /* Model the keyboard matrix ghost keys, on both machines. */
    int key_ghosting;
    /* Let the ARM clock follow the load, keeping the field time. Off holds
     * the board's maximum clock. */
    int cpu_auto;
    /* How the picture fills the HDMI screen. */
    bbc_picture_t picture;
    /* The end display the HDMI picture is made for. */
    bbc_display_t display;
    /* Run this many fields for each one shown. */
    bbc_fastfwd_t fastfwd;
    /* A row of lights along the bottom of the screen. On by default; it is
     * left off a board that cannot hold 50 Hz with it; the log says so only
     * for activity, since on cannot be told from the default. */
    bbc_statusbar_mode_t statusbar;
    /* Test setting: act as this board instead of the one detected.
     * BBC_HOST_UNKNOWN means use the detected board. */
    bbc_host_family_t host;
    /* The cassette image in the tape deck, or empty. */
    char tape[BBC_CONFIG_PATH_MAX];
    /* What happens to each kind of notice. */
    bbc_notice_levels_t notice;
    bbc_config_net_t net;
    bbc_config_control_t control;
    bbc_config_joy_t joy;
    /* The cooling fan. */
    bbc_fan_settings_t fan;
    /* The case: its preset, and the pins as the preset and the user's own
     * keys leave them. case_set holds a BBC_CASE_SET_ bit for each key the
     * user gave, which wins over the preset. */
    bbc_case_settings_t case_;
    unsigned case_set;
    /* Where the menu looks for ROM images first. */
    char rom_folder[BBC_CONFIG_PATH_MAX];
    bbc_config_model_t model[BBC_CONFIG_MODELS];
    bbc_config_drive_t drive[BBC_CONFIG_DRIVES];
    bbc_config_mmb_t mmb;
    /* Boot the disc in drive 0 (SHIFT+BREAK) at power-on and on a change of
     * machine. A machine's own setting overrides it. */
    int autoboot;
} bbc_config_t;

/* Whether the machine boots its disc by itself. */
int bbc_config_autoboot(const bbc_config_t *config, bbc_model_t model);

/* A Model B with MOS 1.20, BASIC 2 and DFS, and a Master 128 with MOS 3.20
 * and sideways RAM in slots 4 to 7, both reading their ROMs from the root
 * of the card. The Model B is selected. */
void bbc_config_defaults(bbc_config_t *config);

/* Every path field of a configuration, so no key that names a file escapes a
 * check. list has BBC_CONFIG_PATH_FIELDS_MAX entries; returns how many are
 * set. */
#define BBC_CONFIG_PATH_FIELDS_MAX (8 + BBC_CONFIG_MODELS * (3 + BBC_MACHINE_SLOT_COUNT + \
                                    BBC_CONFIG_HD_UNITS + BBC_CONFIG_CARTS))
int bbc_config_path_fields(bbc_config_t *config, char *list[BBC_CONFIG_PATH_FIELDS_MAX]);

/* Empties every path field for which is_protected is true, as a file edited
 * by hand may name the settings or the Wi-Fi key. Returns how many it
 * cleared. */
int bbc_config_scrub_protected(bbc_config_t *config, int (*is_protected)(const char *path));

/* Read settings over the current ones. Returns the number of lines not
 * understood. */
int bbc_config_parse(bbc_config_t *config, const char *text, size_t len);

/* The bits of case_set. */
enum
{
    BBC_CASE_SET_PRESET = 1u << 0,
    BBC_CASE_SET_POWER_PIN = 1u << 1,
    BBC_CASE_SET_POWER_ACTIVE = 1u << 2,
    BBC_CASE_SET_POWER_MODE = 1u << 3,
    BBC_CASE_SET_RESET_PIN = 1u << 4,
    BBC_CASE_SET_RESET_ACTIVE = 1u << 5,
    BBC_CASE_SET_HOLD_PIN = 1u << 6,
    BBC_CASE_SET_HOLD_ACTIVE = 1u << 7,
    BBC_CASE_SET_HOLD2_PIN = 1u << 8,
    BBC_CASE_SET_HOLD2_ACTIVE = 1u << 9,
    BBC_CASE_SET_LED_PIN = 1u << 10,
    BBC_CASE_SET_LED_ACTIVE = 1u << 11,
    BBC_CASE_SET_RESET_SHORT = 1u << 12,
    BBC_CASE_SET_RESET_LONG = 1u << 13,
    BBC_CASE_SET_FAN_PIN = 1u << 14
};

/* Rebuild case_ and the fan pin from the preset, then lay the user's own
 * keys over it. A pin key with no preset makes the case `custom`. */
void bbc_config_case_fix(bbc_config_t *config);

/* Choose a preset from the menu: the user's pin keys are dropped so the
 * preset's own pins apply. */
void bbc_config_case_select(bbc_config_t *config, bbc_case_preset_t preset);

/* Set one key of a machine's section, named by its id, leaving the rest of
 * the section as it is. Returns 0, -1 for a bad value, or -2 for an unknown
 * machine or key. A value that cannot be fitted with what the machine has,
 * or whose removal strands another item, gives -1 and the reason in words
 * in why (which may be NULL). */
int bbc_config_set_model(bbc_config_t *config, const char *id,
                         const char *key, const char *value, char *why,
                         size_t size);

/* Called for each line not understood: its number (from 1), the reason and
 * the line's text, cut to BBC_CONFIG_BAD_TEXT - 1 characters. */
#define BBC_CONFIG_BAD_TEXT 64
typedef void (*bbc_config_bad_fn)(void *ctx, unsigned line,
                                  bbc_prob_code_t why, const char *text);

/* As bbc_config_parse, reporting each bad line to bad_fn (may be NULL). */
int bbc_config_parse_ex(bbc_config_t *config, const char *text, size_t len,
                        bbc_config_bad_fn bad_fn, void *ctx);

/* Write the configuration as text. Returns its length, or -1 if it does not
 * fit in cap bytes with a NUL. */
int bbc_config_format(const bbc_config_t *config, char *out, size_t cap);

/* Read a dotted quad such as "192.168.0.7" into four bytes. Returns -1 if
 * it is not one. */
int bbc_config_parse_ip(const char *text, uint8_t out[4]);

/* "modelb" or "master128", the names the scenarios use. */
/* Whether kb is a main RAM size the model can have; 0 means its usual. */
/* The main RAM size in KB, with the model's usual size filled in; 0 for the
 * models that have one size. */
int bbc_config_ram_kb(const bbc_config_model_t *m, bbc_model_t model);
void bbc_config_set_ram_kb(bbc_config_model_t *m, bbc_model_t model, int kb);
int bbc_config_ram_valid(bbc_model_t model, int kb);

/* Parse a plain decimal number of at most max. Returns 0, or -1 for an empty
 * string, a sign, a non-digit (a trailing space or tab is allowed) or a value
 * over max. */
int bbc_config_parse_uint(const char *text, unsigned max, unsigned *out);

const char *bbc_config_model_id(bbc_model_t model);
/* "BBC Model B" or "BBC Master 128". */
const char *bbc_config_model_title(bbc_model_t model);
int bbc_config_model_from_id(const char *id, bbc_model_t *model);
/* What the model itself puts in a slot the configuration leaves empty: the
 * Master 128 has sideways RAM in slots 4 to 7 and its system ROM fills 9
 * to 15. NULL when the slot is truly empty. */
const char *bbc_config_slot_builtin(bbc_model_t model, int slot);

/* The RAM boards (not cartridges or edge devices) that may be added to the
 * model's fitted ones, in catalogue order. Returns how many, at most max. */
int bbc_config_boards_offered(const bbc_config_model_t *m, bbc_model_t model,
                              const bbc_board_t **out, int max);
/* The cartridges that may go in socket 0 or 1 of the Electron, given what
 * is in the other. Empty unless the Plus 1 is fitted. */
int bbc_config_carts_offered(const bbc_config_model_t *m, bbc_model_t model,
                             int socket, const bbc_board_t **out, int max);
/* Take out the boards and cartridges that no longer fit what else is on the
 * machine (after a change of RAM size or of the Plus 1). Returns how many. */
int bbc_config_drop_unfit(bbc_config_model_t *m, bbc_model_t model);
/* The First Byte joystick interface answers at &FCC0, which the Plus 3 and
 * the ElkSD128 also use. */
int bbc_config_firstbyte_blocked(const bbc_config_model_t *m);
/* The Plus 1, Plus 3, AP5 and First Byte interface the model has, as
 * BBC_ITEM_ bits. */
uint32_t bbc_config_edge_items(const bbc_config_model_t *m);
/* Everything the model has fitted, for the compatibility rules. */
bbc_compat_set_t bbc_config_compat_set(const bbc_config_model_t *m,
                                       bbc_model_t model);
/* Whether the item may be added (on) or taken out (off) of the set the model
 * holds, with the reason when it may not. The menu, `config set` and the
 * loader all decide through this. */
bbc_compat_result_t bbc_config_change_check(const bbc_config_model_t *m,
                                            bbc_model_t model,
                                            bbc_item_t item, int on,
                                            bbc_compat_why_t *why);
/* Settle a configuration read from a file: walk the items in the order the
 * compatibility table lists them (edge devices, boards, add-ons), then the
 * cartridges by socket, and take out each one that does not fit with those
 * already kept. Each is reported through bad_fn as a settings problem with
 * the reason. Returns how many were taken out. */
int bbc_config_resolve(bbc_config_model_t *m, bbc_model_t model,
                       bbc_config_bad_fn bad_fn, void *ctx);
/* The expansion flags the machine is built with. */
/* The Plus 3's ADFS ROM as the boot set names it on the card. */
#define BBC_CONFIG_ELK_ADFS_ROM "ELKADFS.ROM"
/* The 1770 DFS ROM, which runs from sideways RAM in bank 0. */
#define BBC_CONFIG_ELK_DFS_ROM "ELKDFS.ROM"

unsigned bbc_config_expansions(const bbc_config_model_t *m);
/* Fit a board in the first free place, or take one out and close the gap.
 * Add returns -1 when there is no place. */
int bbc_config_board_add(bbc_config_model_t *m, const char *id);
void bbc_config_board_remove(bbc_config_model_t *m, int index);

/* Where the battery-backed RAM of a model is kept on the card: one file for
 * each set of banks (a bit mask) and stream size, as the machine reports
 * them. */
void bbc_config_nvram_path(bbc_model_t model, unsigned banks, size_t size,
                           char *out, size_t cap);

/* What a sideways slot can take on a model. */
typedef enum
{
    /* A ROM or sideways RAM. */
    BBC_SLOT_RULE_OK = 0,
    /* A ROM only. */
    BBC_SLOT_RULE_ROM_ONLY,
    /* Holds the system's own ROM; a ROM or RAM may replace it. */
    BBC_SLOT_RULE_BUILTIN,
    /* Nothing can be put here. */
    BBC_SLOT_RULE_LOCKED
} bbc_slot_rule_t;

bbc_slot_rule_t bbc_config_slot_rule(bbc_model_t model, int slot);
/* The rule with what is fitted taken into account: a slot nothing provides
 * (the Electron's banks 0 to 3 with no cartridge, the B+'s 0 and 1 without
 * the 128K) or that a board holds as RAM is LOCKED, and *why says so. */
bbc_slot_rule_t bbc_config_slot_rule_for(const bbc_config_model_t *m,
                                         bbc_model_t model, int slot,
                                         const char **why);
/* The image a slot is being offered: a 32K image takes a pair of slots. NULL
 * asks only whether anything can go in the slot. */
typedef struct
{
    int pair32k;
} bbc_slot_image_t;

/* The one rule for a slot: bbc_config_slot_rule_for, plus the B+'s slot 15
 * when its 32K system ROM already holds BASIC (system_rom_size is that ROM's
 * size, 0 if unknown), and a 32K image needing an even slot with a free
 * slot above it. LOCKED comes with *why. */
bbc_slot_rule_t bbc_config_slot_check(const bbc_config_model_t *m,
                                      bbc_model_t model, int slot,
                                      const bbc_slot_image_t *image,
                                      size_t system_rom_size,
                                      const char **why);
/* What the hardware calls a slot ("Plus 1", "BASIC", "keyboard and ULA"),
 * or NULL. */
const char *bbc_config_slot_label(bbc_model_t model, int slot);

/* Disc layout and sides from a file name: .ssd and .dsd are DFS, .adf, .adm
 * and .adl ADFS, and .dsd and .adl have two sides. .hfe and .fsd are track
 * images, which give their own geometry: sides is 0 and the layout is not
 * used. Returns -1 for other names. */
int bbc_config_disc_kind(const char *name, bbc_disc_layout_t *layout,
                         int *sides);
/* Bytes in a whole 80-track sector image of that kind, 0 for a track image. */
size_t bbc_config_disc_size(bbc_disc_layout_t layout, int sides);

/* File access for bbc_config_build. read returns a malloc() buffer. */
typedef struct
{
    void *context;
    uint8_t *(*read)(void *context, const char *path, size_t *size);
    void (*note)(void *context, const char *text);
    /* The board, for leaving out add-ons it cannot hold; NULL fits all. */
    const bbc_host_t *host;
    /* Core 0 load already taken by the display options, in thousands of
     * instructions per field. */
    unsigned core0_extra_k;
    /* A secondary core can run a parasite; the caller then attaches the
     * worker to a Tube whose mode is TUBE_RUN_OWN. */
    int own_core;
    /* Open a hard disc image in place; NULL reads the whole file and fits it
     * read-only. Returns 0, with the backing filled in, or -1. */
    int (*open_image)(void *context, const char *path, int writable,
                      bus_scsi_backing_t *out);
    /* The same problem as a code, with the file at fault or a detail; either
     * may be NULL. Optional. */
    void (*report)(void *context, bbc_prob_code_t code, const char *file,
                   const char *detail);
    /* The picture is scaled (stretch or whole), not 4:3. */
    int core0_scaled;
} bbc_config_io_t;

/* Fit the boot set's ADFS ROM in the first free bank of 13, 12, 15, 14 and 7
 * to 4 that the model's slots and the taken mask (banks held by cartridges
 * and board RAM) leave open. A missing or unusable ROM is a problem. */
void bbc_config_fit_plus3_rom(const bbc_config_model_t *m,
                              acorn_machine_t *machine,
                              const bbc_config_io_t *io, uint16_t taken);

/* Put the boot set's DFS ROM in bank 0 as sideways RAM that keeps its image
 * across a reset: the ROM pages itself back in bank 0 and writes inside its
 * own bank, so it cannot be a ROM. A bank 0 held by a ROM, RAM or a
 * cartridge, or a missing ROM, is a problem. */
void bbc_config_fit_plus3_dfs(const bbc_config_model_t *m,
                              acorn_machine_t *machine,
                              const bbc_config_io_t *io, uint16_t taken);

/* Set up a newly created machine from the selected model's ROMs, noting
 * each ROM that will not load. Discs are left to the caller. Returns -1 if
 * the system ROM is missing or unusable, so the machine cannot start. */
int bbc_config_build(const bbc_config_t *config, bbc_machine_t *machine,
                     const bbc_config_io_t *io);

#endif

/* As bbc_config_build, for whichever machine the configuration selects. */
int bbc_config_build_acorn(const bbc_config_t *config, acorn_machine_t *machine,
                           const bbc_config_io_t *io);

/* Fit the selected model's boards and cartridges to a machine that already
 * has its ROMs, as bbc_config_build_acorn does after them. */
void bbc_config_build_hardware(const bbc_config_t *config,
                               acorn_machine_t *machine,
                               const bbc_config_io_t *io);

/* The kind of machine a model is. */
acorn_kind_t bbc_config_model_kind(bbc_model_t model);
