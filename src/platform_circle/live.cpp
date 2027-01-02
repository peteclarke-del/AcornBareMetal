#include "live.h"

#include "circle_hal.h"
extern "C" {
#include "crashrec.h"
}
#include "control.h"
#include "display.h"
#include "format.h"
#include "netwatch.h"
#include "ntp.h"
#include "mouse.h"
#include "pads.h"
#include "remote.h"
#include "boot_screen.h"

extern "C" {
#include "acorn_machine.h"
#include "bbc_canvas.h"
#include "bbc_config.h"
#include "bbc_report.h"
#include "bbc_cost.h"
#include "bbc_guard.h"
#include "bbc_speed.h"
#include "bbc_fps.h"
#include "bbc_hudclk.h"
#include "bbc_layout.h"
#include "bbc_logpane.h"
#include "bbc_notice.h"
#include "bbc_pace.h"
#include "bbc_present.h"
#include "bbc_track.h"
#include "bbc_scale.h"
#include "bbc_statusbar.h"
#include "bbc_fan.h"
#include "bbc_thermal.h"
#include "bbc_eco.h"
#include "bbc_idle.h"
#include "bbc_stats.h"
#include "bbc_keysym.h"
#include "bbc_hotkey.h"
#include "bbc_keychord.h"
#include "bbc_joy.h"
#include "bbc_keyhold.h"
#include "bbc_kbdlay.h"
#include "bbc_pckbd.h"
#include "bbc_keymap.h"
#include "bbc_menu.h"
#include "card_queue.h"
#include "bbc_wifi.h"
#include "elk_keys.h"
#include "bbc_machine.h"
#include "bbc_video.h"
#include "ctl_bmp.h"
#include "ctl_config.h"
#include "ctl_path.h"
#include "mmc_volume.h"
#include "tape_file.h"
}

#include <circle/bcmframebuffer.h>
#include <circle/chargenerator.h>
#include <circle/sched/scheduler.h>
#include <circle/sound/hdmisoundbasedevice.h>
#include <circle/startup.h>
#include <circle/synchronize.h>
#include <circle/usb/usbkeyboard.h>

#include <circle/alloc.h>

#include <stdarg.h>
#include <stddef.h>
#include <string.h>

/* Discs are written back to their files once the drive has been quiet for
 * WRITE_BACK_FIELDS. Without a configuration file, images named DRIVE0.SSD
 * or DRIVE0.DSD (and DRIVE1) in the root go in the drives. */
static const char *const k_legacy_discs[2][2] = {
    {"DRIVE0.SSD", "DRIVE0.DSD"},
    {"DRIVE1.SSD", "DRIVE1.DSD"},
};
#define WRITE_BACK_FIELDS 100u

#define FIELD_US 20000u
/* A field is late when it starts this long after its time, or when the
 * loop has to resync, or when it does not reach the screen. */
#define FIELD_LATE_US 2000u
#define STATS_FIELDS 250u
/* ACORN.LOG is saved 10 s and 60 s after the machine starts. */
#define LOG_SAVE_FIRST 500u
#define LOG_SAVE_SECOND 3000u
/* Fields between a restart request and the restart, so the reply is sent. */
#define REBOOT_FIELDS 25u
/* The least time the boot owl stays up, from when it is drawn. */
#define BOOT_OWL_MS 4000u
#define MAX_LINE_PIXELS 4096u
static_assert(MAX_LINE_PIXELS <= BBC_COLMAP_MAX_W,
              "the column map holds a whole output line");

/* USB keyboard reports from the interrupt handler, read by the loop. */
#define REPORT_RING 32u

struct usb_report {
    unsigned char modifiers;
    unsigned char keys[6];
};

static volatile unsigned s_report_head;
static volatile unsigned s_report_tail;
static usb_report s_reports[REPORT_RING];
static usb_report s_last_report;
/* The key that closed the menu or overlay, held back from the machine. */
static bbc_keyhold_t s_hold;
/* Viewer key being handled, so a close can hold it. */
static uint32_t s_remote_keysym;
static bbc_usb_keys_t s_usb_keys;
static CDevice *s_keyboard;

/* Held menu keys repeat after MENU_REPEAT_DELAY_US. */
#define MENU_REPEAT_DELAY_US 400000u
#define MENU_REPEAT_US 60000u

static acorn_machine_t *s_machine;
/* The mouse buttons last given to s_machine, so a held button reaches a
 * machine built meanwhile. */
static unsigned s_mouse_buttons_sent;
static bbc_config_t s_config;
static bbc_menu_t s_menu;
static int s_menu_open;
static ctl_health_t s_health;
static int s_menu_dirty;
static int s_menu_closed; /* the display still shows the menu */
/* The keyboard overlay: the panel is drawn once over the stale picture. */
static int s_overlay_open;

/* The start-up problem report: a page of the menu's grid shown before the
 * machine runs. With a machine it times out; without one it waits. */
#define REPORT_SECONDS 15u
static int s_report_open;
static int s_report_dirty;
static int s_report_screen_dirty;
static int s_report_firstrun;
static char s_report_remote[96];
static size_t s_report_page;
static size_t s_report_pages;
static uint64_t s_report_until;
static char s_report_text[BBC_MENU_ROWS][BBC_MENU_COLS + 1];
static uint8_t s_report_cell[BBC_MENU_ROWS][BBC_MENU_COLS];
static int s_overlay_remote_dirty;
static char s_overlay_text[BBC_MENU_ROWS][BBC_MENU_COLS + 1];
static uint8_t s_overlay_cell[BBC_MENU_ROWS][BBC_MENU_COLS];
static void flush_mmb(void);
static unsigned char s_repeat_usage;
static int s_repeat_key;
static uint64_t s_repeat_at;

static bbc_frame_t s_frame;
static uint32_t s_line[MAX_LINE_PIXELS];
static bbc_colmap_t s_colmap;
static uint32_t s_dim[MAX_LINE_PIXELS];
/* Rows of dimming for the picture drawn, rebuilt when its signature changes. */
static uint8_t s_shade[MAX_LINE_PIXELS];
static bool s_shade_on;

static CSerialDevice *s_serial;

/* The remote display's screen: the field, with the menu over it while the
 * menu is open. */
#define REMOTE_INFO_FIELDS 25u
#define PASTE_CHUNK 256u
static uint8_t s_canvas[BBC_CANVAS_WIDTH * BBC_CANVAS_HEIGHT];
static uint32_t s_canvas_palette[BBC_CANVAS_COLOURS];
static bbc_keysym_state_t s_remote_keys;
static uint8_t s_net_address[4][4];
static int s_was_serving;
static CCharGenerator s_canvas_font;
static bbc_fps_t s_fps;
static bbc_logpane_t s_logpane;
static bbc_logpane_row_t s_log_rows[BBC_LOGPANE_ROWS_MAX];
/* The status bar: what the machine shows, and what the live loop adds. */
static bbc_status_t s_status;
static bbc_status_live_t s_status_live;
static bbc_thermal_t s_thermal;
static unsigned s_power_flags;

/* The last statistics windows, reported by the health command. */
static struct {
    bbc_history_t temp;
    bbc_history_t clock;
    bbc_history_t idle;
    unsigned core_idle[4];
    unsigned core_wakes[4];
} s_history;
/* The fan: whether one is driven, and its state. */
static bbc_fan_t s_fan;
static int s_fan_driven;
static bbc_circle_board_t s_board;
static unsigned s_bar_gen; /* counts changes to what the bar shows */
static int s_bar_shown; /* the bar is up on the remote display too */
static bbc_status_rate_t s_rate;
/* Fast forward: the Page Down key held (bit 0 USB, bit 1 viewer) runs it
 * unlimited; the configured mode applies the rest of the time. */
static unsigned s_ff_hold;
static bbc_overclock_t s_overclock; /* the overclock in force */
static void overclock_options(void);
static bbc_governor_t s_gov;      /* the ratio chosen for "max" */
static unsigned s_gov_ceiling = 2u; /* the most the board holds */
/* The overrun guard: after it steps the overclock down, the most the loop
 * may use, until the configured rate or the machine changes. */
static bbc_guard_t s_guard;
static int s_guarded;
static bbc_overclock_t s_guard_cap;
static bbc_overclock_t s_guard_want;
static bbc_model_t s_guard_machine;
#define USB_PAGE_UP 0x4Bu
#define USB_PAGE_DOWN 0x4Eu
static bbc_fastfwd_t bbc_live_fastfwd_mode(void);
static void fastfwd_cycle(void);
static void fastfwd_set(bbc_fastfwd_t mode);
static unsigned s_field_us = 4000u; /* what one field costs the host, measured */
static int s_held;     /* a debugger is holding the machine */
static int s_no_sound; /* there is no audio output */
static const bbc_input_source_t s_input_source = BBC_INPUT_USB;
static uint8_t s_pckbd_seen; /* backslash keys the keyboard has sent */
static bbc_keychord_t s_chord; /* BREAK hold and Alt+M */
static int s_paste_cr; /* the last pasted byte was CR, across chunks */
static unsigned s_remote_key_wait; /* fields before the next viewer key */

/* HDMI sound fed from the emulation loop. The loop pushes each field's 960
 * samples and the DMA interrupt pulls them, one field per chunk. The loop
 * and the HDMI clock drift apart slowly, so the loop drops or repeats one
 * sample a field to hold the ring between one and three fields. After a
 * stall has drained the ring, a field of silence goes in first so the
 * margin comes back at once. Frames are a left and a right sample. */
#define AUDIO_RING 4096u
#define AUDIO_CHUNK (384u * 5u)
#define AUDIO_FIELD 960u

class live_sound : public CHDMISoundBaseDevice
{
public:
    explicit live_sound(CInterruptSystem *interrupt)
        : CHDMISoundBaseDevice(interrupt, 48000u, AUDIO_CHUNK)
    {
    }

    void push(const int16_t *frames, size_t n)
    {
        unsigned head = __atomic_load_n(&m_head, __ATOMIC_RELAXED);
        unsigned tail = __atomic_load_n(&m_tail, __ATOMIC_ACQUIRE);
        unsigned level = head - tail;

        if (n == 0u) {
            return;
        }
        if (level > 3u * AUDIO_FIELD) {
            n--;
        }
        if (level < AUDIO_FIELD / 2u) {
            for (unsigned i = 0; i < AUDIO_FIELD; i++) {
                m_ring[2u * (head % AUDIO_RING)] = 0;
                m_ring[2u * (head++ % AUDIO_RING) + 1u] = 0;
            }
        }
        for (size_t i = 0; i < n && head - tail < AUDIO_RING; i++) {
            m_ring[2u * (head % AUDIO_RING)] = frames[2u * i];
            m_ring[2u * (head++ % AUDIO_RING) + 1u] = frames[2u * i + 1u];
        }
        if (n > 0u && level < AUDIO_FIELD && head - tail < AUDIO_RING) {
            m_ring[2u * (head % AUDIO_RING)] = frames[2u * (n - 1u)];
            m_ring[2u * (head++ % AUDIO_RING) + 1u] = frames[2u * (n - 1u) + 1u];
        }
        __atomic_store_n(&m_head, head, __ATOMIC_RELEASE);
    }

    unsigned take_underruns(void)
    {
        return __atomic_exchange_n(&m_underruns, 0u, __ATOMIC_RELAXED);
    }

protected:
    unsigned GetChunk(u32 *buffer, unsigned words) override
    {
        unsigned tail = __atomic_load_n(&m_tail, __ATOMIC_RELAXED);
        unsigned head = __atomic_load_n(&m_head, __ATOMIC_ACQUIRE);
        int short_chunk = 0;

        for (unsigned i = 0; i < words / 2u; i++) {
            int16_t left = 0;
            int16_t right = 0;

            if (tail != head) {
                left = m_ring[2u * (tail % AUDIO_RING)];
                right = m_ring[2u * (tail++ % AUDIO_RING) + 1u];
            } else {
                short_chunk = 1;
            }
            buffer[i * 2u] =
                ConvertIEC958Sample((u32)((int32_t)left * 256), m_frame);
            buffer[i * 2u + 1u] =
                ConvertIEC958Sample((u32)((int32_t)right * 256), m_frame);
            if (++m_frame == IEC958_FRAMES_PER_BLOCK) {
                m_frame = 0;
            }
        }
        __atomic_store_n(&m_tail, tail, __ATOMIC_RELEASE);
        if (short_chunk) {
            __atomic_add_fetch(&m_underruns, 1u, __ATOMIC_RELAXED);
        }
        return words;
    }

private:
    int16_t m_ring[2u * AUDIO_RING] = {};
    unsigned m_head = 0;
    unsigned m_tail = 0;
    unsigned m_underruns = 0;
    unsigned m_frame = 0;
};

static int16_t s_field_audio[2u * AUDIO_RING]; /* left, right frames */

/* What each kind of notice does. */
static bbc_notice_levels_t s_levels;
static int s_levels_set;

/* Record a problem from a network task. The tasks share core 0 with the
 * live loop and the scheduler switches only when a task sleeps, so the list
 * needs no lock; this must not yield. */
extern "C" void bbc_circle_problem(int code, const char *detail)
{
    if (!bbc_problems_has((bbc_prob_code_t)code)) {
        (void)bbc_problems_add((bbc_prob_code_t)code, nullptr, 0, detail);
    }
}

/* A notice from anywhere in the platform layer: the log gets it unless its
 * kind is quiet. Returns the level, so a caller can leave the console
 * alone unless the kind shows. */
extern "C" int bbc_circle_notice(int kind, const char *text)
{
    int level;

    if (!s_levels_set) {
        bbc_notice_defaults(&s_levels);
        s_levels_set = 1;
    }
    level = (int)bbc_notice_level(&s_levels, (bbc_notice_kind_t)kind);
    if (level != BBC_NOTICE_QUIET) {
        bbc_circle_log_note(text);
    }
    return level;
}

/* Serial gets every line; the log follows the notice kind. */
static void log_notice(bbc_notice_kind_t kind, const char *fmt, ...)
{
    char text[BBC_STATS_LINE_MAX];
    va_list ap;
    int n;

    va_start(ap, fmt);
    n = bbc_vsnprintf(text, sizeof(text) - 2u, fmt, ap);
    va_end(ap);
    if (n < 0) {
        return;
    }
    if ((size_t)n > sizeof(text) - 3u) {
        n = (int)(sizeof(text) - 3u);
    }
    text[n] = '\0';
    bbc_circle_notice((int)kind, text);
    text[n++] = '\r';
    text[n++] = '\n';
    if (s_serial != nullptr) {
        bbc_circle_serial_write(text, (size_t)n);
    }
}

static uint64_t now_us(void)
{
    return bbc_circle_now_ns() / 1000u;
}

/* Reports are whole key states, so a repeat of the last one is dropped,
 * and when the ring is full the newest is replaced, keeping the final
 * state. */
static usb_report s_irq_last;

static void key_report(unsigned char modifiers, const unsigned char keys[6])
{
    unsigned tail = s_report_tail;
    unsigned next = (tail + 1u) % REPORT_RING;

    if (s_irq_last.modifiers == modifiers &&
        memcmp(s_irq_last.keys, keys, 6u) == 0) {
        return;
    }
    s_irq_last.modifiers = modifiers;
    memcpy(s_irq_last.keys, keys, 6u);
    if (next == s_report_head) {
        /* The consumer never reads the newest entry while the ring is
         * full, as it holds at least one older one. */
        tail = (tail + REPORT_RING - 1u) % REPORT_RING;
        next = s_report_tail;
    }
    s_reports[tail] = s_irq_last;
    DataMemBarrier();
    s_report_tail = next;
}

/* A board with no keyboard says so once, with where the remote display is,
 * when something else can drive it. */
#define KEYBOARD_WAIT_FIELDS 400u
static int s_kbd_noted;

static void keyboard_note(const bbc_live_devices &dev)
{
    char where[96];
    const char *sep;

    if (s_kbd_noted || s_keyboard != nullptr || dev.usb == nullptr ||
        !(s_config.net.remote || s_config.control.on)) {
        return;
    }
    bbc_remote_describe(where, sizeof(where));
    sep = nullptr;
    for (const char *c = where; *c != '\0'; c++) {
        if (*c == ' ') {
            sep = c; /* the address follows the last space */
        }
    }
    if (sep == nullptr || sep[1] < '0' || sep[1] > '9') {
        return; /* no address yet */
    }
    s_kbd_noted = 1;
    bbc_circle_problem(BBC_PROB_NO_KEYBOARD, where);
    log_notice(BBC_NOTICE_NETWORK, "live: no keyboard; remote display at %s",
               where);
}

static void attach_keyboard(const bbc_live_devices &dev)
{
    CDevice *keyboard = dev.devices->GetDevice("ukbd1", FALSE);

    if (keyboard != nullptr && keyboard != s_keyboard) {
        memset(&s_usb_keys, 0, sizeof(s_usb_keys));
        memset(&s_last_report, 0, sizeof(s_last_report));
        bbc_keyhold_clear(&s_hold);
        bbc_break_drop(&s_chord, BBC_BREAK_SRC_USB);
        memset(&s_irq_last, 0, sizeof(s_irq_last));
        ((CUSBKeyboardDevice *)keyboard)
            ->RegisterKeyStatusHandlerRaw(key_report, FALSE);
        s_keyboard = keyboard;
        /* Clear the note that none is attached. */
        bbc_problems_clear_source(BBC_PROB_SRC_INPUT);
        s_kbd_noted = 0;
        log_notice(BBC_NOTICE_INPUT, "live: keyboard attached");
    }
}

/* The sticks last given to the machine, so a field with no change costs a
 * compare. A new machine starts with centred sticks. */
static joy_stick_t s_stick_sent[2];
static acorn_machine_t *s_stick_machine;
static unsigned s_pads_seen;
/* The keys the pads' buttons press now. */
static uint8_t s_pad_usage[BBC_JOY_PADKEYS];
static int s_pad_usage_n;
static void push_keys(const usb_report &report);

static int keys_drive_a_stick(void)
{
    return s_config.joy.port[0] == BBC_JOY_PORT_KEYS ||
           s_config.joy.port[1] == BBC_JOY_PORT_KEYS;
}

static void menu_key(int key);
static void toggle_menu(void);

/* Start opens and closes the menu; while it is open the pads steer it. */
static void pads_menu(void)
{
    static bbc_joy_nav_t nav[PADS_MAX];
    static const int k_key[] = {0,
                                BBC_MENU_KEY_UP,
                                BBC_MENU_KEY_DOWN,
                                BBC_MENU_KEY_LEFT,
                                BBC_MENU_KEY_RIGHT,
                                BBC_MENU_KEY_ENTER,
                                BBC_MENU_KEY_BACK};

    for (unsigned i = 0; i < pads_count() && i < PADS_MAX; i++) {
        bbc_pad_t pad;
        bbc_joy_nav_key_t key;
        int start;

        if (!pads_poll(i, &pad)) {
            continue;
        }
        key = bbc_joy_nav(&nav[i], &pad, now_us(), &start);
        if (start) {
            toggle_menu();
        } else if (key != BBC_JOY_NAV_NONE && s_menu_open) {
            menu_key(k_key[key]);
        }
    }
}

/* Each port's stick from its source, while the menu is closed. */
static void drain_pads(void)
{
    joy_stick_t stick[2];

    pads_menu();
    memset(stick, 0, sizeof(stick));
    if (s_machine == nullptr) {
        return;
    }
    if (pads_count() != s_pads_seen) {
        s_pads_seen = pads_count();
        log_notice(BBC_NOTICE_INPUT, "live: %u pad(s)", s_pads_seen);
    }
    for (int port = 0; port < 2 && !s_menu_open; port++) {
        bbc_joy_port_src_t src = s_config.joy.port[port];
        bbc_pad_t pad;
        unsigned nth = src == BBC_JOY_PORT_PAD2 ? 1u
                       : src == BBC_JOY_PORT_PAD1 ? 0u
                                                  : (unsigned)port;

        int remote = (src == BBC_JOY_PORT_REMOTE || src == BBC_JOY_PORT_AUTO) &&
                     bbc_control_joy(port, &stick[port]);

        if (remote || src == BBC_JOY_PORT_REMOTE) {
            /* A port on the remote source rests until a client drives it. */
        } else if (src == BBC_JOY_PORT_KEYS) {
            bbc_joy_keys_stick(&s_config.joy.keys, s_last_report.keys,
                               s_last_report.modifiers, &stick[port]);
        } else if ((src == BBC_JOY_PORT_AUTO || src == BBC_JOY_PORT_PAD1 ||
                    src == BBC_JOY_PORT_PAD2) &&
                   pads_poll(nth, &pad)) {
            bbc_joy_stick_from_pad(&s_config.joy.map, port, &pad, &stick[port]);
        }
    }
    {
        uint8_t usage[BBC_JOY_PADKEYS];
        uint32_t buttons = 0;
        int n;
        bbc_pad_t pad;

        for (unsigned i = 0; i < pads_count() && !s_menu_open; i++) {
            if (pads_poll(i, &pad)) {
                buttons |= pad.buttons;
            }
        }
        n = bbc_joy_padkeys_usages(&s_config.joy.padkeys, buttons, usage);
        if (n != s_pad_usage_n || memcmp(usage, s_pad_usage, (size_t)n) != 0) {
            memcpy(s_pad_usage, usage, (size_t)n);
            s_pad_usage_n = n;
            if (!s_menu_open) {
                push_keys(s_last_report);
            }
        }
    }
    if (s_machine != s_stick_machine) {
        memset(s_stick_sent, 0, sizeof(s_stick_sent));
        s_stick_machine = s_machine;
        acorn_machine_set_stick(s_machine, 0, &s_stick_sent[0]);
        acorn_machine_set_stick(s_machine, 1, &s_stick_sent[1]);
    }
    for (int port = 0; port < 2; port++) {
        if (memcmp(&stick[port], &s_stick_sent[port], sizeof(stick[port])) != 0) {
            s_stick_sent[port] = stick[port];
            acorn_machine_set_stick(s_machine, port, &stick[port]);
        }
    }
}

/* BREAK on either machine: the matrix survives, so SHIFT+BREAK works. */
static void do_break(void)
{
    if (s_machine != nullptr) {
        acorn_machine_reset(s_machine, BBC_MACHINE_RESET_BREAK);
        flush_mmb();
        log_notice(BBC_NOTICE_INPUT, "live: BREAK");
    }
}

/* BREAK is not a matrix key here: bbc_break_set() times it, and it resets
 * on release or opens the menu after a hold. */
static void machine_key(void *context, int key, int down)
{
    (void)context;
    if (s_machine == nullptr || key == BBC_KEY_BREAK) {
        return;
    }
    if (acorn_machine_kind(s_machine) == ACORN_ELECTRON) {
        key = elk_key_from_bbc_ikn(key);
        if (key == ELK_KEY_NONE) {
            return;
        }
    }
    (void)acorn_machine_key(s_machine, key, down);
}

/* A BREAK source changes. A release that ends a short press resets the
 * machine, unless the menu is up. */
static void break_key(uint8_t source, int down)
{
    if (bbc_break_set(&s_chord, source, down) == BBC_BREAK_RESET &&
        !s_menu_open) {
        do_break();
    }
}

static int has_usage(const unsigned char keys[6], unsigned char usage)
{
    for (unsigned i = 0; i < 6u; i++) {
        if (keys[i] == usage) {
            return 1;
        }
    }
    return 0;
}

/* Card writes made while a machine runs go to core 3 through this queue. */
#define CARD_DRAIN_US 10000000u

static card_queue_t s_cq;

static int card_io_replace(void *, const char *path, const void *data, size_t len)
{
    return bbc_circle_replace_file(path, data, len);
}

static int card_io_make_dir(void *, const char *path)
{
    return bbc_circle_make_dir(path);
}

static const char *card_io_error(void *)
{
    return bbc_circle_card_error();
}

static void card_io_wake(void *)
{
    bbc_circle_wake_core(3u);
}

static uint64_t card_io_now(void *)
{
    return now_us();
}

static void card_io_yield(void *)
{
    CScheduler::Get()->Yield();
}

/* ---- Battery-backed RAM ---- */

/* The banks are compared with the last copy saved to the card about every
 * WRITE_BACK_FIELDS, so a save follows a change by at most that long. */
static uint8_t *s_nv_now;
static uint8_t *s_nv_saved;
static size_t s_nv_cap;
static size_t s_nv_size;
static unsigned s_nv_poll;
static int s_nv_failed; /* the last save did not reach the card */

/* Take the machine's banks as already saved. The buffers are sized to the
 * banks fitted: an AQR alone holds 256K. */
static void nvram_rebase(void)
{
    size_t need = s_machine != nullptr
                      ? acorn_machine_nv_read(s_machine, nullptr, 0)
                      : 0;

    s_nv_size = 0;
    s_nv_poll = 0;
    s_nv_failed = 0;
    if (need > s_nv_cap) {
        free(s_nv_now);
        free(s_nv_saved);
        s_nv_now = static_cast<uint8_t *>(malloc(need));
        s_nv_saved = static_cast<uint8_t *>(malloc(need));
        s_nv_cap = s_nv_now != nullptr && s_nv_saved != nullptr ? need : 0;
        if (s_nv_cap == 0) {
            log_notice(BBC_NOTICE_ERROR,
                       "live: no memory for the battery-backed RAM");
        }
    }
    if (need != 0 && need <= s_nv_cap) {
        s_nv_size = acorn_machine_nv_read(s_machine, s_nv_saved, s_nv_cap);
    }
}

static void nvram_saved(void *, int ok, const char *why)
{
    if (ok == CARD_SUPERSEDED) {
        return;
    }
    if (ok) {
        log_notice(BBC_NOTICE_DISC, "live: battery-backed RAM saved");
    } else {
        s_nv_failed = 1;
        log_notice(BBC_NOTICE_ERROR, "live: battery-backed RAM not saved: %s", why);
    }
}

/* Queue a write of the banks if they changed. A failed save is tried again
 * at the next poll. */
static int flush_nvram(void)
{
    char path[BBC_CONFIG_PATH_MAX];

    if (s_nv_size == 0 || s_machine == nullptr ||
        acorn_machine_nv_read(s_machine, s_nv_now, s_nv_cap) != s_nv_size) {
        return 0;
    }
    if (!s_nv_failed && memcmp(s_nv_now, s_nv_saved, s_nv_size) == 0) {
        return 0;
    }
    bbc_config_nvram_path(s_config.machine, acorn_machine_nv_banks(s_machine),
                          s_nv_size, path, sizeof(path));
    /* Taken as saved now; a failed write is reported later and marks the
     * banks changed again. */
    memcpy(s_nv_saved, s_nv_now, s_nv_size);
    s_nv_failed = 0;
    (void)card_queue_put(&s_cq, path, s_nv_now, s_nv_size, 1, nvram_saved, nullptr);
    return 0;
}

static void write_back_nvram(void)
{
    if (s_nv_size != 0 && ++s_nv_poll >= WRITE_BACK_FIELDS) {
        s_nv_poll = 0;
        (void)flush_nvram();
    }
}

/* ---- Disc images ---- */

struct live_disc {
    uint8_t *data;
    size_t size;
    uint8_t *spare; /* room for a sector image to become an HFE file */
    size_t spare_cap;
    char path[BBC_CONFIG_PATH_MAX];
    int sides;
    bbc_disc_layout_t layout;
    int write_protect;
    unsigned quiet;
    unsigned pending; /* saves queued and not yet reported */
};

static live_disc s_discs[BBC_CONFIG_DRIVES];

/* The card queue reported a save. A failed one is tried again
 * WRITE_BACK_FIELDS later; the copy in memory is kept until one works. */
static void disc_saved(void *user, int ok, const char *why)
{
    live_disc *d = static_cast<live_disc *>(user);

    if (d->pending != 0u) {
        d->pending--;
    }
    if (ok == CARD_SUPERSEDED) {
        return;
    }
    if (ok) {
        log_notice(BBC_NOTICE_DISC, "live: %s saved", d->path);
    } else {
        d->quiet = WRITE_BACK_FIELDS;
        log_notice(BBC_NOTICE_ERROR, "live: %s not saved: %s", d->path, why);
    }
}

/* Hand the image to the card queue. Writes that arrive after this call set
 * quiet again. */
static void save_disc(live_disc *d)
{
    d->quiet = 0u;
    if (d->path[0] == '\0') {
        return;
    }
    d->pending++;
    (void)card_queue_put(&s_cq, d->path, d->data, d->size, 0, disc_saved, d);
}

/* The original of a disc that became a track image was saved by a queued
 * copy; only a failure is worth a line. */
static void retired_saved(void *, int ok, const char *why)
{
    if (!ok) {
        log_notice(BBC_NOTICE_ERROR, "live: earlier writes not saved: %s", why);
    }
}

/* The first name of the form stem.hfe, stem-1.hfe, stem-2.hfe ... that nothing
 * on the card or in the write queue uses. False if there is none. */
static bool free_track_name(const char *stem, size_t stem_len, char *path,
                            size_t cap)
{
    for (unsigned n = 0; n < 10u; n++) {
        uint64_t size;
        int is_dir;

        memcpy(path, stem, stem_len);
        if (n == 0u) {
            bbc_snprintf(path + stem_len, cap - stem_len, ".hfe");
        } else {
            bbc_snprintf(path + stem_len, cap - stem_len, "-%u.hfe", n);
        }
        if (bbc_circle_stat(path, &size, &is_dir) != 0 &&
            card_queue_busy(&s_cq, path) == 0) {
            return true;
        }
    }
    return false;
}

/* A sector image that was given a track it cannot hold is now a track image
 * in the spare buffer. What it held before is saved to its own file, and the
 * track image goes beside it under an unused .hfe name, which is what the
 * drive keeps writing to. The queue holds its own copy of the original, so the
 * buffer can go at once. */
static void become_track_image(int drive, live_disc *d)
{
    char path[BBC_CONFIG_PATH_MAX];
    size_t stem = strlen(d->path);

    /* The name without its extension. */
    for (size_t i = stem; i > 0 && d->path[i - 1] != '/'; i--) {
        if (d->path[i - 1] == '.') {
            stem = i - 1;
            break;
        }
    }
    size_t size = 0;
    const uint8_t *img = acorn_machine_disc_image(s_machine, drive, &size);

    if (img == nullptr || img != d->spare) {
        return;
    }
    if (d->quiet != 0u) {
        d->quiet = 0u;
        (void)card_queue_put(&s_cq, d->path, d->data, d->size, 0, retired_saved,
                             nullptr);
    }
    free(d->data);
    d->data = d->spare;
    d->size = size;
    d->spare = nullptr;
    d->spare_cap = 0;
    if (stem + 8u <= sizeof(path) &&
        free_track_name(d->path, stem, path, sizeof(path))) {
        log_notice(BBC_NOTICE_DISC, "live: %s changed shape, kept as %s",
                   d->path, path);
        bbc_snprintf(d->path, sizeof(d->path), "%s", path);
    } else {
        /* Nowhere to put it: the drive goes on with it, unsaved. */
        log_notice(BBC_NOTICE_ERROR, "live: %s changed shape, no name for it",
                   d->path);
        d->path[0] = '\0';
    }
}

/* Whether the machine wrote to the drive since the last call. */
static int disc_written(int drive, live_disc *d)
{
    int dirty = acorn_machine_take_disc_dirty(s_machine, drive);

    if (dirty == 2) {
        become_track_image(drive, d);
    }
    return dirty != 0;
}

static void write_back_discs(void)
{
    for (int drive = 0; drive < BBC_CONFIG_DRIVES; drive++) {
        live_disc *d = &s_discs[drive];

        if (d->data == nullptr || s_machine == nullptr) {
            continue;
        }
        if (disc_written(drive, d)) {
            d->quiet = WRITE_BACK_FIELDS;
        } else if (d->quiet != 0u && --d->quiet == 0u) {
            (void)save_disc(d);
        }
    }
}

/* Save any writes now and wait for the card, as before an eject or a new
 * machine. 0 if the file on the card is up to date. */
static int flush_disc(int drive)
{
    live_disc *d = &s_discs[drive];

    if (d->data == nullptr) {
        return 0;
    }
    if (s_machine != nullptr && disc_written(drive, d)) {
        d->quiet = 1u;
    }
    if (d->quiet != 0u) {
        save_disc(d);
    }
    if (d->pending != 0u) {
        (void)card_queue_drain(&s_cq, CARD_DRAIN_US);
    }
    return d->quiet == 0u && d->pending == 0u ? 0 : -1;
}

/* Output to the cassette port goes to the end of the inserted tape once the
 * motor has been off for WRITE_BACK_FIELDS. Only a UEF can take it; a CSW, a
 * capture or a read-only file is reported and the output dropped. A tape
 * that was saved to is read in again, so it is rewound. */
static unsigned s_tape_quiet;
static unsigned s_tape_failed;
static bbc_circle_file_t *s_tape_wav;

/* A save that fails is tried again this many times, then dropped. */
#define TAPE_SAVE_TRIES 3u

static int load_tape(const char *path, char *err, size_t cap);
static int tape_apply(const uint8_t *file, size_t size, const char *path, char *err,
                      size_t cap);

static bool is_wav_path(const char *path)
{
    size_t n = strlen(path);

    return n > 4 && path[n - 4] == '.' && (path[n - 3] | 0x20) == 'w' &&
           (path[n - 2] | 0x20) == 'a' && (path[n - 1] | 0x20) == 'v';
}

/* One save of the tape's output: the file is read, joined with the output and
 * written on core 3, then the joined data goes into the machine. */
enum { TJ_OK, TJ_READONLY, TJ_UNREADABLE, TJ_NOT_UEF, TJ_CANNOT, TJ_WRITE };

struct tape_job {
    char path[BBC_CONFIG_PATH_MAX];
    uint8_t *chunks;
    size_t chunks_len;
    uint8_t *joined;
    size_t joined_len;
    int result;
};

static tape_job *s_tape_job; /* in flight, or kept for a retry */
static int s_tape_inflight;

static void tape_job_free(tape_job *j)
{
    free(j->chunks);
    free(j->joined);
    free(j);
}

/* Core 3, or core 0 with no worker. */
static int tape_job_run(void *ctx, char *why)
{
    tape_job *j = static_cast<tape_job *>(ctx);
    uint8_t *file;
    size_t size = 0;
    int status;

    if (bbc_circle_file_is_readonly(j->path)) {
        j->result = TJ_READONLY;
        return -1;
    }
    file = bbc_circle_read_file(j->path, &size);
    if (file == nullptr) {
        j->result = TJ_UNREADABLE;
        return -1;
    }
    status = tape_file_append(file, size, j->chunks, j->chunks_len, &j->joined,
                              &j->joined_len);
    free(file);
    if (status != TAPE_FILE_OK) {
        j->result = status == TAPE_FILE_NOT_UEF ? TJ_NOT_UEF : TJ_CANNOT;
        return -1;
    }
    if (bbc_circle_replace_file(j->path, j->joined, j->joined_len) != 0) {
        bbc_snprintf(why, CARD_WHY_MAX, "%s", bbc_circle_card_error());
        free(j->joined);
        j->joined = nullptr;
        j->result = TJ_WRITE;
        return -1;
    }
    j->result = TJ_OK;
    return 0;
}

/* Core 0. A failed write is kept and tried again later, up to
 * TAPE_SAVE_TRIES times; any other failure drops the output. */
static void tape_job_done(void *user, int ok, const char *why)
{
    tape_job *j = static_cast<tape_job *>(user);
    char err[BBC_MENU_COLS + 1];

    s_tape_inflight = 0;
    switch (j->result) {
    case TJ_OK:
        log_notice(BBC_NOTICE_DISC, "live: tape %s saved", j->path);
        if (s_machine != nullptr && strcmp(j->path, s_config.tape) == 0) {
            (void)tape_apply(j->joined, j->joined_len, j->path, err, sizeof(err));
        }
        break;
    case TJ_READONLY:
        log_notice(BBC_NOTICE_ERROR, "live: tape %s is read-only, output dropped", j->path);
        break;
    case TJ_UNREADABLE:
        log_notice(BBC_NOTICE_ERROR, "live: tape %s not readable, output dropped", j->path);
        break;
    case TJ_NOT_UEF:
        log_notice(BBC_NOTICE_ERROR, "live: tape %s is not a UEF, output dropped", j->path);
        break;
    case TJ_CANNOT:
        log_notice(BBC_NOTICE_ERROR, "live: tape %s cannot take the output", j->path);
        break;
    default:
        log_notice(BBC_NOTICE_ERROR, "live: tape %s not saved: %s", j->path, ok ? "" : why);
        if (++s_tape_failed < TAPE_SAVE_TRIES) {
            s_tape_quiet = WRITE_BACK_FIELDS;
            return;
        }
        log_notice(BBC_NOTICE_ERROR, "live: tape %s output dropped", j->path);
        break;
    }
    s_tape_failed = 0;
    s_tape_job = nullptr;
    tape_job_free(j);
}

static void tape_job_submit(tape_job *j)
{
    s_tape_job = j;
    s_tape_inflight = 1;
    (void)card_queue_put_job(&s_cq, j->path, tape_job_run, j, tape_job_done, j);
}

static void save_tape(const uint8_t *chunks, size_t chunks_len)
{
    const char *path = s_config.tape;
    tape_job *j;

    if (path[0] == '\0') {
        log_notice(BBC_NOTICE_ERROR, "live: tape output dropped, no tape in");
    } else if (is_wav_path(path)) {
        log_notice(BBC_NOTICE_ERROR, "live: tape %s is a recording, output dropped", path);
    } else if ((j = static_cast<tape_job *>(calloc(1, sizeof(*j)))) == nullptr ||
               (j->chunks = static_cast<uint8_t *>(malloc(chunks_len))) == nullptr) {
        log_notice(BBC_NOTICE_ERROR, "live: tape %s output dropped, no memory", path);
        free(j);
    } else {
        memcpy(j->chunks, chunks, chunks_len);
        j->chunks_len = chunks_len;
        memcpy(j->path, path, strlen(path) + 1u);
        acorn_machine_tape_saved_done(s_machine);
        tape_job_submit(j);
        return;
    }
    acorn_machine_tape_saved_done(s_machine);
}

/* Write an empty UEF as the next free TAPEnnn.UEF in the tapes folder, or at
 * the top of the card if that folder cannot be made. The path goes in path. */
static int new_tape(char *path, size_t cap)
{
    static const char folder[] = BBC_CONFIG_SOFTWARE_FOLDER "/tapes";
    uint8_t *blank;
    size_t blank_len;

    if (tape_file_blank(&blank, &blank_len) != TAPE_FILE_OK) {
        return -1;
    }
    (void)bbc_circle_make_dir(BBC_CONFIG_SOFTWARE_FOLDER);
    (void)bbc_circle_make_dir(folder);
    for (int where = 0; where < 2; where++) {
        for (unsigned n = 1; n < 1000u; n++) {
            uint64_t size;
            int is_dir;

            if (where == 0) {
                bbc_snprintf(path, cap, "%s/TAPE%03u.UEF", folder, n);
            } else {
                bbc_snprintf(path, cap, "TAPE%03u.UEF", n);
            }
            if (bbc_circle_stat(path, &size, &is_dir) == 0) {
                continue;
            }
            if (bbc_circle_replace_file(path, blank, blank_len) == 0) {
                free(blank);
                return 0;
            }
            break;
        }
    }
    free(blank);
    return -1;
}

static void write_back_tape(void)
{
    size_t len = 0;
    const uint8_t *chunks;

    if (s_tape_job != nullptr) {
        /* New output waits for the one being saved, or retried. */
        if (!s_tape_inflight && s_tape_quiet != 0u && --s_tape_quiet == 0u) {
            tape_job_submit(s_tape_job);
        }
        return;
    }
    if (s_machine == nullptr) {
        return;
    }
    chunks = acorn_machine_tape_saved(s_machine, &len);
    if (chunks == nullptr) {
        s_tape_quiet = 0;
    } else if (s_tape_quiet == 0u) {
        s_tape_quiet = WRITE_BACK_FIELDS;
    } else if (--s_tape_quiet == 0u) {
        save_tape(chunks, len);
    }
}

/* The tape counter the menu shows: minutes and seconds, and the data block. */
static void tape_note_update(void)
{
    acorn_tape_position_t pos;
    char text[BBC_MENU_COLS + 1];
    unsigned secs;

    if (s_machine == nullptr || !acorn_machine_tape_position(s_machine, &pos)) {
        bbc_menu_set_tape_note(&s_menu, "");
        return;
    }
    secs = (unsigned)(pos.ticks / 16000000u);
    if (pos.blocks != 0u) {
        bbc_snprintf(text, sizeof(text), "%02u:%02u  block %u of %u", secs / 60u,
                     secs % 60u, pos.block, pos.blocks);
    } else {
        bbc_snprintf(text, sizeof(text), "%02u:%02u", secs / 60u, secs % 60u);
    }
    bbc_menu_set_tape_note(&s_menu, text);
}

/* Empty the drive, unless its writes cannot be saved. */
static int unload_disc(int drive)
{
    live_disc *d = &s_discs[drive];

    if (flush_disc(drive) != 0) {
        return -1;
    }
    if (s_machine != nullptr) {
        acorn_machine_eject_disc(s_machine, drive);
    }
    free(d->data);
    free(d->spare);
    memset(d, 0, sizeof(*d));
    return 0;
}

static int insert_disc(int drive)
{
    live_disc *d = &s_discs[drive];

    if (s_machine == nullptr || d->data == nullptr) {
        return 0;
    }
    /* A change drops the drive's dirty flag, so take any write first. */
    if (disc_written(drive, d)) {
        d->quiet = 1u;
    }
    acorn_machine_eject_disc(s_machine, drive);
    acorn_machine_set_disc_spare(s_machine, drive, d->spare, d->spare_cap);
    return acorn_machine_insert_disc(s_machine, drive, d->data, d->size,
                                   d->sides, d->layout, !d->write_protect);
}

/* What the drive holds now. */
static void drive_now(int drive, bbc_config_drive_t *out)
{
    memset(out, 0, sizeof(*out));
    memcpy(out->path, s_discs[drive].path, sizeof(out->path));
    out->write_protect = s_discs[drive].write_protect;
}

static int read_disc(live_disc *d, const char *path, char *err, size_t cap)
{
    uint8_t *file;
    size_t size = 0;
    size_t full;

    if (bbc_config_disc_kind(path, &d->layout, &d->sides) != 0) {
        bbc_snprintf(err, cap, "Not a disc image: %s", path);
        return -1;
    }
    file = bbc_circle_read_file(path, &size);
    if (file == nullptr) {
        bbc_snprintf(err, cap, "Cannot read %s", path);
        return -1;
    }
    /* Pad short images so writes past their end land. */
    full = bbc_config_disc_size(d->layout, d->sides);
    if (size > full) {
        full = size;
    }
    d->data = (uint8_t *)calloc(1, full);
    if (d->data == nullptr) {
        free(file);
        bbc_snprintf(err, cap, "No memory for %s", path);
        return -1;
    }
    memcpy(d->data, file, size);
    free(file);
    d->size = full;
    if (d->sides != 0) {
        d->spare_cap = acorn_machine_disc_spare_size(d->layout, d->sides);
        d->spare = (uint8_t *)calloc(1, d->spare_cap);
        if (d->spare == nullptr) {
            d->spare_cap = 0;
        }
    }
    bbc_snprintf(d->path, sizeof(d->path), "%s", path);
    return 0;
}

/* Put the configured image in the drive, keeping the loaded copy when the
 * file is the same. On failure writes the reason to err; drive_now then
 * tells what the drive holds. */
static int load_disc(int drive, const bbc_config_drive_t *cfg, char *err,
                     size_t cap)
{
    live_disc *d = &s_discs[drive];

    if (d->data == nullptr || strcmp(d->path, cfg->path) != 0) {
        for (int other = 0; other < BBC_CONFIG_DRIVES; other++) {
            if (other != drive && cfg->path[0] != '\0' &&
                strcmp(s_discs[other].path, cfg->path) == 0) {
                bbc_snprintf(err, cap, "Already in drive %d", other);
                return -1;
            }
        }
        if (unload_disc(drive) != 0) {
            bbc_snprintf(err, cap, "Cannot save %s, so it stays", d->path);
            return -1;
        }
        if (cfg->path[0] == '\0') {
            return 0;
        }
        if (read_disc(d, cfg->path, err, cap) != 0) {
            return -1;
        }
    }
    d->write_protect = cfg->write_protect;
    if (insert_disc(drive) != 0) {
        bbc_snprintf(err, cap, "The %s cannot read that disc",
                     bbc_config_model_title(s_config.machine));
        (void)unload_disc(drive);
        return -1;
    }
    log_notice(BBC_NOTICE_DISC, "live: %s in drive %d%s", d->path, drive,
             d->write_protect ? ", write protected" : "");
    return 0;
}

/* Fill the drives from the configuration, which then says what they hold.
 * Returns 0, or -1 with the last problem in err. */
static void media_problem(bbc_prob_code_t code, const char *path,
                          const char *err)
{
    (void)bbc_problems_add(code, path, 0, err);
}

static int load_discs(bbc_config_t *config, char *err, size_t cap)
{
    int result = 0;

    for (int drive = 0; drive < BBC_CONFIG_DRIVES; drive++) {
        if (load_disc(drive, &config->drive[drive], err, cap) != 0) {
            log_notice(BBC_NOTICE_ERROR, "live: %s", err);
            media_problem(BBC_PROB_DISC_FAIL, config->drive[drive].path, err);
            result = -1;
        }
        drive_now(drive, &config->drive[drive]);
    }
    return result;
}

/* ---- MMC card ---- */

/* The MMB file can be 100 MB, so it stays on the card. Its 8 KB header and
 * the 200 KB disc slots are read on first use into a small cache and written
 * back in place once quiet. Only the 512-byte blocks MMFS changed are
 * written, and the file never changes size, so a failed write cannot damage
 * the rest.
 *
 * Card access runs on core 3 as one job at a time. While a slot loads, the
 * emulated SD card answers 0xFF where MMFS polls for the data token, so the
 * emulation never waits on the card. At most one slot is written back per
 * field. With no worker the same jobs run on the calling core.
 *
 * A save reaches the card WRITE_BACK_FIELDS after the last write to its slot
 * (about 2 s), sooner when the menu opens or the machine resets. */
#define MMB_HEADER 8192u
#define MMB_SLOT 204800u
#define MMB_BLOCK 512u
#define MMB_CACHE 12
#define MMB_STEP 32768u
#define MMB_LOG_FIELDS 500u
#define MMB_DRAIN_US 10000000u
#define MMB_NONE 0xFFFFFFFFu

enum { CH_EMPTY, CH_LOADING, CH_READY };
enum { JOB_IDLE, JOB_REQUESTED, JOB_RUNNING, JOB_OK, JOB_FAILED };
enum { JOB_LOAD, JOB_SAVE };

struct mmb_chunk {
    uint8_t *data;
    uint32_t index; /* 0 is the header, n is slot n - 1 */
    uint32_t len;
    int state;
    int saving;
    int failed; /* the last save did not work */
    int has_dirty;
    uint8_t dirty[MMB_SLOT / MMB_BLOCK / 8u];
    unsigned quiet; /* fields until the dirty blocks are written */
    unsigned used;  /* when last touched, for eviction */
};

/* Written by core 0 while the state is idle, by core 3 while it is running,
 * and handed over by the state. */
struct mmb_job {
    int state;
    int kind;
    mmb_chunk *chunk;
    uint8_t dirty[MMB_SLOT / MMB_BLOCK / 8u];
};

struct live_mmb {
    bbc_circle_file_t *file;
    uint64_t size;
    char path[BBC_CONFIG_PATH_MAX];
    int write_protect;
    int writable; /* opened for writing */
    unsigned stamp;
    uint32_t load_failed; /* slot whose read failed, until reported */
    int read_error;
    unsigned log_wait;
    char fault[16];
    mmb_chunk chunk[MMB_CACHE];
};

static live_mmb s_mmb;
static mmb_job s_job;
static int s_mmb_async;

static uint64_t chunk_start(uint32_t index)
{
    return index == 0u ? 0u : MMB_HEADER + (uint64_t)(index - 1u) * MMB_SLOT;
}

static int dirty_at(const uint8_t *map, uint32_t b)
{
    return (map[b / 8u] & (1u << (b % 8u))) != 0;
}

/* Read or write the file in steps, so the card is never held for long. */
static int mmb_save_run(const mmb_chunk *c, const uint8_t *map)
{
    uint32_t blocks = (c->len + MMB_BLOCK - 1u) / MMB_BLOCK;
    uint32_t b = 0;

    while (b < blocks) {
        uint32_t run;
        uint32_t from;
        uint32_t end;

        if (!dirty_at(map, b)) {
            b++;
            continue;
        }
        for (run = b; run < blocks && dirty_at(map, run); run++) {
        }
        from = b * MMB_BLOCK;
        end = run * MMB_BLOCK > c->len ? c->len : run * MMB_BLOCK;
        while (from < end) {
            uint32_t n = end - from < MMB_STEP ? end - from : MMB_STEP;

            if (bbc_circle_file_write(s_mmb.file, chunk_start(c->index) + from,
                                      c->data + from, n) != 0) {
                return -1;
            }
            from += n;
        }
        b = run;
    }
    return bbc_circle_file_sync(s_mmb.file);
}

static int mmb_run_job(void)
{
    mmb_chunk *c = s_job.chunk;

    if (s_job.kind == JOB_SAVE) {
        return mmb_save_run(c, s_job.dirty);
    }
    for (uint32_t at = 0; at < c->len; at += MMB_STEP) {
        uint32_t n = c->len - at < MMB_STEP ? c->len - at : MMB_STEP;

        if (bbc_circle_file_read(s_mmb.file, chunk_start(c->index) + at,
                                 c->data + at, n) != 0) {
            return -1;
        }
    }
    return 0;
}

/* Core 3. */
static int mmb_worker(void)
{
    int ok;

    if (__atomic_load_n(&s_job.state, __ATOMIC_ACQUIRE) != JOB_REQUESTED) {
        return 0;
    }
    __atomic_store_n(&s_job.state, JOB_RUNNING, __ATOMIC_RELAXED);
    ok = mmb_run_job() == 0;
    __atomic_store_n(&s_job.state, ok ? JOB_OK : JOB_FAILED, __ATOMIC_RELEASE);
    return 1;
}

/* Core 3: the queued card writes, then the MMC card's job. */
static int card_worker(void)
{
    int did = card_queue_worker(&s_cq);

    return mmb_worker() | did;
}

/* What the card row of the menu says about the card. */
static void mmb_fault_update(void)
{
    const char *text = "";

    for (int i = 0; i < MMB_CACHE; i++) {
        if (s_mmb.chunk[i].failed) {
            text = "NOT SAVED";
        }
    }
    if (text[0] == '\0' && s_mmb.read_error) {
        text = "READ ERROR";
    }
    if (strcmp(text, s_mmb.fault) != 0) {
        bbc_snprintf(s_mmb.fault, sizeof(s_mmb.fault), "%s", text);
        bbc_menu_set_mmb_fault(&s_menu, text);
        s_menu_dirty = 1;
    }
}

/* Failures are tried again every few seconds, but logged less often. */
static void mmb_log_failure(const char *what, const mmb_chunk *c)
{
    if (s_mmb.log_wait == 0u) {
        s_mmb.log_wait = MMB_LOG_FIELDS;
        log_notice(BBC_NOTICE_ERROR, "live: %s not %s at %u", s_mmb.path, what,
                 (unsigned)chunk_start(c->index));
    }
}

/* Core 0: take in the result of a finished job. */
static void mmb_job_finish(void)
{
    mmb_chunk *c = s_job.chunk;
    int ok = s_job.state == JOB_OK;

    if (s_job.kind == JOB_LOAD) {
        if (ok) {
            c->state = CH_READY;
            s_mmb.read_error = 0;
        } else {
            c->state = CH_EMPTY;
            s_mmb.load_failed = c->index;
            s_mmb.read_error = 1;
            mmb_log_failure("read", c);
        }
    } else {
        c->saving = 0;
        if (ok) {
            c->failed = 0;
            log_notice(BBC_NOTICE_DISC, "live: %s saved", s_mmb.path);
        } else {
            for (size_t i = 0; i < sizeof(c->dirty); i++) {
                c->dirty[i] |= s_job.dirty[i];
            }
            c->has_dirty = 1;
            c->failed = 1;
            c->quiet = WRITE_BACK_FIELDS;
            mmb_log_failure("saved", c);
        }
    }
    __atomic_store_n(&s_job.state, JOB_IDLE, __ATOMIC_RELAXED);
    mmb_fault_update();
}

static int mmb_job_active(void)
{
    int state = __atomic_load_n(&s_job.state, __ATOMIC_ACQUIRE);

    if (state == JOB_OK || state == JOB_FAILED) {
        mmb_job_finish();
        return 0;
    }
    return state != JOB_IDLE;
}

static void mmb_job_start(int kind, mmb_chunk *c)
{
    s_job.kind = kind;
    s_job.chunk = c;
    if (kind == JOB_SAVE) {
        memcpy(s_job.dirty, c->dirty, sizeof(c->dirty));
        memset(c->dirty, 0, sizeof(c->dirty));
        c->has_dirty = 0;
        c->saving = 1;
    }
    if (s_mmb_async) {
        __atomic_store_n(&s_job.state, JOB_REQUESTED, __ATOMIC_RELEASE);
        bbc_circle_wake_core(3u);
        return;
    }
    s_job.state = mmb_run_job() == 0 ? JOB_OK : JOB_FAILED;
    mmb_job_finish();
}

/* Make room for the slot: an empty chunk, or the oldest clean one. Returns
 * null when a save has been started to make one, or none can be made. */
static mmb_chunk *mmb_chunk_free(int *failed)
{
    mmb_chunk *victim = nullptr;
    mmb_chunk *dirty = nullptr;

    for (int i = 0; i < MMB_CACHE; i++) {
        mmb_chunk *c = &s_mmb.chunk[i];

        if (c->state == CH_EMPTY) {
            return c;
        }
        if (c->state != CH_READY || c->saving) {
            continue;
        }
        if (!c->has_dirty) {
            if (victim == nullptr || c->used < victim->used) {
                victim = c;
            }
        } else if (!c->failed && (dirty == nullptr || c->used < dirty->used)) {
            dirty = c;
        }
    }
    if (victim != nullptr) {
        return victim;
    }
    /* Everything left waits to be saved: save the oldest now. */
    if (dirty != nullptr) {
        mmb_job_start(JOB_SAVE, dirty);
    } else {
        *failed = 1;
    }
    return nullptr;
}

/* The cached copy of a header or slot, starting a read if need be. Returns
 * 0 with the chunk, SDCARD_BUSY while it is on its way, or -1. */
static int mmb_chunk_get(uint32_t index, mmb_chunk **out)
{
    uint64_t start = chunk_start(index);
    uint32_t cap = index == 0u ? MMB_HEADER : MMB_SLOT;
    int failed = 0;
    mmb_chunk *c = nullptr;

    for (;;) {
        (void)mmb_job_active();
        for (int i = 0; i < MMB_CACHE; i++) {
            mmb_chunk *k = &s_mmb.chunk[i];

            if (k->state != CH_EMPTY && k->index == index) {
                k->used = ++s_mmb.stamp;
                *out = k;
                return k->state == CH_READY ? 0 : SDCARD_BUSY;
            }
        }
        if (s_mmb.load_failed == index) {
            s_mmb.load_failed = MMB_NONE;
            return -1;
        }
        if (mmb_job_active()) {
            return SDCARD_BUSY;
        }
        c = mmb_chunk_free(&failed);
        if (c != nullptr || failed) {
            break;
        }
        if (s_mmb_async) {
            return SDCARD_BUSY;
        }
    }
    if (c == nullptr) {
        return -1;
    }
    if (c->data == nullptr) {
        c->data = (uint8_t *)malloc(MMB_SLOT);
        if (c->data == nullptr) {
            return -1;
        }
    }
    c->index = index;
    c->len = s_mmb.size - start < cap ? (uint32_t)(s_mmb.size - start) : cap;
    c->state = CH_LOADING;
    c->saving = 0;
    c->failed = 0;
    c->has_dirty = 0;
    c->quiet = 0;
    memset(c->dirty, 0, sizeof(c->dirty));
    c->used = ++s_mmb.stamp;
    mmb_job_start(JOB_LOAD, c);
    if (c->state == CH_READY) {
        *out = c;
        return 0;
    }
    if (c->state == CH_EMPTY) {
        s_mmb.load_failed = MMB_NONE;
        return -1;
    }
    *out = c;
    return SDCARD_BUSY;
}

/* Copy between buf and the file at offset, through the cache. Returns 0,
 * SDCARD_BUSY to be called again with the same arguments, or -1. */
static int mmb_transfer(uint64_t offset, uint8_t *buf, size_t len, int write)
{
    if (offset > s_mmb.size || len > s_mmb.size - offset) {
        return -1;
    }
    while (len != 0u) {
        uint32_t index = offset < MMB_HEADER
                             ? 0u
                             : 1u + (uint32_t)((offset - MMB_HEADER) / MMB_SLOT);
        mmb_chunk *c = nullptr;
        int rc = mmb_chunk_get(index, &c);
        uint32_t at;
        size_t n;

        if (rc != 0) {
            return rc;
        }
        at = (uint32_t)(offset - chunk_start(index));
        n = c->len - at < len ? c->len - at : len;
        if (write) {
            memcpy(c->data + at, buf, n);
            for (uint32_t b = at / MMB_BLOCK; b <= (at + n - 1u) / MMB_BLOCK;
                 b++) {
                c->dirty[b / 8u] |= (uint8_t)(1u << (b % 8u));
            }
            c->has_dirty = 1;
            c->quiet = WRITE_BACK_FIELDS;
        } else {
            memcpy(buf, c->data + at, n);
        }
        offset += n;
        buf += n;
        len -= n;
    }
    return 0;
}

static int mmb_read(void *context, uint64_t offset, uint8_t *buf, size_t len)
{
    (void)context;
    return mmb_transfer(offset, buf, len, 0);
}

static int mmb_write(void *context, uint64_t offset, const uint8_t *buf,
                     size_t len)
{
    (void)context;
    return mmb_transfer(offset, (uint8_t *)buf, len, 1);
}

/* Once a field: count down the quiet time and start the save of one slot
 * that is due. */
static void write_back_mmb(void)
{
    mmb_chunk *due = nullptr;

    if (s_mmb.file == nullptr) {
        return;
    }
    if (s_mmb.log_wait != 0u) {
        s_mmb.log_wait--;
    }
    for (int i = 0; i < MMB_CACHE; i++) {
        mmb_chunk *c = &s_mmb.chunk[i];

        if (c->state != CH_READY || !c->has_dirty) {
            continue;
        }
        if (c->quiet != 0u) {
            c->quiet--;
        }
        if (c->quiet == 0u && !c->saving && due == nullptr) {
            due = c;
        }
    }
    if (due != nullptr && !mmb_job_active()) {
        mmb_job_start(JOB_SAVE, due);
    } else {
        (void)mmb_job_active();
    }
}

/* Have every slot with unsaved writes saved by the next fields, as when the
 * menu opens or the machine resets. */
static void flush_mmb(void)
{
    for (int i = 0; i < MMB_CACHE; i++) {
        s_mmb.chunk[i].quiet = 0;
    }
}

/* Wait for the card to take the writes. 0 if the file on the card is up to
 * date. */
static int drain_mmb(void)
{
    uint64_t end = now_us() + MMB_DRAIN_US;
    int result = 0;

    for (int i = 0; i < MMB_CACHE; i++) {
        mmb_chunk *c = &s_mmb.chunk[i];

        while (mmb_job_active() && now_us() < end) {
            CScheduler::Get()->Yield();
        }
        if (mmb_job_active()) {
            return -1;
        }
        if (c->state == CH_READY && c->has_dirty) {
            mmb_job_start(JOB_SAVE, c);
            while (mmb_job_active() && now_us() < end) {
                CScheduler::Get()->Yield();
            }
            if (mmb_job_active() || c->has_dirty) {
                result = -1;
            }
        }
    }
    return result;
}

/* Close the file, unless its writes cannot be saved. */
static int close_mmb(void)
{
    if (s_mmb.file == nullptr) {
        return 0;
    }
    if (drain_mmb() != 0) {
        return -1;
    }
    for (int i = 0; i < MMB_CACHE; i++) {
        free(s_mmb.chunk[i].data);
    }
    bbc_circle_file_close(s_mmb.file);
    memset(&s_mmb, 0, sizeof(s_mmb));
    s_mmb.load_failed = MMB_NONE;
    bbc_menu_set_mmb_fault(&s_menu, "");
    s_menu_dirty = 1;
    return 0;
}

static void mmb_now(bbc_config_mmb_t *out)
{
    memset(out, 0, sizeof(*out));
    memcpy(out->path, s_mmb.path, sizeof(out->path));
    out->write_protect = s_mmb.write_protect;
}

/* The old card is closed, so the machine must not keep it. */
static void detach_mmb_machine(void)
{
    if (s_machine != nullptr) {
        acorn_machine_detach_mmb(s_machine);
    }
}

/* Put the configured card on the machine's user port, keeping the open file
 * and its cache when it is the same one. When the open card cannot be
 * closed, the machine gets that card and err says so; mmb_now then tells
 * what the card holds. */
static int attach_mmb(const bbc_config_mmb_t *cfg, char *err, size_t cap)
{
    mmc_backing_t backing;
    int result = 0;

    if (s_mmb.file == nullptr || strcmp(s_mmb.path, cfg->path) != 0 ||
        (!cfg->write_protect && !s_mmb.writable)) {
        uint64_t size = 0;
        bbc_circle_file_t *file;

        if (close_mmb() != 0) {
            bbc_snprintf(err, cap, "Cannot save %s, so it stays", s_mmb.path);
            result = -1;
        } else if (cfg->path[0] == '\0') {
            detach_mmb_machine();
            return 0;
        } else {
            file = bbc_circle_file_open(cfg->path, &size, !cfg->write_protect);
            if (file == nullptr) {
                bbc_snprintf(err, cap, "Cannot open %s", cfg->path);
                detach_mmb_machine();
                return -1;
            }
            if (size < MMC_VOLUME_MIN_SIZE || size > MMC_VOLUME_MAX_SIZE) {
                bbc_circle_file_close(file);
                bbc_snprintf(err, cap, "%s is the wrong size", cfg->path);
                detach_mmb_machine();
                return -1;
            }
            s_mmb.file = file;
            s_mmb.size = size;
            s_mmb.writable = !cfg->write_protect;
            s_mmb.load_failed = MMB_NONE;
            bbc_snprintf(s_mmb.path, sizeof(s_mmb.path), "%s", cfg->path);
        }
    }
    if (result == 0) {
        s_mmb.write_protect = cfg->write_protect;
    }
    if (s_machine == nullptr) {
        return result;
    }
    backing.ctx = &s_mmb;
    backing.read = mmb_read;
    backing.write = mmb_write;
    backing.size = s_mmb.size;
    if (acorn_machine_attach_mmb(s_machine, &backing, !s_mmb.write_protect) != 0) {
        bbc_snprintf(err, cap, acorn_machine_has_mouse(s_machine)
                                   ? "Cannot use %s as an MMC card: the AMX "
                                     "mouse is on the user port"
                                   : "Cannot use %s as an MMC card",
                     s_mmb.path);
        (void)close_mmb();
        return -1;
    }
    log_notice(BBC_NOTICE_DISC, "live: %s on the MMC card, %u KB%s", s_mmb.path,
             (unsigned)(s_mmb.size / 1024u),
             s_mmb.write_protect ? ", write protected" : "");
    return result;
}

/* Fill the card slot from the configuration, which then says what it
 * holds. Returns 0, or -1 with the problem in err. */
static int load_mmb(bbc_config_t *config, char *err, size_t cap)
{
    int result = attach_mmb(&config->mmb, err, cap);

    if (result != 0) {
        log_notice(BBC_NOTICE_ERROR, "live: %s", err);
        media_problem(BBC_PROB_MMB_FAIL, config->mmb.path, err);
    }
    mmb_now(&config->mmb);
    return result;
}

/* A WAV recording plays from its file on the card, read as the tape runs, so
 * the file stays open while it is in the deck. */

static int tape_wav_read(void *ctx, uint64_t offset, void *buf, size_t len)
{
    return bbc_circle_file_read(static_cast<bbc_circle_file_t *>(ctx), offset,
                                buf, len);
}

/* Open a WAV from the card as a tape source, or return nullptr with the
 * reason in why. The file handle goes to *file. */
static tape_src_t *open_wav_tape(const char *path, bbc_circle_file_t **file,
                                 char *why, size_t why_cap)
{
    uint64_t size = 0;
    tape_src_t *src;

    *file = bbc_circle_file_open(path, &size, 0);
    if (*file == nullptr) {
        bbc_snprintf(why, why_cap, "Cannot read");
        return nullptr;
    }
    src = tape_src_open_stream(tape_wav_read, *file, size, why, why_cap);
    if (src == nullptr) {
        bbc_circle_file_close(*file);
        *file = nullptr;
    }
    return src;
}

/* Put the cassette image in the tape deck, wound to its start, or take the
 * tape out if the path is empty. Returns 0, or -1 with the problem in err. */
/* Put tape file data into the machine. */
static int tape_apply(const uint8_t *file, size_t size, const char *path, char *err,
                      size_t cap)
{
    char why[48] = "Cannot use the tape";

    if (acorn_machine_load_tape(s_machine, file, size, why, sizeof(why)) != 0) {
        bbc_snprintf(err, cap, "%s: %s", why, path);
        return -1;
    }
    if (s_tape_wav != nullptr) {
        bbc_circle_file_close(s_tape_wav);
        s_tape_wav = nullptr;
    }
    for (unsigned i = 0, id; acorn_machine_tape_note(s_machine, i, &id); i++) {
        log_notice(BBC_NOTICE_DISC, "live: tape chunk &%04X skipped", id);
    }
    return 0;
}

static int load_tape(const char *path, char *err, size_t cap)
{
    static const uint8_t empty[1] = {0};
    uint8_t *file = nullptr;
    size_t size = 0;
    char why[48] = "Cannot use the tape";
    int result;

    if (s_machine == nullptr) {
        return 0;
    }
    if (is_wav_path(path)) {
        bbc_circle_file_t *wav = nullptr;
        tape_src_t *src = open_wav_tape(path, &wav, why, sizeof(why));

        if (src == nullptr) {
            bbc_snprintf(err, cap, "%s: %s", why, path);
            return -1;
        }
        acorn_machine_load_tape_src(s_machine, src);
        if (s_tape_wav != nullptr) {
            bbc_circle_file_close(s_tape_wav);
        }
        s_tape_wav = wav;
        return 0;
    }
    if (path[0] != '\0') {
        file = bbc_circle_read_file(path, &size);
        if (file == nullptr) {
            bbc_snprintf(err, cap, "Cannot read %s", path);
            return -1;
        }
    }
    result = tape_apply(file != nullptr ? file : empty, size, path, err, cap);
    free(file);
    return result;
}

/* load_tape for the start and for apply, which also list a failure. */
static int load_tape_noted(const char *path, char *err, size_t cap)
{
    int result = load_tape(path, err, cap);

    if (result != 0) {
        media_problem(BBC_PROB_TAPE_FAIL, path, err);
    }
    return result;
}

/* ---- Building the machine ---- */

static char s_build_note[BBC_MENU_COLS + 1];

/* A ROM file. A card laid out the other way still works: a name in the ROM
 * folder is looked for at the root, and a bare name in the ROM folder. */
static uint8_t *rom_read_file(const char *path, size_t *size)
{
    const char *folder = s_config.rom_folder[0] != '\0' ? s_config.rom_folder
                                                        : BBC_CONFIG_ROM_FOLDER;
    size_t n = strlen(folder);
    char other[BBC_CONFIG_PATH_MAX];
    uint8_t *file = bbc_circle_read_file(path, size);

    if (file != nullptr) {
        return file;
    }
    if (strncmp(path, folder, n) == 0 && path[n] == '/') {
        bbc_snprintf(other, sizeof(other), "%s", path + n + 1);
    } else if (strchr(path, '/') == nullptr) {
        bbc_snprintf(other, sizeof(other), "%s/%s", folder, path);
    } else {
        return nullptr;
    }
    file = bbc_circle_read_file(other, size);
    if (file != nullptr) {
        log_notice(BBC_NOTICE_CARD, "rom: %s found as %s", path, other);
    }
    return file;
}

static uint8_t *card_read(void *context, const char *path, size_t *size)
{
    (void)context;
    return rom_read_file(path, size);
}

/* An ADFS hard disc image stays on the card and is read and written a sector
 * at a time. With the secondary cores running, core 3 does the card access
 * and the adapter answers busy until the sector is there, so a slow card never
 * holds up a field. Without them the access runs in the call. Each write is
 * pushed out before the next command. */
struct hd_image {
    bbc_circle_file_t *file;
    int writable;
    int worker; /* handle, or -1 for synchronous access */
    int state;  /* HD_IDLE, then handed between the cores */
    int write;
    uint64_t offset;
    uint8_t data[BUS_SCSI_SECTOR];
};

enum { HD_IDLE, HD_REQUESTED, HD_DONE, HD_FAILED };

static int hd_sync_read(hd_image *img, uint64_t offset, uint8_t *buf)
{
    return bbc_circle_file_read(img->file, offset, buf, BUS_SCSI_SECTOR);
}

static int hd_sync_write(hd_image *img, uint64_t offset, const uint8_t *buf)
{
    if (!img->writable ||
        bbc_circle_file_write(img->file, offset, buf, BUS_SCSI_SECTOR) != 0) {
        return -1;
    }
    return bbc_circle_file_sync(img->file);
}

/* Core 3. */
static int hd_worker(void *ctx)
{
    hd_image *img = static_cast<hd_image *>(ctx);
    int ok;

    if (__atomic_load_n(&img->state, __ATOMIC_ACQUIRE) != HD_REQUESTED) {
        return 0;
    }
    ok = (img->write ? hd_sync_write(img, img->offset, img->data)
                     : hd_sync_read(img, img->offset, img->data)) == 0;
    __atomic_store_n(&img->state, ok ? HD_DONE : HD_FAILED, __ATOMIC_RELEASE);
    return 1;
}

/* The adapter repeats a call that answered busy until it gets another answer.
 * Core 0 owns the image while the state is idle or finished. */
static int hd_transfer(hd_image *img, int write, uint64_t offset,
                       const uint8_t *in, uint8_t *out)
{
    switch (__atomic_load_n(&img->state, __ATOMIC_ACQUIRE)) {
    case HD_IDLE:
        img->write = write;
        img->offset = offset;
        if (write) {
            memcpy(img->data, in, BUS_SCSI_SECTOR);
        }
        __atomic_store_n(&img->state, HD_REQUESTED, __ATOMIC_RELEASE);
        bbc_circle_wake_core(3u);
        return BUS_SCSI_BUSY;
    case HD_DONE:
    case HD_FAILED: {
        int ok = img->state == HD_DONE && img->write == write &&
                 img->offset == offset;

        if (ok && !write) {
            memcpy(out, img->data, BUS_SCSI_SECTOR);
        }
        __atomic_store_n(&img->state, HD_IDLE, __ATOMIC_RELAXED);
        return ok ? 0 : -1;
    }
    default:
        return BUS_SCSI_BUSY;
    }
}

static int hd_read(void *ctx, uint64_t offset, uint8_t *buf, size_t len)
{
    hd_image *img = static_cast<hd_image *>(ctx);

    if (len != BUS_SCSI_SECTOR) {
        return -1;
    }
    return img->worker < 0 ? hd_sync_read(img, offset, buf)
                           : hd_transfer(img, 0, offset, nullptr, buf);
}

static int hd_write(void *ctx, uint64_t offset, const uint8_t *buf, size_t len)
{
    hd_image *img = static_cast<hd_image *>(ctx);

    if (len != BUS_SCSI_SECTOR) {
        return -1;
    }
    return img->worker < 0 ? hd_sync_write(img, offset, buf)
                           : hd_transfer(img, 1, offset, buf, nullptr);
}

static void hd_close(void *ctx)
{
    hd_image *img = static_cast<hd_image *>(ctx);

    if (img->worker >= 0 && bbc_circle_remove_worker(img->worker) != 0) {
        return; /* core 3 may still be inside: keep the image */
    }
    bbc_circle_file_close(img->file);
    delete img;
}

static int card_open_image(void *context, const char *path, int writable,
                           bus_scsi_backing_t *out)
{
    uint64_t size = 0;
    bbc_circle_file_t *file;
    hd_image *img;

    (void)context;
    file = bbc_circle_file_open(path, &size, writable);
    if (file == nullptr && writable) {
        writable = 0;
        file = bbc_circle_file_open(path, &size, 0);
    }
    if (file == nullptr) {
        return -1;
    }
    img = new hd_image{};
    img->file = file;
    img->writable = writable;
    img->worker = bbc_circle_workers_available()
                      ? bbc_circle_add_worker_on(3, hd_worker, img)
                      : -1;
    out->ctx = img;
    out->read = hd_read;
    out->write = writable ? hd_write : nullptr;
    out->close = hd_close;
    out->size = size;
    return 0;
}

static void card_note(void *context, const char *text)
{
    (void)context;
    log_notice(BBC_NOTICE_CARD, "live: %s", text);
    bbc_snprintf(s_build_note, sizeof(s_build_note), "%s", text);
}

static void card_report(void *context, bbc_prob_code_t code, const char *file,
                        const char *detail)
{
    (void)context;
    (void)bbc_problems_add(code, file, 0, detail);
}

/* The board and the display options in force, which add-ons are fitted
 * around. */
static bbc_host_t s_host;
static bbc_picture_t s_picture = BBC_PICTURE_4_3;
static bbc_display_t s_display_type = BBC_DISPLAY_GENERIC;
/* Size of the last frame drawn and of the screen, so `machine info` can say
 * whether the current picture has room for scanlines. */
static struct {
    unsigned src_w, src_h, repeat, out_w, out_h;
} s_scan_in;

static int scan_drawn_now(void)
{
    bbc_scale_plan_t plan;

    if (s_scan_in.src_w == 0u) {
        return 1;
    }
    bbc_scale_plan(s_picture, s_scan_in.src_w, s_scan_in.src_h,
                   s_scan_in.repeat, s_scan_in.out_w, s_scan_in.out_h,
                   MAX_LINE_PIXELS, &plan);
    return bbc_scale_scan_drawn(&plan, s_scan_in.src_h);
}
static bbc_statusbar_mode_t s_bar = BBC_STATUSBAR_OFF;
static bbc_cost_latch_t s_latch = {-1, -1, -1, -1};

/* A parasite in own mode runs from a worker on core 1 while its machine is
 * the live one. */
static int s_tube_handle = -1;
static tube_t *s_tube_run;

static int tube_worker(void *ctx)
{
    return tube_worker_step((tube_t *)ctx);
}

static void tube_wake(void *)
{
    bbc_circle_wake_core(1u);
}

/* Returns -1 when core 1 may still be inside the parasite: the machine must
 * then be left in memory. */
static int tube_detach(void)
{
    int rc;

    if (s_tube_run == nullptr) {
        return 0;
    }
    tube_own_detach(s_tube_run);
    rc = bbc_circle_remove_worker(s_tube_handle);
    s_tube_run = nullptr;
    s_tube_handle = -1;
    return rc;
}

static void tube_attach(acorn_machine_t *machine)
{
    tube_t *tube = machine != nullptr ? acorn_machine_tube(machine) : nullptr;

    if (tube == nullptr || tube->mode != TUBE_RUN_OWN) {
        return;
    }
    tube_own_attach(tube, tube_wake, nullptr, now_us);
    s_tube_handle = bbc_circle_add_worker_on(1, tube_worker, tube);
    if (s_tube_handle < 0) {
        tube_own_detach(tube);
        tube_use_same_core(tube);
        log_notice(BBC_NOTICE_MACHINE, "live: no core free for the Tube, running it on core 0");
        return;
    }
    s_tube_run = tube;
    log_notice(BBC_NOTICE_MACHINE, "live: Tube %s on core 1", tube->def->title);
}

/* The 1 MHz bus synths render on core 2, a chunk behind the machine. */
static int s_audio_handle = -1;
static bus1m_t *s_audio_bus;

static int audio_worker(void *ctx)
{
    return bus1m_audio_step((bus1m_t *)ctx);
}

static void audio_wake(void *)
{
    bbc_circle_wake_core(2u);
}

/* Returns -1 when core 2 may still be inside the synths, as for the Tube. */
static int audio_detach(void)
{
    int rc;

    if (s_audio_bus == nullptr) {
        return 0;
    }
    rc = bbc_circle_remove_worker(s_audio_handle);
    if (rc == 0) {
        bus1m_audio_sync(s_audio_bus);
    }
    s_audio_bus = nullptr;
    s_audio_handle = -1;
    return rc;
}

static void audio_attach(acorn_machine_t *machine)
{
    bus1m_t *bus = machine != nullptr ? acorn_machine_bus(machine) : nullptr;

    if (bus == nullptr || !bus1m_has_audio(bus) || !bbc_circle_workers_available()) {
        return;
    }
    bus1m_audio_async(bus, audio_wake, nullptr);
    s_audio_handle = bbc_circle_add_worker_on(2, audio_worker, bus);
    if (s_audio_handle < 0) {
        bus1m_audio_sync(bus);
        return;
    }
    s_audio_bus = bus;
    log_notice(BBC_NOTICE_MACHINE, "live: synths on core 2");
}

/* A new machine from the configuration, or nullptr with the reason in
 * s_build_note. */
static acorn_machine_t *build_machine(const bbc_config_t *config)
{
    bbc_host_t board = s_host;
    bbc_config_io_t io = {nullptr, card_read, card_note, &board,
                          bbc_cost_options_k(s_picture, s_display_type, s_bar),
                          bbc_circle_workers_available(), card_open_image,
                          card_report, s_picture != BBC_PICTURE_4_3};
    acorn_machine_t *machine =
        acorn_machine_create(bbc_config_model_kind(config->machine));

    if (config->host != BBC_HOST_UNKNOWN) {
        bbc_host_make(&board, config->host, 0);
    }
    s_build_note[0] = '\0';
    bbc_problems_clear_source(BBC_PROB_SRC_BUILD);
    if (machine == nullptr) {
        bbc_snprintf(s_build_note, sizeof(s_build_note),
                     "No memory for the machine");
        (void)bbc_problems_add(BBC_PROB_MACHINE_NO_MEMORY, nullptr, 0, nullptr);
        return nullptr;
    }
    if (bbc_config_build_acorn(config, machine, &io) != 0) {
        acorn_machine_destroy(machine);
        return nullptr;
    }
    /* Until the network or the control port has set the board clock, keep the
     * default date. */
    const uint64_t local = bbc_ntp_machine_time();

    if (local != 0) {
        (void)acorn_machine_rtc_set_unix(machine, local);
    }
    return machine;
}

/* The configuration file, else the defaults with any DRIVEn images in the
 * root. Returns 1 if the file was there. */
static void config_bad(void *context, unsigned line, bbc_prob_code_t why,
                       const char *text)
{
    (void)context;
    (void)bbc_problems_add(why, BBC_CONFIG_FILE, line, text);
}

static int read_config(bbc_config_t *config)
{
    size_t size = 0;
    char *text = (char *)bbc_circle_read_file(BBC_CONFIG_FILE, &size);

    bbc_config_defaults(config);
    bbc_problems_clear_source(BBC_PROB_SRC_CONFIG);
    bbc_problems_clear_source(BBC_PROB_SRC_CARD);
    if (!bbc_circle_sd_mount()) {
        bbc_circle_problem(BBC_PROB_CARD_NOT_MOUNTED, nullptr);
    } else {
        size_t crash_size = 0;
        char *crash = (char *)bbc_circle_read_file(CRASHREC_FILE, &crash_size);

        if (crash != nullptr) {
            char cause[BBC_PROB_DETAIL_MAX];

            (void)crashrec_get(crash, "cause", cause, sizeof(cause));
            bbc_circle_problem(BBC_PROB_CRASH_RECORD, cause);
            free(crash);
        }
    }
    if (text != nullptr) {
        int bad = bbc_config_parse_ex(config, text, size, config_bad, nullptr);

        free(text);
        if (bbc_config_scrub_protected(config, ctl_path_protected) != 0) {
            (void)bbc_problems_add(BBC_PROB_INI_VALUE_BAD, BBC_CONFIG_FILE, 0,
                                   "protected path");
            bad++;
        }
        log_notice(BBC_NOTICE_CARD, "live: %s read%s", BBC_CONFIG_FILE,
                 bad != 0 ? " with lines not understood" : "");
        return 1;
    }
    for (int drive = 0; drive < BBC_CONFIG_DRIVES; drive++) {
        for (int sides = 0; sides < 2; sides++) {
            uint8_t *file = bbc_circle_read_file(k_legacy_discs[drive][sides],
                                                 &size);

            if (file != nullptr) {
                free(file);
                bbc_snprintf(config->drive[drive].path, BBC_CONFIG_PATH_MAX,
                             "%s", k_legacy_discs[drive][sides]);
                break;
            }
        }
    }
    return 0;
}

/* Every start-up problem, one log line each. */
static void log_problems(void)
{
    for (size_t i = 0;; i++) {
        const bbc_problem_t *p = bbc_problems_get(i);
        char text[BBC_PROB_FILE_MAX + BBC_PROB_DETAIL_MAX + 160];

        if (p == nullptr) {
            break;
        }
        bbc_problem_summary(p, text, sizeof(text));
        log_notice(BBC_NOTICE_CARD, "live: %s: %s",
                   p->level == BBC_PROB_ERROR ? "error" : "warning", text);
    }
}

/* ---- Menu ---- */

static void dir_entry(void *context, const char *name, int is_dir,
                      uint32_t size)
{
    void **pair = (void **)context;

    ((bbc_menu_add_fn)pair[0])(pair[1], name, is_dir, size);
}

static int card_list(void *context, const char *folder, bbc_menu_add_fn add,
                     void *list)
{
    void *pair[2] = {(void *)add, list};

    (void)context;
    return bbc_circle_list_dir(folder, dir_entry, pair) < 0 ? -1 : 0;
}

/* The first bytes of a file, for telling ROM images apart. */
static int card_read(void *context, const char *path, uint8_t *buf,
                     size_t cap, size_t *len)
{
    size_t size = 0;
    uint8_t *file = rom_read_file(path, &size);

    (void)context;
    if (file == nullptr) {
        return -1;
    }
    *len = size < cap ? size : cap;
    memcpy(buf, file, *len);
    free(file);
    return 0;
}

/* Draw the menu now, ahead of the field loop's own redraw. */
static void present_menu_now(void);

/* Slow menu work calls this with a line saying what it is doing: it is shown
 * in a box and the scheduler runs, so a viewer is served meanwhile. */
static void busy_note(void *context, const char *text)
{
    static int shown;

    (void)context;
    if (text == nullptr) {
        /* Clear only the note this function put up. */
        if (shown) {
            bbc_menu_set_status(&s_menu, "");
        }
        shown = 0;
        return;
    }
    bbc_menu_set_status(&s_menu, text);
    shown = 1;
    present_menu_now();
    CScheduler::Get()->Yield();
}

/* Keys down as the menu or overlay closes are not pressed on the machine
 * and their releases are not seen by it. */
static void hold_closing_keys(void)
{
    bbc_keyhold_arm_usb(&s_hold, s_last_report.keys);
    bbc_keyhold_arm_keysym(&s_hold, s_remote_keysym);
    s_usb_keys.modifiers = s_last_report.modifiers;
    memset(s_usb_keys.keys, 0, sizeof(s_usb_keys.keys));
}

/* Drop the keys that arrived while the menu was busy, so a held or
 * repeated key does not act on what it never saw. Keys still held are
 * not new presses afterwards. */
static void discard_input(void)
{
    uint32_t keysym;
    int down;

    if (s_report_head != s_report_tail) {
        s_last_report = s_reports[(s_report_tail + REPORT_RING - 1u) %
                                  REPORT_RING];
        s_report_head = s_report_tail;
    }
    s_repeat_usage = 0;
    while (bbc_remote_take_key(&keysym, &down)) {
    }
}

static void menu_status(const char *text)
{
    bbc_menu_set_status(&s_menu, text);
    log_notice(BBC_NOTICE_MENU, "menu: %s", text);
}

/* Circle's log and the notices, with the network state, to ACORN.LOG. The
 * write runs on core 3, so a save does not make a field late. */
static void save_log(void)
{
    static char text[BBC_CIRCLE_LOG_MAX];
    char state[96];
    size_t len;

    bbc_remote_describe(state, sizeof(state));
    len = bbc_circle_log_snapshot(text, sizeof(text), state);
    if (len != 0) {
        (void)card_queue_put(&s_cq, "ACORN.LOG", text, len, 0, nullptr, nullptr);
    }
}

/* Restart the board for the control port: every pending write and the log
 * reach the card first. */
static void restart_board(void)
{
    for (int drive = 0; drive < BBC_CONFIG_DRIVES; drive++) {
        (void)flush_disc(drive);
    }
    (void)flush_mmb();
    (void)flush_nvram();
    bbc_circle_log_note("control: restarting the board");
    save_log();
    if (card_queue_drain(&s_cq, CARD_DRAIN_US) != 0) {
        log_notice(BBC_NOTICE_MACHINE, "restart: card writes did not finish");
    }
    bbc_circle_serial_queue(0);
    reboot();
}

static void board_line(char *text, size_t cap);

static void open_menu(void)
{
    static const unsigned char none[6] = {0, 0, 0, 0, 0, 0};

    /* Let go of every key the machine sees held. */
    bbc_keymap_usb_report(&s_usb_keys, 0, none, machine_key, nullptr);
    bbc_keysym_release_all(&s_remote_keys, machine_key, nullptr);
    bbc_break_clear(&s_chord);
    bbc_menu_open(&s_menu, &s_config);
    {
        char text[BBC_MENU_COLS + 1];

        board_line(text, sizeof(text));
        bbc_menu_set_board_info(&s_menu, text);
    }
    tape_note_update();
    if (s_machine == nullptr) {
        bbc_menu_set_status(&s_menu, s_build_note);
    }
    s_overlay_open = 0;
    s_menu_open = 1;
    s_menu_dirty = 1;
    s_repeat_usage = 0;
    flush_mmb();
    save_log();
    log_notice(BBC_NOTICE_MENU, "menu: open");
}

static void close_menu(void)
{
    if (s_machine == nullptr) {
        menu_status("No machine: choose a system ROM, then apply");
        return;
    }
    bbc_break_clear(&s_chord);
    hold_closing_keys();
    s_menu_open = 0;
    s_menu_closed = 1;
    log_notice(BBC_NOTICE_MENU, "menu: close");
}

/* F11 and Alt+M close the menu, or ask what to do with changes that wait
 * for a reset. */
static void close_menu_request(void)
{
    if (bbc_menu_close_request(&s_menu) == BBC_MENU_RESUME) {
        close_menu();
    } else {
        s_menu_dirty = 1;
    }
}

/* ---- Machine control for the control port ---- */

static int media_reset(void *, ctl_reset_t kind)
{
    int err;

    if (s_menu_open) {
        return CTL_E_BUSY;
    }
    if (s_machine == nullptr) {
        return CTL_E_NO_MACHINE;
    }
    (void)flush_nvram();
    err = bbc_control_reset(kind);
    flush_mmb();
    log_notice(BBC_NOTICE_INPUT, "live: control reset");
    return err;
}

/* Mount what cfg says and show it in the menu, as a change in the drives
 * page does. */
static int media_load_disc(int drive, const bbc_config_drive_t *cfg, char *why,
                           size_t cap)
{
    int result;

    if (s_menu_open) {
        bbc_snprintf(why, cap, "menu is open");
        return CTL_E_BUSY;
    }
    if (s_machine == nullptr) {
        return CTL_E_NO_MACHINE;
    }
    if (drive < 0 || drive >= BBC_CONFIG_DRIVES) {
        bbc_snprintf(why, cap, "no drive %d", drive);
        return CTL_E_ARG;
    }
    result = load_disc(drive, cfg, why, cap);
    if (cfg->path[0] != '\0') {
        bbc_problems_clear_file(cfg->path);
    }
    if (result != 0) {
        media_problem(BBC_PROB_DISC_FAIL, cfg->path, why);
        log_notice(BBC_NOTICE_ERROR, "live: %s", why);
    }
    drive_now(drive, &s_config.drive[drive]);
    bbc_menu_set_drive(&s_menu, drive, &s_config.drive[drive]);
    if (result == 0) {
        return 0;
    }
    if (strstr(why, "Already") != nullptr) {
        return CTL_E_BUSY;
    }
    if (strstr(why, "ADFS") != nullptr) {
        return CTL_E_UNSUPPORTED;
    }
    return strstr(why, "Not a disc") != nullptr ? CTL_E_ARG : CTL_E_CARD;
}

static int media_disc_insert(void *, int drive, const char *path, int protect,
                             char *why, size_t cap)
{
    bbc_config_drive_t cfg;

    memset(&cfg, 0, sizeof(cfg));
    bbc_snprintf(cfg.path, sizeof(cfg.path), "%s", path);
    cfg.write_protect = protect;
    return media_load_disc(drive, &cfg, why, cap);
}

static int media_disc_eject(void *, int drive, char *why, size_t cap)
{
    bbc_config_drive_t cfg;

    memset(&cfg, 0, sizeof(cfg));
    return media_load_disc(drive, &cfg, why, cap);
}

static int media_disc_protect(void *, int drive, int on, char *why, size_t cap)
{
    bbc_config_drive_t cfg;

    if (drive < 0 || drive >= BBC_CONFIG_DRIVES ||
        s_discs[drive].data == nullptr) {
        bbc_snprintf(why, cap, "drive %d is empty", drive);
        return drive < 0 || drive >= BBC_CONFIG_DRIVES ? CTL_E_ARG
                                                       : CTL_E_NOT_FOUND;
    }
    drive_now(drive, &cfg);
    cfg.write_protect = on;
    return media_load_disc(drive, &cfg, why, cap);
}

static int media_tape(void *, ctl_tape_t what, const char *path, char *why,
                      size_t cap)
{
    char saved[BBC_CONFIG_PATH_MAX];

    if (s_menu_open) {
        bbc_snprintf(why, cap, "menu is open");
        return CTL_E_BUSY;
    }
    if (s_machine == nullptr) {
        return CTL_E_NO_MACHINE;
    }
    memcpy(saved, s_config.tape, sizeof(saved));
    if (what == CTL_TAPE_INSERT) {
        bbc_snprintf(s_config.tape, sizeof(s_config.tape), "%s", path);
    } else if (what == CTL_TAPE_EJECT) {
        s_config.tape[0] = '\0';
    }
    if (load_tape(s_config.tape, why, cap) != 0) {
        char ignored[BBC_MENU_COLS + 1];

        media_problem(BBC_PROB_TAPE_FAIL, what == CTL_TAPE_INSERT ? path : saved, why);
        log_notice(BBC_NOTICE_ERROR, "live: %s", why);
        memcpy(s_config.tape, saved, sizeof(saved));
        (void)load_tape(s_config.tape, ignored, sizeof(ignored));
        return strstr(why, "Cannot read") != nullptr ? CTL_E_NOT_FOUND
                                                     : CTL_E_ARG;
    }
    if (s_config.tape[0] != '\0') {
        bbc_problems_clear_file(s_config.tape);
    }
    bbc_menu_set_tape(&s_menu, s_config.tape);
    log_notice(BBC_NOTICE_DISC, "live: control tape %s %s",
               what == CTL_TAPE_INSERT   ? "inserted"
               : what == CTL_TAPE_EJECT ? "ejected"
                                        : "rewound",
               s_config.tape);
    return 0;
}

static unsigned s_display_w; /* the frame buffer, 0 when headless */
static unsigned s_display_h;
static unsigned s_refresh_x10; /* fields per second over the last window, x10 */

static int media_health(void *, ctl_describe_emit_t emit, void *ctx)
{
    char text[BBC_HISTORY_SLOTS * 6];
    char idle[40];
    char wakes[64];
    size_t ni = 0;
    size_t nw = 0;

    for (unsigned c = 0; c < 4u; c++) {
        ni += (size_t)bbc_snprintf(idle + ni, sizeof(idle) - ni, c != 0 ? ",%u" : "%u",
                                   s_history.core_idle[c]);
        nw += (size_t)bbc_snprintf(wakes + nw, sizeof(wakes) - nw, c != 0 ? ",%u" : "%u",
                                   s_history.core_wakes[c]);
    }
    char display[24];
    char refresh[16];

    if (s_display_w != 0u) {
        bbc_snprintf(display, sizeof(display), "%ux%u", s_display_w, s_display_h);
    } else {
        bbc_snprintf(display, sizeof(display), "none");
    }
    bbc_snprintf(refresh, sizeof(refresh), "%u.%u", s_refresh_x10 / 10u, s_refresh_x10 % 10u);
    emit(ctx, "display", display);
    emit(ctx, "field_hz", refresh);
    emit(ctx, "core_idle", idle);
    emit(ctx, "core_wakes", wakes);
    bbc_history_format(&s_history.temp, text, sizeof(text));
    emit(ctx, "temp_history", text);
    bbc_history_format(&s_history.clock, text, sizeof(text));
    emit(ctx, "clock_history", text);
    bbc_history_format(&s_history.idle, text, sizeof(text));
    emit(ctx, "idle_history", text);
    return 0;
}

static const char *picture_text(bbc_picture_t picture)
{
    return picture == BBC_PICTURE_STRETCH ? "stretch"
           : picture == BBC_PICTURE_WHOLE ? "whole"
                                          : "4:3";
}

static const char *statusbar_text(bbc_statusbar_mode_t bar)
{
    return bar == BBC_STATUSBAR_ON         ? "on"
           : bar == BBC_STATUSBAR_ACTIVITY ? "activity"
                                           : "off";
}

static void case_describe(ctl_describe_emit_t emit, void *ctx);
static int case_input(void *, unsigned input, int down, unsigned ms);

static int media_describe(void *, ctl_describe_emit_t emit, void *ctx)
{
    char key[16];
    char value[16];

    if (s_machine == nullptr) {
        return CTL_E_NO_MACHINE;
    }
    emit(ctx, "board", bbc_host_key(s_host.family));
    emit(ctx, "clock_source", bbc_clock_source_name(bbc_clock_source(bbc_ntp_clock())));
    emit(ctx, "machine", bbc_config_model_id(s_config.machine));
    bbc_snprintf(value, sizeof(value), "%d",
                 bbc_config_ram_kb(&s_config.model[s_config.machine],
                                   s_config.machine));
    emit(ctx, "ram_kb", value);
    bbc_snprintf(value, sizeof(value), "%d", BBC_CONFIG_DRIVES);
    emit(ctx, "drives", value);
    for (int i = 0; i < BBC_CONFIG_DRIVES; i++) {
        bbc_snprintf(key, sizeof(key), "disc%d", i);
        emit(ctx, key, s_discs[i].path);
        bbc_snprintf(key, sizeof(key), "protect%d", i);
        emit(ctx, key, s_discs[i].data != nullptr && s_discs[i].write_protect
                           ? "1" : "0");
    }
    {
        unsigned mhz;
        unsigned celsius;

        bbc_circle_cpu_status(&mhz, &celsius);
        bbc_snprintf(value, sizeof(value), "%u", mhz);
        emit(ctx, "clock_mhz", value);
        bbc_snprintf(value, sizeof(value), "%u", celsius);
        emit(ctx, "temp_c", value);
        emit(ctx, "throttled",
             bbc_thermal_is_throttled(mhz, s_board.arm_max_mhz) ? "1" : "0");
        emit(ctx, "fan", !s_fan_driven ? "none" : s_fan.on ? "on" : "off");
    }
    case_describe(emit, ctx);
    emit(ctx, "tape", s_config.tape);
    emit(ctx, "autoboot",
         bbc_config_autoboot(&s_config, s_config.machine) ? "on" : "off");
    emit(ctx, "menu", s_menu_open ? "open" : "closed");
    /* What is in force; the setting asked for too when the board holds less. */
    emit(ctx, "picture", picture_text(s_picture));
    if (s_config.picture != s_picture) {
        emit(ctx, "picture_wanted", picture_text(s_config.picture));
    }
    emit(ctx, "overclock", bbc_overclock_name(s_overclock));
    {
        bbc_overclock_t wanted = s_config.model[s_config.machine].overclock;

        if (wanted != s_overclock) {
            emit(ctx, "overclock_wanted", bbc_overclock_name(wanted));
        }
    }
    emit(ctx, "fastfwd", bbc_fastfwd_name(bbc_live_fastfwd_mode()));
    emit(ctx, "display_type", bbc_display_info(s_display_type)->ini);
    if (s_config.display != s_display_type) {
        emit(ctx, "display_type_wanted",
             bbc_display_info(s_config.display)->ini);
    }
    if (bbc_display_info(s_display_type)->level != BBC_SCANLINES_OFF &&
        !scan_drawn_now()) {
        emit(ctx, "scanlines_size", "none");
    }
    emit(ctx, "statusbar", statusbar_text(s_bar));
    if (s_config.statusbar != s_bar) {
        emit(ctx, "statusbar_wanted", statusbar_text(s_config.statusbar));
    }
    {
        const bbc_config_model_t *m = &s_config.model[s_config.machine];
        char slots[BBC_MACHINE_SLOT_COUNT + 1];

        bbc_snprintf(value, sizeof(value), "%X", m->expansions);
        emit(ctx, "expansions", value);
        bbc_snprintf(value, sizeof(value), "%d", m->board);
        emit(ctx, "turbo", value);
        for (int i = 0; i < BBC_MACHINE_SLOT_COUNT; i++) {
            slots[i] = m->slot[i].kind == BBC_SLOT_ROM   ? 'R'
                       : m->slot[i].kind == BBC_SLOT_RAM ? 'W'
                                                         : '-';
        }
        slots[BBC_MACHINE_SLOT_COUNT] = '\0';
        emit(ctx, "slots", slots);
    }
    return 0;
}

/* Screen capture. Copies are taken between fields, so the picture never
 * changes under the client. The frame form copies the last emulated frame;
 * the display form copies the live framebuffer, so its rows cannot mix
 * fields either. A burst holds one copy per slot. */
struct shot_t {
    bbc_frame_t *frame;
    uint8_t *pixels; /* display copy, rows of pitch bytes */
    unsigned width, height, pitch, depth;
};

static shot_t s_shots[CTL_SCREEN_SLOTS];
static CBcmFrameBuffer *s_shot_fb;
static bbc_display s_display;

/* Pacing by the display's vertical sync. s_vsync is set when the display
 * gives syncs at a plausible rate; the live loop then runs one field per
 * sync, or repeats the last. */
static bbc_pace_t s_pace;
static int s_vsync;
static unsigned long s_shown_twice;
static unsigned long s_dropped;
static int s_vsync_skipped; /* the last field was dropped, not shown */

static int shot_begin(void *, ctl_screen_t which, unsigned slot,
                      unsigned *width, unsigned *height)
{
    shot_t *shot = &s_shots[slot];

    if (slot >= CTL_SCREEN_SLOTS || shot->frame != nullptr ||
        shot->pixels != nullptr) {
        return CTL_E_BUSY;
    }
    if (which == CTL_SCREEN_DISPLAY) {
        if (s_shot_fb == nullptr || (s_shot_fb->GetDepth() != 16u &&
                                     s_shot_fb->GetDepth() != 32u)) {
            return CTL_E_UNSUPPORTED;
        }
        shot->width = s_shot_fb->GetWidth();
        shot->height = s_shot_fb->GetHeight();
        shot->pitch = s_shot_fb->GetPitch();
        shot->depth = s_shot_fb->GetDepth();
        shot->pixels = static_cast<uint8_t *>(
            malloc((size_t)shot->pitch * shot->height));
        if (shot->pixels == nullptr) {
            return CTL_E_BUSY;
        }
        memcpy(shot->pixels,
               s_display.paged()
                   ? static_cast<const void *>(s_display.front())
                   : reinterpret_cast<const void *>(
                         static_cast<uintptr_t>(s_shot_fb->GetBuffer())),
               (size_t)shot->pitch * shot->height);
        *width = shot->width;
        *height = shot->height;
        return 0;
    }
    if (s_machine == nullptr || s_frame.width == 0 || s_frame.height == 0) {
        return CTL_E_NO_MACHINE;
    }
    /* Header and picture only: the change stamps and caches after the
     * pixels are not needed to read the picture out. */
    const size_t shot_size = offsetof(bbc_frame_t, pixels) +
                             (size_t)s_frame.width * s_frame.height;

    shot->frame = static_cast<bbc_frame_t *>(malloc(shot_size));
    if (shot->frame == nullptr) {
        return CTL_E_BUSY;
    }
    memcpy(shot->frame, &s_frame, shot_size);
    *width = shot->frame->width;
    *height = ctl_bmp_height(shot->frame);
    return 0;
}

static void shot_display_row(const shot_t *shot, unsigned y, uint8_t *rgb)
{
    const uint8_t *row = shot->pixels + (size_t)y * shot->pitch;
    unsigned width = shot->width;

    if (shot->depth == 16u) {
        const uint16_t *src = reinterpret_cast<const uint16_t *>(row);

        for (unsigned x = 0; x < width; x++) {
            unsigned v = src[x];

            rgb[3 * x] = (uint8_t)(((v >> 11) & 0x1Fu) * 255u / 31u);
            rgb[3 * x + 1] = (uint8_t)(((v >> 5) & 0x3Fu) * 255u / 63u);
            rgb[3 * x + 2] = (uint8_t)((v & 0x1Fu) * 255u / 31u);
        }
        return;
    }
    const uint32_t *src = reinterpret_cast<const uint32_t *>(row);

    for (unsigned x = 0; x < width; x++) {
        rgb[3 * x] = (uint8_t)(src[x] >> 16);
        rgb[3 * x + 1] = (uint8_t)(src[x] >> 8);
        rgb[3 * x + 2] = (uint8_t)src[x];
    }
}

static void shot_row(void *, unsigned slot, unsigned y, uint8_t *rgb)
{
    const shot_t *shot = &s_shots[slot];

    if (shot->pixels != nullptr) {
        shot_display_row(shot, y, rgb);
    } else {
        ctl_bmp_rgb_row(shot->frame, y, rgb);
    }
}

static void shot_end(void *, unsigned slot)
{
    shot_t *shot = &s_shots[slot];

    free(shot->frame);
    free(shot->pixels);
    shot->frame = nullptr;
    shot->pixels = nullptr;
}

static unsigned s_field_serial; /* fields run since the loop began */

extern "C" unsigned bbc_circle_fields_run(void)
{
    return s_field_serial;
}

static unsigned shot_field(void *)
{
    return s_field_serial;
}

static const ctl_screen_ops_t s_screen_ops = {shot_begin, shot_row, shot_end,
                                              shot_field};

static int media_speed_get(void *, ctl_speed_info_t *out)
{
    if (s_machine == nullptr) {
        return CTL_E_NO_MACHINE;
    }
    out->overclock = acorn_machine_overclock(s_machine);
    out->fastfwd = (unsigned)bbc_live_fastfwd_mode();
    out->pct = s_rate.speed_pct;
    return 0;
}

static int media_speed_set(void *, ctl_speed_t what, int value, char *why,
                           size_t cap)
{
    if (s_machine == nullptr) {
        return CTL_E_NO_MACHINE;
    }
    if (s_menu_open) {
        return CTL_E_BUSY;
    }
    if (what == CTL_SPEED_FASTFWD) {
        bbc_live_set_fastfwd(value);
        return 0;
    }
    {
        bbc_overclock_t rate = (bbc_overclock_t)value;
        bbc_host_t host = s_host;

        if (s_config.host != BBC_HOST_UNKNOWN) {
            bbc_host_make(&host, s_config.host, 0);
        }
        if (!bbc_cost_overclock_fits(&host, s_config.machine, rate, s_picture, s_display_type, s_bar)) {
            bbc_snprintf(why, cap, "board cannot hold %s", bbc_overclock_name(rate));
            return CTL_E_REFUSED;
        }
        if (s_config.model[s_config.machine].overclock != rate) {
            s_guarded = 0;
        }
        s_config.model[s_config.machine].overclock = rate;
        bbc_menu_set_overclock(&s_menu, s_config.machine, rate);
        overclock_options();
        log_notice(BBC_NOTICE_MENU, "live: overclock %s", bbc_overclock_name(s_overclock));
    }
    return 0;
}

static int media_problems(void *, ctl_problem_emit_t emit, void *ctx)
{
    for (size_t i = 0;; i++) {
        const bbc_problem_t *p = bbc_problems_get(i);
        char what[BBC_PROB_FILE_MAX + BBC_PROB_DETAIL_MAX + 160];
        char line[BBC_PROB_FILE_MAX + BBC_PROB_DETAIL_MAX + 240];

        if (p == nullptr) {
            break;
        }
        bbc_problem_text(p, what, sizeof(what));
        /* The fields are tab-separated and the lines newline-separated. */
        for (char *c = what; *c != '\0'; c++) {
            if (*c == '\t' || *c == '\n' || *c == '\r') {
                *c = ' ';
            }
        }
        bbc_snprintf(line, sizeof(line), "%s\t%s\t%s\t%s\t%u\t%s",
                     p->level == BBC_PROB_ERROR ? "error" : "warn",
                     bbc_problem_source_name((bbc_prob_src_t)p->source),
                     bbc_problem_id((bbc_prob_code_t)p->code), p->file,
                     (unsigned)p->line, what);
        emit(ctx, line);
    }
    if (bbc_problems_dropped() > 0u) {
        char more[80];
        char line[sizeof(more) + 24];

        bbc_problems_dropped_text(more, sizeof(more));
        bbc_snprintf(line, sizeof(line), "warn\t\tmore\t\t0\t%s", more);
        emit(ctx, line);
    }
    return 0;
}

static int media_boot(void *, char *why, size_t cap)
{
    int code;

    if (s_menu_open) {
        return CTL_E_BUSY;
    }
    if (s_machine == nullptr) {
        return CTL_E_NO_MACHINE;
    }
    code = acorn_machine_boot(s_machine);
    if (code != 0) {
        bbc_snprintf(why, cap, "%s", acorn_boot_reason(code));
        return CTL_E_REFUSED;
    }
    return 0;
}

static const ctl_media_ops_t s_media_ops = {media_reset,      media_disc_insert,
                                            media_disc_eject, media_disc_protect,
                                            media_tape,       media_describe,
                                            media_speed_get,  media_speed_set,  media_health, media_problems,
                                            media_boot, case_input};

static void display_options(void);

/* After a power-on reset: boot the disc in drive 0 when the setting asks for
 * it. An empty drive is not worth a notice; a disc that cannot boot is. */
static void autoboot_start(void)
{
    int code;

    if (s_machine == nullptr ||
        !bbc_config_autoboot(&s_config, s_config.machine)) {
        return;
    }
    code = acorn_machine_boot(s_machine);
    if (code != 0 && code != ACORN_BOOT_NO_DISC) {
        log_notice(BBC_NOTICE_MACHINE, "Auto-boot: %s", acorn_boot_reason(code));
    }
}

static void apply_config(const bbc_config_t *config)
{
    char err[BBC_MENU_COLS + 1];
    acorn_machine_t *machine;
    int discs_ok;

    (void)bbc_snprintf(err, sizeof(err), "Starting %s",
                       bbc_config_model_title(config->machine));
    busy_note(nullptr, err);
    machine = build_machine(config);
    busy_note(nullptr, nullptr);

    if (machine == nullptr) {
        menu_status(s_build_note);
        return;
    }
    for (int drive = 0; drive < BBC_CONFIG_DRIVES; drive++) {
        (void)flush_disc(drive);
    }
    (void)flush_mmb();
    (void)flush_nvram();
    bbc_control_set_machine(machine, bbc_config_model_id(config->machine));
    if ((tube_detach() | audio_detach()) != 0) {
        log_notice(BBC_NOTICE_MACHINE,
                   "live: a core did not stop; the old machine is kept in memory");
    } else {
        acorn_machine_destroy(s_machine);
    }
    s_machine = machine;
    s_mouse_buttons_sent = 0u;
    if (s_tape_wav != nullptr) {
        /* The old machine's WAV is gone with it. */
        bbc_circle_file_close(s_tape_wav);
        s_tape_wav = nullptr;
    }
    tube_attach(s_machine);
    audio_attach(s_machine);
    nvram_rebase();
    s_config = *config;
    display_options();
    s_levels = config->notice;
    s_levels_set = 1;
    bbc_problems_clear_source(BBC_PROB_SRC_MEDIA);
    discs_ok = load_discs(&s_config, err, sizeof(err)) == 0;
    if (load_mmb(&s_config, err, sizeof(err)) != 0) {
        discs_ok = 0;
    }
    if (load_tape_noted(s_config.tape, err, sizeof(err)) != 0) {
        discs_ok = 0;
    }
    acorn_machine_reset(s_machine, BBC_MACHINE_RESET_COLD);
    autoboot_start();
    flush_mmb();
    log_notice(BBC_NOTICE_MENU, "menu: apply, %s running",
             bbc_config_model_title(s_config.machine));
    if (!discs_ok) {
        /* Stay in the menu to say which disc did not go in. */
        for (int drive = 0; drive < BBC_CONFIG_DRIVES; drive++) {
            bbc_menu_set_drive(&s_menu, drive, &s_config.drive[drive]);
        }
        bbc_menu_set_mmb(&s_menu, &s_config.mmb);
        menu_status(err);
        return;
    }
    close_menu();
}

static void change_drive(int drive)
{
    char err[BBC_MENU_COLS + 1];
    const bbc_config_drive_t *cfg = &bbc_menu_config(&s_menu)->drive[drive];

    if (load_disc(drive, cfg, err, sizeof(err)) != 0) {
        menu_status(err);
    } else if (cfg->path[0] == '\0') {
        log_notice(BBC_NOTICE_MENU, "menu: drive %d empty", drive);
    }
    drive_now(drive, &s_config.drive[drive]);
    bbc_menu_set_drive(&s_menu, drive, &s_config.drive[drive]);
}

/* The card queue reported the settings write. */
static void config_saved(void *, int ok, const char *why)
{
    if (ok == CARD_SUPERSEDED) {
        return;
    }
    if (ok) {
        /* The file is written afresh, so its old line errors are gone. */
        bbc_problems_clear_source(BBC_PROB_SRC_CONFIG);
        menu_status("Saved to " BBC_CONFIG_FILE);
    } else {
        char text[BBC_MENU_COLS + 1];

        bbc_snprintf(text, sizeof(text), "Could not save the settings: %s", why);
        menu_status(text);
    }
}

/* The result shows in the menu's status line once core 3 has written the
 * file, a field or two later. */
static void save_config(void)
{
    static char text[8192];
    int n = bbc_config_format(bbc_menu_config(&s_menu), text, sizeof(text));

    if (n <= 0) {
        menu_status("Could not save the settings: too large");
        return;
    }
    menu_status("Saving " BBC_CONFIG_FILE);
    (void)card_queue_put(&s_cq, BBC_CONFIG_FILE, text, (size_t)n, 1, config_saved, nullptr);
}

/* ---- Remote display ---- */

/* The board line at the foot of the menu, and the family tag the
 * statistics line carries. */

/* The picture size and scanlines the presenter uses: what the configuration
 * asks for, less what this board cannot hold at 50 Hz. The configuration and
 * the saved keys keep what was asked, so the card still works in a stronger
 * Pi. */

/* The CPU overclock in force: what the configuration asks for, less what
 * this board cannot hold beside the display options. */
static void overclock_options(void)
{
    bbc_overclock_t want = s_config.model[s_config.machine].overclock;
    unsigned due = bbc_cost_resolve_overclock(&s_host, s_config.host,
                                              s_config.machine, want,
                                              s_picture, s_display_type, s_bar,
                                              &s_latch, &s_overclock);

    if ((due & BBC_COST_DROPPED_OVERCLOCK) != 0u) {
        log_notice(BBC_NOTICE_MACHINE, "live: overclock %s needs %s, using %s",
                   bbc_overclock_name(want),
                   bbc_cost_overclock_needs(s_config.machine, want, s_picture, s_display_type, s_bar),
                   bbc_overclock_name(s_overclock));
    }
    {
        bbc_host_t host = s_host;

        if (s_config.host != BBC_HOST_UNKNOWN) {
            bbc_host_make(&host, s_config.host, 0);
        }
        s_gov_ceiling = bbc_cost_overclock_ceiling(&host, s_config.machine, s_picture, s_display_type, s_bar);
    }
    if (s_guarded && (want != s_guard_want || s_config.machine != s_guard_machine)) {
        s_guarded = 0;
    }
    if (s_guarded) {
        unsigned cap = bbc_overclock_ratio(s_guard_cap);

        if (s_overclock == BBC_OVERCLOCK_MAX) {
            if (cap < 2u) {
                s_overclock = BBC_OVERCLOCK_OFF;
            } else if (s_gov_ceiling > cap) {
                s_gov_ceiling = cap;
            }
        } else if (bbc_overclock_ratio(s_overclock) > cap) {
            s_overclock = s_guard_cap;
        }
        if (s_gov.ratio > s_gov_ceiling && s_gov_ceiling >= 2u) {
            s_gov.ratio = s_gov_ceiling;
        }
    }
    if (s_overclock != BBC_OVERCLOCK_MAX || s_gov.ratio < 2u) {
        bbc_governor_init(&s_gov);
    }
    if (s_machine != nullptr) {
        acorn_machine_set_overclock(s_machine, s_overclock == BBC_OVERCLOCK_MAX
                                                   ? s_gov.ratio
                                                   : bbc_overclock_ratio(s_overclock));
    }
}

/* The loop kept falling behind: hold the overclock one step lower until the
 * configured rate or the machine changes. */
static void guard_step_down(void)
{
    unsigned ratio = s_machine != nullptr ? acorn_machine_overclock(s_machine)
                                          : bbc_overclock_ratio(s_overclock);

    s_guard_cap = bbc_guard_step(s_overclock, ratio);
    s_guard_want = s_config.model[s_config.machine].overclock;
    s_guard_machine = s_config.machine;
    s_guarded = 1;
    overclock_options();
    log_notice(BBC_NOTICE_MACHINE, "live: fields over time, overclock %ux -> %s",
               ratio, bbc_overclock_name(s_guard_cap));
}

/* "max": time the field the machine just ran and move the ratio. */
static void governor_field(unsigned busy_us)
{
    unsigned ratio;

    if (s_overclock != BBC_OVERCLOCK_MAX || s_machine == nullptr ||
        bbc_live_fastfwd_mode() != BBC_FASTFWD_OFF) {
        return;
    }
    ratio = bbc_governor_field(&s_gov, busy_us, s_gov_ceiling);
    if (ratio != acorn_machine_overclock(s_machine)) {
        acorn_machine_set_overclock(s_machine, ratio);
        log_notice(BBC_NOTICE_TIMING, "live: overclock max now %ux", ratio);
    }
}

static void display_options(void)
{
    bbc_picture_t want_picture = s_config.picture;
    bbc_display_t want_display = s_config.display;
    bbc_statusbar_mode_t want_bar = s_config.statusbar;
    unsigned due = bbc_cost_resolve(&s_host, s_config.host, want_picture,
                                    want_display, want_bar, &s_latch, &s_picture,
                                    &s_display_type, &s_bar);

    if ((due & BBC_COST_DROPPED_PICTURE) != 0u) {
        log_notice(BBC_NOTICE_MACHINE, "live: picture %s needs %s, using 4:3",
                   want_picture == BBC_PICTURE_STRETCH ? "stretch" : "whole",
                   bbc_cost_needs(want_picture, BBC_DISPLAY_GENERIC,
                              BBC_STATUSBAR_OFF));
    }
    if ((due & BBC_COST_DROPPED_DISPLAY) != 0u) {
        log_notice(BBC_NOTICE_MACHINE,
                   "live: display type %s needs %s, using generic",
                   bbc_display_info(want_display)->ini,
                   bbc_cost_needs(s_picture, want_display, BBC_STATUSBAR_OFF));
    }
    if ((due & BBC_COST_DROPPED_BAR) != 0u &&
        want_bar != BBC_STATUSBAR_ON) {
        log_notice(BBC_NOTICE_MACHINE, "live: status bar needs %s, using none",
                   bbc_cost_needs(s_picture, s_display_type, want_bar));
    }
    overclock_options();
}

/* The board, and while it is running its clock, temperature and fan. */
static void board_line(char *text, size_t cap)
{
    unsigned mhz;
    unsigned celsius;
    size_t n;

    bbc_circle_cpu_status(&mhz, &celsius);
    n = (size_t)bbc_snprintf(text, cap, "Board  %s  %u MB  ARM ", s_board.name,
                             s_board.ram_mb);
    if (mhz != 0 && mhz != s_board.arm_max_mhz && n < cap) {
        n += (size_t)bbc_snprintf(text + n, cap - n, "%u of ", mhz);
    }
    if (n < cap) {
        n += (size_t)bbc_snprintf(text + n, cap - n, "%u MHz",
                                  s_board.arm_max_mhz);
    }
    if (celsius != 0 && n < cap) {
        n += (size_t)bbc_snprintf(text + n, cap - n, "  %u C", celsius);
    }
    if (s_fan_driven && n < cap) {
        (void)bbc_snprintf(text + n, cap - n, "  fan %s", s_fan.on ? "on" : "off");
    }
}

static bbc_eco_t s_eco;
static int s_eco_on;

/* The automatic clock runs where the board can hold 50 Hz and the firmware
 * has a range to move in. */
static void cpu_clock_apply(void)
{
    int want = s_config.cpu_auto && s_host.budget_k >= BBC_COST_BASE_K &&
               s_board.arm_max_mhz > s_board.arm_min_mhz;

    if (want == s_eco_on || (want && !bbc_circle_cpu_eco(1))) {
        return;
    }
    if (!want) {
        (void)bbc_circle_cpu_eco(0);
    }
    s_eco_on = want;
    bbc_eco_init(&s_eco);
    log_notice(BBC_NOTICE_MACHINE, "live: CPU clock %s", want ? "automatic" : "maximum");
}

static void board_info(void)
{
    char text[BBC_MENU_COLS + 1];

    bbc_circle_board(&s_board);
    bbc_circle_host(&s_host);
    display_options();
    board_line(text, sizeof(text));
    bbc_menu_set_board_info(&s_menu, text);
    bbc_menu_set_host(&s_menu, &s_host);
}

static void fan_log(const char *what, unsigned celsius)
{
    if (celsius != 0) {
        log_notice(BBC_NOTICE_MACHINE, "fan: %s at %u C", what, celsius);
    } else {
        log_notice(BBC_NOTICE_MACHINE, "fan: %s", what);
    }
}

/* Takes the fan pin named in the settings, with the fan running until the
 * first temperature reading. A pin shared with the serial log wins: the log
 * stays on the card and the screen. */
static void fan_start(void)
{
    const bbc_fan_settings_t *f = &s_config.fan;
    const char *why;

    s_fan_driven = 0;
    if (f->pin == BBC_FAN_NO_PIN) {
        return;
    }
    why = bbc_fan_pin_refusal(f->pin, s_host.family == BBC_HOST_PI5);
    if (why != nullptr) {
        log_notice(BBC_NOTICE_ERROR, "fan: GPIO %d refused, %s", f->pin, why);
        return;
    }
    if (bbc_fan_takes_serial(f->pin)) {
        log_notice(BBC_NOTICE_MACHINE,
                   "fan: GPIO %d is the serial transmit pin; serial log off",
                   f->pin);
        s_serial = nullptr;
        bbc_circle_serial_release();
    }
    if (bbc_circle_fan_start(f->pin, bbc_fan_active_high(f)) != 0) {
        log_notice(BBC_NOTICE_ERROR, "fan: GPIO %d would not start", f->pin);
        return;
    }
    bbc_fan_init(&s_fan);
    s_fan_driven = 1;
    log_notice(BBC_NOTICE_MACHINE, "fan: on at boot (GPIO %d)", f->pin);
}

/* A temperature reading, every few seconds. */
static void fan_reading(unsigned celsius)
{
    if (s_fan_driven &&
        bbc_fan_update(&s_fan, &s_config.fan, celsius) != 0) {
        bbc_circle_fan_set(s_fan.on);
        fan_log(s_fan.on ? "on" : "off", celsius);
    }
}

/* The case: buttons, LED and power latch on GPIO pins. Reading runs from the
 * field loop and its wait, at most every 5 ms, so it costs the machine
 * nothing. */
#define CASE_POLL_US 5000u
#define CASE_DEBOUNCE_SAMPLES 3u

static bbc_case_settings_t s_case; /* the pins that were accepted */
static bbc_case_state_t s_case_st;
static int s_case_on;
static unsigned s_case_stable;
static unsigned s_case_last;
static unsigned s_case_same;
static int s_case_ready; /* the first debounced reading has been taken */
static uint64_t s_case_poll_us;
/* Inputs a control client holds down: each inverts its pin. A press a client
 * never releases ends after CASE_VIRTUAL_MAX_US. */
#define CASE_VIRTUAL_MAX_US 30000000u
static unsigned s_case_virtual;
static uint64_t s_case_virtual_at[2];
/* Whether each hold output is driven active, for machine info. */
static int s_case_hold_on[2];

/* Takes one pin. A pin that will not start is dropped from the case, so it
 * is never read as a button held down. Returns 0 when it failed. */
static int case_claim(bbc_case_pin_t *pin, int is_output, int on)
{
    if (pin->pin == BBC_CASE_NO_PIN) {
        return 1;
    }
    if (is_output ? bbc_circle_pin_output(pin->pin, (on != 0) == (pin->active_high != 0))
                  : bbc_circle_pin_input(pin->pin, pin->active_high ? 2 : 1)) {
        log_notice(BBC_NOTICE_ERROR, "case: GPIO %d would not start", pin->pin);
        pin->pin = BBC_CASE_NO_PIN;
        return 0;
    }
    return 1;
}

/* Drive a power-hold output active or idle. */
static void case_hold_set(int second, int active)
{
    const bbc_case_pin_t *pin = second ? &s_case.hold2 : &s_case.hold;

    s_case_hold_on[second] = active != 0;
    if (pin->pin != BBC_CASE_NO_PIN) {
        bbc_circle_pin_write(pin->pin, (active != 0) == (pin->active_high != 0));
    }
}

/* Takes the pins of the case in the settings. A pin the table forbids, or
 * that the fan or another case pin already holds, is left alone and named. A
 * refused power-hold pin leaves both hold pins undriven, so the latch is
 * never half set. */
static void case_start(void)
{
    bbc_case_check_t chk;
    bbc_case_pin_t *pins[BBC_CASE_USERS];

    s_case_on = 0;
    s_case = s_config.case_;
    bbc_case_init(&s_case_st);
    if (s_case.preset == BBC_CASE_NONE) {
        return;
    }
    pins[BBC_CASE_USER_FAN] = nullptr;
    pins[BBC_CASE_USER_POWER] = &s_case.power;
    pins[BBC_CASE_USER_RESET] = &s_case.reset;
    pins[BBC_CASE_USER_HOLD] = &s_case.hold;
    pins[BBC_CASE_USER_HOLD2] = &s_case.hold2;
    pins[BBC_CASE_USER_LED] = &s_case.led;
    (void)bbc_case_check(&s_config.case_, &s_config.fan,
                         s_host.family == BBC_HOST_PI5, 0, &chk);
    for (int u = 0; u < BBC_CASE_USERS; u++) {
        if (pins[u] != nullptr && (chk.refused & (1u << u)) != 0u) {
            log_notice(BBC_NOTICE_ERROR, "case: %s refused", chk.why[u]);
            pins[u]->pin = BBC_CASE_NO_PIN;
        }
    }
    if ((chk.refused & ((1u << BBC_CASE_USER_HOLD) |
                        (1u << BBC_CASE_USER_HOLD2))) != 0u) {
        s_case.hold.pin = BBC_CASE_NO_PIN;
        s_case.hold2.pin = BBC_CASE_NO_PIN;
        log_notice(BBC_NOTICE_ERROR, "case: power hold not driven");
    }
    for (int u = 0; u < BBC_CASE_USERS; u++) {
        if (pins[u] != nullptr && pins[u]->pin != BBC_CASE_NO_PIN &&
            bbc_fan_takes_serial(pins[u]->pin)) {
            log_notice(BBC_NOTICE_MACHINE,
                       "case: GPIO %d is the serial transmit pin; serial log off",
                       pins[u]->pin);
            s_serial = nullptr;
            bbc_circle_serial_release();
        }
    }
    /* The latch first: the case keeps power only while it is held. */
    s_case_hold_on[0] = s_case_hold_on[1] = 0;
    if (case_claim(&s_case.hold, 1, bbc_case_hold_active(&s_case, 0, BBC_CASE_PHASE_RUN))) {
        s_case_hold_on[0] = s_case.hold.pin != BBC_CASE_NO_PIN;
        (void)case_claim(&s_case.hold2, 1, bbc_case_hold_active(&s_case, 1, BBC_CASE_PHASE_RUN));
    } else {
        s_case.hold2.pin = BBC_CASE_NO_PIN;
        log_notice(BBC_NOTICE_ERROR, "case: power hold not driven");
    }
    (void)case_claim(&s_case.power, 0, 0);
    (void)case_claim(&s_case.reset, 0, 0);
    (void)case_claim(&s_case.led, 1, 1);
    s_case_on = s_case.power.pin != BBC_CASE_NO_PIN ||
                s_case.reset.pin != BBC_CASE_NO_PIN ||
                s_case.hold.pin != BBC_CASE_NO_PIN ||
                s_case.led.pin != BBC_CASE_NO_PIN;
    s_case_poll_us = 0;
    s_case_same = 0;
    s_case_ready = 0;
    log_notice(BBC_NOTICE_MACHINE, "case: %s", bbc_case_preset_name(s_case.preset));
}

static void case_shutdown(void);

static unsigned case_read(void)
{
    unsigned levels = 0;

    if (s_case.power.pin != BBC_CASE_NO_PIN &&
        bbc_circle_pin_read(s_case.power.pin)) {
        levels |= BBC_CASE_IN_POWER;
    }
    if (s_case.reset.pin != BBC_CASE_NO_PIN &&
        bbc_circle_pin_read(s_case.reset.pin)) {
        levels |= BBC_CASE_IN_RESET;
    }
    for (unsigned i = 0; i < 2u; i++) {
        if ((s_case_virtual & (1u << i)) != 0u &&
            now_us() - s_case_virtual_at[i] >= CASE_VIRTUAL_MAX_US) {
            s_case_virtual &= ~(1u << i);
        }
    }
    return levels ^ s_case_virtual;
}

/* A held reset button: the machine starts again as at power-on. */
static void case_power_on_reset(void)
{
    bbc_break_drop(&s_chord, BBC_BREAK_SRC_CASE);
    if (s_machine != nullptr && !s_menu_open) {
        (void)flush_nvram();
        acorn_machine_reset(s_machine, BBC_MACHINE_RESET_COLD);
        flush_mmb();
        log_notice(BBC_NOTICE_INPUT, "case: power-on reset");
    }
}

/* The last few presses of the power input, as raw lengths in ms, for
 * `machine info`: a board that signals by pulse width can be read off. */
#define CASE_PULSES 6u
static unsigned s_case_pulse_ms[CASE_PULSES];
static unsigned s_case_pulse_n;
static uint64_t s_case_pulse_at;
static int s_case_pulse_down;

static void case_pulse_note(uint64_t now, int level)
{
    int down = s_case.power.pin != BBC_CASE_NO_PIN &&
               level == (s_case.power.active_high != 0);

    if (down && !s_case_pulse_down) {
        s_case_pulse_at = now;
    } else if (!down && s_case_pulse_down) {
        s_case_pulse_ms[s_case_pulse_n++ % CASE_PULSES] =
            (unsigned)((now - s_case_pulse_at) / 1000u);
    }
    s_case_pulse_down = down;
}

#define CASE_ACK_US 1000000u
static uint64_t s_case_ack_us; /* when the hold line goes back up; 0 for not waiting */

static void case_poll(uint64_t now)
{
    unsigned raw;
    bbc_case_action_t act;

    if (!s_case_on || now - s_case_poll_us < CASE_POLL_US) {
        return;
    }
    s_case_poll_us = now;
    if (s_case_ack_us != 0u && now >= s_case_ack_us) {
        s_case_ack_us = 0;
        case_hold_set(0, 1);
    }
    raw = case_read();
    case_pulse_note(now, (raw & BBC_CASE_IN_POWER) != 0u);
    if (s_case_same == 0u || raw != s_case_last) {
        s_case_last = raw;
        s_case_same = 1u;
    } else if (s_case_same < CASE_DEBOUNCE_SAMPLES) {
        s_case_same++;
    }
    if (s_case_same >= CASE_DEBOUNCE_SAMPLES) {
        s_case_stable = raw;
        s_case_ready = 1;
    }
    act = s_case_ready ? bbc_case_step(&s_case_st, &s_case,
                                       (unsigned)(now / 1000u), s_case_stable)
                       : BBC_CASE_ACT_NONE;
    switch (act) {
    case BBC_CASE_ACT_BREAK_DOWN:
        break_key(BBC_BREAK_SRC_CASE, 1);
        break;
    case BBC_CASE_ACT_BREAK_UP:
        break_key(BBC_BREAK_SRC_CASE, 0);
        break;
    case BBC_CASE_ACT_POWER_ON_RESET:
        case_power_on_reset();
        if (bbc_case_power_mode(&s_case) == BBC_CASE_POWER_PULSE) {
            /* The board waits to see the Pi go down and come back before it
             * reads its button again: show it that on the hold line. */
            case_hold_set(0, 0);
            s_case_ack_us = now + CASE_ACK_US;
        }
        break;
    case BBC_CASE_ACT_SHUTDOWN:
        case_shutdown();
        break;
    default:
        break;
    }
    if (s_case.led.pin != BBC_CASE_NO_PIN) {
        bbc_circle_pin_write(
            s_case.led.pin,
            bbc_case_led(&s_case_st, (unsigned)(now / 1000u),
                         card_queue_busy(&s_cq, nullptr) != 0) ==
                (s_case.led.active_high != 0));
    }
}

/* One case pin for machine info: "off", or the pin and its level. */
static void case_pin_emit(ctl_describe_emit_t emit, void *ctx, const char *key,
                          const bbc_case_pin_t *pin, int level)
{
    char value[16];

    if (pin->pin == BBC_CASE_NO_PIN) {
        emit(ctx, key, "off");
        return;
    }
    bbc_snprintf(value, sizeof(value), "%d:%d", pin->pin, level != 0);
    emit(ctx, key, value);
}

/* The control port presses an input as if its pin changed; the press lasts
 * until released, in real time. */
static int case_input(void *, unsigned input, int down, unsigned)
{
    const bbc_case_pin_t *pin =
        input == BBC_CASE_IN_POWER ? &s_case.power : &s_case.reset;

    if (!s_case_on || pin->pin == BBC_CASE_NO_PIN) {
        return CTL_E_UNSUPPORTED;
    }
    s_case_virtual = down ? (s_case_virtual | input) : (s_case_virtual & ~input);
    s_case_virtual_at[input == BBC_CASE_IN_POWER ? 0 : 1] = now_us();
    return 0;
}

static void case_describe(ctl_describe_emit_t emit, void *ctx)
{
    const unsigned raw = case_read();

    emit(ctx, "case", bbc_case_preset_name(s_config.case_.preset));
    {
        char list[CASE_PULSES * 8u + 1u] = "";
        unsigned have = s_case_pulse_n < CASE_PULSES ? s_case_pulse_n : CASE_PULSES;
        size_t at = 0;

        for (unsigned i = 0; i < have; i++) {
            at += (size_t)bbc_snprintf(list + at, sizeof(list) - at, "%s%u",
                                       i != 0u ? "," : "",
                                       s_case_pulse_ms[(s_case_pulse_n - have + i) % CASE_PULSES]);
        }
        emit(ctx, "case_pulses_ms", have != 0u ? list : "none");
    }
    case_pin_emit(emit, ctx, "case_power", &s_case.power,
                  (raw & BBC_CASE_IN_POWER) != 0u);
    case_pin_emit(emit, ctx, "case_reset", &s_case.reset,
                  (raw & BBC_CASE_IN_RESET) != 0u);
    case_pin_emit(emit, ctx, "case_hold", &s_case.hold,
                  s_case_hold_on[0] == (s_case.hold.active_high != 0));
    case_pin_emit(emit, ctx, "case_hold2", &s_case.hold2,
                  s_case_hold_on[1] == (s_case.hold2.active_high != 0));
    case_pin_emit(emit, ctx, "case_led", &s_case.led,
                  bbc_case_led(&s_case_st, (unsigned)(now_us() / 1000u),
                               card_queue_busy(&s_cq, nullptr) != 0) ==
                      (s_case.led.active_high != 0));
}

static void control_info(void)
{
    char text[BBC_MENU_COLS + 1];

    bbc_control_describe(text, sizeof(text));
    if (strcmp(text, s_menu.control_info) != 0) {
        bbc_menu_set_control_info(&s_menu, text);
        s_menu_dirty = 1;
    }
}

static void remote_info(void)
{
    char text[BBC_MENU_COLS + 1];
    const bbc_clock_source_t source = bbc_clock_source(bbc_ntp_clock());

    control_info();
    if (source != s_menu.clock_source) {
        bbc_menu_set_clock_source(&s_menu, source);
        s_menu_dirty = 1;
    }

    if (!s_config.net.remote) {
        bbc_menu_set_remote_info(&s_menu, "");
        return;
    }
    bbc_remote_describe(text, sizeof(text));
    if (strcmp(text, s_menu.remote_info) != 0) {
        bbc_menu_set_remote_info(&s_menu, text);
        s_menu_dirty = 1;
    }
}

/* DIR is FILE, or a folder FILE lies under. */
static int path_within(const char *dir, const char *file)
{
    while (*dir == '/') {
        dir++;
    }
    while (*file == '/') {
        file++;
    }
    for (; *dir != '\0' && *file != '\0'; dir++, file++) {
        char x = *dir >= 'A' && *dir <= 'Z' ? (char)(*dir + 32) : *dir;
        char y = *file >= 'A' && *file <= 'Z' ? (char)(*file + 32) : *file;

        if (x != y) {
            return 0;
        }
    }
    return *dir == '\0' && (*file == '\0' || *file == '/');
}

static int same_path(const char *a, const char *b)
{
    return path_within(a, b) && path_within(b, a);
}

/* Card paths the running machine holds open, for the control port. */
const char *bbc_live_holds(const char *path)
{
    static char text[48];

    for (int d = 0; d < BBC_CONFIG_DRIVES; d++) {
        if (s_config.drive[d].path[0] != '\0' &&
            path_within(path, s_config.drive[d].path)) {
            bbc_snprintf(text, sizeof(text), "mounted in drive %d; eject first",
                         d);
            return text;
        }
    }
    if (s_config.mmb.path[0] != '\0' && path_within(path, s_config.mmb.path)) {
        return "in use as the MMB; detach it first";
    }
    return nullptr;
}

void bbc_live_flush(const char *path)
{
    for (int d = 0; d < BBC_CONFIG_DRIVES; d++) {
        if (s_config.drive[d].path[0] != '\0' &&
            same_path(path, s_config.drive[d].path)) {
            (void)flush_disc(d);
        }
    }
    if (s_config.mmb.path[0] != '\0' && same_path(path, s_config.mmb.path)) {
        flush_mmb();
        (void)drain_mmb();
    }
    /* Any other file written through the queue (log, settings, ROM index,
     * battery RAM, tape output): the caller must see the finished file. */
    if (card_queue_busy(&s_cq, path)) {
        (void)card_queue_drain(&s_cq, CARD_DRAIN_US);
    }
}

/* Start or stop the remote display as the running settings say. A static
 * address needs the address and netmask; the gateway and DNS server are
 * optional. */
static const bbc_live_devices *s_boot_dev;

/* A key on the keyboard ends the wait for the network at boot. */
static int boot_wait_skip(void)
{
    uint32_t keysym;
    int down;

    if (s_boot_dev->usb != nullptr) {
        (void)s_boot_dev->usb->UpdatePlugAndPlay();
    }
    attach_keyboard(*s_boot_dev);
    return s_report_head != s_report_tail || bbc_remote_take_key(&keysym, &down);
}

static void remote_apply(void)
{
    const bbc_config_net_t *net = &s_config.net;
    const char *text[4] = {net->ip, net->netmask, net->gateway, net->dns};
    const uint8_t *quad[4] = {nullptr, nullptr, nullptr, nullptr};
    bbc_remote_settings settings;

    for (int i = 0; i < 4; i++) {
        if (text[i][0] != '\0' &&
            bbc_config_parse_ip(text[i], s_net_address[i]) == 0) {
            quad[i] = s_net_address[i];
        }
    }
    if (quad[0] == nullptr || quad[1] == nullptr) {
        quad[0] = quad[1] = quad[2] = quad[3] = nullptr;
    }
    settings.ip = quad[0];
    settings.netmask = quad[1];
    settings.gateway = quad[2];
    settings.dns = quad[3];
    settings.hostname = net->hostname;
    settings.password = net->password;
    settings.link = (int)net->link;
    bbc_remote_enable(settings, net->remote, s_canvas, BBC_CANVAS_WIDTH,
                      BBC_CANVAS_HEIGHT, s_canvas_palette);
    log_notice(BBC_NOTICE_NETWORK, "remote: %s", net->remote ? "on" : "off");
    bbc_control_configure(s_config.control, settings);
    bbc_ntp_configure(*net, net->remote || s_config.control.on, settings);
    remote_info();
}

static int canvas_glyph(void *context, char c, unsigned x, unsigned y)
{
    CCharGenerator *font = (CCharGenerator *)context;

    return font->GetPixel(x, font->GetPixelLine(c, y)) ? 1 : 0;
}

/* The status bar in the canvas's rows under the picture, rebuilt when what
 * it shows has changed. */
static void canvas_statusbar(void)
{
    static bbc_status_items_t items;
    static unsigned built = ~0u;
    bbc_fps_surface_t surface = {s_canvas, BBC_CANVAS_WIDTH, 1u,
                                 BBC_CANVAS_WIDTH, BBC_CANVAS_HEIGHT};
    bbc_fps_style_t style = {7u, 1u, 0u, BBC_CANVAS_GLYPH_WIDTH,
                             BBC_CANVAS_GLYPH_HEIGHT, 1u, canvas_glyph,
                             &s_canvas_font};
    bbc_statusbar_layout_t bar;
    bbc_statusbar_inks_t inks;

    bbc_canvas_statusbar_place(&bar);
    bbc_canvas_statusbar_inks(&inks);
    if (built != s_bar_gen) {
        bbc_status_items(&s_status.view, bbc_statusbar_cells(&bar, &style),
                         &items);
        built = s_bar_gen;
    }
    bbc_statusbar_paint(&surface, &style, &inks, &items, nullptr, &bar);
}

/* Keep the canvas current while a viewer is connected. */
/* The counter's second line: the emulated clock in force and the ARM clock.
 * Set after each field so a change shows in the next reading. */
static void hud_clock(void)
{
    bbc_hudclk_in_t in;
    unsigned celsius;
    unsigned ratio = s_machine != nullptr ? acorn_machine_overclock(s_machine) : 1u;
    char line[BBC_FPS_TEXT_MAX];

    if (s_fps.text[0] == '\0') {
        s_fps.text2[0] = '\0';
        return;
    }
    bbc_circle_cpu_status(&in.host_mhz, &celsius);
    in.emulated_khz = 2000u * (ratio > 1u ? ratio : 1u);
    bbc_hudclk_format(line, sizeof(line), &in);
    if (strcmp(line, s_fps.text2) != 0) {
        memcpy(s_fps.text2, line, sizeof(line));
    }
}

/* The counter on the remote canvas, placed by the same layout as the
 * screen's. The picture area has no margin, so it falls back onto the
 * picture's top right. */
static void canvas_overlays(void)
{
    bbc_fps_surface_t surface = {s_canvas, BBC_CANVAS_WIDTH, 1u,
                                 BBC_CANVAS_WIDTH, BBC_CANVAS_HEIGHT};
    bbc_fps_style_t style = {7u, 1u, 0u, BBC_CANVAS_GLYPH_WIDTH,
                             BBC_CANVAS_GLYPH_HEIGHT, 1u, canvas_glyph,
                             &s_canvas_font};
    bbc_scale_plan_t plan = {};
    unsigned slot = (BBC_CANVAS_GLYPH_HEIGHT + 4u) + 4u;
    bbc_layout_t lay;

    plan.out_w = BBC_CANVAS_WIDTH;
    plan.out_h = BBC_CANVAS_PICTURE_HEIGHT;
    bbc_layout_make(BBC_CANVAS_WIDTH, BBC_CANVAS_PICTURE_HEIGHT, &plan,
                    nullptr,
                    s_config.show_fps
                        ? (bbc_fps_chars(&s_fps) *
                               BBC_CANVAS_GLYPH_WIDTH + 4u) + 4u
                        : 0u,
                    s_config.show_fps
                        ? slot + (bbc_fps_lines(&s_fps) > 1u
                                      ? BBC_CANVAS_GLYPH_HEIGHT : 0u)
                        : 0u,
                    &lay);
    if (s_config.show_fps && lay.counter.h != 0u) {
        bbc_fps_draw(&surface, &style, &s_fps, lay.counter.x + lay.counter.w,
                     lay.counter.y);
    }
}

static void remote_canvas(void)
{
    int serving = bbc_remote_serving();
    int want = serving && bbc_remote_wants_frame();

    if (s_report_open) {
        if (want && (s_report_dirty || !s_was_serving)) {
            bbc_canvas_panel(s_canvas, s_report_text, s_report_cell,
                             canvas_glyph, &s_canvas_font);
            bbc_remote_frame();
            s_report_dirty = 0;
        }
        if (!serving || want) {
            s_was_serving = serving;
        }
        return;
    }
    if (s_overlay_open) {
        if (want && (s_overlay_remote_dirty || !s_was_serving)) {
            bbc_canvas_panel(s_canvas, s_overlay_text, s_overlay_cell,
                             canvas_glyph, &s_canvas_font);
            bbc_remote_frame();
            s_overlay_remote_dirty = 0;
        }
        if (!serving || want) {
            s_was_serving = serving;
        }
        return;
    }
    if (want && (!s_menu_open || s_menu_dirty || !s_was_serving)) {
        bbc_canvas_frame(s_canvas, &s_frame);
        if (!s_menu_open && s_machine != nullptr && s_bar_shown) {
            canvas_statusbar();
        }
        if (!s_menu_open && s_machine != nullptr) {
            canvas_overlays();
        }
        if (s_menu_open) {
            bbc_menu_render(&s_menu);
            bbc_canvas_menu(s_canvas, &s_menu, canvas_glyph, &s_canvas_font);
        }
        bbc_remote_frame();
    }
    if (!serving || want) {
        s_was_serving = serving;
    }
}

static void menu_key(int key);
static void open_overlay(void);
static void close_overlay(void);
static void report_key(void);

static void toggle_menu(void)
{
    if (s_report_open) {
        report_key();
    } else if (s_menu_open) {
        close_menu_request();
    } else {
        open_menu();
    }
}

/* The viewer's pointer and the USB mouse drive the AMX mouse while the
 * machine has one and nothing is open over it. What it moved meanwhile is
 * dropped. */
static void apply_mouse(void)
{
    int dx = 0;
    int dy = 0;
    int ux = 0;
    int uy = 0;
    unsigned buttons = bbc_remote_take_pointer(&dx, &dy);

    buttons |= mouse_take(&ux, &uy);
    dx += ux;
    dy += uy;

    if (s_machine == nullptr || !acorn_machine_has_mouse(s_machine)) {
        s_mouse_buttons_sent = 0u;
        return;
    }
    if (s_menu_open || s_overlay_open || s_report_open) {
        buttons = 0u;
        dx = dy = 0;
    }
    if (dx != 0 || dy != 0) {
        (void)acorn_machine_mouse_move(s_machine, dx, dy);
    }
    if (buttons != s_mouse_buttons_sent) {
        s_mouse_buttons_sent = buttons;
        (void)acorn_machine_mouse_buttons(s_machine, buttons);
    }
}

/* The viewer's keys go by character to the machine, or to the menu while
 * it is open; F11 opens and closes it as on a USB keyboard. Pasted text is
 * typed into the machine. */
static void drain_remote(void)
{
    uint32_t keysym;
    int down;
    static char paste[PASTE_CHUNK + 1];
    size_t n;

    /* A viewer can send a press and its release together; the MOS scans
     * the keyboard every 10 ms, so machine keys change at most every
     * other field. */
    if (s_remote_key_wait > 0u) {
        s_remote_key_wait--;
    }
    while (s_remote_key_wait == 0u && bbc_remote_take_key(&keysym, &down)) {
        int shift;
        int chord;

        s_remote_keysym = down ? keysym : 0u;
        if (keysym == 0u) {
            bbc_keyhold_keysym(&s_hold, 0u, 0);
            bbc_keysym_release_all(&s_remote_keys, machine_key, nullptr);
            bbc_break_drop(&s_chord, BBC_BREAK_SRC_REMOTE);
            bbc_chord_remote_reset(&s_chord);
            s_ff_hold &= ~2u;
        } else if ((chord = bbc_chord_remote(&s_chord, keysym, down)) !=
                   BBC_CHORD_PASS) {
            if (chord == BBC_CHORD_TOGGLE) {
                toggle_menu();
            } else if (chord == BBC_CHORD_PASTE) {
                if (!s_menu_open && !s_overlay_open) {
                    (void)bbc_remote_paste();
                }
            } else if (chord == BBC_CHORD_KEYBOARD && s_overlay_open) {
                close_overlay();
            } else if (chord == BBC_CHORD_KEYBOARD &&
                       !s_menu_open && s_machine != nullptr) {
                open_overlay();
            }
        } else if (bbc_keyhold_keysym(&s_hold, keysym, down)) {
            /* The key that closed the menu is still down. */
        } else if (s_report_open) {
            /* Any key moves the report on and is not passed to the machine. */
            if (down) {
                report_key();
            }
        } else if (s_overlay_open) {
            /* Any key closes the overlay and is not passed on. */
            if (down) {
                close_overlay();
            }
        } else if (keysym == BBC_KEYSYM_SCROLL_LOCK) {
            if (down && !s_menu_open && s_machine != nullptr) {
                open_overlay();
            }
        } else if (bbc_keysym_bbc(keysym, &shift) == BBC_KEY_BREAK) {
            break_key(BBC_BREAK_SRC_REMOTE, down);
        } else if (keysym == BBC_KEYSYM_F11) {
            if (down) {
                toggle_menu();
            }
        } else if (keysym == BBC_KEYSYM_PAGE_DOWN && !s_menu_open) {
            s_ff_hold = down ? s_ff_hold | 2u : s_ff_hold & ~2u;
        } else if (keysym == BBC_KEYSYM_PAGE_UP && !s_menu_open) {
            if (down) {
                fastfwd_cycle();
            }
        } else if (s_menu_open) {
            uint8_t usage = bbc_keysym_usb(keysym);
            int key = usage != 0u && down ? bbc_menu_usb_key(usage, 0) : 0;

            if (key != 0) {
                menu_key(key);
            }
        } else {
            bbc_keysym_event(&s_remote_keys, keysym, down, machine_key,
                             nullptr);
            s_remote_key_wait = 2u;
        }
        s_remote_keysym = 0u;
    }
    apply_mouse();
    if (s_menu_open || s_machine == nullptr ||
        acorn_machine_keys_pending(s_machine)) {
        return;
    }
    n = bbc_remote_take_text(paste, PASTE_CHUNK);
    if (n == 0u) {
        s_paste_cr = 0; /* a later paste starts afresh */
    } else {
        size_t out = 0;

        /* A line break of CR LF is one RETURN. */
        for (size_t i = 0; i < n; i++) {
            char c = paste[i];

            if (c == '\n' && s_paste_cr) {
                s_paste_cr = 0;
                continue;
            }
            s_paste_cr = c == '\r';
            paste[out++] = c == '\n' ? '\r' : c;
        }
        paste[out] = '\0';
        (void)acorn_machine_type_text(s_machine, paste);
    }
}

static void rom_index_saved(void *, int ok, const char *why)
{
    if (ok == 0) {
        log_notice(BBC_NOTICE_ERROR, "menu: could not write the ROM index: %s", why);
    }
}

/* The menu found ROMs its index did not hold: keep the index on the card. */
static void write_rom_index(void)
{
    size_t len = 0;
    const char *path = nullptr;
    char *text = bbc_menu_take_index(&s_menu, &len, &path);

    if (text == nullptr) {
        return;
    }
    (void)card_queue_put(&s_cq, path, text, len, 0, rom_index_saved, nullptr);
    free(text);
}

/* Carry out what the menu asked for, or what a setting changed asks for. */
static void menu_act(bbc_menu_action_t action)
{
    switch (action) {
    case BBC_MENU_RESUME:
        close_menu();
        break;
    case BBC_MENU_APPLY:
        bbc_menu_unstage(&s_menu);
        apply_config(bbc_menu_config(&s_menu));
        break;
    case BBC_MENU_BREAK:
    case BBC_MENU_POWER:
        if (s_machine != nullptr) {
            (void)flush_nvram();
            acorn_machine_reset(s_machine, action == BBC_MENU_BREAK
                                             ? BBC_MACHINE_RESET_BREAK
                                             : BBC_MACHINE_RESET_COLD);
            flush_mmb();
        }
        close_menu();
        break;
    case BBC_MENU_DRIVE:
        change_drive(bbc_menu_drive(&s_menu));
        break;
    case BBC_MENU_DRIVE_BOOT: {
        int code;

        change_drive(0);
        if (s_machine == nullptr || s_discs[0].data == nullptr ||
            strcmp(s_discs[0].path, bbc_menu_config(&s_menu)->drive[0].path) != 0) {
            break; /* the disc did not load; the menu says why */
        }
        code = acorn_machine_boot(s_machine);
        if (code != 0) {
            menu_status(acorn_boot_reason(code));
        } else {
            close_menu();
        }
        break;
    }
    case BBC_MENU_TAPE:
    case BBC_MENU_TAPE_NEW:
    case BBC_MENU_TAPE_REWIND: {
        char err[BBC_MENU_COLS + 1];

        if (action == BBC_MENU_TAPE_NEW) {
            char made[BBC_CONFIG_PATH_MAX];

            if (new_tape(made, sizeof(made)) != 0) {
                menu_status("Cannot make a tape");
                break;
            }
            bbc_menu_set_tape(&s_menu, made);
        }
        if (action != BBC_MENU_TAPE_REWIND) {
            memcpy(s_config.tape, bbc_menu_config(&s_menu)->tape,
                   sizeof(s_config.tape));
        }
        if (load_tape(s_config.tape, err, sizeof(err)) != 0) {
            menu_status(err);
        } else if (s_config.tape[0] == '\0') {
            log_notice(BBC_NOTICE_DISC, "menu: tape ejected");
        } else {
            log_notice(BBC_NOTICE_DISC, "menu: tape %s %s",
                       action == BBC_MENU_TAPE_REWIND ? "rewound" : "inserted",
                       s_config.tape);
        }
        tape_note_update();
        break;
    }
    case BBC_MENU_SAVE:
        save_config();
        break;
    case BBC_MENU_LOAD: {
        bbc_config_t saved;

        if (read_config(&saved)) {
            bbc_menu_replace_edit(&s_menu, &saved);
        } else {
            menu_status("No saved settings on the card");
        }
        break;
    }
    case BBC_MENU_FPS:
        s_config.show_fps = bbc_menu_config(&s_menu)->show_fps;
        break;
    case BBC_MENU_CPU_CLOCK:
        s_config.cpu_auto = bbc_menu_config(&s_menu)->cpu_auto;
        cpu_clock_apply();
        break;
    case BBC_MENU_PICTURE:
        s_config.picture = bbc_menu_config(&s_menu)->picture;
        s_config.host = bbc_menu_config(&s_menu)->host;
        display_options();
        overclock_options();
        log_notice(BBC_NOTICE_MENU, "live: picture size %s",
                 s_config.picture == BBC_PICTURE_STRETCH ? "stretch"
                 : s_config.picture == BBC_PICTURE_WHOLE ? "whole"
                                                         : "4:3");
        break;
    case BBC_MENU_SHOW_KEYBOARD:
        if (s_machine == nullptr) {
            menu_status("No machine: choose a system ROM, then apply");
        } else {
            /* Changes that wait for a reset stay waiting. */
            s_menu.keep = 1;
            close_menu();
            open_overlay();
        }
        break;
    case BBC_MENU_KEY_GHOSTING:
        /* The menu and the control port both act here, on the thread that
         * runs the machine, so the key matrix is not shared. */
        s_config.key_ghosting = bbc_menu_config(&s_menu)->key_ghosting;
        if (s_machine != nullptr) {
            acorn_machine_set_key_ghosting(s_machine, s_config.key_ghosting);
        }
        log_notice(BBC_NOTICE_MENU, "live: key ghosting %s",
                   s_config.key_ghosting ? "on" : "off");
        break;
    case BBC_MENU_JOYSTICK:
        s_config.joy = bbc_menu_config(&s_menu)->joy;
        log_notice(BBC_NOTICE_MENU, "live: joystick settings changed");
        break;
    case BBC_MENU_OVERCLOCK:
        for (int i = 0; i < BBC_CONFIG_MODELS; i++) {
            s_config.model[i].overclock = bbc_menu_config(&s_menu)->model[i].overclock;
        }
        overclock_options();
        log_notice(BBC_NOTICE_MENU, "live: overclock %s",
                   bbc_overclock_name(s_overclock));
        break;
    case BBC_MENU_FASTFWD:
        s_config.fastfwd = bbc_menu_config(&s_menu)->fastfwd;
        log_notice(BBC_NOTICE_MENU, "live: fast forward %s",
                   bbc_fastfwd_name(s_config.fastfwd));
        break;
    case BBC_MENU_STATUSBAR:
        s_config.statusbar = bbc_menu_config(&s_menu)->statusbar;
        display_options();
        log_notice(BBC_NOTICE_MENU, "live: status bar %s",
                   s_config.statusbar == BBC_STATUSBAR_ON         ? "on"
                   : s_config.statusbar == BBC_STATUSBAR_ACTIVITY ? "on activity"
                                                                  : "off");
        break;
    case BBC_MENU_FAN:
        s_config.fan.on_c = bbc_menu_config(&s_menu)->fan.on_c;
        s_config.fan.off_c = bbc_menu_config(&s_menu)->fan.off_c;
        log_notice(BBC_NOTICE_MENU, "live: fan on at %u C, off at %u C",
                   s_config.fan.on_c, s_config.fan.off_c);
        break;
    case BBC_MENU_NOTICES:
        s_config.notice = bbc_menu_config(&s_menu)->notice;
        s_levels = s_config.notice;
        s_levels_set = 1;
        log_notice(BBC_NOTICE_MENU, "live: notice levels changed");
        break;
    case BBC_MENU_DISPLAY:
        s_config.display = bbc_menu_config(&s_menu)->display;
        display_options();
        log_notice(BBC_NOTICE_MENU, "live: display type %s",
                   bbc_display_info(s_config.display)->ini);
        break;
    case BBC_MENU_REMOTE:
        s_config.net = bbc_menu_config(&s_menu)->net;
        remote_apply();
        break;
    case BBC_MENU_CONTROL:
        s_config.control = bbc_menu_config(&s_menu)->control;
        remote_apply();
        break;
    default:
        break;
    }
}

static void menu_key(int key)
{
    uint64_t started = now_us();
    bbc_menu_action_t action = bbc_menu_key(&s_menu, key);
    const char *note = bbc_menu_take_log(&s_menu);

    if (note != nullptr) {
        log_notice(BBC_NOTICE_MENU, "menu: %s", note);
    }
    s_menu_dirty = 1;
    menu_act(action);
    write_rom_index();
    /* Keys queued during slow work are not meant for what follows. */
    if (now_us() - started > FIELD_US) {
        discard_input();
        log_notice(BBC_NOTICE_MENU, "menu: ready");
    }
}

/* The menu for the control port. These run in the control task between
 * fields, as the media operations do. */
static int ctl_menu_state(void *, ctl_menu_info_t *info, int first, int max,
                          ctl_menu_row_fn emit, void *ctx)
{
    int rows;

    info->open = s_menu_open;
    if (!s_menu_open) {
        return 0;
    }
    rows = bbc_menu_row_count(&s_menu);
    info->cursor = bbc_menu_cursor(&s_menu);
    info->rows = rows;
    bbc_snprintf(info->title, sizeof(info->title), "%s",
                 bbc_menu_title(&s_menu));
    if (first < 0) {
        first = info->cursor - max / 2;
        if (first > rows - max) {
            first = rows - max;
        }
        if (first < 0) {
            first = 0;
        }
    }
    info->first = first;
    bbc_menu_describe(&s_menu, first, max, emit, ctx);
    return 0;
}

static int ctl_menu_open(void *)
{
    if (!s_menu_open) {
        open_menu();
    }
    return 0;
}

static int ctl_menu_close(void *)
{
    if (s_menu_open) {
        close_menu();
    }
    return s_menu_open ? CTL_E_NO_MACHINE : 0;
}

static int ctl_menu_key(void *, const char *name)
{
    int key = bbc_menu_key_named(name);

    if (!s_menu_open) {
        return CTL_E_REFUSED;
    }
    if (key == 0) {
        return CTL_E_ARG;
    }
    menu_key(key);
    return 0;
}

static const ctl_menu_ops_t s_ctl_menu_ops = {ctl_menu_state, ctl_menu_open,
                                              ctl_menu_close, ctl_menu_key};

/* Settings for the control port: the menu's edited configuration, changed
 * through the menu's own action path. */
static int ctl_cfg_get(void *, const char *key, char *out, size_t cap)
{
    return ctl_config_get(bbc_menu_config(&s_menu), key, out, cap) == 0
               ? 0 : CTL_E_ARG;
}

static int ctl_cfg_set(void *, const char *key, const char *value, char *why,
                       size_t cap)
{
    bbc_menu_action_t action = BBC_MENU_NONE;
    bbc_config_t *edit = static_cast<bbc_config_t *>(malloc(sizeof(*edit)));
    int drive = 0;
    int r;

    if (edit == nullptr) {
        return CTL_E_BUSY;
    }
    r = ctl_config_stage_set(&s_menu, edit, key, value, &action, &drive, why, cap);
    free(edit);
    if (r != 0) {
        if (r == -1 || why[0] == '\0') {
            bbc_snprintf(why, cap, r == -1 ? "no such setting" : "bad value");
        }
        return CTL_E_ARG;
    }
    s_menu.drive = drive;
    s_menu_dirty = 1;
    if (action != BBC_MENU_NONE) {
        menu_act(action);
    }
    return 0;
}

static int ctl_cfg_apply(void *, char *why, size_t cap)
{
    bbc_config_t *edit = static_cast<bbc_config_t *>(malloc(sizeof(*edit)));
    int cleared;

    if (edit == nullptr) {
        return CTL_E_BUSY;
    }
    cleared = ctl_config_stage_scrub(&s_menu, edit);
    if (cleared != 0) {
        s_menu_dirty = 1;
    }
    free(edit);
    if (cleared != 0) {
        bbc_snprintf(why, cap, "a protected path was removed");
        return CTL_E_ARG;
    }
    menu_act(BBC_MENU_APPLY);
    s_menu_dirty = 1;
    return 0;
}

static int ctl_cfg_list(void *, ctl_describe_emit_t emit, void *ctx)
{
    ctl_config_list(bbc_menu_config(&s_menu), emit, ctx);
    return 0;
}

/* The menu's Save, Load and Restore defaults rows, run through the same
 * code. The save is queued; its result lands in the menu's status line. */
static int ctl_cfg_save(void *, char *, size_t)
{
    menu_act(BBC_MENU_SAVE);
    return 0;
}

static int ctl_cfg_load(void *, char *why, size_t cap)
{
    bbc_config_t *saved = static_cast<bbc_config_t *>(malloc(sizeof(*saved)));
    int found;

    if (saved == nullptr) {
        return CTL_E_BUSY;
    }
    found = read_config(saved);
    if (found) {
        bbc_menu_replace_edit(&s_menu, saved);
        s_menu_dirty = 1;
    }
    free(saved);
    if (!found) {
        bbc_snprintf(why, cap, "no saved settings on the card");
        return CTL_E_REFUSED;
    }
    return 0;
}

static int ctl_cfg_defaults(void *, char *, size_t)
{
    bbc_menu_restore_defaults(&s_menu);
    s_menu_dirty = 1;
    return 0;
}

static const ctl_config_ops_t s_ctl_config_ops = {ctl_cfg_get, ctl_cfg_set,
                                                  ctl_cfg_apply, ctl_cfg_list,
                                                  ctl_cfg_save, ctl_cfg_load,
                                                  ctl_cfg_defaults};


static int repeats(int key)
{
    return key == BBC_MENU_KEY_UP || key == BBC_MENU_KEY_DOWN ||
           key == BBC_MENU_KEY_PAGE_UP || key == BBC_MENU_KEY_PAGE_DOWN;
}

/* What the machine's keyboard sees: the report without a keyboard
 * joystick's keys, and with the keys the pad buttons press. */
static void push_keys(const usb_report &report)
{
    usb_report m = report;

    bbc_keyhold_report(&s_hold, m.keys);
    if (keys_drive_a_stick()) {
        bbc_joy_keys_strip(&s_config.joy.keys, m.keys, &m.modifiers);
    }
    if (m.keys[0] != 0x01u) {
        for (int i = 0; i < s_pad_usage_n; i++) {
            uint8_t usage = s_pad_usage[i];
            int slot = -1;

            if (usage >= 0xE0u && usage <= 0xE7u) {
                m.modifiers |= (unsigned char)(1u << (usage - 0xE0u));
                continue;
            }
            for (int k = 0; k < 6; k++) {
                if (m.keys[k] == usage) {
                    slot = -2;
                    break;
                }
                if (m.keys[k] == 0u && slot == -1) {
                    slot = k;
                }
            }
            if (slot >= 0) {
                m.keys[slot] = usage;
            }
        }
    }
    bbc_keymap_usb_report(&s_usb_keys, m.modifiers, m.keys, machine_key,
                          nullptr);
}

/* F11 and Alt+M open and close the menu. Otherwise keys go to the menu while
 * it is open and to the machine while it is not. */
static void drain_keys(uint64_t now)
{
    while (s_report_head != s_report_tail) {
        unsigned head = s_report_head;
        usb_report report = s_reports[head];
        usb_report prev = s_last_report;
        int alt_m;
        int alt_k;
        int breaking = 0;

        DataMemBarrier();
        s_report_head = (head + 1u) % REPORT_RING;
        /* Alt+M is the menu's, so M is kept from the machine and the menu. */
        alt_m = bbc_chord_alt_m(&s_chord, report.modifiers, report.keys,
                                report.keys);
        alt_k = bbc_chord_alt_k(&s_chord, report.modifiers, report.keys,
                                report.keys);
        for (unsigned i = 0; i < 6u; i++) {
            breaking |= bbc_keymap_usb(report.keys[i]) == BBC_KEY_BREAK;
        }
        /* A rollover report (all keys 0x01) says nothing about BREAK. */
        if (report.keys[0] != 0x01u) {
            break_key(BBC_BREAK_SRC_USB, breaking);
        }
        s_last_report = report;
        s_ff_hold = has_usage(report.keys, USB_PAGE_DOWN) ? s_ff_hold | 1u
                                                          : s_ff_hold & ~1u;
        if (!s_menu_open && has_usage(report.keys, USB_PAGE_UP) &&
            !has_usage(prev.keys, USB_PAGE_UP)) {
            fastfwd_cycle();
        }
        (void)bbc_pckbd_variant(&s_pckbd_seen, report.keys);
        if (s_report_open) {
            for (unsigned i = 0; i < 6u && s_report_open; i++) {
                if (report.keys[i] > 1u && !has_usage(prev.keys, report.keys[i])) {
                    report_key();
                }
            }
            continue;
        }
        if (s_overlay_open) {
            uint8_t held[6];

            /* Release the holds armed when the menu closed to open this. */
            memcpy(held, report.keys, sizeof(held));
            bbc_keyhold_report(&s_hold, held);
            if (alt_k || alt_m) {
                close_overlay();
                continue;
            }
            for (unsigned i = 0; i < 6u; i++) {
                if (report.keys[i] > 1u && !has_usage(prev.keys, report.keys[i])) {
                    close_overlay();
                    break;
                }
            }
            continue;
        }
        if (!s_menu_open && s_machine != nullptr &&
            (alt_k || (has_usage(report.keys, BBC_KBDLAY_USB_HOTKEY) &&
                       !has_usage(prev.keys, BBC_KBDLAY_USB_HOTKEY)))) {
            open_overlay();
            continue;
        }
        if (alt_m || (has_usage(report.keys, BBC_MENU_USB_HOTKEY) &&
                      !has_usage(prev.keys, BBC_MENU_USB_HOTKEY))) {
            toggle_menu();
            continue;
        }
        if (!s_menu_open) {
            push_keys(report);
            continue;
        }
        if (s_repeat_usage != 0 && !has_usage(report.keys, s_repeat_usage)) {
            s_repeat_usage = 0;
        }
        for (unsigned i = 0; i < 6u && s_menu_open; i++) {
            unsigned char usage = report.keys[i];
            int key;

            if (usage == 0 || has_usage(prev.keys, usage)) {
                continue;
            }
            key = bbc_menu_usb_key(usage, report.modifiers);
            if (key == 0) {
                continue;
            }
            menu_key(key);
            if (repeats(key)) {
                s_repeat_usage = usage;
                s_repeat_key = key;
                s_repeat_at = now + MENU_REPEAT_DELAY_US;
            }
        }
    }
    if (s_menu_open && s_repeat_usage != 0 && now >= s_repeat_at) {
        menu_key(s_repeat_key);
        s_repeat_at = now + MENU_REPEAT_US;
    }
}

/* Draw the frame as bbc_scale_plan() lays it out. Lines are built in
 * cached memory, then copied to the screen. */
class presenter {
    struct draw_sig {
        unsigned out_w, out_h, x0, y0, scale_x, lines, depth, bar_y;
        unsigned picture, scanlines, width, height, repeat, teletext;
        bbc_fps_rect_t hole;
    };

    /* The signature s_shade was built for: the table is shared by both pages. */
    draw_sig m_shade_sig = {};
    bool m_shade_valid = false;

    /* What one page of the display last held. */
    struct page_state {
        draw_sig sig;
        bbc_track_t track;
        unsigned x0, y0, out_w, out_h, bar_y;
        bbc_fps_rect_t counter_slot;
        int bar_drawn;
        bbc_status_items_t bar_items;
        unsigned bar_cells;
        unsigned log_y; /* the log repaint's next scanline on this page */

        page_state() : sig(), track(), x0(0), y0(0), out_w(0), out_h(0),
                       bar_y(0), counter_slot(), bar_drawn(0), bar_items(),
                       bar_cells(0), log_y(0)
        {
            bbc_track_init(&track);
        }
    };

public:
    presenter(void) { bbc_overlays_init(&m_ov); }

    /* Returns 1 if the frame was copied to the screen. With fps set, the
     * area the reading will cover is left alone, so it does not flicker
     * while the frame is drawn. */
    int draw(CBcmFrameBuffer *fb, const bbc_frame_t *frame,
             const bbc_fps_t *fps, bbc_picture_t picture,
             bbc_display_t display,
             const bbc_status_view_t *bar, int bar_changed)
    {
        unsigned width = fb->GetWidth();
        unsigned height = fb->GetHeight();
        unsigned pitch = fb->GetPitch();
        unsigned depth = fb->GetDepth();
        unsigned bytes = depth / 8u;
        uint8_t *base = m_base;
        bbc_scale_plan_t plan;
        unsigned out_w;
        unsigned out_h;
        unsigned x0;
        unsigned y0;
        bbc_fps_rect_t hole = {0u, 0u, 0u, 0u};
        bbc_statusbar_layout_t bl = {0u, 0u, 0u, 0u, 1u};
        bbc_layout_t lay;

        if ((depth != 16u && depth != 32u) || frame->width == 0u ||
            frame->height == 0u) {
            return 0;
        }
        bbc_scanlines_t scanlines = bbc_display_info(display)->level;

        if (depth != m_depth || display != m_display) {
            set_colours(depth, display);
        }
        bbc_scale_plan(picture, frame->width, frame->height,
                       frame->line_repeat, width, height, MAX_LINE_PIXELS,
                       &plan);
        s_scan_in.src_w = frame->width;
        s_scan_in.src_h = frame->height;
        s_scan_in.repeat = frame->line_repeat;
        s_scan_in.out_w = width;
        s_scan_in.out_h = height;
        if (bar != nullptr &&
            !bbc_statusbar_layout(width, height, m_font.GetCharHeight(), &plan,
                                  &bl)) {
            bar = nullptr;
        }
        out_w = plan.out_w;
        out_h = plan.out_h;
        x0 = plan.x0;
        y0 = plan.y0;
        if (out_w == 0u || out_h == 0u) {
            return 0;
        }
        /* Rows from here down belong to the bar. */
        unsigned bar_y = bar != nullptr ? bl.y : height;
        bbc_fps_surface_t surface = {base, pitch, bytes, width, height};
        unsigned counter_w = 0u;
        unsigned counter_h = 0u;

        m_scale = plan.scale_x != 0u ? plan.scale_x
                                     : (out_w / frame->width > 1u
                                            ? out_w / frame->width
                                            : 1u);

        bbc_fps_style_t style = fps_style(bytes);
        unsigned sc = style.scale != 0u ? style.scale : 1u;

        /* Slots are the drawn panel plus the margin the drawing leaves. */
        if (fps != nullptr) {
            bbc_layout_counter_slot(bbc_fps_chars(fps), style.cell_w,
                                    style.cell_h * (bbc_fps_lines(fps) > 1u ? 2u : 1u),
                                    sc, &counter_w, &counter_h);
        }
        bbc_layout_make(width, height, &plan, bar != nullptr ? &bl : nullptr,
                        counter_w, counter_h, &lay);
        m_lay = lay;
        if (lay.counter_over_picture && lay.counter.h != 0u &&
            (!bbc_fps_panel(&surface, &style, fps,
                            lay.counter.x + lay.counter.w, lay.counter.y,
                            &hole) ||
             hole.x < x0 || hole.x + hole.w > x0 + out_w)) {
            hole.w = 0u;
        }
        /* A reading that was in a margin and is now elsewhere, or shorter,
         * is cleared to black. */
        bbc_fps_rect_t counter_slot = {0u, 0u, 0u, 0u};

        if (lay.counter.h != 0u && !lay.counter_over_picture) {
            counter_slot = lay.counter;
        }
        page_state &pg = m_page[m_cur];

        if (!same_rect(counter_slot, pg.counter_slot)) {
            clear_rect(&surface, pg.counter_slot);
        }
        pg.counter_slot = counter_slot;
        uint32_t seen;
        bool full = bbc_track_plan(&pg.track, &seen) != 0;

        bool moved = out_w != pg.out_w || out_h != pg.out_h || x0 != pg.x0 ||
                     y0 != pg.y0;
        unsigned strip = 0u;

        if (!moved && bar_y != pg.bar_y &&
            bbc_layout_bar_rows(y0 + out_h, pg.bar_y, bar_y, &strip)) {
            /* The bar came or went below the picture: only its rows change
             * hands, and the overlays are laid out again round it. */
            for (unsigned y = strip; y < height; y++) {
                memset(base + y * pitch, 0, width * bytes);
            }
            pg.bar_y = bar_y;
            pg.bar_drawn = 0;
            bbc_track_forget_overlays(&pg.track);
        } else if (moved || bar_y != pg.bar_y) {
            full = true;
            for (unsigned y = 0; y < height; y++) {
                memset(base + y * pitch, 0, width * bytes);
            }
            pg.out_w = out_w;
            pg.out_h = out_h;
            pg.x0 = x0;
            pg.y0 = y0;
            pg.bar_y = bar_y;
            pg.bar_drawn = 0;
            /* The page was cleared: its overlays are gone. */
            bbc_track_forget_overlays(&pg.track);
        }
        if (plan.scale_x == 0u && (m_map_out != out_w || m_map_src != frame->width)) {
            bbc_colmap_build(&s_colmap, out_w, frame->width);
            m_map_out = out_w;
            m_map_src = frame->width;
        }
        /* Everything but the picture's own rows that decides what a row
         * looks like. A change redraws every row. */
        draw_sig sig;

        memset(&sig, 0, sizeof sig);
        sig.out_w = out_w;
        sig.out_h = out_h;
        sig.x0 = x0;
        sig.y0 = y0;
        sig.scale_x = plan.scale_x;
        sig.lines = plan.lines;
        sig.depth = depth;
        /* The row the picture stops at: a bar below it changes no row. */
        sig.bar_y = bar_y < y0 + out_h ? bar_y : y0 + out_h;
        sig.picture = (unsigned)picture;
        sig.scanlines = (unsigned)scanlines;
        sig.hole = hole;
        sig.width = frame->width;
        sig.height = frame->height;
        sig.repeat = frame->line_repeat;
        sig.teletext = frame->teletext;
        if (memcmp(&sig, &pg.sig, sizeof sig) != 0) {
            full = true;
            pg.sig = sig;
        }
        if (!m_shade_valid || memcmp(&sig, &m_shade_sig, sizeof sig) != 0) {
            m_shade_sig = sig;
            m_shade_valid = true;
            s_shade_on = scanlines != BBC_SCANLINES_OFF &&
                         bbc_scale_scan_drawn(&plan, frame->height) &&
                         out_h <= MAX_LINE_PIXELS;
            if (s_shade_on) {
                bbc_scale_shades(&plan, frame->height, scanlines, s_shade);
            }
        }
        bbc_track_done(&pg.track, frame->serial);
        bbc_present_job_t job = {};

        job.frame = frame;
        job.plan = &plan;
        job.shade = s_shade_on ? s_shade : nullptr;
        job.graded = bbc_scale_graded(&plan, frame->height);
        job.bytes = bytes;
        job.out_w = out_w;
        job.out_h = out_h;
        job.x0 = x0;
        job.y0 = y0;
        job.bar_y = bar_y;
        job.pitch = pitch;
        job.hole = hole;
        job.full = full;
        job.seen = seen;
        job.map = &s_colmap;
        job.colour = m_colour;
        job.base = base;
        job.line = s_line;
        job.dim = s_dim;
        bbc_present_rows(&job);
        if (bar_changed) {
            bbc_overlays_bump(&m_ov, BBC_OVERLAY_BAR);
        }
        if (bar != nullptr) {
            paint_bar(pg, base, pitch, bytes, width, height, bar, bl);
        }
        m_dirty = true;
        return 1;
    }

    /* The frame rate reading in its slot from the last draw(). */
    void draw_fps(CBcmFrameBuffer *fb, const bbc_fps_t *fps)
    {
        unsigned bytes = fb->GetDepth() / 8u;
        bbc_fps_surface_t surface = {m_base,
                                     fb->GetPitch(), bytes, fb->GetWidth(),
                                     fb->GetHeight()};
        bbc_fps_style_t style = fps_style(bytes);

        if (m_lay.counter.h != 0u && (bytes == 2u || bytes == 4u)) {
            bbc_fps_draw(&surface, &style, fps,
                         m_lay.counter.x + m_lay.counter.w, m_lay.counter.y);
        }
    }

    /* Whether a page holds part of the current log pane repaint. */
    bool log_busy(void) const
    {
        for (const page_state &pg : m_page) {
            if (!bbc_track_overlay_stale(&pg.track, &m_ov, BBC_OVERLAY_LOG) &&
                pg.log_y < m_log_area.h) {
                return true;
            }
        }
        return false;
    }

    /* The log pane in the left margin of the last draw(): repainted from
     * the ring when a line was added (at most every few fields) or the
     * screen was cleared since it was last drawn. A repaint is spread over
     * the fields that follow, a band of scanlines each, so no field carries
     * the whole column; each page takes the same text. Nothing is drawn
     * where there is no margin. */
    void draw_log(CBcmFrameBuffer *fb, bbc_logpane_t *pane)
    {
        unsigned bytes = fb->GetDepth() / 8u;
        unsigned cw = m_font.GetCharWidth();
        unsigned ch = m_font.GetCharHeight();
        int due = bbc_logpane_take_due(pane);
        page_state &pg = m_page[m_cur];

        if (due) {
            /* A change that arrives while a page is part drawn waits for
             * it, so both pages end on the same text. */
            if (log_busy()) {
                bbc_logpane_touch(pane);
            } else {
                bbc_overlays_bump(&m_ov, BBC_OVERLAY_LOG);
            }
        }
        if (m_lay.picture.w == 0u || (bytes != 2u && bytes != 4u)) {
            return;
        }
        if (bbc_track_overlay_stale(&pg.track, &m_ov, BBC_OVERLAY_LOG)) {
            bbc_fps_rect_t fit = {0, 0, 0, 0};
            unsigned cols = 0;
            unsigned rows = 0;

            if (!bbc_logpane_fit(&m_lay, cw, ch, &fit, &cols, &rows) ||
                fit.w > MAX_LINE_PIXELS) {
                fit.h = 0;
            }
            /* The text is taken once for both pages, and again only if the
             * margin moved while the other page was part drawn. */
            if (!log_busy() || fit.x != m_log_area.x || fit.y != m_log_area.y ||
                fit.w != m_log_area.w || fit.h != m_log_area.h) {
                if (log_busy()) {
                    bbc_overlays_bump(&m_ov, BBC_OVERLAY_LOG);
                }
                m_log_area = fit;
                m_log_n = fit.h != 0u
                              ? bbc_logpane_view(pane, cols, rows, s_log_rows)
                              : 0u;
            }
            bbc_track_overlay_done(&pg.track, &m_ov, BBC_OVERLAY_LOG);
            pg.log_y = 0;
        }
        if (pg.log_y >= m_log_area.h) {
            return;
        }
        const bbc_fps_rect_t &area = m_log_area;
        uint32_t ink = pack(0xFFFFFFu, bytes);
        uint8_t *base = m_base;
        unsigned pitch = fb->GetPitch();
        unsigned end = pg.log_y + BBC_LOGPANE_BAND_ROWS;

        if (end > area.h) {
            end = area.h;
        }
        for (unsigned y = pg.log_y; y < end; y++) {
            unsigned text_y = y >= BBC_LOGPANE_PAD ? y - BBC_LOGPANE_PAD : 0u;
            unsigned row = text_y / ch;

            memset(s_line, 0, area.w * bytes);
            if (y >= BBC_LOGPANE_PAD && row < m_log_n) {
                const char *text = s_log_rows[row];

                for (unsigned c = 0; text[c] != '\0'; c++) {
                    for (unsigned gx = 0; gx < cw; gx++) {
                        if (!canvas_glyph(&m_font, text[c], gx, text_y % ch)) {
                            continue;
                        }
                        unsigned x = BBC_LOGPANE_PAD + c * cw + gx;

                        if (bytes == 2u) {
                            ((uint16_t *)s_line)[x] = (uint16_t)ink;
                        } else {
                            s_line[x] = ink;
                        }
                    }
                }
            }
            memcpy(base + (area.y + y) * pitch, s_line, area.w * bytes);
        }
        pg.log_y = end;
        m_dirty = true;
    }

    /* Clear the screen and redraw the frame in full on the next draw. */
    void invalidate(void)
    {
        m_panel_on = false;
        invalidate_pages();
    }

    /* Draw into the page at base, whose state is page number index. */
    void bind(unsigned index, uint8_t *base)
    {
        m_cur = index;
        m_base = base;
    }

    /* The menu as a panel in the middle of the screen, in the largest
     * whole scale of the font that fits. */
    void draw_menu(CBcmFrameBuffer *fb, const bbc_menu_t *menu)
    {
        draw_panel(fb, menu->text, menu->cell, 1);
    }

    /* Any text and cell grid of the menu's size as that panel. With clear
     * set the rest of the screen goes black; otherwise the panel is drawn
     * over the picture. */
    void draw_panel(CBcmFrameBuffer *fb,
                    const char text[BBC_MENU_ROWS][BBC_MENU_COLS + 1],
                    const uint8_t cells[BBC_MENU_ROWS][BBC_MENU_COLS],
                    int clear)
    {
        m_panel_text = text;
        m_panel_cells = cells;
        m_panel_clear = clear;
        m_panel_on = true;
        bbc_overlays_bump(&m_ov, BBC_OVERLAY_PANEL);
        paint_panel(fb);
    }

    /* Bring the page being drawn up to date with the panel on show, if it
     * is behind. */
    void refresh(CBcmFrameBuffer *fb)
    {
        if (m_panel_on && bbc_track_overlay_stale(&m_page[m_cur].track, &m_ov,
                                                  BBC_OVERLAY_PANEL)) {
            paint_panel(fb);
        }
    }

    /* Whether anything was drawn since the last swap; clears the flag. */
    bool take_dirty(void)
    {
        bool d = m_dirty;

        m_dirty = false;
        return d;
    }

    /* Whether the page being drawn lacks the panel on show. */
    bool panel_stale(void) const
    {
        return m_panel_on &&
               bbc_track_overlay_stale(&m_page[m_cur].track, &m_ov,
                                       BBC_OVERLAY_PANEL);
    }

private:
    void paint_panel(CBcmFrameBuffer *fb)
    {
        const char (*text)[BBC_MENU_COLS + 1] = m_panel_text;
        const uint8_t (*cells)[BBC_MENU_COLS] = m_panel_cells;
        int clear = m_panel_clear;
        uint32_t palette[BBC_CANVAS_COLOURS];
        unsigned width = fb->GetWidth();
        unsigned height = fb->GetHeight();
        unsigned pitch = fb->GetPitch();
        unsigned bytes = fb->GetDepth() / 8u;
        uint8_t *base = m_base;
        unsigned cw = m_font.GetCharWidth();
        unsigned ch = m_font.GetCharHeight();
        unsigned border = 8u;
        unsigned scale;
        unsigned panel_w;
        unsigned panel_h;
        unsigned x0;
        unsigned y0;

        if (bytes != 2u && bytes != 4u) {
            return;
        }
        bbc_canvas_palette(palette);
        scale = width / (BBC_MENU_COLS * cw + 2u * border);
        if (height / (BBC_MENU_ROWS * ch + 2u * border) < scale) {
            scale = height / (BBC_MENU_ROWS * ch + 2u * border);
        }
        if (scale == 0u) {
            scale = 1u;
        }
        panel_w = (BBC_MENU_COLS * cw + 2u * border) * scale;
        panel_h = (BBC_MENU_ROWS * ch + 2u * border) * scale;
        if (panel_w > width || panel_w > MAX_LINE_PIXELS ||
            panel_h > height) {
            return;
        }
        x0 = (width - panel_w) / 2u;
        y0 = (height - panel_h) / 2u;
        if (clear) {
            /* The menu takes the whole screen: black round the panel. The
             * panel's own area is left for the rows below to replace, so a
             * redraw does not flash. */
            for (unsigned x = 0; x < panel_w; x++) {
                put_pixel(x, 0u, bytes);
            }
            for (unsigned y = 0; y < height; y++) {
                int beside = y >= y0 && y < y0 + panel_h;

                for (unsigned x = 0; x < width;) {
                    unsigned end = beside && x < x0 ? x0 : width;
                    unsigned n = end - x < panel_w ? end - x : panel_w;

                    if (beside && x == x0) {
                        x += panel_w;
                        continue;
                    }
                    memcpy(base + y * pitch + x * bytes, s_line, n * bytes);
                    x += n;
                }
            }
        }
        for (unsigned y = 0; y < panel_h; y++) {
            unsigned py = y / scale;
            int row = (int)((py - border) / ch);
            unsigned line_y = (py - border) % ch;
            int in_text = py >= border && row < BBC_MENU_ROWS;

            for (unsigned x = 0; x < panel_w; x++) {
                unsigned px = x / scale;
                unsigned col = (px - border) / cw;
                uint32_t rgb = palette[BBC_CANVAS_PAPER(BBC_MENU_CELL_TEXT)];

                if (in_text && px >= border && col < BBC_MENU_COLS) {
                    unsigned cell = cells[row][col] & 0x1Fu;
                    char c = text[row][col];

                    rgb = bbc_canvas_menu_glyph(canvas_glyph, &m_font, c,
                                                (px - border) % cw, line_y)
                              ? palette[BBC_CANVAS_INK(cell)]
                              : palette[BBC_CANVAS_PAPER(cell)];
                }
                put_pixel(x, rgb, bytes);
            }
            memcpy(base + (y0 + y) * pitch + x0 * bytes, s_line,
                   panel_w * bytes);
        }
        bbc_track_overlay_done(&m_page[m_cur].track, &m_ov,
                               BBC_OVERLAY_PANEL);
        m_dirty = true;
    }

    static int same_rect(const bbc_fps_rect_t &a, const bbc_fps_rect_t &b)
    {
        return a.x == b.x && a.y == b.y && a.w == b.w && a.h == b.h;
    }

    /* Black over a margin slot; the picture never reaches one. */
    static void clear_rect(const bbc_fps_surface_t *surface,
                           const bbc_fps_rect_t &r)
    {
        for (unsigned y = r.y; y < r.y + r.h && y < surface->height; y++) {
            memset(surface->base + y * surface->pitch + r.x * surface->bytes,
                   0, r.w * surface->bytes);
        }
    }

    /* Draw the bar from the status view, repainting only the items that
     * differ from what is on the screen. The items are rebuilt when the view
     * changed or the bar's width in cells did. */
    void paint_bar(page_state &pg, uint8_t *base, unsigned pitch, unsigned bytes,
                   unsigned width, unsigned height,
                   const bbc_status_view_t *view,
                   const bbc_statusbar_layout_t &bl)
    {
        bbc_fps_surface_t surface = {base, pitch, bytes, width, height};
        bbc_fps_style_t style = fps_style(bytes);
        unsigned cells = bbc_statusbar_cells(&bl, &style);
        bbc_status_items_t items;
        bbc_statusbar_inks_t inks;
        uint32_t palette[BBC_CANVAS_COLOURS];

        int stale = bbc_track_overlay_stale(&pg.track, &m_ov, BBC_OVERLAY_BAR);

        if (pg.bar_drawn && !stale && cells == pg.bar_cells) {
            return;
        }
        bbc_status_items(view, cells, &items);
        bbc_track_overlay_done(&pg.track, &m_ov, BBC_OVERLAY_BAR);
        if (pg.bar_drawn && cells == pg.bar_cells &&
            bbc_status_items_equal(&items, &pg.bar_items)) {
            return;
        }
        bbc_canvas_palette(palette);
        inks.paper = pack(palette[BBC_CANVAS_PAPER(BBC_MENU_CELL_TEXT)], bytes);
        inks.text = pack(palette[BBC_CANVAS_INK(BBC_MENU_CELL_TEXT)], bytes);
        inks.dim = pack(palette[BBC_CANVAS_INK(BBC_MENU_CELL_DIM)], bytes);
        inks.warn = pack(palette[BBC_CANVAS_INK(BBC_MENU_CELL_OFF)], bytes);
        inks.led[BBC_LED_OFF] = inks.dim;
        inks.led[BBC_LED_GREEN] = pack(palette[2], bytes);
        inks.led[BBC_LED_RED] = pack(palette[1], bytes);
        inks.led[BBC_LED_AMBER] = pack(palette[3], bytes);
        bbc_statusbar_paint(&surface, &style, &inks, &items,
                            pg.bar_drawn && cells == pg.bar_cells ? &pg.bar_items
                                                                : nullptr,
                            &bl);
        pg.bar_items = items;
        pg.bar_cells = cells;
        pg.bar_drawn = 1;
        m_dirty = true;
    }

    bbc_fps_style_t fps_style(unsigned bytes)
    {
        bbc_fps_style_t style = {pack(0xFFFFFFu, bytes),
                                 pack(0xFF0000u, bytes),
                                 pack(0x000000u, bytes),
                                 m_font.GetCharWidth(),
                                 m_font.GetCharHeight(), m_scale,
                                 canvas_glyph, &m_font};

        return style;
    }

    static uint32_t pack(uint32_t rgb, unsigned bytes)
    {
        uint32_t r = (rgb >> 16) & 0xFFu;
        uint32_t g = (rgb >> 8) & 0xFFu;
        uint32_t b = rgb & 0xFFu;

        return bytes == 2u ? ((r >> 3) << 11) | ((g >> 2) << 5) | (b >> 3)
                           : 0xFF000000u | rgb;
    }

    static void put_pixel(unsigned x, uint32_t rgb, unsigned bytes)
    {
        uint32_t r = (rgb >> 16) & 0xFFu;
        uint32_t g = (rgb >> 8) & 0xFFu;
        uint32_t b = rgb & 0xFFu;

        if (bytes == 2u) {
            ((uint16_t *)s_line)[x] =
                (uint16_t)(((r >> 3) << 11) | ((g >> 2) << 5) | (b >> 3));
        } else {
            s_line[x] = 0xFF000000u | rgb;
        }
    }

    void set_colours(unsigned depth, bbc_display_t display)
    {
        for (uint8_t c = 0; c < 8u; c++) {
            uint32_t rgb = bbc_display_rgb(display, bbc_video_rgb(c));
            uint32_t r = (rgb >> 16) & 0xFFu;
            uint32_t g = (rgb >> 8) & 0xFFu;
            uint32_t b = rgb & 0xFFu;

            m_colour[c] = depth == 16u
                              ? ((r >> 3) << 11) | ((g >> 2) << 5) | (b >> 3)
                              : 0xFF000000u | (r << 16) | (g << 8) | b;
        }
        m_depth = depth;
        m_display = display;
        invalidate_pages();
    }

    void invalidate_pages(void)
    {
        for (page_state &pg : m_page) {
            pg.out_w = 0;
            pg.out_h = 0;
            bbc_track_invalidate(&pg.track);
        }
    }

    CCharGenerator m_font;
    page_state m_page[2];
    bbc_overlays_t m_ov = {};
    bool m_dirty = false;
    bool m_panel_on = false;
    int m_panel_clear = 0;
    const char (*m_panel_text)[BBC_MENU_COLS + 1] = nullptr;
    const uint8_t (*m_panel_cells)[BBC_MENU_COLS] = nullptr;
    unsigned m_cur = 0;
    uint8_t *m_base = nullptr;
    uint32_t m_colour[8] = {};
    unsigned m_depth = 0;
    bbc_display_t m_display = BBC_DISPLAY_GENERIC;
    unsigned m_map_out = 0;
    unsigned m_map_src = 0;
    bbc_layout_t m_lay = {};
    unsigned m_scale = 1;
    bbc_fps_rect_t m_log_area = {0, 0, 0, 0}; /* the repaint in progress */
    unsigned m_log_n = 0;       /* the rows of text it paints */
};

static presenter s_presenter;
static CBcmFrameBuffer *s_screen;

/* Point the presenter at the page to draw into. */
static void screen_bind(void)
{
    if (s_display.paged()) {
        s_presenter.bind(s_display.back_index(), s_display.back());
    }
}

/* A field paced by the display has been drawn: ask for its page at once, so
 * the request has all the time there is before the sync, and return when the
 * loop should wake for that sync. A field that missed the sync it was meant
 * for is counted as dropped and is not shown: the next field is run at once
 * and drawn over it, so the machine keeps time and the display loses one
 * picture. Two fields in a row are never dropped. */
static uint64_t vsync_begin(int *late, uint64_t *over_us)
{
    uint64_t t = now_us();

    *late = 0;
    *over_us = 0;
    if (bbc_pace_fresh(&s_pace, t) && t >= bbc_pace_next_sync(&s_pace)) {
        *late = 1;
        *over_us = t - bbc_pace_next_sync(&s_pace);
        s_dropped++;
        while (t >= bbc_pace_next_sync(&s_pace)) {
            bbc_pace_coast(&s_pace);
        }
        if (!s_vsync_skipped) {
            s_vsync_skipped = 1;
            return t;
        }
    }
    s_vsync_skipped = 0;
    if (s_presenter.take_dirty() && !s_display.request()) {
        screen_bind();
    }
    return bbc_pace_fresh(&s_pace, t) ? bbc_pace_wake_at(&s_pace, t) : t;
}

/* End that pass once the loop has slept: wait for the sync when one is due
 * and there is the lead for it, else take it as having come on time. Either
 * way the page asked for is then the one on show. */
static void vsync_finish(void)
{
    uint64_t t = now_us();
    int ok = 1;

    if (s_vsync_skipped) {
        return;
    }
    if (!bbc_pace_fresh(&s_pace, t) || bbc_pace_wait_due(&s_pace, t)) {
        ok = s_display.pending() ? s_display.settle(~0u)
                                 : s_display.wait_sync();
        if (ok) {
            (void)bbc_pace_sync(&s_pace, s_display.last_sync_us());
        } else {
            s_vsync = 0;
        }
    } else {
        (void)s_display.settle(0);
        bbc_pace_coast(&s_pace);
    }
    screen_bind();
}

/* Show what was drawn since the last call, in the next vertical blank. With
 * defer set the swap is only asked for and the caller goes on to wait for
 * its next field; screen_settle() must run before anything is drawn. */
static void screen_flush(int defer = 0)
{
    if (s_display.paged() && s_presenter.take_dirty()) {
        if (defer) {
            if (s_display.request()) {
                return;
            }
        } else if (s_display.swap()) {
            (void)bbc_pace_sync(&s_pace, s_display.last_sync_us());
        }
        screen_bind();
    }
}

/* Finish a deferred swap: free the old page and draw into it from here on. */
static void screen_settle(void)
{
    if (s_display.pending()) {
        (void)s_display.settle(s_pace.period_us);
        screen_bind();
    }
}

/* Read the machine's front panel and return the bar's row, or nullptr while
 * the Activity setting keeps the bar hidden. *changed is set when what is
 * drawn differs from the last call. */
static const bbc_status_view_t *status_bar(int *changed)
{
    static int was_shown;
    acorn_status_t machine;
    uint64_t now = now_us();
    int shown;

    acorn_machine_status(s_machine, &machine);
    s_status_live.power = 1;
    s_status_live.speed_pct = s_rate.speed_pct;
    s_status_live.fps_x10 = s_rate.fps_x10;
    s_status_live.late = s_rate.late_last;
    s_status_live.throttled = s_thermal.throttled != 0;
    s_status_live.undervolt = (s_power_flags & BBC_THROTTLE_UNDERVOLT) != 0u;
    s_status_live.guarded = s_guarded != 0;
    s_status_live.muted = s_no_sound != 0;
    s_status_live.viewer = bbc_remote_serving() != 0;
    s_status_live.control = bbc_control_clients() != 0u;
    s_status_live.debugger = s_held != 0;
    s_status_live.warp = bbc_status_warp(s_rate.speed_pct) != 0;
    s_status_live.overclock = (uint8_t)bbc_overclock_ratio(s_overclock);
    s_status_live.tube = acorn_machine_tube(s_machine) != nullptr;
    s_status_live.stick[0] = bbc_status_stick(&s_stick_sent[0]);
    s_status_live.stick[1] = bbc_status_stick(&s_stick_sent[1]);
    *changed = bbc_status_update(&s_status, &machine, &s_status_live, now);
    shown = s_bar == BBC_STATUSBAR_ON ||
            bbc_status_busy(&s_status, now, BBC_STATUS_LINGER_US);
    if (shown != was_shown) {
        was_shown = shown;
        *changed = 1;
    }
    s_bar_shown = shown;
    if (*changed) {
        s_bar_gen++;
    }
    return shown ? &s_status.view : nullptr;
}

static void present_menu_now(void)
{
    s_menu_dirty = 1;
    bbc_menu_render(&s_menu);
    if (s_screen != nullptr) {
        screen_settle();
        s_presenter.draw_menu(s_screen, &s_menu);
        screen_flush();
    }
    remote_canvas();
    s_menu_dirty = 1;
    if (!s_menu_open) {
        /* A note over the running machine, as the control port's apply
         * puts up: every page is cleared of it when the machine draws. */
        s_menu_closed = 1;
    }
}

static int overlay_has(int ikn)
{
    return elk_key_from_bbc_ikn(ikn) != ELK_KEY_NONE;
}

static void present_overlay_now(void)
{
    if (s_screen != nullptr) {
        screen_settle();
        s_presenter.draw_panel(s_screen, s_overlay_text, s_overlay_cell, 0);
        screen_flush();
    }
    s_overlay_remote_dirty = 1;
    remote_canvas();
}

#define CASE_CARD_WAIT_US 10000000u
#define CASE_CUT_DELAY_US 1500000u

/* Fills the panel with a title and a line of text, centred. */
static void case_panel(const char *title, const char *line)
{
    const int row = BBC_MENU_ROWS / 2 - 1;

    for (int r = 0; r < BBC_MENU_ROWS; r++) {
        memset(s_overlay_text[r], ' ', BBC_MENU_COLS);
        s_overlay_text[r][BBC_MENU_COLS] = '\0';
    }
    memset(s_overlay_cell, BBC_MENU_CELL_TEXT, sizeof(s_overlay_cell));
    memset(s_overlay_cell[row], BBC_MENU_CELL_TITLE, BBC_MENU_COLS);
    const char *rows[2] = {title, line};
    for (int i = 0; i < 2; i++) {
        size_t n = strlen(rows[i]);

        if (n > (size_t)BBC_MENU_COLS) {
            n = BBC_MENU_COLS;
        }
        memcpy(s_overlay_text[row + i * 2] + (BBC_MENU_COLS - n) / 2, rows[i], n);
    }
    if (s_screen != nullptr) {
        screen_settle();
        s_presenter.draw_panel(s_screen, s_overlay_text, s_overlay_cell, 1);
        screen_flush();
    }
    s_overlay_open = 1;
    s_overlay_remote_dirty = 1;
    remote_canvas();
}

/* The power switch or button asked for a shutdown. Everything reaches the
 * card, the card is unmounted, and the power latch drops so the case cuts
 * power; with no latch the board stays here, idle, for the user to switch
 * off. A card write that will not finish keeps the latch held: power is
 * never cut under a write. */
#define CASE_HALT_US 3000000u /* as long as a halt takes */

static void case_wait(uint64_t us)
{
    for (uint64_t until = now_us() + us; now_us() < until;) {
        CScheduler::Get()->Yield();
    }
}

static void case_shutdown(void)
{
    int stuck;
    /* Asked for over the control port, not by the case's own button. */
    const int by_request = (s_case_virtual & 1u) != 0u;

    /* Nothing returns to the poll from here: serial text is sent as it is
     * written, the hold line goes back up if an acknowledgement had it down,
     * and the LED is lit, not mid-flash. */
    bbc_circle_serial_queue(0);
    s_case_ack_us = 0;
    case_hold_set(0, bbc_case_hold_active(&s_case, 0, BBC_CASE_PHASE_RUN));
    if (s_case.led.pin != BBC_CASE_NO_PIN) {
        bbc_circle_pin_write(s_case.led.pin, s_case.led.active_high != 0);
    }
    log_notice(BBC_NOTICE_MACHINE, "case: shutting down");
    for (int drive = 0; drive < BBC_CONFIG_DRIVES; drive++) {
        (void)flush_disc(drive);
    }
    (void)flush_mmb();
    (void)flush_nvram();
    bbc_circle_log_note("case: shutdown");
    save_log();
    card_queue_close(&s_cq);
    stuck = card_queue_drain(&s_cq, CASE_CARD_WAIT_US) != 0;
    if (stuck) {
        log_notice(BBC_NOTICE_ERROR, "case: card writes did not finish");
        case_panel("Card busy", "A write did not finish: do not cut power");
    } else {
        bbc_circle_sd_unmount();
        case_panel("Safe to power off",
                   s_case.hold.pin != BBC_CASE_NO_PIN
                       ? "The case cuts power now"
                       : "Switch the power off");
    }
    /* The LED stays lit while the message is read: on a RetroFlag board it
     * is the serial transmit pin, and the case takes that line going low as
     * the board having stopped. */
    for (uint64_t until = now_us() + CASE_CUT_DELAY_US; now_us() < until;) {
        CScheduler::Get()->Yield();
    }
    if (!stuck) {
        if (s_case.hold2.pin != BBC_CASE_NO_PIN) {
            if (by_request) {
                /* The board was not told by its own button: hold its
                 * software button line for a long press. */
                case_hold_set(1, bbc_case_hold_active(&s_case, 1, BBC_CASE_PHASE_CUT));
                case_wait(BBC_CASE_CUT_PULSE_MS * 1000u);
                case_hold_set(1, 0);
            }
            /* The board cuts power when the hold line falls, and expects
             * that as late as a halting board would show it. */
            case_wait(CASE_HALT_US);
        }
        case_hold_set(0, bbc_case_hold_active(&s_case, 0, BBC_CASE_PHASE_CUT));
        if (s_case.led.pin != BBC_CASE_NO_PIN) {
            bbc_circle_pin_write(s_case.led.pin, s_case.led.active_high == 0);
        }
    }
    for (;;) {
        CScheduler::Get()->Yield();
        bbc_circle_sleep_until(now_us() + FIELD_US);
    }
}

/* The Acorn keyboard with the PC key for each key, over the picture. The
 * machine keeps running; the picture below stays as it was. */
static void open_overlay(void)
{
    static const unsigned char none[6] = {0, 0, 0, 0, 0, 0};

    bbc_keymap_usb_report(&s_usb_keys, 0, none, machine_key, nullptr);
    bbc_keysym_release_all(&s_remote_keys, machine_key, nullptr);
    bbc_break_clear(&s_chord);
    int electron = acorn_machine_kind(s_machine) == ACORN_ELECTRON;

    if (s_input_source == BBC_INPUT_USB) {
        bbc_pckbd_render(s_overlay_text, s_overlay_cell,
                         bbc_pckbd_variant(&s_pckbd_seen, none),
                         electron ? overlay_has : nullptr,
                         electron ? "Your keyboard on the Electron"
                                  : "Your keyboard on the BBC");
    } else {
        bbc_kbdlay_render(s_overlay_text, electron ? overlay_has : nullptr,
                          electron ? "Electron keyboard" : "BBC keyboard");
        memset(s_overlay_cell, BBC_MENU_CELL_TEXT, sizeof(s_overlay_cell));
        memset(s_overlay_cell[0], BBC_MENU_CELL_TITLE, BBC_MENU_COLS);
    }
    s_overlay_open = 1;
    log_notice(BBC_NOTICE_INPUT, "live: keyboard overlay open");
    present_overlay_now();
}

static void report_draw(void)
{
    if (s_report_firstrun) {
        bbc_remote_describe(s_report_remote, sizeof(s_report_remote));
        bbc_report_firstrun(s_report_text, s_report_cell,
                            bbc_config_model_title(s_config.machine),
                            s_report_remote);
        s_report_pages = 1;
    } else {
        s_report_pages = bbc_report_layout(
            s_report_text, s_report_cell, "Start-up problems", s_report_page,
            s_machine != nullptr ? "Press any key to continue"
                                 : "Press any key to open the menu");
    }
    s_report_dirty = 1;
    s_report_screen_dirty = 1;
}

/* Show the problems found while starting, if there are any. */
static void report_open(void)
{
    if (bbc_problems_count() == 0u) {
        return;
    }
    bbc_break_clear(&s_chord);
    s_report_page = 0;
    /* No machine for want of a system ROM: say where ROMs go. */
    s_report_firstrun = s_machine == nullptr &&
                        (bbc_problems_has(BBC_PROB_ROM_SYSTEM_MISSING) ||
                         bbc_problems_has(BBC_PROB_ROM_SYSTEM_SIZE) ||
                         bbc_problems_has(BBC_PROB_ROM_SYSTEM_BAD));
    s_report_until = now_us() + (uint64_t)REPORT_SECONDS * 1000000u;
    s_report_open = 1;
    log_notice(BBC_NOTICE_MENU, "live: start-up report open");
    report_draw();
}

/* A key, or the timeout: the next page, then the machine or the menu. */
static void report_key(void)
{
    if (s_report_page + 1u < s_report_pages) {
        s_report_page++;
        s_report_until = now_us() + (uint64_t)REPORT_SECONDS * 1000000u;
        report_draw();
        return;
    }
    /* Keys still held are not pressed on the machine. */
    s_usb_keys.modifiers = s_last_report.modifiers;
    memcpy(s_usb_keys.keys, s_last_report.keys, 6u);
    s_report_open = 0;
    s_menu_dirty = 1;
    s_presenter.invalidate();
    log_notice(BBC_NOTICE_MENU, "live: start-up report closed");
}

static void close_overlay(void)
{
    hold_closing_keys();
    s_overlay_open = 0;
    log_notice(BBC_NOTICE_INPUT, "live: keyboard overlay closed");
    s_presenter.invalidate();
}

/* Called once at the start of every field. It does nothing; the QEMU speed
 * check (tools/qemu-plugins/perfprof.c) counts instructions between its
 * calls. */
extern "C" __attribute__((noinline)) void bbc_perf_mark(void)
{
    __asm__ volatile("");
}

static bbc_fastfwd_t bbc_live_fastfwd_mode(void)
{
    return s_ff_hold != 0u ? BBC_FASTFWD_UNLIMITED : s_config.fastfwd;
}

/* The configured mode changed: keep the menu in step and say so. */
static void fastfwd_set(bbc_fastfwd_t mode)
{
    s_config.fastfwd = mode;
    bbc_menu_set_fastfwd(&s_menu, mode);
    log_notice(BBC_NOTICE_MENU, "live: fast forward %s", bbc_fastfwd_name(mode));
}

/* Page Up steps through off, 2x, 4x and unlimited. */
static void fastfwd_cycle(void)
{
    fastfwd_set((bbc_fastfwd_t)((s_config.fastfwd + 1) % BBC_FASTFWD_COUNT));
}

void bbc_live_set_fastfwd(int mode)
{
    if ((unsigned)mode < BBC_FASTFWD_COUNT) {
        fastfwd_set((bbc_fastfwd_t)mode);
    }
}

int bbc_live_fastfwd(void)
{
    return (int)bbc_live_fastfwd_mode();
}

/* Console text queued from any core goes into the log pane. */
static void take_console(void)
{
    char text[256];
    size_t n;

    while ((n = bbc_circle_console_take(text, sizeof(text))) > 0u) {
        bbc_logpane_put(&s_logpane, text, n);
    }
}

void bbc_live_run(const bbc_live_devices &dev)
{
    CBcmFrameBuffer *fb =
        dev.screen != nullptr ? dev.screen->GetFrameBuffer() : nullptr;
    s_shot_fb = fb;
    if (fb != nullptr) {
        s_display_w = fb->GetWidth();
        s_display_h = fb->GetHeight();
    }
    uint64_t next;
    uint64_t stats_start;
    unsigned fields = 0;
    unsigned changed_fields = 0; /* fields in the window that drew a new picture */
    uint32_t last_changed = 0;
    uint64_t window_start_us = now_us();
    unsigned log_fields = 0; /* fields since boot, for the timed log saves */
    unsigned reboot_fields = 0;
    unsigned late = 0;
    uint64_t field_start;
    uint64_t worst_busy = 0;
    /* Busiest field in which the machine ran: what the overrun guard judges. */
    uint64_t worst_run = 0;
    uint64_t worst_start = 0;
    int presented;
    int resynced;
    unsigned fps_why = 0; /* why the counter's second has a late field */
    uint64_t vsync_over;
    int machine_ran;
    int fps_shown = 0;
    live_sound *sound = nullptr;
    size_t audio;
    int have_file;

    s_serial = dev.serial;
    s_mmb_async = bbc_circle_add_worker(card_worker) == 0;
    {
        card_io_t io = {card_io_replace, card_io_make_dir, card_io_error, card_io_wake,
                        card_io_now, card_io_yield, nullptr};

        card_queue_init(&s_cq, &io, s_mmb_async);
    }
    log_notice(BBC_NOTICE_MACHINE, "live: card access on core %s", s_mmb_async ? "3" : "0");
    log_notice(BBC_NOTICE_NETWORK, "%s", bbc_wifi_driver_line());
    bbc_canvas_palette(s_canvas_palette);
    bbc_boot_status("Reading settings");
    bbc_control_recover();
    have_file = read_config(&s_config);
    s_levels = s_config.notice;
    s_levels_set = 1;
    bbc_circle_host(&s_host);
    fan_start();
    case_start();
    bbc_menu_init(&s_menu, &s_config, card_list, nullptr);
    bbc_menu_set_reader(&s_menu, card_read, nullptr);
    bbc_menu_set_busy(&s_menu, busy_note, nullptr);
    s_screen = fb;
    s_presenter.bind(0, fb != nullptr ? (uint8_t *)(uintptr_t)fb->GetBuffer()
                                      : nullptr);
    board_info();
    cpu_clock_apply();
    bbc_boot_status("Building the machine");
    s_machine = build_machine(&s_config);
    tube_attach(s_machine);
    audio_attach(s_machine);
    bbc_control_set_machine(s_machine, bbc_config_model_id(s_config.machine));
    bbc_control_set_media(&s_media_ops);
    bbc_control_set_screen(&s_screen_ops);
    bbc_control_set_menu(&s_ctl_menu_ops);
    bbc_control_set_config(&s_ctl_config_ops);
    bbc_control_set_health(&s_health);
    if (s_machine == nullptr && !have_file) {
        /* Not a card for the live machine. */
        return;
    }
    {
        char err[BBC_MENU_COLS + 1];

        bbc_boot_status("Loading discs");
        bbc_problems_clear_source(BBC_PROB_SRC_MEDIA);
        (void)load_discs(&s_config, err, sizeof(err));
        (void)load_mmb(&s_config, err, sizeof(err));
        if (load_tape_noted(s_config.tape, err, sizeof(err)) != 0) {
            log_notice(BBC_NOTICE_ERROR, "live: %s", err);
        }
        bbc_menu_set_mmb(&s_menu, &s_config.mmb);
    }
    log_problems();
    nvram_rebase();
    if (s_machine != nullptr) {
        acorn_machine_reset(s_machine, BBC_MACHINE_RESET_COLD);
        autoboot_start();
        if (fb != nullptr) {
            log_notice(BBC_NOTICE_MACHINE, "live: %s running, screen %ux%u depth %u",
                       bbc_config_model_title(s_config.machine), fb->GetWidth(),
                       fb->GetHeight(), fb->GetDepth());
        } else {
            log_notice(BBC_NOTICE_MACHINE, "live: %s running, headless: no display",
                       bbc_config_model_title(s_config.machine));
        }
    } else {
        open_menu();
    }
    report_open();

    if (s_config.net.remote || s_config.control.on) {
        remote_apply();
        if (s_config.net.wait) {
            s_boot_dev = &dev;
            (void)bbc_netwatch_boot_wait(s_config.net.wait_timeout, boot_wait_skip);
            discard_input();
        }
    }

#ifndef BBC_QEMU
    /* Before the sound starts, so its queue does not run dry meanwhile. */
    bbc_boot_hold(BOOT_OWL_MS);
#endif
#ifdef BBC_QEMU
    log_notice(BBC_NOTICE_MACHINE, "live: QEMU has no HDMI sound; running silent");
#else
    sound = new live_sound(dev.interrupt);
    if (sound != nullptr) {
        memset(s_field_audio, 0, sizeof(s_field_audio));
        sound->push(s_field_audio, 2u * AUDIO_FIELD);
        if (!sound->Start()) {
            log_notice(BBC_NOTICE_MACHINE, "live: no HDMI sound; running silent");
            delete sound;
            sound = nullptr;
        }
    }
#endif

    bbc_boot_end();
    bbc_logpane_init(&s_logpane);
    bbc_circle_console_pane(1);
    if (s_display.open(fb)) {
        log_notice(BBC_NOTICE_MENU, "live: display has two pages");
    } else {
        log_notice(BBC_NOTICE_MENU, "live: display has one page");
    }
    /* open() may have replaced the buffer or, after a failed attempt, moved
     * it: draw by what the display now holds. */
    fb = s_display.fb();
    s_screen = fb;
    s_shot_fb = fb;
    s_presenter.bind(s_display.back_index(), s_display.back());
    s_vsync = 0;
    bbc_pace_init(&s_pace);
    if (s_display.paged()) {
        unsigned syncs = 0;

        while (syncs < 24u && s_display.wait_sync()) {
            (void)bbc_pace_sync(&s_pace, s_display.last_sync_us());
            syncs++;
        }
        s_vsync = syncs == 24u && bbc_pace_usable(&s_pace);
        log_notice(BBC_NOTICE_MENU, "live: vertical sync %s, period %u us%s",
                   s_vsync ? "paces the loop" : "not used", s_pace.period_us,
                   bbc_pace_locked(&s_pace) ? " (50 Hz)" : "");
    }
    if (s_report_open) {
        /* The owl and the network wait came first: time the report from here
         * and draw it on the cleared screen. */
        s_report_until = now_us() + (uint64_t)REPORT_SECONDS * 1000000u;
        s_report_screen_dirty = 1;
        s_report_dirty = 1;
    }
    s_no_sound = sound == nullptr;
    next = now_us();
    stats_start = next;
    int stop_drawn = 0;
    bbc_statusbar_mode_t bar_mode = s_bar;
    bbc_circle_serial_queue(1);
    for (;;) {
        uint64_t now;

        bbc_circle_serial_pump();
        int was_open = s_menu_open;
        int was_overlay = s_overlay_open;
        int vsync_pass = 0;
        int repeated = 0;

        bbc_perf_mark();
        field_start = now_us();
        presented = 0;
        resynced = 0;
        vsync_over = 0;
        machine_ran = 0;

        card_queue_poll(&s_cq);
        take_console();
        write_back_mmb();
        if (log_fields <= LOG_SAVE_SECOND && (++log_fields == LOG_SAVE_FIRST ||
                                              log_fields == LOG_SAVE_SECOND) &&
            !s_menu_open) {
            /* A card pulled from a Pi with no keyboard still has a log.
             * Not while the menu is open: opening it saved the log. */
            save_log();
        }
        if (s_machine != nullptr && bbc_ntp_take_correction()) {
            (void)acorn_machine_rtc_set_unix(s_machine, bbc_ntp_machine_time());
        }
        if (bbc_netwatch_log_due()) {
            /* The reason is on the card when the network came up late or not at all. */
            save_log();
        }
        if (dev.usb != nullptr) {
            (void)dev.usb->UpdatePlugAndPlay();
        }
        attach_keyboard(dev);
        pads_attach(dev.devices);
        mouse_attach(dev.devices);
        if (bbc_control_reboot_due() && ++reboot_fields >= REBOOT_FIELDS) {
            restart_board();
        }
        drain_keys(now_us());
        drain_pads();
        drain_remote();
        case_poll(now_us());
        if (bbc_break_tick(&s_chord) == BBC_BREAK_MENU) {
            toggle_menu();
        }
        if (s_menu_open && fields % REMOTE_INFO_FIELDS == 0u) {
            remote_info();
        }
        if (s_menu_open) {
            bbc_joy_live_t live;

            memset(&live, 0, sizeof(live));
            for (unsigned i = 0; i < 2; i++) {
                (void)pads_poll(i, &live.pad[i]);
            }
            if (memcmp(&live, &s_menu.joy_live, sizeof(live)) != 0) {
                bbc_menu_set_joy(&s_menu, &live);
                s_menu_dirty = 1;
            }
        }
        if (fields >= KEYBOARD_WAIT_FIELDS && fields % REMOTE_INFO_FIELDS == 0u) {
            keyboard_note(dev);
        }
        if (s_report_open && s_machine != nullptr && now_us() >= s_report_until) {
            report_key();
        }
        if (s_report_open) {
            /* The machine has not started: silent, with the report up. */
            memset(s_field_audio, 0, 2u * AUDIO_FIELD * sizeof(s_field_audio[0]));
            audio = AUDIO_FIELD;
            if (bbc_control_enabled()) {
                bbc_control_tick();
            }
            if (s_report_firstrun && fields % REMOTE_INFO_FIELDS == 0u) {
                /* The address appears once the network is up. */
                char now_remote[sizeof(s_report_remote)];

                bbc_remote_describe(now_remote, sizeof(now_remote));
                if (strcmp(now_remote, s_report_remote) != 0) {
                    report_draw();
                }
            }
            remote_canvas();
            if (s_report_screen_dirty && s_screen != nullptr) {
                s_presenter.draw_panel(s_screen, s_report_text, s_report_cell, 1);
                s_report_screen_dirty = 0;
            } else {
                s_presenter.refresh(fb);
            }
        } else if (s_menu_open) {
            /* The machine stands still and the sound is silent. */
            memset(s_field_audio, 0, 2u * AUDIO_FIELD * sizeof(s_field_audio[0]));
            audio = AUDIO_FIELD;
            if (bbc_control_enabled()) {
                bbc_control_tick();
            }
            remote_canvas();
            if (s_menu_dirty) {
                bbc_menu_render(&s_menu);
                if (fb != nullptr) {
                    s_presenter.draw_menu(fb, &s_menu);
                }
                s_menu_dirty = 0;
            } else {
                s_presenter.refresh(fb);
            }
        } else if (s_vsync && bbc_live_fastfwd_mode() == BBC_FASTFWD_OFF &&
                   !s_overlay_open && s_machine != nullptr &&
                   !bbc_break_holding(&s_chord) &&
                   (vsync_pass = 1, bbc_pace_decide(&s_pace) ==
                                       BBC_PACE_REPEAT)) {
            /* The display is ahead of the machine: it shows the last field
             * again and the sound has nothing new to take. */
            if (bbc_control_enabled()) {
                bbc_control_tick();
            }
            repeated = 1;
            presented = 1;
            audio = 0;
            s_shown_twice++;
        } else if (bbc_break_holding(&s_chord)) {
            /* BREAK held: the machine stands still, as in reset. */
            memset(s_field_audio, 0, 2u * AUDIO_FIELD * sizeof(s_field_audio[0]));
            audio = AUDIO_FIELD;
            if (bbc_control_enabled()) {
                bbc_control_tick();
            }
        } else {
            /* The flag covers a close late in the last field, as the
             * control port's is. */
            if (was_open || s_menu_closed || (was_overlay && !s_overlay_open)) {
                s_menu_closed = 0;
                s_presenter.invalidate();
                stop_drawn = 0;
            }
            int ran = 1;

            unsigned burst = bbc_fastfwd_fields(bbc_live_fastfwd_mode(), s_field_us);
            unsigned done = 0;

            while (done < burst) {
                if (bbc_control_enabled()) {
                    ran = bbc_control_field();
                } else {
                    acorn_machine_run_field(s_machine);
                }
                if (!ran) {
                    break;
                }
                done++;
                if (done < burst) {
                    /* Only the last field of a burst is presented. */
                    (void)acorn_machine_take_audio_stereo(s_machine, s_field_audio,
                                                          AUDIO_RING);
                    /* Stop when another field like these would pass the
                     * budget, whatever the last burst cost. */
                    uint64_t spent = now_us() - field_start;

                    if (spent + spent / done > BBC_FASTFWD_BUDGET_US) {
                        break;
                    }
                }
            }
            if (done > 0u) {
                uint64_t spent = now_us() - field_start;

                s_field_us = (unsigned)(spent / done);
            }
            machine_ran = (int)done;
            /* A pause part way through a burst still presents the fields run. */
            ran = done > 0u;
            s_held = !ran;
            if (ran) {
                audio = acorn_machine_take_audio_stereo(s_machine, s_field_audio,
                                                        AUDIO_RING);
                if (burst > 1u) {
                    /* Sound is muted while fast forwarding. */
                    memset(s_field_audio, 0, 2u * AUDIO_FIELD * sizeof(s_field_audio[0]));
                    audio = AUDIO_FIELD;
                }
                write_back_discs();
                write_back_tape();
                write_back_nvram();
            } else {
                /* A debugger holds the machine: silent, and the screen
                 * shows where it stopped. */
                memset(s_field_audio, 0,
                       2u * AUDIO_FIELD * sizeof(s_field_audio[0]));
                audio = AUDIO_FIELD;
            }
            const bbc_status_view_t *bar = nullptr;
            int bar_changed = 0;

            if (s_bar != BBC_STATUSBAR_OFF) {
                bar = status_bar(&bar_changed);
            } else {
                s_bar_shown = 0;
            }
            if (s_bar != bar_mode) {
                /* A held machine is redrawn so the bar goes or comes. */
                bar_mode = s_bar;
                bar_changed = 1;
            }
            if (s_overlay_open) {
                /* The picture below the overlay stays as it was. */
                remote_canvas();
                s_presenter.refresh(fb);
            } else if (ran || stop_drawn < 2 || bar_changed) {
                /* A held machine is drawn twice, once into each page. */
                stop_drawn = ran ? 0 : (bar_changed ? 1 : stop_drawn + 1);
                acorn_machine_render(s_machine, &s_frame);

                presented = fb == nullptr ? 1 : s_presenter.draw(
                    fb, &s_frame, s_config.show_fps ? &s_fps : nullptr,
                    s_picture,
                    s_display_type, bar, bar_changed);
                if (fb != nullptr && presented && s_config.show_fps) {
                    s_presenter.draw_fps(fb, &s_fps);
                }
                remote_canvas();
            }
            if (fb != nullptr && !s_overlay_open) {
                s_presenter.draw_log(fb, &s_logpane);
            }
        }
        if (sound != nullptr && !repeated) {
            sound->push(s_field_audio, audio);
        }

        if (vsync_pass && s_vsync) {
            next = vsync_begin(&resynced, &vsync_over);
        } else {
            next += FIELD_US;
        }
        now = now_us();
        if (now - field_start > worst_busy) {
            worst_busy = now - field_start;
            if (s_eco_on && bbc_eco_field_over((unsigned)worst_busy, FIELD_US)) {
                bbc_circle_cpu_raise();
            }
        }
        if (machine_ran > 0) {
            if (now - field_start > worst_run) {
                worst_run = now - field_start;
            }
            governor_field((unsigned)(now - field_start));
        }
        if (!(vsync_pass && s_vsync) && now > next + 5u * FIELD_US) {
            /* Too far behind to catch up: start timing again from now. */
            late++;
            resynced = 1;
            next = now;
        }
        if (!(vsync_pass && s_vsync)) {
            screen_flush(1);
        }
        /* The remote display's network tasks run while the loop waits,
         * and get one pass each field even when it is behind. Each pass is
         * short; how late the next field starts shows whether they keep it
         * so. */
        CScheduler::Get()->Yield();
        now = now_us();
        while (now < next) {
            bbc_circle_sleep_until(next);
            CScheduler::Get()->Yield();
            bbc_circle_serial_pump();
            now = now_us();
            case_poll(now);
        }
        if (vsync_pass && s_vsync) {
            vsync_finish();
            now = now_us();
            next = now;
            if (vsync_over > worst_start) {
                worst_start = vsync_over;
            }
        } else {
            screen_settle();
        }
        if (now - next > worst_start) {
            worst_start = now - next;
        }
        if (s_config.show_fps != fps_shown) {
            fps_shown = !fps_shown;
            log_notice(BBC_NOTICE_MENU, "live: frame rate counter %s", fps_shown ? "on" : "off");
        }
        /* The counter runs only while the machine is on the screen. */
        if (s_menu_open || !s_config.show_fps) {
            bbc_fps_reset(&s_fps);
        } else {
            /* A field dropped at its sync was drawn but never shown. */
            int dropped = vsync_pass && s_vsync && resynced;
            int shown = presented && !dropped;
            int late_start = now - next > FIELD_LATE_US;
            int was_red = s_fps.red;
            int changed = bbc_fps_field(&s_fps, now, machine_ran, shown,
                                        resynced || !shown || late_start);

            if (dropped) {
                fps_why |= 1u;
            } else if (resynced) {
                fps_why |= 2u;
            }
            if (!presented) {
                fps_why |= 4u;
            }
            if (late_start) {
                fps_why |= 8u;
            }
            if (changed) {
                if (s_fps.red && !was_red) {
                    log_notice(BBC_NOTICE_TIMING,
                               "live: counter red:%s%s%s%s",
                               (fps_why & 1u) ? " field missed its sync" : "",
                               (fps_why & 2u) ? " timing restarted" : "",
                               (fps_why & 4u) ? " field not drawn" : "",
                               (fps_why & 8u) ? " field started late" : "");
                }
                fps_why = 0;
            }
            if (changed || s_fps.text2[0] == '\0') {
                hud_clock();
            }
        }
        /* Counted with the bar off too: the control port reports it. */
        if (s_menu_open) {
            bbc_status_rate_reset(&s_rate);
        } else {
            int shown = presented && !(vsync_pass && s_vsync && resynced);

            (void)bbc_status_rate_field(&s_rate, now, machine_ran, shown,
                                        resynced || !shown ||
                                            now - next > FIELD_LATE_US);
        }
        bbc_circle_cpu_update();
        s_field_serial++;
        if (s_frame.changed_serial != last_changed) {
            last_changed = s_frame.changed_serial;
            changed_fields++;
        }
        if (++fields == STATS_FIELDS) {
            unsigned mhz;
            unsigned celsius;
            bbc_thermal_reading_t thermal;

            bbc_circle_cpu_status(&mhz, &celsius);
            if (now > window_start_us) {
                s_refresh_x10 = (unsigned)((uint64_t)fields * 10000000u / (now - window_start_us));
            }
            window_start_us = now;
            s_health.fields = fields;
            s_health.changed_fields = changed_fields;
            changed_fields = 0;
            s_health.window++;
            s_health.busiest_us = (uint32_t)worst_busy;
            s_health.late_us = (uint32_t)worst_start;
            s_health.resyncs = late;
            if (s_overclock == BBC_OVERCLOCK_OFF) {
                bbc_guard_init(&s_guard);
            } else if (bbc_guard_judge(&s_guard,
                                       machine_ran > 0 && bbc_live_fastfwd_mode() == BBC_FASTFWD_OFF,
                                       late, (unsigned)worst_run)) {
                guard_step_down();
            }
            const unsigned underruns = sound != nullptr ? sound->take_underruns() : 0u;
            s_health.underruns = underruns;
            s_health.pages = s_display.paged() ? 2u : 1u;
            s_health.vsync = s_vsync != 0;
            s_health.swaps = (uint32_t)s_display.swaps();
            s_health.shown_twice = (uint32_t)s_shown_twice;
            s_health.dropped = (uint32_t)s_dropped;
            s_health.vsync_period_us = s_pace.measured != 0u ? s_pace.period_us : 0u;
            s_health.swap_latency_max_us = s_display.max_latency_us();
            s_health.clock_mhz = mhz;
            s_health.temp_c = celsius;
            s_health.free_kb = bbc_circle_free_kb();
            thermal = bbc_thermal_update(&s_thermal, mhz, s_board.arm_max_mhz);
            fan_reading(celsius);
            bbc_stats_t stats;
            char line[BBC_STATS_LINE_MAX];

            stats.fields = fields;
            stats.window_ms = (unsigned)((now - stats_start) / 1000u);
            stats.busiest_us = (unsigned)worst_busy;
            stats.late_us = (unsigned)worst_start;
            stats.resyncs = late;
            stats.underruns = underruns;
            stats.pi = s_board.build;
            stats.mhz = mhz;
            stats.celsius = celsius;
            stats.throttled = thermal.throttled;
            stats.idle_percent = bbc_circle_idle_percent(now - stats_start);
            for (unsigned c = 0; c < 3u; c++) {
                stats.core_idle[c] = bbc_circle_core_idle_percent(c + 1u, now - stats_start);
            }
            for (unsigned c = 0; c < 3u; c++) {
                static uint64_t last_wakes[3];
                uint64_t wakes;
                uint64_t busy;

                bbc_circle_core_counts(c + 1u, &wakes, &busy);
                stats.core_wakes[c] = (unsigned)(wakes - last_wakes[c]);
                last_wakes[c] = wakes;
            }
            stats.counter_mhz = bbc_circle_counter_mhz();
            stats.pages = s_display.paged() ? 2u : 0u;
            stats.swaps = (unsigned)s_display.swaps();
            stats.shown_twice = (unsigned)s_shown_twice;
            stats.dropped = (unsigned)s_dropped;
            stats.vsync_us = s_vsync ? s_pace.period_us : 0u;
            s_history.core_idle[0] = stats.idle_percent;
            s_history.core_wakes[0] = 0;
            for (unsigned c = 0; c < 3u; c++) {
                s_history.core_idle[c + 1u] = stats.core_idle[c];
                s_history.core_wakes[c + 1u] = stats.core_wakes[c];
            }
            if (s_eco_on) {
                static unsigned eco_last_behind;
                unsigned behind_now =
                    s_tube_run != nullptr
                        ? __atomic_load_n(&s_tube_run->behind_events, __ATOMIC_RELAXED)
                        : eco_last_behind;
                unsigned load = bbc_eco_load_us((unsigned)worst_busy, FIELD_US, stats.core_idle, 3u,
                                                behind_now != eco_last_behind);
                unsigned next_mhz = bbc_eco_next(&s_eco, mhz, load, FIELD_US,
                                                 s_board.arm_min_mhz, s_board.arm_max_mhz, 100u);

                eco_last_behind = behind_now;
                stats.eco_mhz = next_mhz;
                if (next_mhz != mhz) {
                    bbc_circle_cpu_set_mhz(next_mhz);
                }
            } else {
                stats.eco_mhz = 0;
            }
            bbc_history_push(&s_history.temp, celsius);
            bbc_history_push(&s_history.clock, mhz);
            bbc_history_push(&s_history.idle, stats.idle_percent);
            (void)bbc_stats_line(line, sizeof(line), &stats);
            log_notice(BBC_NOTICE_TIMING, "%s", line);
            if (thermal.notice) {
                log_notice(BBC_NOTICE_MACHINE, "CPU throttled at %u C", celsius);
            }
            s_power_flags = bbc_circle_throttled();
            /* The control port reports this reading and makes no firmware
             * call of its own: one can hold the loop for many fields. */
            s_health.throttled = s_power_flags;
            const unsigned fresh = bbc_thermal_power_new(&s_thermal, s_power_flags);
            for (unsigned bit = 1u; bit <= BBC_THROTTLE_SOFT; bit <<= 1) {
                if ((fresh & bit) != 0u) {
                    log_notice(BBC_NOTICE_MACHINE, "%s", bbc_thermal_flag_text(bit));
                }
            }
            if (s_tube_run != nullptr) {
                static uint64_t last_cycles;
                static unsigned last_behind;
                uint64_t cycles = __atomic_load_n(&s_tube_run->own_cycles, __ATOMIC_RELAXED);
                unsigned behind = __atomic_load_n(&s_tube_run->behind_events, __ATOMIC_RELAXED);
                uint64_t us = now - stats_start;

                /* A rebuilt machine's parasite counts from zero again. */
                if (cycles < last_cycles || behind < last_behind) {
                    last_cycles = 0;
                    last_behind = 0;
                }
                log_notice(BBC_NOTICE_TIMING, "live: Tube on core 1, %u.%02u MHz, behind %u times",
                           (unsigned)((cycles - last_cycles) / (us != 0 ? us : 1u)),
                           (unsigned)((cycles - last_cycles) * 100u / (us != 0 ? us : 1u) % 100u),
                           behind - last_behind);
                last_cycles = cycles;
                last_behind = behind;
            }
            fields = 0;
            late = 0;
            worst_busy = 0;
            worst_run = 0;
            worst_start = 0;
            stats_start = now;
        }
    }
}
