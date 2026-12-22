#include "live.h"

#include "circle_hal.h"
#include "format.h"

extern "C" {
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

/* ROM images in the root of the SD card. */
#define MOS_ROM "OS12.ROM"
#define BASIC_ROM "BASIC2.ROM"
#define DFS_ROM "DNFS.ROM"
#define FONT_ROM "SAA5050.ROM"

/* Disc images in the root of the SD card, by drive: .ssd for one side, .dsd
 * for two. Writes go back to the same file once the drive has been quiet
 * for WRITE_BACK_FIELDS. */
static const char *const k_disc_names[2][2] = {
    {"DRIVE0.SSD", "DRIVE0.DSD"},
    {"DRIVE1.SSD", "DRIVE1.DSD"},
};
#define DISC_TRACKS 80u
#define WRITE_BACK_FIELDS 100u

#define FIELD_US 20000u
#define STATS_FIELDS 250u
#define MAX_LINE_PIXELS 4096u

/* Keys from the USB interrupt handler, read by the emulation loop. */
#define KEY_RING_SIZE 64u

static volatile unsigned s_key_head;
static volatile unsigned s_key_tail;
static int s_key_code[KEY_RING_SIZE];
static int s_key_down[KEY_RING_SIZE];
static bbc_usb_keys_t s_usb_keys;
static CDevice *s_keyboard;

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

static void key_ring_push(void *context, int key, int down)
{
    unsigned next = (s_key_tail + 1u) % KEY_RING_SIZE;

    (void)context;
    if (next == s_key_head) {
        return;
    }
    s_key_code[s_key_tail] = key;
    s_key_down[s_key_tail] = down;
    DataMemBarrier();
    s_key_tail = next;
}

static void key_report(unsigned char modifiers, const unsigned char keys[6])
{
    bbc_keymap_usb_report(&s_usb_keys, modifiers, keys, key_ring_push,
                          nullptr);
}

static void attach_keyboard(const bbc_live_devices &dev)
{
    CDevice *keyboard = dev.devices->GetDevice("ukbd1", FALSE);

    if (keyboard != nullptr && keyboard != s_keyboard) {
        memset(&s_usb_keys, 0, sizeof(s_usb_keys));
        ((CUSBKeyboardDevice *)keyboard)
            ->RegisterKeyStatusHandlerRaw(key_report, FALSE);
        s_keyboard = keyboard;
        log_line("live: keyboard attached");
    }
}

static void drain_keys(bbc_machine_t *machine)
{
    while (s_key_head != s_key_tail) {
        unsigned head = s_key_head;
        int key = s_key_code[head];
        int down = s_key_down[head];

        DataMemBarrier();
        s_key_head = (head + 1u) % KEY_RING_SIZE;
        if (key != BBC_KEY_BREAK) {
            (void)bbc_machine_key(machine, key, down);
        } else if (down != 0) {
            /* The matrix survives, so SHIFT+BREAK works. */
            bbc_machine_reset(machine, BBC_MACHINE_RESET_BREAK);
        }
    }
}

struct live_disc {
    uint8_t *data;
    size_t size;
    const char *name;
    unsigned quiet;
};

static live_disc s_discs[2];

static void load_discs(bbc_machine_t *machine)
{
    for (int drive = 0; drive < 2; drive++) {
        for (int sides = 1; sides <= 2; sides++) {
            const char *name = k_disc_names[drive][sides - 1];
            size_t size = 0;
            size_t full = (size_t)sides * DISC_TRACKS * 2560u;
            uint8_t *file = bbc_circle_read_file(name, &size);
            uint8_t *disc;

            if (file == nullptr) {
                continue;
            }
            /* Pad short images so writes past their end land. */
            if (size > full) {
                full = size;
            }
            disc = (uint8_t *)calloc(1, full);
            if (disc == nullptr) {
                free(file);
                log_line("live: no memory for %s", name);
                break;
            }
            memcpy(disc, file, size);
            free(file);
            (void)bbc_machine_insert_disc(machine, drive, disc, full, sides,
                                          BBC_DISC_DFS, 1);
            s_discs[drive].data = disc;
            s_discs[drive].size = full;
            s_discs[drive].name = name;
            log_line("live: %s in drive %d", name, drive);
            break;
        }
    }
}

static void write_back_discs(bbc_machine_t *machine)
{
    for (int drive = 0; drive < 2; drive++) {
        live_disc *d = &s_discs[drive];

        if (d->data == nullptr) {
            continue;
        }
        if (bbc_machine_take_disc_dirty(machine, drive)) {
            d->quiet = WRITE_BACK_FIELDS;
        } else if (d->quiet != 0u && --d->quiet == 0u) {
            int ok = bbc_circle_write_file(d->name, (const char *)d->data,
                                           d->size, 0) == 0;
            bbc_circle_report_finish();
            log_line("live: %s %s", d->name, ok ? "saved" : "not saved");
        }
    }
}

static int load_rom(bbc_machine_t *machine, const char *name, int slot)
{
    size_t size = 0;
    uint8_t *data = bbc_circle_read_file(name, &size);
    int ok;

    if (data == nullptr) {
        return 0;
    }
    if (slot < 0) {
        ok = bbc_machine_load_system_rom(machine, data, size) == 0;
    } else if (slot == 16) {
        ok = bbc_machine_set_teletext_font(machine, data, size) == 0;
    } else {
        ok = bbc_machine_set_slot_rom(machine, slot, data, size) == 0;
    }
    free(data);
    log_line("live: %s %s", name, ok ? "loaded" : "rejected");
    return ok;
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
    bbc_machine_t *machine;
    CBcmFrameBuffer *fb = dev.screen->GetFrameBuffer();
    uint64_t next;
    uint64_t stats_start;
    unsigned fields = 0;
    unsigned late = 0;
    live_sound *sound = nullptr;
    size_t audio;

    s_serial = dev.serial;
    machine = bbc_machine_create();
    if (machine == nullptr) {
        log_line("live: no memory for the machine");
        return;
    }
    bbc_machine_set_model(machine, BBC_MODEL_B);
    if (!load_rom(machine, MOS_ROM, -1)) {
        bbc_machine_destroy(machine);
        return;
    }
    (void)load_rom(machine, BASIC_ROM, 15);
    (void)load_rom(machine, DFS_ROM, 14);
    (void)load_rom(machine, FONT_ROM, 16);
    load_discs(machine);
    bbc_machine_reset(machine, BBC_MACHINE_RESET_COLD);
    log_line("live: Model B running, screen %ux%u depth %u",
             fb->GetWidth(), fb->GetHeight(), fb->GetDepth());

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
        drain_keys(machine);
        bbc_machine_run_field(machine);
        audio = bbc_machine_take_audio(machine, s_field_audio, AUDIO_RING);
        if (sound != nullptr) {
            sound->push(s_field_audio, audio);
        }
        write_back_discs(machine);
        bbc_machine_render(machine, &s_frame);
        s_presenter.draw(fb, &s_frame);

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
