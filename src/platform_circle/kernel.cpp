#include "kernel.h"

#include "boot_screen.h"
#include "circle_hal.h"
extern "C" {
#include "crashrec.h"
}
#include "bbc_idle.h"
#include "bbc_logq.h"
#include "format.h"
#include "live.h"
#include "version.h"

#include <circle/alloc.h>
#include <circle/atomic.h>
#include <circle/bcmframebuffer.h>
#include <circle/bcmpropertytags.h>
#include <circle/koptions.h>
#include <circle/gpiopin.h>
#include <circle/input/mouse.h>
#include <circle/machineinfo.h>
#include <circle/memory.h>
#include <circle/multicore.h>
#include <circle/new.h>
#include <circle/sound/hdmisoundbasedevice.h>
#include <circle/synchronize.h>
#include <circle/usertimer.h>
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

static int s_usb_ok = 0;

static uint64_t now_us(void)
{
    return (uint64_t)CTimer::GetClockTicks64();
}

static bbc_logq_t s_console_q;
static volatile int s_pane_on;

uint64_t bbc_circle_wall_clock(void)
{
    return s_pTimer != nullptr ? (uint64_t)s_pTimer->GetUniversalTime() : 0u;
}

void bbc_circle_set_wall_clock(uint64_t utc)
{
    if (s_pTimer != nullptr) {
        s_pTimer->SetTime((unsigned)utc, FALSE);
    }
}

static void write_all_console(const char *text, size_t len)
{
    if (text == nullptr || len == 0) {
        return;
    }
    bbc_circle_serial_write(text, len);
    if (bbc_boot_active()) {
        /* The owl is up: the text becomes its status line. */
        bbc_boot_status(text);
        return;
    }
    if (s_pane_on) {
        /* The live loop owns the display: it takes the text from here. */
        EnterCritical();
        (void)bbc_logq_put(&s_console_q, text, len);
        LeaveCritical();
        return;
    }
    if (s_pScreen != nullptr) {
        (void)s_pScreen->Write(text, len);
    }
}

extern "C" void bbc_circle_console_pane(int on)
{
    s_pane_on = on;
}

extern "C" size_t bbc_circle_console_take(char *out, size_t cap)
{
    size_t n;

    EnterCritical();
    n = bbc_logq_take(&s_console_q, out, cap);
    LeaveCritical();
    return n;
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

static int s_cpu_have;

/* The clock held by the caller of bbc_circle_cpu_eco. */
static int s_eco;
static int s_eco_hot;           /* over the temperature limit: at the minimum */
static unsigned s_eco_mhz;      /* requested */
static unsigned s_eco_set_mhz;  /* last set */
static uint64_t s_eco_check_us;

static int set_arm_mhz(unsigned mhz)
{
    CBcmPropertyTags tags;
    TPropertyTagSetClockRate tag;

    tag.nClockId = CLOCK_ID_ARM;
    tag.nRate = mhz * 1000000u;
    tag.nSkipSettingTurbo = 0;
    if (!tags.GetTag(PROPTAG_SET_CLOCK_RATE, &tag, sizeof(tag), 12)) {
        return 0;
    }
    s_eco_set_mhz = mhz;
    s_cpu_have = 0;
    return 1;
}

/* Every 4 seconds, as the throttle does: the minimum above the limit, the
 * requested rate once 3 C below it. */
static void eco_protect(CCPUThrottle *throttle)
{
    unsigned celsius = throttle->GetTemperature();
    unsigned limit = CKernelOptions::Get()->GetSoCMaxTemp();
    unsigned min_mhz = throttle->GetMinClockRate() / 1000000u;

    if (celsius == 0) {
        return;
    }
    if (celsius > limit) {
        s_eco_hot = 1;
        if (s_eco_set_mhz != min_mhz) {
            (void)set_arm_mhz(min_mhz);
        }
    } else if (celsius + 3u < limit && s_eco_hot) {
        s_eco_hot = 0;
        if (s_eco_set_mhz != s_eco_mhz) {
            (void)set_arm_mhz(s_eco_mhz);
        }
    }
}

extern "C" void bbc_circle_cpu_update(void)
{
    CCPUThrottle *throttle = CCPUThrottle::Get();

    s_cpu_have = 0;
    if (throttle == nullptr) {
        return;
    }
    if (!s_eco) {
        (void)throttle->Update();
    } else if (now_us() - s_eco_check_us >= 4000000u) {
        s_eco_check_us = now_us();
        eco_protect(throttle);
    }
}

extern "C" int bbc_circle_cpu_eco(int on)
{
    CCPUThrottle *throttle = CCPUThrottle::Get();

    if (throttle == nullptr || !throttle->IsDynamic()) {
        return 0;
    }
    /* With a fan pin the throttle drives the fan and leaves the clock alone. */
    if (on && CKernelOptions::Get()->GetGPIOFanPin() != 0) {
        return 0;
    }
    if (on && !s_eco) {
        s_eco_mhz = throttle->GetClockRate() / 1000000u;
        s_eco_set_mhz = s_eco_mhz;
        s_eco_hot = 0;
        s_eco_check_us = now_us();
        s_eco = 1;
    } else if (!on && s_eco) {
        s_eco = 0;
        (void)throttle->SetSpeed(s_eco_hot ? CPUSpeedLow : CPUSpeedMaximum, FALSE);
        s_cpu_have = 0;
    }
    return 1;
}

extern "C" void bbc_circle_cpu_set_mhz(unsigned mhz)
{
    CCPUThrottle *throttle = CCPUThrottle::Get();

    if (!s_eco || throttle == nullptr) {
        return;
    }
    if (mhz < throttle->GetMinClockRate() / 1000000u) {
        mhz = throttle->GetMinClockRate() / 1000000u;
    }
    if (mhz > throttle->GetMaxClockRate() / 1000000u) {
        mhz = throttle->GetMaxClockRate() / 1000000u;
    }
    s_eco_mhz = mhz;
    if (!s_eco_hot && s_eco_set_mhz != mhz) {
        (void)set_arm_mhz(mhz);
    }
}

extern "C" void bbc_circle_cpu_raise(void)
{
    CCPUThrottle *throttle = CCPUThrottle::Get();

    if (!s_eco || throttle == nullptr) {
        return;
    }
    bbc_circle_cpu_set_mhz(throttle->GetMaxClockRate() / 1000000u);
}

/* Each reading is two firmware mailbox calls, so a poll is answered from the
 * last reading when it is under a second old. */
#define CPU_STATUS_MAX_AGE_US 1000000u

extern "C" void bbc_circle_cpu_status(unsigned *mhz, unsigned *celsius)
{
    static unsigned s_mhz, s_celsius;
    static uint64_t s_read_us;
    uint64_t now = now_us();

    if (!s_cpu_have || now - s_read_us >= CPU_STATUS_MAX_AGE_US) {
        CCPUThrottle *throttle = CCPUThrottle::Get();

        s_mhz = 0;
        s_celsius = 0;
        if (throttle != nullptr) {
            s_mhz = throttle->GetClockRate() / 1000000u;
            s_celsius = throttle->GetTemperature();
        }
        s_read_us = now;
        s_cpu_have = 1;
    }
    *mhz = s_mhz;
    *celsius = s_celsius;
}

extern "C" unsigned bbc_circle_throttled(void)
{
    CBcmPropertyTags tags;
    TPropertyTagSimple tag;

    tag.nValue = 0;
    if (!tags.GetTag(PROPTAG_GET_THROTTLED, &tag, sizeof tag, 4)) {
        return 0;
    }
    return tag.nValue;
}

extern "C" unsigned bbc_circle_free_kb(void)
{
    return (unsigned)(CMemorySystem::Get()->GetHeapFreeSpace(HEAP_ANY) / 1024u);
}

#define PIN_COUNT 64
static CGPIOPin s_pins[PIN_COUNT];
static unsigned char s_pin_mode[PIN_COUNT]; /* 0 free, 1 input, 2 output */

extern "C" int bbc_circle_pin_input(int pin, int pull)
{
    if (pin < 0 || pin >= PIN_COUNT || s_pin_mode[pin] != 0) {
        return -1;
    }
    s_pins[pin].AssignPin((unsigned)pin);
    s_pins[pin].SetMode(pull == 1 ? GPIOModeInputPullUp
                        : pull == 2 ? GPIOModeInputPullDown
                                    : GPIOModeInput,
                        FALSE);
    s_pin_mode[pin] = 1;
    return 0;
}

extern "C" int bbc_circle_pin_output(int pin, int level)
{
    if (pin < 0 || pin >= PIN_COUNT || s_pin_mode[pin] != 0) {
        return -1;
    }
    s_pins[pin].AssignPin((unsigned)pin);
    s_pins[pin].SetMode(GPIOModeOutput, FALSE);
    s_pin_mode[pin] = 2;
    s_pins[pin].Write(level != 0 ? HIGH : LOW);
    return 0;
}

extern "C" int bbc_circle_pin_read(int pin)
{
    if (pin < 0 || pin >= PIN_COUNT || s_pin_mode[pin] != 1) {
        return 0;
    }
    return s_pins[pin].Read() == HIGH ? 1 : 0;
}

extern "C" void bbc_circle_pin_write(int pin, int level)
{
    if (pin >= 0 && pin < PIN_COUNT && s_pin_mode[pin] == 2) {
        s_pins[pin].Write(level != 0 ? HIGH : LOW);
    }
}

static int s_fan_pin = -1;
static int s_fan_active_high = 1;

extern "C" int bbc_circle_fan_start(int pin, int active_high)
{
    if (s_fan_pin >= 0 ||
        bbc_circle_pin_output(pin, active_high != 0) != 0) {
        return -1;
    }
    s_fan_pin = pin;
    s_fan_active_high = active_high;
    return 0;
}

extern "C" void bbc_circle_fan_set(int on)
{
    if (s_fan_pin >= 0) {
        bbc_circle_pin_write(s_fan_pin, (on != 0) == (s_fan_active_high != 0));
    }
}

extern "C" void bbc_circle_serial_release(void)
{
    s_pSerial = nullptr;
}

/* Idle wait for the live loop. Core 0 sleeps in WFI until a one-shot wake
 * timer, then the last SLEEP_MARGIN_US are spun so a field starts as
 * punctually as from a pure spin. Every device interrupt also ends the
 * sleep, so USB and audio are serviced as before. The wake timer is
 * Circle's user timer (the system timer's compare channel 1) where the board
 * has one; the Pi 5 has none, so it uses the ARM virtual counter's compare,
 * which Circle leaves unused. The timer is tested once at start-up;
 * if it does not fire, only the 100 Hz kernel tick wakes the core, and it
 * sleeps only while that tick is certain to arrive before the spin margin. */
#define SLEEP_MARGIN_US 300u
#define MIN_SLEEP_US 20u
#define KERNEL_TICK_US 10000u
#define WAKE_TEST_US 2000u
#define WAKE_PARK_US (3600u * 1000000u)

static int s_wake_state; /* 0 not tried, 1 working, -1 unavailable */
static volatile int s_wake_fired;
static bbc_idle_t s_idle;

#if RASPPI >= 5
#define WAKE_IRQ GIC_PPI(11)
static uint64_t s_cntfrq;

static void wake_handler(void *param)
{
    (void)param;
    asm volatile("msr CNTV_CTL_EL0, %0" ::"r"(0ul));
    s_wake_fired = 1;
}

static int wake_hw_init(void)
{
    asm volatile("mrs %0, CNTFRQ_EL0" : "=r"(s_cntfrq));
    if (s_cntfrq == 0) {
        return 0;
    }
    s_pInterrupt->ConnectIRQ(WAKE_IRQ, wake_handler, nullptr);
    return 1;
}

static void wake_start(unsigned delay_us)
{
    uint64_t ticks = (uint64_t)delay_us * s_cntfrq / 1000000ull;

    asm volatile("msr CNTV_TVAL_EL0, %0" ::"r"(ticks));
    asm volatile("msr CNTV_CTL_EL0, %0" ::"r"(1ul));
    asm volatile("isb");
}

static void wake_park(void)
{
    asm volatile("msr CNTV_CTL_EL0, %0" ::"r"(0ul));
}
#else
static CUserTimer *s_pWake = nullptr;

static void wake_handler(CUserTimer *timer, void *param)
{
    (void)timer;
    (void)param;
    s_wake_fired = 1;
}

static int wake_hw_init(void)
{
    s_pWake = new CUserTimer(s_pInterrupt, wake_handler);
    return s_pWake != nullptr && s_pWake->Initialize();
}

static void wake_start(unsigned delay_us)
{
    s_pWake->Start(delay_us);
}

static void wake_park(void)
{
    s_pWake->Start(WAKE_PARK_US);
}
#endif

static void wake_init(void)
{
    uint64_t start;

    s_wake_state = -1;
    if (s_pInterrupt == nullptr || !wake_hw_init()) {
        return;
    }
    /* Prove the timer fires before trusting it with a sleep. */
    s_wake_fired = 0;
    wake_start(WAKE_TEST_US);
    start = now_us();
    while (!s_wake_fired && now_us() - start < 10u * WAKE_TEST_US) {
    }
    wake_park();
    if (s_wake_fired) {
        s_wake_state = 1;
    }
}

extern "C" void bbc_circle_sleep_until(uint64_t deadline_us)
{
    uint64_t now = now_us();
    bbc_idle_plan_t plan;
    uint64_t daif;

    if (s_wake_state == 0) {
        wake_init();
    }
    plan = bbc_idle_plan(now, deadline_us, SLEEP_MARGIN_US, s_wake_state > 0,
                         now + KERNEL_TICK_US);
    if (plan.action != BBC_IDLE_SLEEP) {
        return;
    }
    asm volatile("mrs %0, DAIF" : "=r"(daif));
    asm volatile("msr DAIFSet, #2" ::: "memory");
    now = now_us();
    if (now + MIN_SLEEP_US < plan.wake_us) {
        if (s_wake_state > 0) {
            wake_start((unsigned)(plan.wake_us - now));
        }
        asm volatile("wfi");
        if (s_wake_state > 0) {
            wake_park();
        }
    }
    bbc_idle_add_sleep(&s_idle, now, now_us());
    asm volatile("msr DAIF, %0" ::"r"(daif) : "memory");
}

extern "C" int bbc_circle_idle_timer(void)
{
    return s_wake_state > 0;
}

extern "C" unsigned bbc_circle_idle_percent(uint64_t window_us)
{
    unsigned pct = bbc_idle_percent(&s_idle, window_us);

    bbc_idle_reset(&s_idle);
    return pct;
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

/* The logger's target: the text stays in the logger's ring buffer. */
class CLogSink : public CDevice
{
public:
    int Write(const void *pBuffer, size_t nCount) override
    {
        (void)pBuffer;
        return (int)nCount;
    }
};

static CLogSink s_log_sink;

/* The log so far, kept across saves; the oldest half goes when it fills. */
static char s_log_text[0x10000];
static size_t s_log_used;

/* Taken by every reader and writer outside the panic path, which may run
 * with the lock held and so does not take it. Tasks share core 0 and never
 * contend; this keeps a caller on another core from reading a half-moved
 * ring. */
static volatile char s_log_lock;

static void log_lock(void)
{
    while (__atomic_test_and_set(&s_log_lock, __ATOMIC_ACQUIRE)) {
    }
}

static void log_unlock(void)
{
    __atomic_clear(&s_log_lock, __ATOMIC_RELEASE);
}

/* Append text to the saved log, making room by dropping the oldest half. */
static void log_append(const char *text, size_t got)
{
    if (s_log_used + got > sizeof(s_log_text)) {
        size_t drop = sizeof(s_log_text) / 2u;

        if (drop < got) {
            drop = got;
        }
        if (drop > s_log_used) {
            drop = s_log_used;
        }
        memmove(s_log_text, s_log_text + drop, s_log_used - drop);
        s_log_used -= drop;
    }
    memcpy(s_log_text + s_log_used, text, got);
    s_log_used += got;
}

/* Circle logs a panic to the in-memory sink only: put the last of it on the
 * serial port before the machine halts. */
static void log_panic(void);

/* Take what Circle has logged so far, so later text follows it. */
static void log_drain(void)
{
    static char chunk[LOGGER_BUFSIZE];
    int got;

    while ((got = CLogger::Get()->Read(chunk, sizeof(chunk), TRUE)) > 0) {
        log_append(chunk, (size_t)got);
    }
}

/* Leave the cause and the end of the log on the card, for the next boot to
 * report. Best effort: the card driver may not be usable from here. */
static void crash_record(void)
{
    static char text[CRASHREC_MAX];
    char cause[CRASHREC_CAUSE_MAX];
    crashrec_t rec;
    static char tail_text[1501];
    size_t tail = s_log_used > sizeof(tail_text) - 1u ? sizeof(tail_text) - 1u : s_log_used;

    crashrec_cause(s_log_text, s_log_used, cause, sizeof(cause));
    rec.cause = cause;
    rec.build = bbc_build_id + BBC_BUILD_MARKER_LEN;
    rec.uptime_s = CTimer::Get() != nullptr ? CTimer::Get()->GetUptime() : 0u;
    rec.fields = bbc_circle_fields_run();
    memcpy(tail_text, s_log_text + s_log_used - tail, tail);
    tail_text[tail] = '\0';
    rec.tail = tail_text;
    size_t len = crashrec_format(text, sizeof(text), &rec);

    (void)bbc_circle_write_file(CRASHREC_FILE, text, len, 0);
    bbc_circle_report_finish();
}

static void log_panic(void)
{
    size_t from;

    log_drain();
    bbc_circle_serial_queue(0);
    from = s_log_used > 400u ? s_log_used - 400u : 0u;
    if (s_pSerial != nullptr) {
        (void)s_pSerial->Write(s_log_text + from, s_log_used - from);
    }
    crash_record();
}

extern "C" void bbc_circle_log_note(const char *line)
{
    log_lock();
    log_drain();
    log_append(line, strlen(line));
    log_append("\n", 1u);
    log_unlock();
}

extern "C" size_t bbc_circle_log_tail(char *out, size_t cap, unsigned lines)
{
    size_t from;
    unsigned seen = 0;

    if (cap == 0) {
        return 0;
    }
    log_lock();
    log_drain();
    /* Back up over `lines` lines or as far as fits, to a line start. */
    for (from = s_log_used; from > 0 && s_log_used - from < cap - 1u; from--) {
        if (s_log_text[from - 1u] == '\n' && from != s_log_used && ++seen == lines) {
            break;
        }
    }
    if (from > 0 && s_log_text[from - 1u] != '\n') {
        while (from < s_log_used && s_log_text[from - 1u] != '\n') {
            from++;
        }
    }
    memcpy(out, s_log_text + from, s_log_used - from);
    out[s_log_used - from] = '\0';
    from = s_log_used - from;
    log_unlock();
    return from;
}

extern "C" size_t bbc_circle_log_snapshot(char *out, size_t cap, const char *status)
{
    int tail;

    log_lock();
    log_drain();
    if (cap < sizeof(s_log_text)) {
        log_unlock();
        return 0;
    }
    memcpy(out, s_log_text, s_log_used);
    tail = bbc_snprintf(out + s_log_used, cap - s_log_used, "now: %s\n",
                        status != nullptr ? status : "");
    if (tail < 0) {
        tail = 0;
    }
    tail = (int)(s_log_used + (size_t)tail);
    log_unlock();
    return (size_t)tail;
}

extern "C" void bbc_circle_write(const char *text, size_t len)
{
    write_all_console(text, len);
}

/* Serial text while the machine runs. A write to the UART waits 87 us for
 * each character once its 16-character buffer is full, so a line of 200 would
 * hold the live loop for most of a field. While queueing is on the text goes
 * to a ring, and the pump sends from it no faster than the UART empties. */
#define SERIAL_RING 4096u
#define SERIAL_FIFO 16u
#define SERIAL_BYTES_PER_S 11000u /* 115200 baud, a little under */

static char s_tx_ring[SERIAL_RING];
static unsigned s_tx_head;
static unsigned s_tx_used;
static int s_tx_queued;
static uint64_t s_tx_credit_us; /* time not yet spent on characters */
static uint64_t s_tx_last_us;
static unsigned long s_tx_lost;
static CSpinLock s_tx_lock(IRQ_LEVEL); /* any core, task or interrupt writes */

static void serial_send(unsigned count)
{
    while (count != 0u) {
        unsigned run = SERIAL_RING - s_tx_head;

        if (run > count) {
            run = count;
        }
        (void)s_pSerial->Write(s_tx_ring + s_tx_head, run);
        s_tx_head = (s_tx_head + run) % SERIAL_RING;
        s_tx_used -= run;
        count -= run;
    }
}

extern "C" void bbc_circle_serial_pump(void)
{
    uint64_t now = bbc_circle_now_ns() / 1000u;
    const uint64_t full = (uint64_t)SERIAL_FIFO * 1000000u / SERIAL_BYTES_PER_S;
    unsigned count;

    s_tx_lock.Acquire();
    s_tx_credit_us += now - s_tx_last_us;
    s_tx_last_us = now;
    if (s_tx_credit_us > full) {
        s_tx_credit_us = full;
    }
    if (s_tx_used == 0u || s_pSerial == nullptr) {
        s_tx_lock.Release();
        return;
    }
    count = (unsigned)(s_tx_credit_us * SERIAL_BYTES_PER_S / 1000000u);
    if (count > s_tx_used) {
        count = s_tx_used;
    }
    s_tx_credit_us -= (uint64_t)count * 1000000u / SERIAL_BYTES_PER_S;
    serial_send(count);
    s_tx_lock.Release();
}

extern "C" void bbc_circle_serial_queue(int on)
{
    s_tx_lock.Acquire();
    if (!on && s_pSerial != nullptr) {
        serial_send(s_tx_used);
    }
    s_tx_queued = on;
    s_tx_credit_us = 0;
    s_tx_last_us = bbc_circle_now_ns() / 1000u;
    s_tx_lock.Release();
}

extern "C" void bbc_circle_serial_write(const char *text, size_t len)
{
    if (s_pSerial == nullptr || text == nullptr || len == 0) {
        return;
    }
    s_tx_lock.Acquire();
    if (!s_tx_queued) {
        s_tx_lock.Release();
        (void)s_pSerial->Write(text, len);
        return;
    }
    if (len > SERIAL_RING - s_tx_used) {
        /* Whole lines are kept or lost, never part of one. */
        s_tx_lost++;
    } else {
        for (size_t i = 0; i < len; i++) {
            s_tx_ring[(s_tx_head + s_tx_used + i) % SERIAL_RING] = text[i];
        }
        s_tx_used += (unsigned)len;
    }
    s_tx_lock.Release();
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
    static const char path[] = "PH0TEST.TXT";
    uint8_t pattern[64];
    uint8_t *back;
    size_t got = 0;
    int equal;
    int removed;

    if (!bbc_circle_sd_mount()) {
        fmt_detail(detail, cap, "cannot mount the FAT volume on the SD card");
        return 0;
    }
    for (unsigned i = 0; i < sizeof(pattern); i++) {
        pattern[i] = (uint8_t)((i * 3u + 0x5Au) & 0xFFu);
    }
    if (bbc_circle_write_file(path, (const char *)pattern, sizeof(pattern),
                              0) != 0) {
        fmt_detail(detail, cap, "cannot create and write %s", path);
        bbc_circle_report_finish();
        return 0;
    }
    bbc_circle_report_finish();
    back = bbc_circle_read_file(path, &got);
    if (back == nullptr) {
        fmt_detail(detail, cap, "cannot reopen %s after writing", path);
        return 0;
    }
    equal = got == sizeof(pattern) && memcmp(back, pattern, got) == 0;
    free(back);
    if (!equal) {
        fmt_detail(detail, cap,
                   "read back %u bytes from %s, not the 64 written",
                   (unsigned)got, path);
        return 0;
    }
    removed = bbc_circle_delete_file(path) == 0;
    fmt_detail(detail, cap,
               "mounted the SD FAT volume; created, wrote, closed, reopened "
               "and verified 64 bytes in %s; delete %s",
               path, removed ? "ok" : "failed");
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

/* Work for the secondary cores while the live machine runs: each active
 * entry is called over and over by its core until the cores are released; a
 * core waits for an event when none of its entries had anything to do. An
 * entry is claimed FREE to ACTIVE with its fields written first, and removed
 * ACTIVE to DISABLED to FREE once the core has finished a pass that did not
 * see it active. */
#define WORKERS_MAX 8
enum { WORKER_FREE, WORKER_ACTIVE, WORKER_DISABLED };

typedef struct
{
    bbc_circle_worker_fn fn;
    bbc_circle_worker_ctx_fn cfn;
    void *ctx;
    unsigned core;
    volatile int state;
} worker_t;

static worker_t s_workers[WORKERS_MAX];
static volatile unsigned s_worker_pass[4];

#ifdef ARM_ALLOW_MULTI_CORE
static volatile int s_mc_go = 0;
static volatile int s_mc_entered = 0;
static volatile int s_mc_ack[4];
static volatile int s_mc_work[4];
static volatile uint64_t s_mc_time[4];
static volatile uint64_t s_core_slept[4]; /* counter ticks inside WFI */
static volatile uint64_t s_core_wakes[4]; /* WFI returns */
static volatile uint64_t s_core_since[4]; /* counter at the start of the sleep in progress, else 0 */
static volatile unsigned s_core_workers[4]; /* active workers per core */
static volatile unsigned s_core_wake[4];    /* a wake was sent since the core last slept */
static volatile uint64_t s_core_busy[4];  /* passes where a worker had work */
static uint64_t s_core_taken[4];
static uint64_t s_counter_hz; /* measured rate of CNTVCT_EL0 */
static int s_mc_ok = 0;

/* Times the counter over 20 ms of the system timer, which the sleep figures
 * are scaled by. */
static void calibrate_counter(void)
{
    uint64_t nominal;
    uint64_t c0;
    uint64_t c1;
    uint64_t t0 = (uint64_t)CTimer::GetClockTicks64();
    uint64_t t1;

    asm volatile("mrs %0, CNTFRQ_EL0" : "=r"(nominal));
    asm volatile("mrs %0, CNTVCT_EL0" : "=r"(c0));
    do {
        t1 = (uint64_t)CTimer::GetClockTicks64();
    } while (t1 - t0 < 20000u);
    asm volatile("mrs %0, CNTVCT_EL0" : "=r"(c1));
    s_counter_hz = bbc_counter_choose_hz(bbc_counter_hz(c1 - c0, t1 - t0), nominal);
}

/* Wakes a worker core from its sleep. A core announces a sleep (s_core_since)
 * before it checks the wake flag, and a waker sets the flag before it looks
 * at the announcement, all sequentially consistent: either the core sees the
 * flag and does not sleep, or the waker sees the sleep and sends the
 * interrupt. A core that is running gets no interrupt. */
static void kick_core(unsigned core)
{
    __atomic_store_n(&s_core_wake[core], 1u, __ATOMIC_SEQ_CST);
    if (__atomic_load_n(&s_core_since[core], __ATOMIC_SEQ_CST) != 0u) {
        DataSyncBarrier();
        CMultiCoreSupport::SendIPI(core, IPI_USER);
    }
}

class CProofMultiCore : public CMultiCoreSupport
{
public:
    CProofMultiCore(CMemorySystem *pMemorySystem)
        : CMultiCoreSupport(pMemorySystem)
    {
    }

    /* The wake interrupt carries no work: the loop in Run looks. */
    void IPIHandler(unsigned nCore, unsigned nIPI) override
    {
        if (nIPI != IPI_USER) {
            CMultiCoreSupport::IPIHandler(nCore, nIPI);
        }
    }

    void Run(unsigned nCore) override
    {
        if (nCore == 0 || nCore >= 4u) {
            return;
        }
        AtomicIncrement(&s_mc_entered);
        while (AtomicGet(&s_mc_go) == 0) {
            int busy = 0;

            for (int i = 0; i < WORKERS_MAX; i++) {
                worker_t *w = &s_workers[i];

                if (__atomic_load_n(&w->state, __ATOMIC_ACQUIRE) !=
                        WORKER_ACTIVE ||
                    w->core != nCore) {
                    continue;
                }
                busy |= w->cfn != nullptr ? w->cfn(w->ctx) : w->fn();
            }
            __atomic_add_fetch(&s_worker_pass[nCore], 1u, __ATOMIC_RELEASE);
            if (busy) {
                __atomic_store_n(&s_core_busy[nCore], s_core_busy[nCore] + 1u,
                                 __ATOMIC_RELAXED);
            } else {
                uint64_t before = 0;
                uint64_t after = 0;
                int slept = 0;

                /* With interrupts masked, a wake that arrives after the
                 * check makes WFI return at once instead of being lost. */
                DisableIRQs();
                asm volatile("mrs %0, CNTVCT_EL0" : "=r"(before));
                __atomic_store_n(&s_core_since[nCore], before, __ATOMIC_SEQ_CST);
                if (__atomic_load_n(&s_core_wake[nCore], __ATOMIC_SEQ_CST) == 0 &&
                    AtomicGet(&s_mc_go) == 0) {
                    asm volatile("wfi" ::: "memory");
                    asm volatile("mrs %0, CNTVCT_EL0" : "=r"(after));
                    slept = 1;
                }
                __atomic_store_n(&s_core_wake[nCore], 0u, __ATOMIC_RELAXED);
                EnableIRQs();
                if (!slept) {
                    __atomic_store_n(&s_core_since[nCore], 0u, __ATOMIC_RELEASE);
                }
                if (slept) {
                    __atomic_store_n(&s_core_wakes[nCore], s_core_wakes[nCore] + 1u,
                                     __ATOMIC_RELAXED);
                    __atomic_store_n(&s_core_slept[nCore],
                                     s_core_slept[nCore] + (after - before),
                                     __ATOMIC_RELAXED);
                    __atomic_store_n(&s_core_since[nCore], 0u, __ATOMIC_RELEASE);
                }
            }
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

extern "C" unsigned bbc_circle_core_idle_percent(unsigned core,
                                                 uint64_t window_us)
{
#ifdef ARM_ALLOW_MULTI_CORE
    uint64_t slept;
    uint64_t part;

    if (core == 0u || core >= 4u || window_us == 0u) {
        return 0;
    }
    /* A core parked since before the window has not added that sleep yet:
     * count the part of it that has passed. */
    for (;;) {
        uint64_t since = __atomic_load_n(&s_core_since[core], __ATOMIC_ACQUIRE);
        uint64_t now;

        slept = __atomic_load_n(&s_core_slept[core], __ATOMIC_RELAXED);
        asm volatile("mrs %0, CNTVCT_EL0" : "=r"(now));
        if (since == __atomic_load_n(&s_core_since[core], __ATOMIC_ACQUIRE)) {
            if (since != 0u && now > since) {
                slept += now - since;
            }
            break;
        }
    }
    /* A sleep counted in progress can end a little earlier than it was
     * counted: never go backwards. */
    part = slept > s_core_taken[core] ? slept - s_core_taken[core] : 0u;
    if (slept > s_core_taken[core]) {
        s_core_taken[core] = slept;
    }
    return bbc_idle_ticks_percent(part, window_us * s_counter_hz / 1000000ull);
#else
    (void)core;
    (void)window_us;
    return 0;
#endif
}

extern "C" void bbc_circle_core_counts(unsigned core, uint64_t *wakes,
                                       uint64_t *busy_passes)
{
#ifdef ARM_ALLOW_MULTI_CORE
    if (core >= 4u) {
        core = 0;
    }
    *wakes = __atomic_load_n(&s_core_wakes[core], __ATOMIC_RELAXED);
    *busy_passes = __atomic_load_n(&s_core_busy[core], __ATOMIC_RELAXED);
#else
    (void)core;
    *wakes = 0;
    *busy_passes = 0;
#endif
}

extern "C" unsigned bbc_circle_counter_mhz(void)
{
#ifdef ARM_ALLOW_MULTI_CORE
    static uint64_t last_ticks;
    static uint64_t last_us;
    uint64_t ticks;
    uint64_t us = (uint64_t)CTimer::GetClockTicks64();
    uint64_t nominal;
    uint64_t hz;

    asm volatile("mrs %0, CNTVCT_EL0" : "=r"(ticks));
    asm volatile("mrs %0, CNTFRQ_EL0" : "=r"(nominal));
    hz = last_us != 0 ? bbc_counter_hz(ticks - last_ticks, us - last_us) : 0;
    last_ticks = ticks;
    last_us = us;
    /* Zero when the counter agrees with its nominal rate. */
    if (hz == 0 || bbc_counter_choose_hz(hz, nominal) == nominal) {
        return 0;
    }
    return (unsigned)((hz + 500000u) / 1000000u);
#else
    return 0;
#endif
}

static int add_worker(unsigned core, bbc_circle_worker_fn fn,
                       bbc_circle_worker_ctx_fn cfn, void *ctx)
{
#ifdef ARM_ALLOW_MULTI_CORE
    if (!s_mc_ok || core < 1u || core > 3u) {
        return -1;
    }
    for (int i = 0; i < WORKERS_MAX; i++) {
        worker_t *w = &s_workers[i];
        int expect = WORKER_FREE;

        /* A slot is claimed by moving it to DISABLED, which no core runs. */
        if (!__atomic_compare_exchange_n(&w->state, &expect, WORKER_DISABLED, 0,
                                         __ATOMIC_ACQUIRE, __ATOMIC_RELAXED)) {
            continue;
        }
        w->fn = fn;
        w->cfn = cfn;
        w->ctx = ctx;
        w->core = core;
        __atomic_add_fetch(&s_core_workers[core], 1u, __ATOMIC_RELAXED);
        __atomic_store_n(&w->state, WORKER_ACTIVE, __ATOMIC_RELEASE);
        kick_core(core);
        return i;
    }
    return -1;
#else
    (void)core;
    (void)fn;
    (void)cfn;
    (void)ctx;
    return -1;
#endif
}

extern "C" int bbc_circle_add_worker(bbc_circle_worker_fn fn)
{
    return add_worker(3u, fn, nullptr, nullptr) >= 0 ? 0 : -1;
}

extern "C" int bbc_circle_add_worker_on(unsigned core,
                                        bbc_circle_worker_ctx_fn fn, void *ctx)
{
    return add_worker(core, nullptr, fn, ctx);
}

extern "C" int bbc_circle_workers_available(void)
{
#ifdef ARM_ALLOW_MULTI_CORE
    return s_mc_ok;
#else
    return 0;
#endif
}

extern "C" int bbc_circle_remove_worker(int handle)
{
#ifdef ARM_ALLOW_MULTI_CORE
    worker_t *w;
    unsigned core;
    unsigned seen;
    uint64_t start;

    if (handle < 0 || handle >= WORKERS_MAX) {
        return 0;
    }
    w = &s_workers[handle];
    if (__atomic_load_n(&w->state, __ATOMIC_ACQUIRE) != WORKER_ACTIVE) {
        return 0;
    }
    core = w->core;
    __atomic_store_n(&w->state, WORKER_DISABLED, __ATOMIC_RELEASE);
    __atomic_sub_fetch(&s_core_workers[core], 1u, __ATOMIC_RELAXED);
    kick_core(core);
    /* Two passes of the owning core: one may have been inside the call. */
    seen = __atomic_load_n(&s_worker_pass[core], __ATOMIC_ACQUIRE);
    start = (uint64_t)CTimer::GetClockTicks64();
    while (__atomic_load_n(&s_worker_pass[core], __ATOMIC_ACQUIRE) - seen < 2u &&
           (uint64_t)CTimer::GetClockTicks64() - start < 50000u) {
        kick_core(core);
    }
    if (__atomic_load_n(&s_worker_pass[core], __ATOMIC_ACQUIRE) - seen < 2u) {
        return -1; /* the slot stays disabled while the core may be inside */
    }
    __atomic_store_n(&w->state, WORKER_FREE, __ATOMIC_RELEASE);
    return 0;
#else
    (void)handle;
    return 0;
#endif
}

extern "C" void bbc_circle_wake_core(unsigned core)
{
#ifdef ARM_ALLOW_MULTI_CORE
    /* A core with no worker stays asleep. */
    if (core >= 1u && core < 4u &&
        __atomic_load_n(&s_core_workers[core], __ATOMIC_RELAXED) != 0) {
        kick_core(core);
    }
#else
    (void)core;
#endif
}

// Circle's halt() on core 0 waits for every secondary core to halt, and the
// secondary cores wait for the go signal. Give it even if the cores check did
// not run, so the image can halt (and leave QEMU).
static void release_secondary_cores(void)
{
#ifdef ARM_ALLOW_MULTI_CORE
    AtomicSet(&s_mc_go, 1);
    DataSyncBarrier();
    for (unsigned core = 1; core < 4u; core++) {
        kick_core(core);
    }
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
    for (unsigned c = 1; c < 4u; c++) {
        kick_core(c);
    }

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
    : m_CPUThrottle(CPUSpeedMaximum),
      m_Screen(m_Options.GetWidth(), m_Options.GetHeight()),
      m_Logger(LogDebug, &m_Timer),
      m_Timer(&m_Interrupt),
      m_USBHCI(&m_Interrupt, &m_Timer, TRUE),
      m_EMMC(&m_Interrupt, &m_Timer, &m_ActLED)
{
    s_pSerial = &m_Serial;
    s_pInterrupt = &m_Interrupt;
    s_pTimer = &m_Timer;
    s_pUSBHCI = &m_USBHCI;
    s_pDevices = &m_DeviceNameService;

    m_ActLED.Blink(5);
}

CKernel::~CKernel(void)
{
}

boolean CKernel::Initialize(void)
{
    boolean bOK = TRUE;

    /* The serial port first, so a board whose screen does not start (a Pi 4
     * with no display) still says so. */
    if (bOK) {
        bOK = m_Serial.Initialize(115200);
    }
    if (bOK) {
        bOK = m_Logger.Initialize(&s_log_sink);
        if (bOK) {
            m_Logger.RegisterPanicHandler(log_panic);
        }
    }
    if (bOK) {
        /* No frame buffer is not a failure: the machine, the network, the
         * control port and the remote display all run without one. */
        boolean screen_ok = FALSE;
#ifdef BBC_QEMU
        /* nofb=1 in cmdline.txt stands in for a Pi with no display. */
        boolean forced = m_Options.GetAppOptionDecimal("nofb", 0) != 0;

        if (!forced) {
            screen_ok = m_Screen.Initialize();
        }
#else
        screen_ok = m_Screen.Initialize();
#endif
        if (screen_ok) {
            s_pScreen = &m_Screen;
            bbc_boot_show(&m_Screen);
        } else {
            static const char msg[] = "screen: no frame buffer; running "
                                      "headless\r\n";

            (void)m_Serial.Write(msg, sizeof(msg) - 1u);
        }
    }
    if (bOK) {
        bOK = m_Interrupt.Initialize();
    }
    if (bOK) {
        bOK = m_Timer.Initialize();
    }
    if (bOK) {
        /* Prove the wake timer here, not in the first field. */
        wake_init();
    }
    if (bOK) {
#if defined(BBC_QEMU) && RASPPI == 4
        /* QEMU's Pi 4 has no PCIe bus, so no xHCI controller to start. */
        s_usb_ok = 0;
#else
        s_usb_ok = m_USBHCI.Initialize() ? 1 : 0;
#endif
        bbc_circle_sd_ready(m_EMMC.Initialize() ? 1 : 0);
    }
#ifdef ARM_ALLOW_MULTI_CORE
    if (bOK) {
        calibrate_counter();
        s_pMultiCore = new CProofMultiCore(CMemorySystem::Get());
        if (s_pMultiCore != nullptr) {
            s_mc_ok = s_pMultiCore->Initialize() ? 1 : 0;
        }
    }
#endif
    if (!bOK && bbc_boot_active()) {
        static const char msg[] = "kernel: start-up failed\r\n";

        bbc_boot_end();
        write_all_console(msg, sizeof(msg) - 1u);
    }
    return bOK;
}

static int can_write_report(void)
{
    int ok = bbc_circle_write_file("PH0PI.TXT", "", 0, 0) == 0;

    bbc_circle_report_finish();
    return ok && bbc_circle_delete_file("PH0PI.TXT") == 0;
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

/* One startup line naming the board, written to the screen and the serial
 * port before anything else runs. */
static void log_board(void)
{
    bbc_circle_board_t board;

    bbc_circle_board(&board);
    console_printf("board: %s, %s, revision %08x, %u MB, ARM %u to %u MHz, "
                   "USB %s, network %s",
                   board.name, board.soc, board.revision, board.ram_mb,
                   board.arm_min_mhz, board.arm_max_mhz, board.usb,
                   board.network);
    if (!board.matches_build) {
        /* A fault: the whole text, not a status line. */
        bbc_boot_end();
        console_printf("board: this image is built for the Pi %u but the SoC "
                       "is %s; use the kernel for this board",
                       board.build, board.soc);
    }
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

    log_board();

    if (sd_argc == 0) {
        bbc_live_devices devices = {s_pScreen, &m_Serial, &m_DeviceNameService,
                                    s_usb_ok ? &m_USBHCI : nullptr,
                                    &m_Interrupt};
        bbc_live_run(devices);
    }
    /* Not a live card: the runner's text goes to the plain console. */
    bbc_boot_end();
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
