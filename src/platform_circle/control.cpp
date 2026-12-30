#include "control.h"
#include "netauth.h"

#include "live.h"
#include "ntp.h"
#include "version.h"

#include "bbc_notice.h"
#include "bbc_problems.h"
#include "circle_hal.h"
#include "format.h"

extern "C" {
#include "ctl_auth.h"
#include "crashrec.h"
#include "ctl_chatter.h"
#include "ctl_proto.h"
#include "ctl_session.h"
}

#include <circle/logger.h>
#include <circle/timer.h>
#include <circle/net/in.h>
#include <circle/net/ipaddress.h>
#include <circle/net/mdnspublisher.h>
#include <circle/net/netsubsystem.h>
#include <circle/net/socket.h>
#include <circle/sched/scheduler.h>
#include <circle/sched/task.h>

#include <stdlib.h>
#include <string.h>

#define MAX_CONNECTIONS CTL_MAX_CLIENTS
#define RECEIVE_SIZE 2048u
#define SEND_CHUNK 1400u

static bbc_config_control_t s_cfg;
static bbc_remote_settings s_net_settings;
static char s_password[BBC_CONFIG_CONTROL_PASSWORD_MAX + 1];
static ctl_session_t s_session;
static ctl_ops_t s_ops;
static ctl_chatter_t s_chatter;
static const char *s_state = "off";
static int s_ready_registered;
static int s_listening;
static int s_enabled;

class control_conn;
static control_conn *s_conns[MAX_CONNECTIONS];

/* The card, for the file commands. Each call touches the card once, so a
 * transfer costs the live loop one short wait per pass. */
struct list_context {
    ctl_dir_emit_t emit;
    void *ctx;
};

static void list_entry(void *context, const char *name, int is_dir,
                       uint32_t size)
{
    list_context *l = (list_context *)context;
    ctl_dirent_t e;
    size_t n = strlen(name);

    if (n >= sizeof(e.name)) {
        return;
    }
    memset(&e, 0, sizeof(e));
    memcpy(e.name, name, n);
    e.size = size;
    e.is_dir = is_dir ? 1 : 0;
    (void)l->emit(l->ctx, &e);
}

static int card_list(void *, const char *path, ctl_dir_emit_t emit, void *ctx)
{
    list_context l = {emit, ctx};

    return bbc_circle_list_dir_alias(path, list_entry, &l) >= 0 ? 0 : CTL_E_NOT_FOUND;
}

static int card_stat(void *, const char *path, ctl_dirent_t *out)
{
    uint64_t size;
    int dir;

    if (bbc_circle_stat(path, &size, &dir) != 0) {
        return CTL_E_NOT_FOUND;
    }
    memset(out, 0, sizeof(*out));
    out->size = size > 0xFFFFFFFFu ? 0xFFFFFFFFu : (uint32_t)size;
    out->is_dir = dir ? 1 : 0;
    return 0;
}

static int card_read(void *, const char *path, uint64_t offset, void *buf,
                     size_t len)
{
    return bbc_circle_read_at(path, offset, buf, len);
}

static int card_write_open(void *, const char *path, uint64_t)
{
    switch (bbc_circle_wopen(path)) {
    case 0:
        return 0;
    case BBC_CIRCLE_W_BUSY:
        return CTL_E_BUSY;
    case BBC_CIRCLE_W_NO_PATH:
        return CTL_E_NOT_FOUND;
    default:
        return CTL_E_CARD;
    }
}

static int card_write(void *, const void *data, size_t len)
{
    return bbc_circle_wwrite(data, len) == 0 ? 0 : CTL_E_CARD;
}

static int card_write_close(void *, int commit)
{
    return bbc_circle_wclose(commit) == 0 ? 0 : CTL_E_CARD;
}

static int log_tail(void *, unsigned lines, char *out, size_t cap)
{
    return (int)bbc_circle_log_tail(out, cap, lines);
}

static int log_crash(void *, char *out, size_t cap, int clear)
{
    size_t size = 0;
    char *text = (char *)bbc_circle_read_file(CRASHREC_FILE, &size);
    int len;

    if (text == nullptr) {
        return 0;
    }
    len = (int)(size < cap - 1u ? size : cap - 1u);
    memcpy(out, text, (size_t)len);
    out[len] = '\0';
    free(text);
    if (clear && bbc_circle_delete_file(CRASHREC_FILE) == 0) {
        bbc_problems_clear_code(BBC_PROB_CRASH_RECORD);
    }
    return len;
}

static const ctl_log_ops_t s_log_ops = {log_tail, log_crash};

static int card_remove(void *, const char *path)
{
    return bbc_circle_delete_file(path) == 0 ? 0 : CTL_E_NOT_FOUND;
}

static int card_rename(void *, const char *from, const char *to)
{
    return bbc_circle_rename(from, to) == 0 ? 0 : CTL_E_NOT_FOUND;
}

static int card_make_dir(void *, const char *path)
{
    return bbc_circle_make_dir(path) == 0 ? 0 : CTL_E_CARD;
}

static int card_free(void *, uint64_t *bytes)
{
    return bbc_circle_free_space(bytes) == 0 ? 0 : CTL_E_CARD;
}

static const char *card_held(void *, const char *path)
{
    return bbc_live_holds(path);
}

static void card_flush(void *, const char *path)
{
    bbc_live_flush(path);
}

static volatile int s_reboot_due;

static void card_reboot(void *)
{
    s_reboot_due = 1;
}

int bbc_control_reboot_due(void)
{
    return s_reboot_due;
}

static ctl_card_ops_t s_card = {};

static void card_init(void)
{
    s_card.list = card_list;
    s_card.stat = card_stat;
    s_card.read = card_read;
    s_card.write_open = card_write_open;
    s_card.write = card_write;
    s_card.write_close = card_write_close;
    s_card.remove = card_remove;
    s_card.rename = card_rename;
    s_card.make_dir = card_make_dir;
    s_card.free_space = card_free;
    s_card.held = card_held;
    s_card.flush = card_flush;
    s_card.reboot = card_reboot;
}

static uint32_t now_ms(void)
{
    return (uint32_t)(bbc_circle_now_ns() / 1000000u);
}

static uint32_t op_now_ms(void *user)
{
    (void)user;
    return now_ms();
}

/* quiet: the line goes to the log and the serial port, never the screen.
 * Connection traffic comes at script rate and must not redraw the log column
 * in the emulator's fields. */
static void log_line(bbc_notice_kind_t kind, const char *fmt, const char *arg,
                     int quiet)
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
    if (level == BBC_NOTICE_SHOW && !quiet) {
        bbc_circle_write(line, (size_t)n);
    } else {
        bbc_circle_serial_write(line, (size_t)n);
    }
}

static void log_text(bbc_notice_kind_t kind, const char *fmt, const char *arg)
{
    log_line(kind, fmt, arg, 0);
}

static void log_quiet(const char *fmt, const char *arg)
{
    log_line(BBC_NOTICE_CONTROL, fmt, arg, 1);
}

static const char *format_address(uint32_t addr, char *out, size_t cap)
{
    bbc_snprintf(out, cap, "%u.%u.%u.%u", (addr >> 24) & 255u,
                 (addr >> 16) & 255u, (addr >> 8) & 255u, addr & 255u);
    return out;
}

/* The folded connection lines: one when an address first arrives, one
 * summary when it has gone quiet. */
static void report_chatter(void)
{
    uint32_t addr, sessions;
    char text[16], line[48];

    while (ctl_chatter_poll(&s_chatter, now_ms(), &addr, &sessions)) {
        format_address(addr, text, sizeof(text));
        if (sessions > 1u) {
            bbc_snprintf(line, sizeof(line), "%s: %u sessions", text, sessions);
            log_quiet("control: client %s", line);
        } else {
            log_quiet("control: client %s gone", text);
        }
    }
}

static void hex_nonce(char out[CTL_NONCE_HEX + 1])
{
    uint8_t raw[CTL_NONCE_HEX / 2];

    bbc_net_random(raw, sizeof(raw));
    for (unsigned i = 0; i < sizeof(raw); i++) {
        out[2u * i] = "0123456789abcdef"[raw[i] >> 4];
        out[2u * i + 1u] = "0123456789abcdef"[raw[i] & 15u];
    }
    out[CTL_NONCE_HEX] = '\0';
}

/* One client. The task reads without blocking and yields on every pass, so
 * a slow or silent peer holds nothing but its own slot. */
class control_conn : public CTask {
public:
    control_conn(CSocket *socket, uint32_t address)
        : CTask(0x10000u), m_socket(socket), m_address(address)
    {
    }

    int unauthenticated(void) const
    {
        return m_proto.password_required != 0 && m_proto.authed == 0;
    }

    uint32_t address(void) const { return m_address; }

    /* Whether the peer is quiet for long enough, and not mid-transfer, to be
     * dropped to make room for a new client. */
    int evictable(unsigned seconds) const
    {
        return ctl_proto_evictable(&m_proto, quiet_ms(), seconds);
    }
    uint32_t quiet_ms(void) const { return now_ms() - m_last_rx; }
    void evict(void) { m_evict = 1; }

    void Run(void) override
    {
        CScheduler *sched = CScheduler::Get();
        char nonce[CTL_NONCE_HEX + 1];
        uint8_t pending[RECEIVE_SIZE];
        size_t pending_len = 0;
        uint32_t born = now_ms();
        uint32_t line_since = born;
        int was_authed = 0;
        int counted = 0;
        uint32_t rx_acc = 0;

        m_last_rx = born;
        /* A peer that stops reading ends the send, not the whole port. */
        (void)m_socket->SetOptionSendTimeout(CTL_SEND_TIMEOUT_US);

        hex_nonce(nonce);
        ctl_proto_init(&m_proto, &s_ops, &s_session,
                       s_cfg.open ? 0 : 1, nonce);
        ctl_proto_set_password(&m_proto, s_password);
        ctl_hub_add(&s_session.hub, &m_proto);
        for (;;) {
            const uint8_t *out;
            size_t out_len;
            uint32_t now;
            int failures = m_proto.auth_failures;

            sched->Yield();
            now = now_ms();
            if (pending_len < sizeof(pending)) {
                int n = m_socket->Receive(pending + pending_len,
                                          (unsigned)(sizeof(pending) -
                                                     pending_len),
                                          MSG_DONTWAIT);

                if (n < 0) {
                    break;
                }
                pending_len += (size_t)n;
                if (n > 0) {
                    /* In a transfer the peer must keep up a minimum rate,
                     * so a byte a minute cannot hold the writer. */
                    rx_acc += (uint32_t)n;
                    if (!ctl_proto_transferring(&m_proto) ||
                        rx_acc >= CTL_PUT_MIN_BYTES) {
                        m_last_rx = now;
                        rx_acc = 0;
                    }
                }
            }
            if (pending_len > 0) {
                size_t used = ctl_proto_receive(&m_proto, pending, pending_len);

                memmove(pending, pending + used, pending_len - used);
                pending_len -= used;
                if (now_ms() - now >= 1000u) {
                    /* Our own slow work, such as a card write, is not the
                     * peer's silence. */
                    m_last_rx = now_ms();
                }
            }
            ctl_proto_pump(&m_proto);
            if (m_proto.auth_failures != failures) {
                bbc_net_login_failed(m_address);
                log_text(BBC_NOTICE_ERROR, "control: login failed from %s", address_text());
            }
            if (!was_authed && !unauthenticated()) {
                was_authed = 1;
                if (m_proto.password_required != 0) {
                    bbc_net_login_ok(m_address);
                }
                if (ctl_chatter_in(&s_chatter, m_address, now)) {
                    log_quiet("control: client %s logged in", address_text());
                }
                counted = 1;
            }
            out = ctl_proto_pending(&m_proto, &out_len);
            if (out_len > 0) {
                unsigned len = out_len > SEND_CHUNK ? SEND_CHUNK
                                                    : (unsigned)out_len;

                if (m_socket->Send(out, len, 0) < 0) {
                    break;
                }
                ctl_proto_sent(&m_proto, len);
                continue;
            }
            if (ctl_proto_done(&m_proto)) {
                break;
            }
            if (m_proto.line_len == 0 && m_proto.overflow == 0) {
                line_since = now;
            }
            if (ctl_proto_stalled(&m_proto, now - born, now - line_since,
                                  now - m_last_rx)) {
                log_quiet("control: client %s timed out", address_text());
                break;
            }
            if (!s_enabled || m_evict ||
                bbc_net_blocked(m_address)) {
                break;
            }
        }
        ctl_files_abort(&m_proto);
        ctl_hub_remove(&s_session.hub, &m_proto);
        if (ctl_hub_count(&s_session.hub) == 0) {
            ctl_session_release(&s_session);
        }
        for (unsigned i = 0; i < MAX_CONNECTIONS; i++) {
            if (s_conns[i] == this) {
                s_conns[i] = nullptr;
            }
        }
        if (counted) {
            ctl_chatter_out(&s_chatter, m_address, now_ms());
        } else {
            log_quiet("control: client %s gone", address_text());
        }
        delete m_socket;
    }

private:
    const char *address_text(void)
    {
        return format_address(m_address, m_text, sizeof(m_text));
    }

    CSocket *m_socket;
    uint32_t m_address;
    uint32_t m_last_rx = 0;
    volatile int m_evict = 0;
    char m_text[16];
    ctl_proto_t m_proto;
};

static bool may_accept(uint32_t address)
{
    unsigned used = 0;

    if (bbc_net_blocked(address)) {
        return false;
    }
    for (unsigned i = 0; i < MAX_CONNECTIONS; i++) {
        if (s_conns[i] == nullptr) {
            continue;
        }
        used++;
        if (s_conns[i]->unauthenticated() && s_conns[i]->address() == address) {
            return false;
        }
    }
    return used < MAX_CONNECTIONS;
}

/* The first free connection slot, or -1. */
static int free_slot(void)
{
    for (int i = 0; i < (int)MAX_CONNECTIONS; i++) {
        if (s_conns[i] == nullptr) {
            return i;
        }
    }
    return -1;
}

/* With every slot held, ask the connection quiet the longest (over
 * control_evict_seconds, and not mid-transfer) to leave, so idle or parked
 * peers cannot lock the port. Returns 1 if one was asked. */
static int evict_quietest(void)
{
    control_conn *quietest = nullptr;

    for (unsigned i = 0; i < MAX_CONNECTIONS; i++) {
        control_conn *c = s_conns[i];

        if (c != nullptr && c->evictable(s_cfg.evict_seconds) &&
            (quietest == nullptr || c->quiet_ms() > quietest->quiet_ms())) {
            quietest = c;
        }
    }
    if (quietest == nullptr) {
        return 0;
    }
    quietest->evict();
    return 1;
}

class control_listener : public CTask {
public:
    control_listener() : CTask(0x10000u) {}

    void Run(void) override
    {
        CScheduler *sched = CScheduler::Get();
        CNetSubSystem *net = bbc_net_subsystem();
        CSocket listener(net, IPPROTO_TCP);

        while (!net->IsRunning()) {
            sched->MsSleep(100);
        }
        if (listener.Bind(BBC_CONTROL_PORT) < 0 || listener.Listen() < 0) {
            s_state = "cannot listen";
            log_text(BBC_NOTICE_ERROR, "control: %s", s_state);
            bbc_circle_problem(BBC_PROB_CONTROL_FAILED, s_state);
            return;
        }
        bbc_net_publish("_acorn-ctl._tcp", BBC_CONTROL_PORT);
        s_listening = 1;
        s_state = "listening";
        log_text(BBC_NOTICE_CONTROL, "control: listening on port %s", "6500");
        if (s_cfg.open) {
            log_text(BBC_NOTICE_ERROR, "control: %s", "WARNING: no password, anyone on the "
                                    "network has full access");
            bbc_circle_problem(BBC_PROB_CONTROL_NO_PASSWORD, nullptr);
        }
        for (;;) {
            CIPAddress from;
            u16 port;
            CSocket *client = listener.Accept(&from, &port);
            uint32_t key;

            if (client == nullptr) {
                report_chatter();
                sched->MsSleep(100);
                continue;
            }
            key = bbc_net_address_key(from);
            if (!s_enabled || !may_accept(key)) {
                delete client;
                continue;
            }
            if (free_slot() < 0 && evict_quietest()) {
                /* The evicted task frees its slot on its next pass. */
                for (int tries = 0; tries < 50 && free_slot() < 0; tries++) {
                    sched->MsSleep(20);
                }
            }
            if (free_slot() >= 0) {
                s_conns[free_slot()] = new control_conn(client, key);
                client = nullptr;
            }
            delete client;
        }
    }
};

static const ctl_health_t *s_health;

static int op_health(void *user, ctl_health_t *out)
{
    (void)user;
    if (s_health != nullptr) {
        *out = *s_health;
    }
    out->uptime_s = now_ms() / 1000u;
    out->throttled = bbc_circle_throttled();
    return 0;
}

void bbc_control_set_screen(const ctl_screen_ops_t *screen)
{
    s_ops.screen = screen;
}

void bbc_control_set_menu(const ctl_menu_ops_t *menu)
{
    s_ops.menu = menu;
}

void bbc_control_set_config(const ctl_config_ops_t *config)
{
    s_ops.config = config;
}

void bbc_control_set_health(const ctl_health_t *health)
{
    s_health = health;
}

static void start_listener(void)
{
    new control_listener;
}

/* The machine can be set before the settings are applied. */
static void init_once(void)
{
    static int initialised;

    if (!initialised) {
        initialised = 1;
        ctl_session_init(&s_session, "1", "debug,basic,media,screen,menu,config,hw,wcond,profile,config-save,trace-dev,screen-burst,log-crash");
        s_session.build = bbc_build_id + BBC_BUILD_MARKER_LEN;
        s_session.clock = bbc_ntp_clock();
        s_session.board_clock = bbc_ntp_set_board_clock;
        ctl_session_fill_ops(&s_ops);
        s_ops.now_ms = op_now_ms;
        s_ops.health = op_health;
        card_init();
        s_ops.card = &s_card;
        s_ops.log = &s_log_ops;
    }
}

void bbc_control_recover(void)
{
    static int recovered;

    if (!recovered) {
        recovered = 1;
        init_once();
        const unsigned start = CTimer::GetClockTicks();

        ctl_recover_old(&s_card, nullptr, bbc_circle_log_note);

        char line[48];

        bbc_snprintf(line, sizeof line, "card: leftover walk %u ms",
                     (CTimer::GetClockTicks() - start) / 1000u);
        bbc_circle_log_note(line);
    }
}

void bbc_control_configure(const bbc_config_control_t &control,
                           const bbc_remote_settings &net)
{
    init_once();
    s_cfg = control;
    s_card.firmware_ok = control.firmware;
    s_net_settings = net;
    bbc_snprintf(s_password, sizeof(s_password), "%s", control.password);
    s_enabled = 0;
    if (!control.on) {
        s_state = "off";
        ctl_session_release(&s_session);
        return;
    }
    if (!control.open && !ctl_password_valid(control.password)) {
        s_state = "set a password";
        log_text(BBC_NOTICE_ERROR, "control: %s", s_state);
        return;
    }
    s_enabled = 1;
    s_state = s_listening ? "listening" : "starting";
    if (!s_ready_registered) {
        s_ready_registered = 1;
        bbc_net_require(s_net_settings, start_listener);
    }
}

void bbc_control_set_machine(acorn_machine_t *machine, const char *name)
{
    init_once();
    ctl_session_set_machine(&s_session, machine, name);
}

int bbc_control_joy(int port, joy_stick_t *out)
{
    return ctl_session_joy(&s_session, port, out);
}

void bbc_control_set_media(const ctl_media_ops_t *media)
{
    init_once();
    s_ops.media = media;
}

int bbc_control_reset(ctl_reset_t kind)
{
    return ctl_session_reset(&s_session, kind);
}

int bbc_control_enabled(void)
{
    return s_enabled;
}

void bbc_control_tick(void)
{
    ctl_hub_poll(&s_session.hub, now_ms());
}

int bbc_control_field(void)
{
    int ran = ctl_session_field(&s_session);

    bbc_control_tick();
    return ran;
}

unsigned bbc_control_clients(void)
{
    unsigned n = 0;

    for (unsigned i = 0; i < MAX_CONNECTIONS; i++) {
        if (s_conns[i] != nullptr && !s_conns[i]->unauthenticated()) {
            n++;
        }
    }
    return n;
}

void bbc_control_describe(char *out, size_t cap)
{
    if (!s_enabled) {
        bbc_snprintf(out, cap, "control: %s", s_state);
    } else {
        bbc_snprintf(out, cap, "control: %s, port %u%s", s_state,
                     (unsigned)BBC_CONTROL_PORT,
                     s_cfg.open ? ", open" : "");
    }
}
