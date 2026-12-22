#include "kernel.h"

#include "circle_hal.h"
#include "format.h"
#include "live.h"

#include <circle/alloc.h>
#include <circle/atomic.h>
#include <circle/bcmframebuffer.h>
#include <circle/input/mouse.h>
#include <circle/machineinfo.h>
#include <circle/memory.h>
#include <circle/multicore.h>
#include <circle/new.h>
#include <circle/sound/hdmisoundbasedevice.h>
#include <circle/synchronize.h>
#include <circle/timer.h>
#include <circle/usb/usbkeyboard.h>
#include <circle/util.h>
#include <circle/version.h>

#include <stdarg.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

extern "C" int bbc_runner_main(int argc, char **argv);

static CScreenDevice *s_pScreen = nullptr;
static CSerialDevice *s_pSerial = nullptr;
static CInterruptSystem *s_pInterrupt = nullptr;
static CTimer *s_pTimer = nullptr;
static CUSBHCIDevice *s_pUSBHCI = nullptr;
static CDeviceNameService *s_pDevices = nullptr;
static CFATFileSystem *s_pFileSystem = nullptr;

static int s_usb_ok = 0;
static int s_emmc_ok = 0;
static int s_sd_mounted = 0;
static int s_sd_mount_tried = 0;

static unsigned s_report_handle = 0;
static int s_report_open = 0;
static char s_report_name[16];

static uint64_t now_us(void)
{
    return (uint64_t)CTimer::GetClockTicks64();
}

static void write_all_console(const char *text, size_t len)
{
    if (text == nullptr || len == 0) {
        return;
    }
    if (s_pSerial != nullptr) {
        (void)s_pSerial->Write(text, len);
    }
    if (s_pScreen != nullptr) {
        (void)s_pScreen->Write(text, len);
    }
}

static void console_printf(const char *fmt, ...)
{
    char line[384];
    va_list ap;
    int len;

    va_start(ap, fmt);
    len = bbc_vsnprintf(line, sizeof(line), fmt, ap);
    va_end(ap);
    if (len < 0) {
        return;
    }
    if ((size_t)len < sizeof(line)) {
        line[len++] = '\n';
        line[len] = '\0';
    }
    write_all_console(line, (size_t)len);
}

static void fmt_detail(char *detail, size_t cap, const char *fmt, ...)
{
    va_list ap;

    if (detail == nullptr || cap == 0) {
        return;
    }
    va_start(ap, fmt);
    (void)bbc_vsnprintf(detail, cap, fmt, ap);
    va_end(ap);
}

extern "C" uint64_t bbc_circle_now_ns(void)
{
    return now_us() * 1000ull;
}

extern "C" void bbc_circle_describe(char *out, size_t cap)
{
    CMachineInfo *pInfo = CMachineInfo::Get();
    const char *name = (pInfo != nullptr) ? pInfo->GetMachineName()
                                          : "unknown";

    (void)bbc_snprintf(out, cap,
                       "circle=%s model=%s clock=CTimer.GetClockTicks64",
                       CIRCLE_VERSION_STRING, name);
}

extern "C" void bbc_circle_write(const char *text, size_t len)
{
    write_all_console(text, len);
}

extern "C" int bbc_circle_sd_mount(void)
{
    if (s_sd_mounted) {
        return 1;
    }
    if (s_sd_mount_tried) {
        return 0;
    }
    s_sd_mount_tried = 1;
    if (!s_emmc_ok || s_pFileSystem == nullptr || s_pDevices == nullptr) {
        return 0;
    }

    CDevice *pPartition = s_pDevices->GetDevice("emmc1-1", TRUE);
    if (pPartition == nullptr) {
        return 0;
    }
    if (!s_pFileSystem->Mount(pPartition)) {
        return 0;
    }
    s_sd_mounted = 1;
    return 1;
}

static int fat_title_from_path(const char *path, char *out, size_t cap)
{
    const char *dot;
    size_t len;
    size_t base_len;
    size_t ext_len;

    if (path == nullptr || out == nullptr || cap == 0) {
        return -1;
    }
    while (*path == '/') {
        path++;
    }
    if (*path == '\0' || strchr(path, '/') != nullptr) {
        return -1;
    }
    len = strlen(path);
    if (len == 0 || len >= cap || len > 12u) {
        return -1;
    }
    dot = strchr(path, '.');
    if (dot == nullptr) {
        base_len = len;
        ext_len = 0;
    } else {
        base_len = (size_t)(dot - path);
        ext_len = strlen(dot + 1u);
        if (strchr(dot + 1u, '.') != nullptr) {
            return -1;
        }
    }
    if (base_len == 0 || base_len > 8u || ext_len > 3u) {
        return -1;
    }
    memcpy(out, path, len + 1u);
    return 0;
}

extern "C" int bbc_circle_write_file(const char *path, const char *text,
                                     size_t len, int append)
{
    char title[16];

    if (!bbc_circle_sd_mount()) {
        return -1;
    }
    if (fat_title_from_path(path, title, sizeof(title)) != 0) {
        return -1;
    }

    if (!append) {
        unsigned handle;
        if (s_report_open) {
            (void)s_pFileSystem->FileClose(s_report_handle);
            s_report_open = 0;
        }
        handle = s_pFileSystem->FileCreate(title);
        if (handle == 0) {
            return -1;
        }
        s_report_handle = handle;
        s_report_open = 1;
        memcpy(s_report_name, title, strlen(title) + 1u);
    } else if (!s_report_open || strcmp(title, s_report_name) != 0) {
        return -1;
    }

    if (len > 0) {
        unsigned written = s_pFileSystem->FileWrite(
            s_report_handle, text, (unsigned)len);
        if (written != (unsigned)len) {
            return -1;
        }
    }
    return 0;
}

extern "C" uint8_t *bbc_circle_read_file(const char *path, size_t *size_out)
{
    char title[16];
    TDirentry entry;
    TFindCurrentEntry current;
    unsigned found;
    unsigned size = 0;
    int have_size = 0;
    unsigned handle;
    uint8_t *buffer;
    unsigned got = 0;

    if (size_out == nullptr || !bbc_circle_sd_mount() ||
        fat_title_from_path(path, title, sizeof(title)) != 0) {
        return nullptr;
    }
    for (found = s_pFileSystem->RootFindFirst(&entry, &current); found != 0;
         found = s_pFileSystem->RootFindNext(&entry, &current)) {
        if (strcasecmp(entry.chTitle, title) == 0) {
            size = entry.nSize;
            have_size = 1;
            break;
        }
    }
    if (!have_size) {
        return nullptr;
    }
    buffer = (uint8_t *)malloc((size_t)size + 1u);
    if (buffer == nullptr) {
        return nullptr;
    }
    handle = s_pFileSystem->FileOpen(title);
    if (handle == 0) {
        free(buffer);
        return nullptr;
    }
    while (got < size) {
        unsigned n = s_pFileSystem->FileRead(handle, buffer + got, size - got);
        if (n == 0 || n == FS_ERROR) {
            break;
        }
        got += n;
    }
    (void)s_pFileSystem->FileClose(handle);
    if (got != size) {
        free(buffer);
        return nullptr;
    }
    buffer[size] = 0;
    *size_out = size;
    return buffer;
}

extern "C" void bbc_circle_report_finish(void)
{
    if (s_pFileSystem == nullptr) {
        return;
    }
    if (s_report_open) {
        (void)s_pFileSystem->FileClose(s_report_handle);
        s_report_open = 0;
        s_report_handle = 0;
    }
    if (s_sd_mounted) {
        s_pFileSystem->Synchronize();
    }
}

/* HDMI audio proof source. 1920 words = 960 stereo frames = 20 ms at 48 kHz. */
class CProofSound : public CHDMISoundBaseDevice
{
public:
    CProofSound(CInterruptSystem *pInterrupt, unsigned nSampleRate,
                unsigned nChunkSize)
        : CHDMISoundBaseDevice(pInterrupt, nSampleRate, nChunkSize),
          m_chunks(0),
          m_frames(0),
          m_last_us(0),
          m_max_gap_us(0),
          m_frame(0)
    {
    }

    void ResetStats(void)
    {
        m_chunks = 0;
        m_frames = 0;
        m_last_us = 0;
        m_max_gap_us = 0;
        m_frame = 0;
    }

    int Chunks(void) const { return AtomicGet(&m_chunks); }
    int Frames(void) const { return m_frames; }
    uint64_t MaxGapUs(void) const { return m_max_gap_us; }

protected:
    unsigned GetChunk(u32 *pBuffer, unsigned nChunkSize) override
    {
        unsigned nFrames = nChunkSize / 2u;
        uint64_t t = now_us();

        if (m_last_us != 0 && t > m_last_us) {
            uint64_t gap = t - m_last_us;
            if (gap > m_max_gap_us) {
                m_max_gap_us = gap;
            }
        }
        m_last_us = t;
        m_frames += (int)nFrames;

        for (unsigned i = 0; i < nFrames; i++) {
            u32 sample = ConvertIEC958Sample(0x000000, m_frame);
            pBuffer[i * 2u] = sample;
            pBuffer[i * 2u + 1u] = sample;
            if (++m_frame == IEC958_FRAMES_PER_BLOCK) {
                m_frame = 0;
            }
        }
        AtomicIncrement(&m_chunks);
        return nChunkSize;
    }

private:
    volatile int m_chunks;
    volatile int m_frames;
    volatile uint64_t m_last_us;
    volatile uint64_t m_max_gap_us;
    unsigned m_frame;
};

static CProofSound *s_pProofSound = nullptr;

static int ensure_sound_started(char *detail, size_t cap)
{
    if (s_pInterrupt == nullptr) {
        fmt_detail(detail, cap, "sound proof has no interrupt system");
        return 0;
    }
    if (s_pProofSound == nullptr) {
        s_pProofSound =
            new CProofSound(s_pInterrupt, 48000u, 384u * 5u);
        if (s_pProofSound == nullptr) {
            fmt_detail(detail, cap, "cannot allocate HDMI sound device");
            return 0;
        }
    }
    s_pProofSound->ResetStats();
    if (!s_pProofSound->Start()) {
        fmt_detail(detail, cap,
                   "HDMI sound start failed; an HDMI display with audio "
                   "support is required");
        return 0;
    }
    if (s_pProofSound->GetHWTXChannels() != 2u) {
        s_pProofSound->Cancel();
        fmt_detail(detail, cap,
                   "HDMI sound has %u output channels, expected 2",
                   s_pProofSound->GetHWTXChannels());
        return 0;
    }
    return 1;
}

static int check_audio(char *detail, size_t cap)
{
    uint64_t start_us;
    uint64_t elapsed_us;
    int chunks;
    int frames;
    int per_chunk;
    uint64_t rate;
    uint64_t max_gap;

    if (!ensure_sound_started(detail, cap)) {
        return 0;
    }

    start_us = now_us();
    do {
        CTimer::SimpleusDelay(1000u);
    } while (now_us() - start_us < 1000000ull);

    elapsed_us = now_us() - start_us;
    if (elapsed_us == 0) {
        elapsed_us = 1;
    }
    chunks = s_pProofSound->Chunks();
    frames = s_pProofSound->Frames();
    max_gap = s_pProofSound->MaxGapUs();

    if (!s_pProofSound->IsActive()) {
        s_pProofSound->Cancel();
        fmt_detail(detail, cap,
                   "HDMI sound stopped during the 48 kHz test");
        return 0;
    }
    if (chunks < 20) {
        s_pProofSound->Cancel();
        fmt_detail(detail, cap,
                   "HDMI sound delivered only %d chunks in 1 s, expected "
                   "about 50", chunks);
        return 0;
    }
    if (frames % chunks != 0) {
        s_pProofSound->Cancel();
        fmt_detail(detail, cap,
                   "inconsistent HDMI sound chunk count: frames=%d chunks=%d",
                   frames, chunks);
        return 0;
    }
    per_chunk = frames / chunks;
    rate = (uint64_t)frames * 1000000ull / elapsed_us;

    s_pProofSound->Cancel();

    if (per_chunk != 960) {
        fmt_detail(detail, cap,
                   "HDMI sound block has %d stereo frames, expected 960 "
                   "(20 ms at 48 kHz)", per_chunk);
        return 0;
    }
    if (max_gap > 30000ull) {
        fmt_detail(detail, cap,
                   "HDMI sound had a %llu us gap between blocks at 48 kHz; "
                   "expected no underrun",
                   (unsigned long long)max_gap);
        return 0;
    }
    if (rate < 47040ull || rate > 48960ull) {
        fmt_detail(detail, cap,
                   "HDMI sound measured rate=%llu Hz, expected 48000 Hz "
                   "(within 2%%)",
                   (unsigned long long)rate);
        return 0;
    }

    fmt_detail(detail, cap,
               "48 kHz stereo HDMI sound: %d chunks in %llu us; "
               "%d stereo frames per 20 ms block; measured %llu Hz; "
               "max gap %llu us; no underrun",
               chunks, (unsigned long long)elapsed_us, per_chunk,
               (unsigned long long)rate,
               (unsigned long long)max_gap);
    return 1;
}

static int check_hdmi_50(char *detail, size_t cap)
{
    CBcmFrameBuffer *pFrameBuffer;
    unsigned width;
    unsigned height;
    unsigned count = 0;
    unsigned failed_waits = 0;
    uint64_t prev_us;
    uint64_t min_us = ~0ull;
    uint64_t max_us = 0;
    uint64_t sum_us = 0;

    if (s_pScreen == nullptr) {
        fmt_detail(detail, cap, "screen device is not available");
        return 0;
    }
    width = s_pScreen->GetWidth();
    height = s_pScreen->GetHeight();
    if (width != 1280u || height != 720u) {
        fmt_detail(detail, cap,
                   "screen is %ux%u, expected 1280x720p50 (check "
                   "hdmi_group=1 hdmi_mode=19 and cmdline.txt)",
                   width, height);
        return 0;
    }
    pFrameBuffer = s_pScreen->GetFrameBuffer();
    if (pFrameBuffer == nullptr) {
        fmt_detail(detail, cap, "framebuffer is not available");
        return 0;
    }
    if (!pFrameBuffer->WaitForVerticalSync()) {
        fmt_detail(detail, cap, "wait for vertical sync failed");
        return 0;
    }

    prev_us = now_us();
    while (count < 100u) {
        uint64_t t;
        uint64_t delta;

        if (!pFrameBuffer->WaitForVerticalSync()) {
            failed_waits++;
            break;
        }
        t = now_us();
        delta = t > prev_us ? t - prev_us : 0;
        prev_us = t;
        if (delta < min_us) {
            min_us = delta;
        }
        if (delta > max_us) {
            max_us = delta;
        }
        sum_us += delta;
        count++;
    }

    if (failed_waits != 0 || count != 100u) {
        fmt_detail(detail, cap,
                   "vertical sync wait failed after %u intervals", count);
        return 0;
    }
    if (min_us < 18000ull || max_us > 22000ull) {
        fmt_detail(detail, cap,
                   "1280x720 mode selected but vsync intervals are "
                   "%llu..%llu us, expected 50 Hz (20000 us)",
                   (unsigned long long)min_us,
                   (unsigned long long)max_us);
        return 0;
    }
    if (sum_us < 100u * 19500ull || sum_us > 100u * 20500ull) {
        fmt_detail(detail, cap,
                   "1280x720 mode selected but average vsync period is "
                   "%llu us, expected 20000 us (50 Hz)",
                   (unsigned long long)(sum_us / 100u));
        return 0;
    }

    fmt_detail(detail, cap,
               "HDMI %ux%u 50 Hz: 100 vsync intervals, period avg=%llu us "
               "min=%llu us max=%llu us",
               width, height, (unsigned long long)(sum_us / 100u),
               (unsigned long long)min_us, (unsigned long long)max_us);
    return 1;
}

static int check_sd_fat(char *detail, size_t cap)
{
    static const char title[] = "PH0TEST.TXT";
    uint8_t pattern[64];
    uint8_t buffer[80];
    uint8_t extra_byte = 0;
    unsigned handle;
    unsigned written;
    unsigned got;
    unsigned extra;
    int equal = 1;
    int removed;

    if (!bbc_circle_sd_mount()) {
        fmt_detail(detail, cap,
                   "cannot mount FAT partition emmc1-1 on the SD card");
        return 0;
    }
    for (unsigned i = 0; i < sizeof(pattern); i++) {
        pattern[i] = (uint8_t)((i * 3u + 0x5Au) & 0xFFu);
    }

    handle = s_pFileSystem->FileCreate(title);
    if (handle == 0) {
        fmt_detail(detail, cap, "cannot create %s on the SD card", title);
        return 0;
    }
    written = s_pFileSystem->FileWrite(handle, pattern, sizeof(pattern));
    if (written != sizeof(pattern)) {
        (void)s_pFileSystem->FileClose(handle);
        fmt_detail(detail, cap,
                   "short write of %s: wrote %u of %u bytes", title, written,
                   (unsigned)sizeof(pattern));
        return 0;
    }
    if (!s_pFileSystem->FileClose(handle)) {
        fmt_detail(detail, cap, "cannot close %s after writing", title);
        return 0;
    }

    handle = s_pFileSystem->FileOpen(title);
    if (handle == 0) {
        fmt_detail(detail, cap, "cannot reopen %s after writing", title);
        return 0;
    }
    got = s_pFileSystem->FileRead(handle, buffer, sizeof(buffer));
    extra = s_pFileSystem->FileRead(handle, &extra_byte, 1u);
    if (!s_pFileSystem->FileClose(handle)) {
        fmt_detail(detail, cap, "cannot close %s after reading", title);
        return 0;
    }
    if (got != sizeof(pattern)) {
        fmt_detail(detail, cap,
                   "read %u bytes from %s, expected %u", got, title,
                   (unsigned)sizeof(pattern));
        return 0;
    }
    for (unsigned i = 0; i < sizeof(pattern); i++) {
        if (buffer[i] != pattern[i]) {
            equal = 0;
            break;
        }
    }
    if (!equal) {
        fmt_detail(detail, cap,
                   "read-back data from %s does not match the written pattern",
                   title);
        return 0;
    }
    if (extra != 0) {
        fmt_detail(detail, cap,
                   "read-back from %s returned %u extra bytes, expected EOF",
                   title, extra);
        return 0;
    }

    removed = s_pFileSystem->FileDelete(title);
    fmt_detail(detail, cap,
               "mounted emmc1-1 FAT32 on SD; created, wrote, closed, "
               "reopened and verified 64 bytes in %s; delete %s", title,
               removed > 0 ? "ok" : "failed");
    return 1;
}

static int usb_keyboard_present(void)
{
    return s_pDevices != nullptr &&
           s_pDevices->GetDevice("ukbd1", FALSE) != nullptr;
}

static int usb_mouse_present(void)
{
    return s_pDevices != nullptr &&
           s_pDevices->GetDevice("mouse1", FALSE) != nullptr;
}

static void pump_usb(void)
{
    if (s_pUSBHCI != nullptr) {
        (void)s_pUSBHCI->UpdatePlugAndPlay();
    }
}

static int wait_usb_state(int want_keyboard, int want_mouse,
                          unsigned timeout_ms)
{
    uint64_t start = now_us();
    uint64_t timeout_us = (uint64_t)timeout_ms * 1000ull;

    for (;;) {
        int ok_kbd = usb_keyboard_present();
        int ok_mouse = usb_mouse_present();

        if (ok_kbd == want_keyboard && ok_mouse == want_mouse) {
            return 1;
        }
        if (now_us() - start >= timeout_us) {
            return 0;
        }
        pump_usb();
        CTimer::SimpleMsDelay(10u);
    }
}

static volatile int s_key_events = 0;
static volatile int s_mouse_events = 0;
static CDevice *s_kbd_registered = nullptr;
static CDevice *s_mouse_registered = nullptr;

static void proof_key_handler(unsigned char modifiers,
                              const unsigned char raw_keys[6])
{
    int pressed = modifiers != 0;

    for (unsigned i = 0; i < 6u; i++) {
        if (raw_keys[i] != 0) {
            pressed = 1;
        }
    }
    if (pressed) {
        AtomicIncrement(&s_key_events);
    }
}

static void proof_mouse_handler(unsigned buttons, int dx, int dy, int wheel)
{
    if (buttons != 0 || dx != 0 || dy != 0 || wheel != 0) {
        AtomicIncrement(&s_mouse_events);
    }
}

static void attach_usb_input_handlers(void)
{
    CDevice *pKbd = s_pDevices != nullptr
                        ? s_pDevices->GetDevice("ukbd1", FALSE)
                        : nullptr;
    CDevice *pMouse = s_pDevices != nullptr
                          ? s_pDevices->GetDevice("mouse1", FALSE)
                          : nullptr;

    if (pKbd != nullptr && pKbd != s_kbd_registered) {
        ((CUSBKeyboardDevice *)pKbd)
            ->RegisterKeyStatusHandlerRaw(proof_key_handler, FALSE);
        s_kbd_registered = pKbd;
    }
    if (pMouse != nullptr && pMouse != s_mouse_registered) {
        ((CMouseDevice *)pMouse)->RegisterStatusHandler(proof_mouse_handler);
        s_mouse_registered = pMouse;
    }
}

static int wait_input_events(unsigned timeout_ms)
{
    uint64_t start = now_us();
    uint64_t timeout_us = (uint64_t)timeout_ms * 1000ull;

    for (;;) {
        if (AtomicGet(&s_key_events) > 0 &&
            AtomicGet(&s_mouse_events) > 0) {
            return 1;
        }
        if (now_us() - start >= timeout_us) {
            return 0;
        }
        pump_usb();
        CTimer::SimpleMsDelay(10u);
    }
}

static int check_usb_hid(char *detail, size_t cap)
{
    if (!s_usb_ok) {
        fmt_detail(detail, cap, "USB host controller did not initialize");
        return 0;
    }

    console_printf("USB HID proof: attach a USB keyboard and mouse");
    s_kbd_registered = nullptr;
    s_mouse_registered = nullptr;
    if (!wait_usb_state(1, 1, 60000u)) {
        fmt_detail(detail, cap,
                   "timed out waiting for USB keyboard and mouse; "
                   "keyboard=%u mouse=%u",
                   usb_keyboard_present(), usb_mouse_present());
        return 0;
    }

    AtomicSet(&s_key_events, 0);
    AtomicSet(&s_mouse_events, 0);
    attach_usb_input_handlers();
    console_printf("USB HID proof: press a key and move the mouse");
    if (!wait_input_events(60000u)) {
        fmt_detail(detail, cap,
                   "timed out waiting for keyboard key and mouse movement; "
                   "key events=%d mouse events=%d",
                   AtomicGet(&s_key_events), AtomicGet(&s_mouse_events));
        return 0;
    }

    s_kbd_registered = nullptr;
    s_mouse_registered = nullptr;
    console_printf("USB HID proof: unplug the USB keyboard and mouse");
    if (!wait_usb_state(0, 0, 60000u)) {
        fmt_detail(detail, cap,
                   "timed out waiting for keyboard and mouse removal; "
                   "keyboard=%u mouse=%u",
                   usb_keyboard_present(), usb_mouse_present());
        return 0;
    }

    console_printf("USB HID proof: replug the USB keyboard and mouse");
    if (!wait_usb_state(1, 1, 60000u)) {
        fmt_detail(detail, cap,
                   "timed out waiting for keyboard and mouse after replug; "
                   "keyboard=%u mouse=%u",
                   usb_keyboard_present(), usb_mouse_present());
        return 0;
    }

    AtomicSet(&s_key_events, 0);
    AtomicSet(&s_mouse_events, 0);
    attach_usb_input_handlers();
    console_printf("USB HID proof: press a key and move the mouse again");
    if (!wait_input_events(60000u)) {
        fmt_detail(detail, cap,
                   "timed out waiting for keyboard and mouse input after "
                   "replug; key events=%d mouse events=%d",
                   AtomicGet(&s_key_events), AtomicGet(&s_mouse_events));
        return 0;
    }

    fmt_detail(detail, cap,
               "USB keyboard and mouse input worked before and after "
               "unplug/replug");
    return 1;
}

#ifdef ARM_ALLOW_MULTI_CORE
static volatile int s_mc_go = 0;
static volatile int s_mc_entered = 0;
static volatile int s_mc_ack[4];
static volatile int s_mc_work[4];
static volatile uint64_t s_mc_time[4];
static int s_mc_ok = 0;

class CProofMultiCore : public CMultiCoreSupport
{
public:
    CProofMultiCore(CMemorySystem *pMemorySystem)
        : CMultiCoreSupport(pMemorySystem)
    {
    }

    void Run(unsigned nCore) override
    {
        if (nCore == 0 || nCore >= 4u) {
            return;
        }
        AtomicIncrement(&s_mc_entered);
        while (AtomicGet(&s_mc_go) == 0) {
            WaitForEvent();
        }
        for (unsigned i = 0; i < 1000u; i++) {
            AtomicIncrement(&s_mc_work[nCore]);
        }
        uint64_t t = (uint64_t)CTimer::GetClockTicks64();
        __atomic_store_n(&s_mc_time[nCore], t, __ATOMIC_SEQ_CST);
        DataSyncBarrier();
        AtomicSet(&s_mc_ack[nCore], 1);
        SendEvent();
    }
};

static CProofMultiCore *s_pMultiCore = nullptr;
#endif

// Circle's halt() on core 0 waits for every secondary core to halt, and the
// secondary cores wait for the go signal. Give it even if the cores check did
// not run, so the image can halt (and leave QEMU).
static void release_secondary_cores(void)
{
#ifdef ARM_ALLOW_MULTI_CORE
    AtomicSet(&s_mc_go, 1);
    DataSyncBarrier();
    SendEvent();
#endif
}

static int check_cores_timer(char *detail, size_t cap)
{
#ifndef ARM_ALLOW_MULTI_CORE
    fmt_detail(detail, cap,
               "NOT RUN: Circle was built without ARM_ALLOW_MULTI_CORE");
    return -1;
#else
    uint64_t start;
    uint64_t worst_dev = 0;
    uint64_t sum_interval = 0;
    unsigned tick_count = 0;
    unsigned last_tick;
    uint64_t last_tick_us;

    if (!s_mc_ok || s_pMultiCore == nullptr) {
        fmt_detail(detail, cap, "multi-core initialization failed");
        return 0;
    }

    start = now_us();
    while (AtomicGet(&s_mc_entered) < 3) {
        if (now_us() - start >= 2000000ull) {
            fmt_detail(detail, cap,
                       "only %d of 3 secondary cores entered Run()",
                       AtomicGet(&s_mc_entered));
            return 0;
        }
        CTimer::SimpleusDelay(100u);
    }

    for (unsigned core = 1; core < 4u; core++) {
        AtomicSet(&s_mc_ack[core], 0);
        AtomicSet(&s_mc_work[core], 0);
        __atomic_store_n(&s_mc_time[core], 0ull, __ATOMIC_SEQ_CST);
    }
    DataMemBarrier();
    AtomicSet(&s_mc_go, 1);
    SendEvent();

    start = now_us();
    for (;;) {
        int done = 1;
        for (unsigned core = 1; core < 4u; core++) {
            if (AtomicGet(&s_mc_ack[core]) == 0) {
                done = 0;
            }
        }
        if (done) {
            break;
        }
        if (now_us() - start >= 2000000ull) {
            fmt_detail(detail, cap,
                       "secondary cores timed out: ack=%d,%d,%d",
                       AtomicGet(&s_mc_ack[1]), AtomicGet(&s_mc_ack[2]),
                       AtomicGet(&s_mc_ack[3]));
            return 0;
        }
        CTimer::SimpleusDelay(100u);
    }

    for (unsigned core = 1; core < 4u; core++) {
        uint64_t t = __atomic_load_n(&s_mc_time[core], __ATOMIC_SEQ_CST);
        if (AtomicGet(&s_mc_work[core]) != 1000 || t == 0) {
            fmt_detail(detail, cap,
                       "core %u work check failed: work=%d time=%llu",
                       core, AtomicGet(&s_mc_work[core]),
                       (unsigned long long)t);
            return 0;
        }
    }

    last_tick = s_pTimer->GetTicks();
    last_tick_us = now_us();
    start = last_tick_us;
    while (tick_count < 100u) {
        unsigned ticks = s_pTimer->GetTicks();
        if (ticks != last_tick) {
            uint64_t t = now_us();
            uint64_t delta = t - last_tick_us;
            if (tick_count > 0) {
                uint64_t dev = delta > 10000ull ? delta - 10000ull
                                                : 10000ull - delta;
                if (dev > worst_dev) {
                    worst_dev = dev;
                }
                sum_interval += delta;
            }
            last_tick = ticks;
            last_tick_us = t;
            tick_count++;
        }
        if (now_us() - start > 3000000ull) {
            break;
        }
        CTimer::SimpleusDelay(50u);
    }
    if (tick_count < 100u) {
        fmt_detail(detail, cap,
                   "timer delivered only %u of 100 expected 100 Hz ticks",
                   tick_count);
        return 0;
    }
#ifndef BBC_QEMU
    // QEMU's timer follows host scheduling, so jitter is only checked on a
    // real board.
    if (worst_dev > 5000ull) {
        fmt_detail(detail, cap,
                   "timer 100 Hz tick jitter is %llu us, maximum allowed "
                   "is 5000 us",
                   (unsigned long long)worst_dev);
        return 0;
    }
#endif

    fmt_detail(detail, cap,
               "all 4 cores ran work; 100 timer ticks, avg interval %llu us, "
               "worst deviation %llu us",
               (unsigned long long)(sum_interval / 99ull),
               (unsigned long long)worst_dev);
    return 1;
#endif
}

static int check_soak_30min(char *detail, size_t cap)
{
    const unsigned fields = 90000u;
    unsigned missed_vsync = 0;
    unsigned stalled_audio = 0;
    int have_prev = 0;
    uint64_t prev_us = 0;
    uint64_t worst_period_us = 0;
    int start_chunks;
    int last_chunks;
    int end_chunks;
    int chunk_delta;
    uint64_t max_gap;

    if (s_pScreen == nullptr || s_pScreen->GetWidth() != 1280u ||
        s_pScreen->GetHeight() != 720u) {
        fmt_detail(detail, cap,
                   "1280x720p50 screen mode is required for the soak");
        return 0;
    }
    if (s_pScreen->GetFrameBuffer() == nullptr) {
        fmt_detail(detail, cap, "framebuffer is not available for the soak");
        return 0;
    }
    if (!s_usb_ok || !wait_usb_state(1, 1, 10000u)) {
        fmt_detail(detail, cap,
                   "soak requires a USB keyboard and mouse attached");
        return 0;
    }
    if (!ensure_sound_started(detail, cap)) {
        return 0;
    }

    /* Let the first audio blocks settle. */
    CTimer::SimpleMsDelay(100u);
    start_chunks = s_pProofSound->Chunks();
    last_chunks = start_chunks;
    console_printf("soak: running 90000 fields at 720p50 (30 minutes)");

    for (unsigned field = 0; field < fields; field++) {
        uint64_t t;

        if (!s_pScreen->GetFrameBuffer()->WaitForVerticalSync()) {
            s_pProofSound->Cancel();
            fmt_detail(detail, cap,
                       "vsync wait failed at field %u of %u", field, fields);
            return 0;
        }
        t = now_us();
        if (have_prev) {
            uint64_t delta = t - prev_us;
            if (delta > worst_period_us) {
                worst_period_us = delta;
            }
            if (delta > 30000ull) {
                missed_vsync++;
            }
        }
        prev_us = t;
        have_prev = 1;

        if ((field % 50u) == 0u) {
            pump_usb();
            if (!usb_keyboard_present() || !usb_mouse_present()) {
                s_pProofSound->Cancel();
                fmt_detail(detail, cap,
                           "USB keyboard or mouse was lost at field %u: "
                           "keyboard=%u mouse=%u",
                           field, usb_keyboard_present(),
                           usb_mouse_present());
                return 0;
            }
        }
        if ((field % 500u) == 0u) {
            int chunks = s_pProofSound->Chunks();
            if (chunks == last_chunks) {
                stalled_audio++;
                s_pProofSound->Cancel();
                fmt_detail(detail, cap,
                           "audio stopped advancing at field %u (chunks=%d)",
                           field, chunks);
                return 0;
            }
            last_chunks = chunks;
        }
        if ((field % 3000u) == 0u && field != 0u) {
            console_printf("soak: %u of %u fields complete", field, fields);
        }
    }

    end_chunks = s_pProofSound->Chunks();
    chunk_delta = end_chunks - start_chunks;
    max_gap = s_pProofSound->MaxGapUs();
    if (!s_pProofSound->IsActive()) {
        s_pProofSound->Cancel();
        fmt_detail(detail, cap,
                   "HDMI sound stopped during the soak");
        return 0;
    }
    s_pProofSound->Cancel();

    if (missed_vsync != 0) {
        fmt_detail(detail, cap,
                   "30-minute soak had %u missed vsync intervals; worst "
                   "interval %llu us",
                   missed_vsync, (unsigned long long)worst_period_us);
        return 0;
    }
    if (max_gap > 30000ull) {
        fmt_detail(detail, cap,
                   "30-minute soak had an audio gap of %llu us; expected "
                   "no underrun",
                   (unsigned long long)max_gap);
        return 0;
    }
    if (chunk_delta < (int)(fields - fields / 10u) || stalled_audio != 0) {
        fmt_detail(detail, cap,
                   "30-minute soak audio progress was %d chunks for %u "
                   "fields, expected about %u",
                   chunk_delta, fields, fields);
        return 0;
    }

    fmt_detail(detail, cap,
               "30-minute 720p50 soak passed: %u vsyncs, 0 missed, "
               "worst period %llu us; %d audio chunks of 960 frames, "
               "max gap %llu us, 0 underruns; USB keyboard and mouse "
               "stayed present",
               fields, (unsigned long long)worst_period_us, chunk_delta,
               (unsigned long long)max_gap);
    return 1;
}

extern "C" int bbc_circle_check_proof(const char *proof_id, char *detail,
                                      size_t cap)
{
    CMachineInfo *pInfo = CMachineInfo::Get();
    TMachineModel model = (pInfo != nullptr) ? pInfo->GetMachineModel()
                                              : MachineModelUnknown;
    const char *name = (pInfo != nullptr) ? pInfo->GetMachineName()
                                          : "unknown";

    if (proof_id == nullptr) {
        fmt_detail(detail, cap, "missing proof id");
        return -1;
    }

#ifdef BBC_QEMU
    // QEMU's raspi3b machine reports a Pi 3 Model B. Run what it emulates and
    // leave timing, HDMI, audio and hot-plug to the real board.
    if (model != MachineModel3B) {
        fmt_detail(detail, cap,
                   "QEMU image expects the raspi3b machine; this board "
                   "reports %s", name);
        return 0;
    }
    if (strcmp(proof_id, "pi3b.boot") == 0) {
        fmt_detail(detail, cap,
                   "Circle %s booted in AArch64 under QEMU raspi3b",
                   CIRCLE_VERSION_STRING);
        return 1;
    }
    if (strcmp(proof_id, "pi3b.hdmi_720p50") == 0 ||
        strcmp(proof_id, "pi3b.soak_30min") == 0) {
        fmt_detail(detail, cap,
                   "NOT RUN: QEMU has no HDMI mode or real vsync; %s needs "
                   "a Pi 3B+", proof_id);
        return -1;
    }
    if (strcmp(proof_id, "pi3b.audio_48khz_960_samples") == 0) {
        fmt_detail(detail, cap,
                   "NOT RUN: QEMU raspi3b has no HDMI audio; %s needs a "
                   "Pi 3B+", proof_id);
        return -1;
    }
    if (strcmp(proof_id, "pi3b.usb_hid_hotplug") == 0) {
        fmt_detail(detail, cap,
                   "NOT RUN: hot-plug needs devices replugged by hand on a "
                   "Pi 3B+");
        return -1;
    }
    if (strcmp(proof_id, "pi3b.sd_fat") == 0) {
        return check_sd_fat(detail, cap);
    }
    if (strcmp(proof_id, "pi3b.four_cores_timer") == 0) {
        return check_cores_timer(detail, cap);
    }
#endif

    if (strcmp(proof_id, "pi3b.boot") == 0) {
        if (model == MachineModel3BPlus) {
            fmt_detail(detail, cap,
                       "Circle %s booted in AArch64 on %s; board matches "
                       "Raspberry Pi 3B+",
                       CIRCLE_VERSION_STRING, name);
            return 1;
        }
        fmt_detail(detail, cap,
                   "pi3b.boot requires a Raspberry Pi 3B+; this board "
                   "reports %s", name);
        return 0;
    }

    if (strcmp(proof_id, "pi5.hdmi_50hz") == 0) {
        if (model != MachineModel5) {
            fmt_detail(detail, cap,
                       "NOT RUN: pi5.hdmi_50hz requires a Raspberry Pi 5 "
                       "board and build; this board reports %s", name);
            return -1;
        }
        return check_hdmi_50(detail, cap);
    }
    if (strcmp(proof_id, "pi5.usb_sd_audio_cores") == 0) {
        if (model != MachineModel5) {
            fmt_detail(detail, cap,
                       "NOT RUN: pi5.usb_sd_audio_cores requires a "
                       "Raspberry Pi 5 board and build; this board reports "
                       "%s", name);
            return -1;
        }
        fmt_detail(detail, cap,
                   "NOT RUN: Pi 5 service proof is not part of the Pi 3B+ "
                   "image");
        return -1;
    }

    if (model != MachineModel3BPlus) {
        fmt_detail(detail, cap,
                   "%s requires a Raspberry Pi 3B+; this board reports %s",
                   proof_id, name);
        return 0;
    }

    if (strcmp(proof_id, "pi3b.hdmi_720p50") == 0) {
        return check_hdmi_50(detail, cap);
    }
    if (strcmp(proof_id, "pi3b.audio_48khz_960_samples") == 0) {
        return check_audio(detail, cap);
    }
    if (strcmp(proof_id, "pi3b.usb_hid_hotplug") == 0) {
        return check_usb_hid(detail, cap);
    }
    if (strcmp(proof_id, "pi3b.sd_fat") == 0) {
        return check_sd_fat(detail, cap);
    }
    if (strcmp(proof_id, "pi3b.four_cores_timer") == 0) {
        return check_cores_timer(detail, cap);
    }
    if (strcmp(proof_id, "pi3b.soak_30min") == 0) {
        return check_soak_30min(detail, cap);
    }

    fmt_detail(detail, cap,
               "NOT RUN: %s has no Circle proof hook", proof_id);
    return -1;
}

CKernel::CKernel(void)
    : m_Screen(m_Options.GetWidth(), m_Options.GetHeight()),
      m_Timer(&m_Interrupt),
      m_USBHCI(&m_Interrupt, &m_Timer, TRUE),
      m_EMMC(&m_Interrupt, &m_Timer, &m_ActLED)
{
    s_pScreen = &m_Screen;
    s_pSerial = &m_Serial;
    s_pInterrupt = &m_Interrupt;
    s_pTimer = &m_Timer;
    s_pUSBHCI = &m_USBHCI;
    s_pDevices = &m_DeviceNameService;
    s_pFileSystem = &m_FileSystem;

    m_ActLED.Blink(5);
}

CKernel::~CKernel(void)
{
}

boolean CKernel::Initialize(void)
{
    boolean bOK = TRUE;

    if (bOK) {
        bOK = m_Screen.Initialize();
    }
    if (bOK) {
        bOK = m_Serial.Initialize(115200);
    }
    if (bOK) {
        bOK = m_Interrupt.Initialize();
    }
    if (bOK) {
        bOK = m_Timer.Initialize();
    }
    if (bOK) {
        s_usb_ok = m_USBHCI.Initialize() ? 1 : 0;
        s_emmc_ok = m_EMMC.Initialize() ? 1 : 0;
    }
#ifdef ARM_ALLOW_MULTI_CORE
    if (bOK) {
        s_pMultiCore = new CProofMultiCore(CMemorySystem::Get());
        if (s_pMultiCore != nullptr) {
            s_mc_ok = s_pMultiCore->Initialize() ? 1 : 0;
        }
    }
#endif
    return bOK;
}

static int can_write_report(void)
{
    unsigned handle;

    if (!bbc_circle_sd_mount()) {
        return 0;
    }
    handle = s_pFileSystem->FileCreate("PH0PI.TXT");
    if (handle == 0) {
        return 0;
    }
    (void)s_pFileSystem->FileClose(handle);
    (void)s_pFileSystem->FileDelete("PH0PI.TXT");
    return 1;
}

/* Split RUNNER.TXT into arguments for the runner. The host test tools
 * write it to run a suite other than phase0, such as the scenarios. */
#define RUNNER_ARGS_MAX 300

static int runner_args_from_sd(char **argv, char *arg0, char **text_out)
{
    size_t size = 0;
    char *text = (char *)bbc_circle_read_file("RUNNER.TXT", &size);
    int argc = 1;
    char *p;

    if (text == nullptr) {
        return 0;
    }
    argv[0] = arg0;
    p = text;
    while (*p != '\0' && argc < RUNNER_ARGS_MAX) {
        while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n') {
            *p++ = '\0';
        }
        if (*p == '\0') {
            break;
        }
        argv[argc++] = p;
        while (*p != '\0' && *p != ' ' && *p != '\t' && *p != '\r' &&
               *p != '\n') {
            p++;
        }
    }
    argv[argc] = nullptr;
    *text_out = text;
    return argc;
}

TShutdownMode CKernel::Run(void)
{
    static char *argv_sd[RUNNER_ARGS_MAX + 1];
    char *args_text = nullptr;
    static char arg0[] = "bbc-harness";
    static char arg1[] = "--suite";
    static char arg2[] = "phase0";
    static char arg3[] = "--report";
    static char arg4[] = "PH0PI.TXT";
    static char *argv_console[] = {arg0, arg1, arg2, nullptr};
    static char *argv_report[] = {arg0, arg1, arg2, arg3, arg4, nullptr};
    int sd_argc = runner_args_from_sd(argv_sd, arg0, &args_text);
    int report;

    if (sd_argc == 0) {
        bbc_live_devices devices = {&m_Screen, &m_Serial, &m_DeviceNameService,
                                    &m_USBHCI, &m_Interrupt};
        bbc_live_run(devices);
    }
    report = sd_argc == 0 && can_write_report();
    int argc = report ? 5 : 3;
    char **argv = report ? argv_report : argv_console;

    write_all_console("phase0 Pi runner starting\n",
                      sizeof("phase0 Pi runner starting\n") - 1u);
    if (sd_argc > 0) {
        argc = sd_argc;
        argv = argv_sd;
        console_printf("arguments: RUNNER.TXT");
    } else if (report) {
        console_printf("report file: PH0PI.TXT");
    } else {
        console_printf("report file: none (SD FAT mount failed)");
    }

    (void)bbc_runner_main(argc, argv);
    bbc_circle_report_finish();
    free(args_text);
    release_secondary_cores();

    write_all_console("phase0 Pi runner complete\n",
                      sizeof("phase0 Pi runner complete\n") - 1u);
    return ShutdownHalt;
}
