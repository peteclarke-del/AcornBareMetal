#include "remote.h"
#include "netauth.h"

#include "bbc_notice.h"
#include "bbc_problems.h"
#include "circle_hal.h"
#include "format.h"
#include "netwatch.h"

extern "C" {
#include "bbc_wifi.h"
#include "bbc_pointer.h"
#include "rfb_server.h"
}

#include <circle/alloc.h>
#include <circle/bcmrandom.h>
#include <circle/net/in.h>
#include <circle/net/ipaddress.h>
#include <circle/logger.h>
#include <circle/net/mdnsdaemon.h>
#include <circle/net/mdnspublisher.h>
#include <circle/net/netsubsystem.h>
#include <circle/net/socket.h>
#include <circle/sched/scheduler.h>
#include <circle/sched/task.h>
#include <circle/string.h>
#include <circle/synchronize.h>

#ifdef BBC_WIFI
#include <fatfs/ff.h>
#include <wlan/bcm4343.h>
#include <wlan/hostap/wpa_supplicant/wpasupplicant.h>
#endif

#include <string.h>

/* Viewer events, filled by the task and drained by the live loop once a
 * field. The task reads the socket only while a whole receive buffer of
 * key events (8 bytes each) would fit. */
#define KEY_RING 512u
#define TEXT_MAX 4096u
/* Largest piece handed to the socket at once; Send blocks the task while
 * the connection's queue is full, which paces the updates. */
#define SEND_CHUNK 16384u
#define RECEIVE_SIZE 2048u

struct key_event {
    uint32_t keysym;
    uint8_t down;
};

static key_event s_keys[KEY_RING];
static unsigned s_key_head;
static unsigned s_key_tail;
static char s_text[TEXT_MAX];
static size_t s_text_len;
/* The viewer's clipboard as it last sent it: typed only when asked for. */
static char s_clip[TEXT_MAX];
static size_t s_clip_len;
static int s_release_all;

/* Screen updates are encoded on core 3 when it is free, so the emulation
 * core only copies the canvas and moves bytes. s_job is 0 when the server
 * belongs to the task, 1 while core 3 encodes, 2 when it has finished. */
static volatile int s_job;
static rfb_server_t *s_job_server;
static uint8_t *s_job_canvas;
static uint32_t s_job_palette[RFB_PALETTE];
static int s_worker;
/* Made on first use: its registers are not there before the board is up, and
 * not in QEMU's Pi 4. */
static CBcmRandomNumberGenerator *s_random;

static CNetSubSystem *s_net;
static int s_started;
static volatile int s_net_up;
static bbc_net_ready_fn s_ready[4];
static unsigned s_ready_count;
static bbc_remote_settings s_settings;
static bbc_link_t s_link = BBC_LINK_AUTO; /* the link in use, once chosen */
static bbc_net_state_t s_fail = BBC_NET_STARTING; /* why there is no network */
static int s_on;
static int s_serving;
static unsigned s_frame_seq;
static volatile int s_want;
static const uint8_t *s_canvas;
static const uint32_t *s_palette;
static char s_password[RFB_PASSWORD_MAX + 1];
static char s_hostname[32];
static const char *s_failure;
static bool s_eth_failed; /* the Ethernet device did not start */
static unsigned s_width;
/* Written by the remote task, read by the live loop: both run on the one
   core under the cooperative scheduler, so it needs no lock. */
static bbc_pointer_t s_pointer;
static unsigned s_height;

static void log_text(bbc_notice_kind_t kind, const char *fmt, const char *arg)
{
    char line[120];
    int n = bbc_snprintf(line, sizeof(line) - 2u, fmt, arg);

    if (n < 0) {
        return;
    }
    if ((size_t)n > sizeof(line) - 3u) {
        n = (int)(sizeof(line) - 3u);
    }
    line[n] = '\0';
    int level = bbc_circle_notice((int)kind, line);
    line[n++] = '\r';
    line[n++] = '\n';
    if (level == BBC_NOTICE_SHOW) {
        bbc_circle_write(line, (size_t)n);
    } else {
        bbc_circle_serial_write(line, (size_t)n);
    }
}

static unsigned key_room(void)
{
    return (s_key_head + KEY_RING - s_key_tail - 1u) % KEY_RING;
}

static void push_key(uint32_t keysym, int down)
{
    unsigned next = (s_key_tail + 1u) % KEY_RING;

    if (next == s_key_head) {
        return; /* cannot happen while the task checks key_room */
    }
    s_keys[s_key_tail].keysym = keysym;
    s_keys[s_key_tail].down = down != 0 ? 1u : 0u;
    s_key_tail = next;
}

static void on_key(void *context, uint32_t keysym, int down)
{
    (void)context;
    if (keysym != 0u) {
        push_key(keysym, down);
    }
}

static void on_pointer(void *context, unsigned buttons, unsigned x,
                       unsigned y)
{
    (void)context;
    bbc_pointer_event(&s_pointer, buttons, (int)x, (int)y);
}

static void on_text(void *context, const char *text, size_t len)
{
    (void)context;
    /* Viewers send their clipboard when they connect and whenever it
     * changes, so it is kept here and not typed. */
    if (len > TEXT_MAX) {
        len = TEXT_MAX;
    }
    memcpy(s_clip, text, len);
    s_clip_len = len;
}

/* Creating the generator restarts its warm-up on the Pi 3 family, and a read
 * during warm-up waits with interrupts off: most of a second with no field
 * run. It is created when the network is first asked for, so the warm-up is
 * over before a client can connect. */
static void start_random(void)
{
    if (s_random == nullptr) {
        s_random = new CBcmRandomNumberGenerator;
    }
}

static void fill_random(void *context, uint8_t *out, size_t len)
{
    (void)context;
    start_random();
    for (size_t i = 0; i < len; i += 4u) {
        u32 r = s_random->GetNumber();

        for (size_t j = 0; j < 4u && i + j < len; j++) {
            out[i + j] = (uint8_t)(r >> (8u * j));
        }
    }
}

void bbc_net_random(uint8_t *out, size_t len)
{
    fill_random(nullptr, out, len);
}

static int encode_worker(void)
{
    if (__atomic_load_n(&s_job, __ATOMIC_ACQUIRE) != 1) {
        return 0;
    }
    (void)rfb_server_update(s_job_server, s_job_canvas, s_job_palette);
    __atomic_store_n(&s_job, 2, __ATOMIC_RELEASE);
    return 1;
}

/* Core 3 still owns the server. */
static int job_busy(void)
{
    int job = __atomic_load_n(&s_job, __ATOMIC_ACQUIRE);

    if (job == 2) {
        __atomic_store_n(&s_job, 0, __ATOMIC_RELAXED);
        job = 0;
    }
    return job == 1;
}

static void start_job(rfb_server_t *rfb)
{
    if (!s_worker) {
        (void)rfb_server_update(rfb, s_canvas, s_palette);
        return;
    }
    memcpy(s_job_canvas, s_canvas, (size_t)s_width * s_height);
    memcpy(s_job_palette, s_palette, sizeof(s_job_palette));
    s_job_server = rfb;
    __atomic_store_n(&s_job, 1, __ATOMIC_RELEASE);
    bbc_circle_wake_core(3u);
}

/* The newest viewer that has connected and not yet been served. Without a
 * password it replaces the one being served at once. With one, it is
 * authenticated on a second server first and replaces the viewer only once
 * it has passed, so a stranger cannot knock a viewer off. Both tasks run on
 * one core and switch only when they yield, so no lock guards these. */
static CSocket *s_pending;
static uint32_t s_pending_key;
static CSocket *s_listener;

class accept_task : public CTask {
public:
    void Run(void) override
    {
        for (;;) {
            CIPAddress from;
            u16 port;
            CSocket *client = s_listener->Accept(&from, &port);
            uint32_t key;

            if (client == nullptr) {
                CScheduler::Get()->MsSleep(100);
                continue;
            }
            key = bbc_net_address_key(from);
            {
                CString who;

                from.Format(&who);
                if (bbc_net_blocked(key)) {
                    log_text(BBC_NOTICE_VIEWER, "remote: refused %s after failed logins",
                             (const char *)who);
                    delete client;
                    continue;
                }
                log_text(BBC_NOTICE_VIEWER, "remote: viewer %s connected", (const char *)who);
            }
            delete s_pending;
            (void)client->SetOptionSendTimeout(BBC_NET_SEND_TIMEOUT_US);
            s_pending = client;
            s_pending_key = key;
        }
    }
};

class remote_task : public CTask {
public:
    void Run(void) override
    {
        CScheduler *sched = CScheduler::Get();
        CSocket listener(s_net, IPPROTO_TCP);
        rfb_server_t *rfb, *gate;
        CSocket *next = nullptr;
        uint32_t next_key = 0;

        while (!s_net->IsRunning()) {
            sched->MsSleep(100);
        }
        rfb = rfb_server_create(s_width, s_height, s_hostname);
        gate = rfb_server_create(s_width, s_height, s_hostname);
        if (rfb == nullptr || gate == nullptr || listener.Bind(BBC_REMOTE_PORT) < 0 ||
            listener.Listen() < 0) {
            s_failure = "cannot listen";
            log_text(BBC_NOTICE_ERROR, "remote: %s", s_failure);
            bbc_circle_problem(BBC_PROB_REMOTE_FAILED, s_failure);
            return;
        }
        rfb_server_set_handlers(rfb, on_key, on_text, nullptr);
        rfb_server_set_pointer(rfb, on_pointer);
        rfb_server_set_random(rfb, fill_random, nullptr);
        rfb_server_set_handlers(gate, on_key, on_text, nullptr);
        rfb_server_set_random(gate, fill_random, nullptr);
        s_job_canvas = new uint8_t[(size_t)s_width * s_height];
        s_worker = s_job_canvas != nullptr &&
                   bbc_circle_add_worker(encode_worker) == 0;
        log_text(BBC_NOTICE_NETWORK, "remote: updates encoded on core %s", s_worker ? "3" : "0");
        {
            char line[80];

            bbc_remote_describe(line, sizeof(line));
            log_text(BBC_NOTICE_NETWORK, "remote: listening on %s", line);
        }
        if (s_password[0] == '\0') {
            log_text(BBC_NOTICE_ERROR, "remote: %s", "WARNING: no password, anyone on the "
                                    "network can view and type");
            bbc_circle_problem(BBC_PROB_REMOTE_NO_PASSWORD, nullptr);
        }
        bbc_net_publish("_rfb._tcp", BBC_REMOTE_PORT);
        s_listener = &listener;
        new accept_task;
        for (;;) {
            CSocket *client = next;
            int vetted = client != nullptr;
            uint32_t key = next_key;

            next = nullptr;
            if (client == nullptr) {
                client = s_pending;
                if (client == nullptr) {
                    sched->MsSleep(50);
                    continue;
                }
                s_pending = nullptr;
                key = s_pending_key;
            }
            if (s_on) {
                next = serve(&rfb, &gate, client, key, vetted, &next_key);
                log_text(BBC_NOTICE_VIEWER, "remote: %s", "viewer gone");
            }
            delete client;
        }
    }

private:
    /* Drive a waiting viewer through the handshake on the spare server.
     * Returns 1 once it has authenticated, -1 when it is to be dropped. */
    static int vet(rfb_server_t *gate, CSocket *client, uint32_t key,
                   int *closing)
    {
        uint8_t buffer[64];
        const uint8_t *data;
        size_t pending;
        int n;

        if (!*closing) {
            n = client->Receive(buffer, sizeof(buffer), MSG_DONTWAIT);
            if (n < 0) {
                return -1;
            }
            if (n > 0 && rfb_server_receive(gate, buffer, (size_t)n) < 0) {
                *closing = 1;
                if (rfb_server_auth_failures(gate) != 0u) {
                    bbc_net_login_failed(key);
                }
            }
        }
        pending = rfb_server_pending(gate, &data);
        if (pending > 0u) {
            if (client->Send(data, (unsigned)pending, 0) < 0) {
                return -1;
            }
            rfb_server_sent(gate, pending);
        } else if (*closing) {
            return -1;
        }
        if (!*closing && rfb_server_authenticated(gate)) {
            if (s_password[0] != '\0') {
                bbc_net_login_ok(key);
            }
            return 1;
        }
        return 0;
    }

    /* Serve one viewer, or carry on with one that the spare server has
     * already authenticated. Returns the viewer that took over, if any, with
     * the servers swapped so that *active holds its session. The task yields
     * on every pass, so no step keeps the emulation core for long. */
    static CSocket *serve(rfb_server_t **active, rfb_server_t **spare,
                          CSocket *client, uint32_t key, int vetted,
                          uint32_t *taken_key)
    {
        rfb_server_t *rfb = *active;
        CSocket *waiting = nullptr, *taken = nullptr;
        unsigned waiting_since = 0, waiting_closing = 0;
        uint32_t waiting_key = 0;
        int logged_in = vetted;
        CScheduler *sched = CScheduler::Get();
        static uint8_t buffer[RECEIVE_SIZE];
        unsigned seen = s_frame_seq - 1u;
        int closing = 0;

        rfb_server_set_password(rfb, s_password);
        if (!vetted) {
            rfb_server_connect(rfb);
        }
        s_serving = 1;
        s_want = 1;
        while (s_on) {
            const uint8_t *data;
            size_t pending;
            int n = 0;

            sched->Yield();
            if (s_pending != nullptr) {
                if (s_password[0] == '\0') {
                    log_text(BBC_NOTICE_VIEWER, "remote: %s", "viewer replaced");
                    break;
                }
                if (waiting == nullptr) {
                    waiting = s_pending;
                    waiting_key = s_pending_key;
                    s_pending = nullptr;
                    waiting_since = CTimer::GetClockTicks();
                    waiting_closing = 0;
                    rfb_server_set_password(*spare, s_password);
                    rfb_server_connect(*spare);
                } else {
                    delete s_pending;
                    s_pending = nullptr;
                }
            }
            if (waiting != nullptr) {
                int closing_now = (int)waiting_closing;
                int state = vet(*spare, waiting, waiting_key, &closing_now);

                waiting_closing = (unsigned)closing_now;
                if (state > 0) {
                    log_text(BBC_NOTICE_VIEWER, "remote: %s", "viewer replaced");
                    taken = waiting;
                    *taken_key = waiting_key;
                    waiting = nullptr;
                    break;
                }
                if (state < 0 ||
                    CTimer::GetClockTicks() - waiting_since > 10000000u) {
                    delete waiting;
                    waiting = nullptr;
                }
            }
            if (job_busy()) {
                continue;
            }
            if (!closing && key_room() > RECEIVE_SIZE / 8u) {
                n = client->Receive(buffer, sizeof(buffer), MSG_DONTWAIT);
                if (n < 0) {
                    break;
                }
                if (n > 0 && rfb_server_receive(rfb, buffer, (size_t)n) < 0) {
                    closing = 1;
                    if (rfb_server_auth_failures(rfb) != 0u) {
                        bbc_net_login_failed(key);
                    }
                }
                if (!logged_in && rfb_server_authenticated(rfb)) {
                    logged_in = 1;
                    if (s_password[0] != '\0') {
                        bbc_net_login_ok(key);
                    }
                }
            }
            pending = rfb_server_pending(rfb, &data);
            if (pending > 0u) {
                unsigned len = pending > SEND_CHUNK ? SEND_CHUNK
                                                    : (unsigned)pending;

                if (client->Send(data, len, 0) < 0) {
                    break;
                }
                rfb_server_sent(rfb, len);
            } else if (closing) {
                break;
            } else if (rfb_server_ready(rfb) && s_canvas != nullptr &&
                       (n > 0 || seen != s_frame_seq)) {
                s_want = seen == s_frame_seq;
                seen = s_frame_seq;
                start_job(rfb);
            } else if (rfb_server_ready(rfb)) {
                s_want = 1;
            }
        }
        while (job_busy()) {
            sched->Yield();
        }
        s_serving = 0;
        /* Keys still queued from this viewer would follow the release and
         * stay held. The loop runs on this core between task passes. */
        s_key_head = s_key_tail;
        s_release_all = 1;
        bbc_pointer_reset(&s_pointer);
        s_clip_len = 0;
        delete waiting;
        if (taken != nullptr) {
            rfb_server_t *old = *active;

            *active = *spare;
            *spare = old;
        }
        return taken;
    }
};

static void fail(bbc_net_state_t state, const char *what)
{
    s_fail = state;
    bbc_netwatch_error(what);
    log_text(BBC_NOTICE_NETWORK, "remote: %s", what);
}

/* Read config/wpa_supplicant.conf; 1 when it names a network. */
static int wifi_configured(void)
{
    bbc_wifi_conf_t conf;
    size_t size = 0;
    uint8_t *text = bbc_circle_read_file(BBC_WIFI_CONF_FILE, &size);
    int configured;

    if (text == nullptr) {
        return 0;
    }
    configured = bbc_wifi_parse_conf((const char *)text, size, &conf);
    free(text);
    return configured;
}

#ifdef BBC_WIFI
static CBcm4343Device *s_wlan;

/* The driver picks one of these sets by chip and fails inside the Plan 9
 * layer when a file of the set is missing, so check them first. The 43455
 * set has its own names on the Pi 5 and Pi 500. A set counts
 * when its .bin is present; every counted set needs its other two files. */
static int wifi_firmware_complete(void)
{
    static const char *const bases[] = {
        "brcmfmac43430-sdio",
#if RASPPI <= 4
        "brcmfmac43455-sdio",
#else
        "brcmfmac43455-sdio.raspberrypi,5-model-b",
#endif
        "brcmfmac43456-sdio"};
    static const char *const others[] = {".clm_blob", ".txt"};
    FILINFO info;
    CString path;
    int found = 0;

    for (size_t b = 0; b < sizeof bases / sizeof *bases; b++) {
        path.Format("SD:/" BBC_WIFI_FIRMWARE_DIR "/%s.bin", bases[b]);
        if (f_stat(path, &info) != FR_OK) {
            continue;
        }
        found = 1;
        for (size_t o = 0; o < sizeof others / sizeof *others; o++) {
            path.Format("SD:/" BBC_WIFI_FIRMWARE_DIR "/%s%s", bases[b],
                        others[o]);
            if (f_stat(path, &info) != FR_OK) {
                return 0;
            }
        }
    }
    return found;
}

/* Load the chip's firmware from the card. Returns BBC_NET_STARTING when the
 * device is up, else the reason it is not. */
static bbc_net_state_t wifi_device_start(void)
{
    if (!bbc_circle_sd_mount() || !wifi_firmware_complete()) {
        return BBC_NET_WIFI_NO_FIRMWARE;
    }
    s_wlan = new CBcm4343Device("SD:/" BBC_WIFI_FIRMWARE_DIR "/");
    if (s_wlan == nullptr || !s_wlan->Initialize()) {
        s_wlan = nullptr; /* the driver keeps its own state; do not free */
        return BBC_NET_WIFI_NO_DEVICE;
    }
    return BBC_NET_STARTING;
}

static int wifi_supplicant_start(void)
{
    CWPASupplicant *supplicant =
        new CWPASupplicant("SD:/" BBC_WIFI_CONF_FILE);

    return supplicant != nullptr && supplicant->Initialize();
}
#else
static bbc_net_state_t wifi_device_start(void)
{
    return BBC_NET_WIFI_NO_DEVICE;
}

static int wifi_supplicant_start(void)
{
    return 0;
}
#endif

/* Brings the network up in the background: chooses the link, starts the
 * Wi-Fi chip and its supplicant when needed, then the viewer task. Nothing
 * on the way blocks the other tasks for long, and every failure leaves the
 * remote off with a reason for the menu. */
class net_task : public CTask {
public:
    net_task() : CTask(0x20000u) {}

    void Run(void) override
    {
        bbc_link_t setting = (bbc_link_t)s_settings.link;
        int built = bbc_wifi_driver_built();
        int configured =
            setting != BBC_LINK_ETHERNET && built && wifi_configured();
        bbc_net_state_t device = BBC_NET_STARTING;
        bbc_link_t chosen;

        if (setting == BBC_LINK_WIFI && !built) {
            fail(BBC_NET_WIFI_NOT_BUILT, "Wi-Fi: not in this build");
            return;
        }
        if (setting == BBC_LINK_WIFI && !configured) {
            fail(BBC_NET_WIFI_NO_NETWORK, "Wi-Fi: no network configured");
            return;
        }
        if (configured) {
            device = wifi_device_start();
            if (device != BBC_NET_STARTING) {
                log_text(BBC_NOTICE_ERROR, "remote: Wi-Fi cannot start (%s)",
                         device == BBC_NET_WIFI_NO_FIRMWARE
                             ? "no firmware on the card"
                             : "no network device");
            }
        }
        chosen = bbc_wifi_choose(setting, configured,
                                 device == BBC_NET_STARTING);
        if (chosen == BBC_LINK_WIFI && device != BBC_NET_STARTING) {
            s_fail = device;
            bbc_netwatch_error(device == BBC_NET_WIFI_NO_FIRMWARE
                                   ? "Wi-Fi: no firmware on the card"
                                   : "Wi-Fi: no network device");
            return;
        }
        const TNetDeviceType type = chosen == BBC_LINK_WIFI
                                        ? NetDeviceTypeWLAN
                                        : NetDeviceTypeEthernet;

        s_net = new CNetSubSystem(
            s_settings.ip, s_settings.netmask, s_settings.gateway,
            s_settings.dns, s_hostname, type);

        if (s_net == nullptr || !s_net->Initialize(FALSE)) {
            s_net = nullptr;
            bbc_netwatch_start(nullptr, type, s_settings.ip == nullptr,
                               "no network device");
            if (chosen == BBC_LINK_WIFI) {
                fail(BBC_NET_WIFI_NO_DEVICE, "no network device");
            } else {
                s_link = chosen;
                s_eth_failed = true;
            }
            return;
        }
        if (chosen == BBC_LINK_WIFI && !wifi_supplicant_start()) {
            s_failure = "Wi-Fi: supplicant failed";
            log_text(BBC_NOTICE_ERROR, "remote: %s", s_failure);
            bbc_circle_problem(BBC_PROB_REMOTE_FAILED, s_failure);
            bbc_netwatch_error(s_failure);
            return;
        }
        s_link = chosen;
        bbc_netwatch_start(s_net, type, s_settings.ip == nullptr, nullptr);
        log_text(BBC_NOTICE_NETWORK, "remote: link %s", chosen == BBC_LINK_WIFI ? "Wi-Fi"
                                                            : "Ethernet");
        s_net_up = 1;
        for (unsigned i = 0; i < s_ready_count; i++) {
            s_ready[i]();
        }
    }
};

static void start_remote_task(void)
{
    new remote_task;
}

void bbc_net_require(const bbc_remote_settings &settings,
                     bbc_net_ready_fn ready)
{
    for (unsigned i = 0; i < s_ready_count; i++) {
        if (s_ready[i] == ready) {
            return;
        }
    }
    if (s_ready_count < sizeof(s_ready) / sizeof(s_ready[0])) {
        s_ready[s_ready_count++] = ready;
    }
    if (s_net_up) {
        ready();
    }
    if (s_started) {
        return;
    }
    s_started = 1;
    s_settings = settings;
    bbc_snprintf(s_hostname, sizeof(s_hostname), "%s",
                 settings.hostname != nullptr && settings.hostname[0] != '\0'
                     ? settings.hostname
                     : "acorn");
    s_settings.hostname = s_hostname;
    start_random();
    bbc_netwatch_init();
    new net_task;
}

#define PUBLISHERS 2u

static CmDNSPublisher *s_publisher[PUBLISHERS];
static unsigned s_publishers;

void bbc_net_publish(const char *service, uint16_t port)
{
    CmDNSPublisher *mdns;
    int done = 0;

    if (s_net == nullptr || s_publishers >= PUBLISHERS) {
        return;
    }
    mdns = new CmDNSPublisher(s_net);
    if (mdns == nullptr) {
        return;
    }
    s_publisher[s_publishers++] = mdns;
    for (unsigned tries = 0; tries < 25u && !done; tries++) {
        done = mdns->PublishService(s_hostname, service, port);
        if (!done) {
            CScheduler::Get()->MsSleep(200);
        }
    }
    if (!done) {
        log_text(BBC_NOTICE_ERROR, "mDNS: cannot publish %s", service);
        return;
    }
    CString name = CmDNSDaemon::Get()->GetHostname();

    if (strcmp((const char *)name, s_hostname) != 0) {
        log_text(BBC_NOTICE_NETWORK, "mDNS: the name is %s.local, as another host has this one",
                 (const char *)name);
    }
}

void bbc_net_announce(void)
{
#ifdef CIRCLE_NET_WATCH
    for (unsigned i = 0; i < s_publishers; i++) {
        s_publisher[i]->Announce();
    }
#endif
}

CNetSubSystem *bbc_net_subsystem(void)
{
    return s_net_up ? s_net : nullptr;
}

const char *bbc_net_hostname(void)
{
    return s_hostname;
}

void bbc_remote_enable(const bbc_remote_settings &settings, int on,
                       const uint8_t *canvas, unsigned width, unsigned height,
                       const uint32_t *palette)
{
    s_canvas = canvas;
    s_width = width;
    s_height = height;
    bbc_pointer_init(&s_pointer, (int)width, (int)height);
    s_palette = palette;
    bbc_snprintf(s_password, sizeof(s_password), "%s",
                 settings.password != nullptr ? settings.password : "");
    s_on = on;
    if (on) {
        bbc_net_require(settings, start_remote_task);
    }
}

int bbc_remote_serving(void)
{
    return s_on && s_serving;
}

void bbc_remote_frame(void)
{
    s_want = 0;
    s_frame_seq++;
}

int bbc_remote_wants_frame(void)
{
    return s_want;
}

int bbc_remote_take_key(uint32_t *keysym, int *down)
{
    if (s_release_all) {
        s_release_all = 0;
        *keysym = 0u;
        *down = 0;
        return 1;
    }
    if (s_key_head == s_key_tail) {
        return 0;
    }
    *keysym = s_keys[s_key_head].keysym;
    *down = s_keys[s_key_head].down;
    s_key_head = (s_key_head + 1u) % KEY_RING;
    return 1;
}

unsigned bbc_remote_take_pointer(int *dx, int *dy)
{
    return bbc_pointer_take(&s_pointer, dx, dy);
}

int bbc_remote_paste(void)
{
    size_t len = s_clip_len;

    if (len > TEXT_MAX - s_text_len) {
        len = TEXT_MAX - s_text_len;
    }
    memcpy(s_text + s_text_len, s_clip, len);
    s_text_len += len;
    return len != 0u;
}

size_t bbc_remote_take_text(char *out, size_t cap)
{
    size_t len = s_text_len < cap ? s_text_len : cap;

    memcpy(out, s_text, len);
    memmove(s_text, s_text + len, s_text_len - len);
    s_text_len -= len;
    return len;
}

void bbc_remote_describe(char *out, size_t cap)
{
    bbc_net_state_t state = BBC_NET_STARTING;
    CString ip;

    if (!s_on) {
        bbc_snprintf(out, cap, "%s", "Off");
        return;
    }
    if (s_failure != nullptr) {
        bbc_snprintf(out, cap, "%s", s_failure);
        return;
    }
    if (s_fail != BBC_NET_STARTING) {
        state = s_fail;
    } else if (s_net != nullptr && s_net->IsRunning()) {
        state = BBC_NET_UP;
        s_net->GetConfig()->GetIPAddress()->Format(&ip);
    } else if (s_link == BBC_LINK_WIFI) {
#ifdef BBC_WIFI
        state = s_wlan != nullptr && s_wlan->IsLinkUp()
                    ? BBC_NET_WIFI_ADDRESS
                    : BBC_NET_WIFI_CONNECTING;
#endif
    } else if (s_net != nullptr || s_eth_failed) {
        char watch[64];

        bbc_netwatch_status(watch, sizeof(watch));
        bbc_snprintf(out, cap, "Ethernet: %s", watch);
        return;
    }
    bbc_net_describe(out, cap, s_link, state, (const char *)ip,
                     BBC_REMOTE_PORT, s_serving);
}
