#include "remote.h"

#include "circle_hal.h"
#include "format.h"

extern "C" {
#include "rfb_server.h"
}

#include <circle/bcmrandom.h>
#include <circle/net/in.h>
#include <circle/net/ipaddress.h>
#include <circle/net/mdnspublisher.h>
#include <circle/net/netsubsystem.h>
#include <circle/net/socket.h>
#include <circle/sched/scheduler.h>
#include <circle/sched/task.h>
#include <circle/string.h>
#include <circle/synchronize.h>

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
static int s_on;
static int s_serving;
static unsigned s_frame_seq;
static const uint8_t *s_canvas;
static const uint32_t *s_palette;
static char s_password[RFB_PASSWORD_MAX + 1];
static char s_hostname[32];
static const char *s_failure;
static unsigned s_width;
static unsigned s_height;

static void log_text(const char *fmt, const char *arg)
{
    char line[120];
    int n = bbc_snprintf(line, sizeof(line) - 2u, fmt, arg);

    if (n < 0) {
        return;
    }
    if ((size_t)n > sizeof(line) - 3u) {
        n = (int)(sizeof(line) - 3u);
    }
    line[n++] = '\r';
    line[n++] = '\n';
    bbc_circle_write(line, (size_t)n);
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

static void on_text(void *context, const char *text, size_t len)
{
    (void)context;
    if (len > TEXT_MAX - s_text_len) {
        len = TEXT_MAX - s_text_len;
    }
    memcpy(s_text + s_text_len, text, len);
    s_text_len += len;
}

static void fill_random(void *context, uint8_t *out, size_t len)
{
    (void)context;
    if (s_random == nullptr) {
        s_random = new CBcmRandomNumberGenerator;
    }
    for (size_t i = 0; i < len; i += 4u) {
        u32 r = s_random->GetNumber();

        for (size_t j = 0; j < 4u && i + j < len; j++) {
            out[i + j] = (uint8_t)(r >> (8u * j));
        }
    }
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
    bbc_circle_wake_worker();
}

class remote_task : public CTask {
public:
    void Run(void) override
    {
        CScheduler *sched = CScheduler::Get();
        CmDNSPublisher *mdns;
        CSocket listener(s_net, IPPROTO_TCP);
        rfb_server_t *rfb;

        while (!s_net->IsRunning()) {
            sched->MsSleep(100);
        }
        rfb = rfb_server_create(s_width, s_height, s_hostname);
        if (rfb == nullptr || listener.Bind(BBC_REMOTE_PORT) < 0 ||
            listener.Listen() < 0) {
            s_failure = "cannot listen";
            log_text("remote: %s", s_failure);
            return;
        }
        rfb_server_set_handlers(rfb, on_key, on_text, nullptr);
        rfb_server_set_random(rfb, fill_random, nullptr);
        s_job_canvas = new uint8_t[(size_t)s_width * s_height];
        s_worker = s_job_canvas != nullptr &&
                   bbc_circle_add_worker(encode_worker) == 0;
        log_text("remote: updates encoded on core %s", s_worker ? "3" : "0");
        {
            char line[80];

            bbc_remote_describe(line, sizeof(line));
            log_text("remote: listening on %s", line);
        }
        mdns = new CmDNSPublisher(s_net);
        if (mdns != nullptr) {
            (void)mdns->PublishService(s_hostname, "_rfb._tcp",
                                       BBC_REMOTE_PORT);
        }
        for (;;) {
            CIPAddress from;
            u16 port;
            CSocket *client = listener.Accept(&from, &port);

            if (client == nullptr) {
                sched->MsSleep(100);
                continue;
            }
            if (s_on) {
                CString who;

                from.Format(&who);
                log_text("remote: viewer %s connected", (const char *)who);
                serve(rfb, client);
                log_text("remote: viewer %s gone", (const char *)who);
            }
            delete client;
        }
    }

private:
    /* Serve one viewer. The task yields on every pass, so no step keeps
     * the emulation core for long. */
    static void serve(rfb_server_t *rfb, CSocket *client)
    {
        CScheduler *sched = CScheduler::Get();
        static uint8_t buffer[RECEIVE_SIZE];
        unsigned seen = s_frame_seq - 1u;
        int closing = 0;

        rfb_server_set_password(rfb, s_password);
        rfb_server_connect(rfb);
        s_serving = 1;
        while (s_on) {
            const uint8_t *data;
            size_t pending;
            int n = 0;

            sched->Yield();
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
                seen = s_frame_seq;
                start_job(rfb);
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
    }
};

void bbc_remote_enable(const bbc_remote_settings &settings, int on,
                       const uint8_t *canvas, unsigned width, unsigned height,
                       const uint32_t *palette)
{
    s_canvas = canvas;
    s_width = width;
    s_height = height;
    s_palette = palette;
    bbc_snprintf(s_password, sizeof(s_password), "%s",
                 settings.password != nullptr ? settings.password : "");
    s_on = on;
    if (!on || s_net != nullptr || s_failure != nullptr) {
        return;
    }
    bbc_snprintf(s_hostname, sizeof(s_hostname), "%s",
                 settings.hostname != nullptr && settings.hostname[0] != '\0'
                     ? settings.hostname
                     : "acorn");
    s_net = new CNetSubSystem(settings.ip, settings.netmask, settings.gateway,
                              settings.dns, s_hostname);
    if (s_net == nullptr || !s_net->Initialize(FALSE)) {
        s_failure = "no network device";
        log_text("remote: %s", s_failure);
        return;
    }
    new remote_task;
}

int bbc_remote_serving(void)
{
    return s_on && s_serving;
}

void bbc_remote_frame(void)
{
    s_frame_seq++;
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
    if (!s_on) {
        bbc_snprintf(out, cap, "%s", "Off");
    } else if (s_failure != nullptr) {
        bbc_snprintf(out, cap, "%s", s_failure);
    } else if (s_net == nullptr || !s_net->IsRunning()) {
        bbc_snprintf(out, cap, "%s", "waiting for the network");
    } else {
        CString ip;

        s_net->GetConfig()->GetIPAddress()->Format(&ip);
        bbc_snprintf(out, cap, "%s:%u%s", (const char *)ip, BBC_REMOTE_PORT,
                     s_serving ? ", viewer connected" : "");
    }
}
