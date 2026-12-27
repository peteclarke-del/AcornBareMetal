#ifndef BBC_STATUS_H
#define BBC_STATUS_H

/* What the status bar shows, as one record: the machine's front panel
 * (acorn_status.h) turned into lights, plus what only the live loop knows.
 * An activity light stays lit for BBC_STATUS_HOLD_US after the data count
 * last moved, so a one sector read can be seen. Pure functions of the inputs
 * and the clock; nothing here touches the machine. */

#include "acorn_status.h"
#include "joy.h"

#include <stdint.h>

#define BBC_STATUS_HOLD_US 120000u
#define BBC_STATUS_LINGER_US 2000000u

enum
{
    BBC_STATUS_IDLE = 0,
    BBC_STATUS_READ = 1,
    BBC_STATUS_WRITE = 2
};

/* From the live loop: not part of the machine. */
typedef struct
{
    uint8_t power;      /* running, not held in reset */
    uint16_t speed_pct; /* 100 is real time */
    uint16_t fps_x10;
    uint8_t late;       /* a field was late in the last second */
    uint8_t throttled;  /* the ARM runs below its top clock: the SoC is hot */
    uint8_t muted;
    uint8_t viewer;     /* a VNC viewer is connected */
    uint8_t control;    /* a control client is connected */
    uint8_t debugger;   /* a debugger is holding the machine: paused */
    uint8_t warp;       /* running faster than real time */
    uint8_t overclock;  /* the CPU clock ratio, 1 when none */
    uint8_t tube;       /* a second processor is fitted */
    uint8_t stick[2];   /* BBC_STATUS_JOY_* of each port */
} bbc_status_live_t;

/* Stick state bits as the bar shows them. */
#define BBC_STATUS_JOY_UP 0x01u
#define BBC_STATUS_JOY_DOWN 0x02u
#define BBC_STATUS_JOY_LEFT 0x04u
#define BBC_STATUS_JOY_RIGHT 0x08u
#define BBC_STATUS_JOY_FIRE 0x10u

/* The bits for a stick: a direction is lit once the axis is past half
 * travel, either fire button lights the fire dot. */
uint8_t bbc_status_stick(const joy_stick_t *stick);

/* Whether a speed reading counts as running above real time. */
int bbc_status_warp(unsigned speed_pct);

/* The part that is shown; two of these compare equal when a redraw would
 * give the same row. */
typedef struct
{
    uint32_t has;
    bbc_status_live_t live;
    uint8_t caps;
    uint8_t shift;
    uint8_t tape_motor;
    uint16_t tape_pos_x10;
    struct
    {
        uint8_t motor;
        uint8_t track;
        uint8_t side;
        uint8_t loaded;
        uint8_t rw; /* BBC_STATUS_* */
    } drive[ACORN_STATUS_DRIVES];
    uint8_t mmc;    /* BBC_STATUS_* */
} bbc_status_view_t;

typedef struct
{
    bbc_status_view_t view;

    int started;
    uint32_t drive_count[ACORN_STATUS_DRIVES];
    uint64_t drive_at[ACORN_STATUS_DRIVES];
    uint32_t mmc_count;
    uint64_t mmc_at;
    uint8_t drive_dir[ACORN_STATUS_DRIVES];
    uint8_t mmc_dir;
    uint64_t busy_at; /* the last time any light was lit */
    int busy_seen;
} bbc_status_t;

void bbc_status_init(bbc_status_t *s);

/* Take a new reading at time now_us. The first call only learns the counts.
 * Returns 1 if anything shown changed since the last call. */
int bbc_status_update(bbc_status_t *s, const acorn_status_t *machine,
                      const bbc_status_live_t *live, uint64_t now_us);

/* Whether a drive, tape or card light is lit, or was within linger_us. */
int bbc_status_busy(const bbc_status_t *s, uint64_t now_us, uint64_t linger_us);

/* Speed and frame rate over each second of fields, from the live loop's
 * count of fields run and fields shown. A field is late as in bbc_fps.h. */
#define BBC_STATUS_RATE_WINDOW_US 1000000u
#define BBC_STATUS_FIELDS_PER_SECOND 50u

typedef struct
{
    int started;
    uint64_t start_us;
    unsigned ran;
    unsigned shown;
    int late;
    /* The last second's reading. */
    uint16_t speed_pct;
    uint16_t fps_x10;
    uint8_t late_last;
} bbc_status_rate_t;

void bbc_status_rate_reset(bbc_status_rate_t *r);

/* Count one presented field at now_us. ran is how many emulated fields the
 * machine ran for it (1 normally, more while fast forwarding, 0 if held);
 * shown is 1 if it reached the screen. Returns 1 when a second closed and the reading
 * changed. The first field after a reset only starts the clock. */
int bbc_status_rate_field(bbc_status_rate_t *r, uint64_t now_us, int ran,
                          int shown, int late);

/* The row as text: one cell per column, each with an attribute that says how
 * to colour it. Eighty columns fit the 640 pixel remote display at 8 pixels
 * a cell. */
#define BBC_STATUS_COLS 80

typedef enum
{
    BBC_STATUS_ATTR_TEXT = 0, /* labels and numbers */
    BBC_STATUS_ATTR_DIM,      /* off or not loaded */
    BBC_STATUS_ATTR_ON,       /* a lit LED, a running motor */
    BBC_STATUS_ATTR_READ,     /* reading */
    BBC_STATUS_ATTR_WRITE,    /* writing */
    BBC_STATUS_ATTR_WARN,     /* late fields, a debugger holding the machine */
    BBC_STATUS_ATTR_COUNT
} bbc_status_attr_t;

typedef struct
{
    char ch[BBC_STATUS_COLS];
    uint8_t attr[BBC_STATUS_COLS];
} bbc_status_cells_t;

/* Lay out the row for a reading. Items the machine does not have are left
 * out. The machine's items run from the left, speed and remote state from
 * the right. */
void bbc_status_cells(const bbc_status_view_t *view,
                      bbc_status_cells_t *cells);

/* The bar as items placed in font cells, the form the drawer takes. An LED
 * item is a lamp two cells wide, a gap, then its legend; a text item is its
 * legend alone; a stick item is its legend and a gap and a four cell
 * picture of the directions and the fire button. */
typedef enum
{
    BBC_ITEM_LED = 0,
    BBC_ITEM_TEXT,
    BBC_ITEM_STICK
} bbc_status_kind_t;

typedef enum
{
    BBC_LED_OFF = 0,
    BBC_LED_GREEN,
    BBC_LED_RED,
    BBC_LED_AMBER,
    BBC_LED_COUNT
} bbc_status_led_t;

#define BBC_ITEM_TEXT_MAX 16u
#define BBC_ITEM_LED_CELLS 2u
#define BBC_ITEM_STICK_CELLS 4u
#define BBC_ITEM_GAP 2u
#define BBC_STATUS_ITEMS 24u

typedef struct
{
    uint8_t kind;  /* bbc_status_kind_t */
    uint8_t led;   /* bbc_status_led_t, for an LED item */
    uint8_t attr;  /* BBC_STATUS_ATTR_* of the legend */
    uint8_t stick; /* BBC_STATUS_JOY_* bits, for a stick item */
    uint16_t x;    /* first cell */
    uint16_t w;    /* cells */
    char text[BBC_ITEM_TEXT_MAX];
} bbc_status_item_t;

typedef struct
{
    unsigned count;
    bbc_status_item_t item[BBC_STATUS_ITEMS];
} bbc_status_items_t;

/* Lay out the bar for a width in cells. The machine's items run from the
 * left edge and speed and remote state from the right, each group one cell
 * in. When the two cannot both fit, the least useful item goes first: the
 * speed and frame rate stay longest, then a debugger hold and the power
 * light, and the joystick and Tube lights go before the rest. Items the
 * machine does not have are left out. */
void bbc_status_items(const bbc_status_view_t *view, unsigned width_cells,
                      bbc_status_items_t *out);

/* Whether two items draw the same. */
int bbc_status_item_equal(const bbc_status_item_t *a,
                          const bbc_status_item_t *b);

int bbc_status_cells_equal(const bbc_status_cells_t *a,
                           const bbc_status_cells_t *b);

#endif
