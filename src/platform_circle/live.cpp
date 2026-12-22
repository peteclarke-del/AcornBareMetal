#include "live.h"

#include "circle_hal.h"
#include "format.h"

extern "C" {
#include "bbc_config.h"
#include "bbc_keymap.h"
#include "bbc_machine.h"
#include "bbc_video.h"
}

#include <circle/bcmframebuffer.h>
#include <circle/sound/hdmisoundbasedevice.h>
#include <circle/synchronize.h>
#include <circle/usb/usbkeyboard.h>

#include <circle/alloc.h>

#include <stdarg.h>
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
#define STATS_FIELDS 250u
#define MAX_LINE_PIXELS 4096u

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
static bbc_usb_keys_t s_usb_keys;
static CDevice *s_keyboard;

static bbc_machine_t *s_machine;
static bbc_config_t s_config;

static bbc_frame_t s_frame;
static uint32_t s_line[MAX_LINE_PIXELS];

static CSerialDevice *s_serial;

/* HDMI sound fed from the emulation loop. The loop pushes each field's 960
 * samples and the DMA interrupt pulls them, one field per chunk. The loop
 * and the HDMI clock drift apart slowly, so the loop drops or repeats one
 * sample a field to hold the ring between one and three fields. After a
 * stall has drained the ring, a field of silence goes in first so the
 * margin comes back at once. */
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

    void push(const int16_t *samples, size_t n)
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
                m_ring[head++ % AUDIO_RING] = 0;
            }
        }
        for (size_t i = 0; i < n && head - tail < AUDIO_RING; i++) {
            m_ring[head++ % AUDIO_RING] = samples[i];
        }
        if (level < AUDIO_FIELD && head - tail < AUDIO_RING) {
            m_ring[head++ % AUDIO_RING] = samples[n - 1u];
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
            int16_t value = 0;
            u32 sample;

            if (tail != head) {
                value = m_ring[tail++ % AUDIO_RING];
            } else {
                short_chunk = 1;
            }
            sample = ConvertIEC958Sample((u32)((int32_t)value * 256), m_frame);
            buffer[i * 2u] = sample;
            buffer[i * 2u + 1u] = sample;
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
    int16_t m_ring[AUDIO_RING] = {};
    unsigned m_head = 0;
    unsigned m_tail = 0;
    unsigned m_underruns = 0;
    unsigned m_frame = 0;
};

static int16_t s_field_audio[AUDIO_RING];

static void log_line(const char *fmt, ...)
{
    char text[160];
    va_list ap;
    int n;

    va_start(ap, fmt);
    n = bbc_vsnprintf(text, sizeof(text) - 2u, fmt, ap);
    va_end(ap);
    if (n < 0 || s_serial == nullptr) {
        return;
    }
    if ((size_t)n > sizeof(text) - 3u) {
        n = (int)(sizeof(text) - 3u);
    }
    text[n++] = '\r';
    text[n++] = '\n';
    (void)s_serial->Write(text, (size_t)n);
}

static uint64_t now_us(void)
{
    return bbc_circle_now_ns() / 1000u;
}

static void key_report(unsigned char modifiers, const unsigned char keys[6])
{
    unsigned next = (s_report_tail + 1u) % REPORT_RING;

    if (next == s_report_head) {
        return;
    }
    s_reports[s_report_tail].modifiers = modifiers;
    memcpy(s_reports[s_report_tail].keys, keys, 6u);
    DataMemBarrier();
    s_report_tail = next;
}

static void attach_keyboard(const bbc_live_devices &dev)
{
    CDevice *keyboard = dev.devices->GetDevice("ukbd1", FALSE);

    if (keyboard != nullptr && keyboard != s_keyboard) {
        memset(&s_usb_keys, 0, sizeof(s_usb_keys));
        memset(&s_last_report, 0, sizeof(s_last_report));
        ((CUSBKeyboardDevice *)keyboard)
            ->RegisterKeyStatusHandlerRaw(key_report, FALSE);
        s_keyboard = keyboard;
        log_line("live: keyboard attached");
    }
}

static void machine_key(void *context, int key, int down)
{
    (void)context;
    if (s_machine == nullptr) {
        return;
    }
    if (key != BBC_KEY_BREAK) {
        (void)bbc_machine_key(s_machine, key, down);
    } else if (down != 0) {
        /* The matrix survives, so SHIFT+BREAK works. */
        bbc_machine_reset(s_machine, BBC_MACHINE_RESET_BREAK);
    }
}

/* ---- Disc images ---- */

struct live_disc {
    uint8_t *data;
    size_t size;
    char path[BBC_CONFIG_PATH_MAX];
    int sides;
    bbc_disc_layout_t layout;
    unsigned quiet;
};

static live_disc s_discs[BBC_CONFIG_DRIVES];

static void save_disc(live_disc *d)
{
    int ok = bbc_circle_write_file(d->path, (const char *)d->data, d->size,
                                   0) == 0;

    bbc_circle_report_finish();
    d->quiet = 0;
    log_line("live: %s %s", d->path, ok ? "saved" : "not saved");
}

static void write_back_discs(void)
{
    for (int drive = 0; drive < BBC_CONFIG_DRIVES; drive++) {
        live_disc *d = &s_discs[drive];

        if (d->data == nullptr || s_machine == nullptr) {
            continue;
        }
        if (bbc_machine_take_disc_dirty(s_machine, drive)) {
            d->quiet = WRITE_BACK_FIELDS;
        } else if (d->quiet != 0u && --d->quiet == 0u) {
            save_disc(d);
        }
    }
}

/* Save any writes now, as before an eject or a new machine. */
static void flush_disc(int drive)
{
    live_disc *d = &s_discs[drive];

    if (d->data == nullptr) {
        return;
    }
    if (s_machine != nullptr && bbc_machine_take_disc_dirty(s_machine, drive)) {
        d->quiet = 1u;
    }
    if (d->quiet != 0u) {
        save_disc(d);
    }
}

static void unload_disc(int drive)
{
    live_disc *d = &s_discs[drive];

    flush_disc(drive);
    if (s_machine != nullptr) {
        bbc_machine_eject_disc(s_machine, drive);
    }
    free(d->data);
    memset(d, 0, sizeof(*d));
}

static int insert_disc(int drive, int writable)
{
    live_disc *d = &s_discs[drive];

    if (s_machine == nullptr || d->data == nullptr) {
        return 0;
    }
    bbc_machine_eject_disc(s_machine, drive);
    return bbc_machine_insert_disc(s_machine, drive, d->data, d->size,
                                   d->sides, d->layout, writable);
}

/* Put the configured image in the drive, keeping the loaded copy when the
 * file is the same. Writes a reason to err and empties the drive if the
 * image will not go in. */
static int load_disc(int drive, const bbc_config_drive_t *cfg, char *err,
                     size_t cap)
{
    live_disc *d = &s_discs[drive];
    uint8_t *file;
    size_t size = 0;
    size_t full;

    if (d->data != nullptr && strcmp(d->path, cfg->path) == 0) {
        flush_disc(drive);
    } else {
        unload_disc(drive);
        if (cfg->path[0] == '\0') {
            return 0;
        }
        if (bbc_config_disc_kind(cfg->path, &d->layout, &d->sides) != 0) {
            bbc_snprintf(err, cap, "Not a disc image: %s", cfg->path);
            return -1;
        }
        file = bbc_circle_read_file(cfg->path, &size);
        if (file == nullptr) {
            bbc_snprintf(err, cap, "Cannot read %s", cfg->path);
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
            bbc_snprintf(err, cap, "No memory for %s", cfg->path);
            return -1;
        }
        memcpy(d->data, file, size);
        free(file);
        d->size = full;
        memcpy(d->path, cfg->path, sizeof(d->path));
    }
    if (insert_disc(drive, !cfg->write_protect) != 0) {
        bbc_snprintf(err, cap, "The %s cannot read ADFS discs",
                     bbc_config_model_title(s_config.machine));
        unload_disc(drive);
        return -1;
    }
    log_line("live: %s in drive %d%s", d->path, drive,
             cfg->write_protect ? ", write protected" : "");
    return 0;
}

static void load_discs(bbc_config_t *config)
{
    char err[96];

    for (int drive = 0; drive < BBC_CONFIG_DRIVES; drive++) {
        if (load_disc(drive, &config->drive[drive], err, sizeof(err)) != 0) {
            log_line("live: %s", err);
            config->drive[drive].path[0] = '\0';
        }
    }
}

/* ---- Building the machine ---- */

static char s_build_note[96];

static uint8_t *card_read(void *context, const char *path, size_t *size)
{
    (void)context;
    return bbc_circle_read_file(path, size);
}

static void card_note(void *context, const char *text)
{
    (void)context;
    log_line("live: %s", text);
    bbc_snprintf(s_build_note, sizeof(s_build_note), "%s", text);
}

/* A new machine from the configuration, or nullptr with the reason in
 * s_build_note. */
static bbc_machine_t *build_machine(const bbc_config_t *config)
{
    bbc_config_io_t io = {nullptr, card_read, card_note};
    bbc_machine_t *machine = bbc_machine_create();

    s_build_note[0] = '\0';
    if (machine == nullptr) {
        bbc_snprintf(s_build_note, sizeof(s_build_note),
                     "No memory for the machine");
        return nullptr;
    }
    if (bbc_config_build(config, machine, &io) != 0) {
        bbc_machine_destroy(machine);
        return nullptr;
    }
    return machine;
}

/* The configuration file, else the defaults with any DRIVEn images in the
 * root. Returns 1 if the file was there. */
static int read_config(bbc_config_t *config)
{
    size_t size = 0;
    char *text = (char *)bbc_circle_read_file(BBC_CONFIG_FILE, &size);

    bbc_config_defaults(config);
    if (text != nullptr) {
        int bad = bbc_config_parse(config, text, size);

        free(text);
        log_line("live: %s read%s", BBC_CONFIG_FILE,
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

static void drain_keys(void)
{
    while (s_report_head != s_report_tail) {
        unsigned head = s_report_head;
        usb_report report = s_reports[head];

        DataMemBarrier();
        s_report_head = (head + 1u) % REPORT_RING;
        s_last_report = report;
        bbc_keymap_usb_report(&s_usb_keys, report.modifiers, report.keys,
                              machine_key, nullptr);
    }
}

/* Draw the frame centred at the largest whole multiple of its size that
 * fits. Lines are built in cached memory, then copied to the screen. */
class presenter {
public:
    void draw(CBcmFrameBuffer *fb, const bbc_frame_t *frame)
    {
        unsigned width = fb->GetWidth();
        unsigned height = fb->GetHeight();
        unsigned pitch = fb->GetPitch();
        unsigned depth = fb->GetDepth();
        unsigned bytes = depth / 8u;
        uint8_t *base = (uint8_t *)(uintptr_t)fb->GetBuffer();
        unsigned scale;
        unsigned out_w;
        unsigned out_h;
        unsigned x0;
        unsigned y0;
        unsigned lines;

        if ((depth != 16u && depth != 32u) || frame->width == 0u ||
            frame->height == 0u) {
            return;
        }
        if (depth != m_depth) {
            set_colours(depth);
        }
        scale = width / BBC_VIDEO_MAX_WIDTH;
        if (height / BBC_VIDEO_MAX_HEIGHT < scale) {
            scale = height / BBC_VIDEO_MAX_HEIGHT;
        }
        if (scale == 0u) {
            scale = 1u;
        }
        lines = (unsigned)frame->line_repeat * scale;
        out_w = frame->width * scale;
        out_h = frame->height * lines;
        if (out_w > width) {
            out_w = width;
        }
        if (out_w > MAX_LINE_PIXELS) {
            out_w = MAX_LINE_PIXELS;
        }
        if (out_h > height) {
            out_h = height;
        }
        x0 = (width - out_w) / 2u;
        y0 = (height - out_h) / 2u;
        if (out_w != m_out_w || out_h != m_out_h) {
            for (unsigned y = 0; y < height; y++) {
                memset(base + y * pitch, 0, width * bytes);
            }
            m_out_w = out_w;
            m_out_h = out_h;
        }
        for (unsigned y = 0; y * lines < out_h; y++) {
            const uint8_t *src = &frame->pixels[y * frame->width];
            unsigned copies = out_h - y * lines;

            if (copies > lines) {
                copies = lines;
            }
            if (bytes == 2u) {
                uint16_t *dst = (uint16_t *)s_line;
                for (unsigned x = 0; x < out_w; x++) {
                    dst[x] = (uint16_t)m_colour[src[x / scale] & 7u];
                }
            } else {
                for (unsigned x = 0; x < out_w; x++) {
                    s_line[x] = m_colour[src[x / scale] & 7u];
                }
            }
            for (unsigned c = 0; c < copies; c++) {
                memcpy(base + (y0 + y * lines + c) * pitch + x0 * bytes,
                       s_line, out_w * bytes);
            }
        }
    }

private:
    void set_colours(unsigned depth)
    {
        for (uint8_t c = 0; c < 8u; c++) {
            uint32_t rgb = bbc_video_rgb(c);
            uint32_t r = (rgb >> 16) & 0xFFu;
            uint32_t g = (rgb >> 8) & 0xFFu;
            uint32_t b = rgb & 0xFFu;

            m_colour[c] = depth == 16u
                              ? ((r >> 3) << 11) | ((g >> 2) << 5) | (b >> 3)
                              : 0xFF000000u | (r << 16) | (g << 8) | b;
        }
        m_depth = depth;
        m_out_w = 0;
        m_out_h = 0;
    }

    uint32_t m_colour[8] = {};
    unsigned m_depth = 0;
    unsigned m_out_w = 0;
    unsigned m_out_h = 0;
};

static presenter s_presenter;

void bbc_live_run(const bbc_live_devices &dev)
{
    CBcmFrameBuffer *fb = dev.screen->GetFrameBuffer();
    uint64_t next;
    uint64_t stats_start;
    unsigned fields = 0;
    unsigned late = 0;
    live_sound *sound = nullptr;
    size_t audio;
    int have_file;

    s_serial = dev.serial;
    have_file = read_config(&s_config);
    s_machine = build_machine(&s_config);
    if (s_machine == nullptr) {
        if (have_file) {
            log_line("live: %s", s_build_note);
        }
        return;
    }
    load_discs(&s_config);
    bbc_machine_reset(s_machine, BBC_MACHINE_RESET_COLD);
    log_line("live: %s running, screen %ux%u depth %u",
             bbc_config_model_title(s_config.machine), fb->GetWidth(),
             fb->GetHeight(), fb->GetDepth());

#ifdef BBC_QEMU
    log_line("live: QEMU has no HDMI sound; running silent");
#else
    sound = new live_sound(dev.interrupt);
    if (sound != nullptr) {
        memset(s_field_audio, 0, sizeof(s_field_audio));
        sound->push(s_field_audio, 2u * AUDIO_FIELD);
        if (!sound->Start()) {
            log_line("live: no HDMI sound; running silent");
            delete sound;
            sound = nullptr;
        }
    }
#endif

    next = now_us();
    stats_start = next;
    for (;;) {
        uint64_t now;

        (void)dev.usb->UpdatePlugAndPlay();
        attach_keyboard(dev);
        drain_keys();
        bbc_machine_run_field(s_machine);
        audio = bbc_machine_take_audio(s_machine, s_field_audio, AUDIO_RING);
        write_back_discs();
        bbc_machine_render(s_machine, &s_frame);
        s_presenter.draw(fb, &s_frame);
        if (sound != nullptr) {
            sound->push(s_field_audio, audio);
        }

        next += FIELD_US;
        now = now_us();
        if (now > next + 5u * FIELD_US) {
            /* Too far behind to catch up: start timing again from now. */
            late++;
            next = now;
        }
        while (now < next) {
            now = now_us();
        }
        if (++fields == STATS_FIELDS) {
            log_line("live: %u fields in %u ms, %u resyncs, %u audio "
                     "underruns",
                     fields, (unsigned)((now - stats_start) / 1000u), late,
                     sound != nullptr ? sound->take_underruns() : 0u);
            fields = 0;
            late = 0;
            stats_start = now;
        }
    }
}
