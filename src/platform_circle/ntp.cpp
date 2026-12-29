#include "ntp.h"

#include "circle_hal.h"
#include "format.h"

extern "C" {
#include "bbc_notice.h"
#include "bbc_problems.h"
#include "bbc_sntp.h"
}

#include "netwatch.h"

#include <circle/net/dnsclient.h>
#include <circle/net/in.h>
#include <circle/net/ipaddress.h>
#include <circle/net/netsubsystem.h>
#include <circle/net/socket.h>
#include <circle/sched/scheduler.h>
#include <circle/sched/task.h>
#include <circle/timer.h>

#include <string.h>

#define NTP_PORT 123u
#define TRIES 3u
#define REPLY_WAIT_MS 1000u
#define POLL_MS 50u
#define MAX_PORT 65535u
#define RETRY_S 300u   /* after a failure */
#define REFRESH_S 3600u /* after a success */

/* The task, the live loop and the control session all run on one core and
 * switch only at yields, so the settings below need no lock. The clock state
 * is atomic because the menu and control port read it between those points. */
static bbc_clock_state_t s_clock;
static bbc_clock_tz_t s_tz;
static bbc_ntp_t s_mode = BBC_NTP_AUTO;
static char s_server[BBC_CONFIG_NTP_SERVER_MAX + 1];
static volatile int s_enabled;
static int s_registered;
static bbc_sntp_gate_t s_gate; /* a task exists and has not returned */

static void log_line(const char *text)
{
    char line[160];
    int n = bbc_snprintf(line, sizeof(line) - 2u, "ntp: %s", text);

    if (n < 0) {
        return;
    }
    if ((size_t)n > sizeof(line) - 3u) {
        n = (int)(sizeof(line) - 3u);
    }
    line[n] = '\0';
    bbc_circle_log_note(line);
    line[n++] = '\r';
    line[n++] = '\n';
    bbc_circle_serial_write(line, (size_t)n);
}

class ntp_task : public CTask {
public:
    explicit ntp_task(CNetSubSystem *net) : CTask(0x8000u), m_net(net)
    {
    }

    void Run(void) override
    {
        run_loop();
        bbc_sntp_gate_finished(&s_gate);
    }

private:
    void run_loop(void)
    {
        unsigned failures = 0;

        while (!bbc_netwatch_up()) {
            CScheduler::Get()->MsSleep(500);
        }
        for (;;) {
            if (!s_enabled || bbc_clock_source(&s_clock) == BBC_CLOCK_HAND) {
                return; /* switched off, or the clock was set by hand */
            }
            char why[80];
            uint64_t utc = 0;

            if (exchange(&utc, why, sizeof(why))) {
                apply(utc);
                failures = 0;
                pause_s(REFRESH_S);
                continue;
            }
            /* A failed refresh after a good sync leaves a correct clock. */
            if (++failures == 1 && bbc_clock_source(&s_clock) != BBC_CLOCK_NETWORK) {
                failed(why);
            }
            pause_s(RETRY_S);
        }
    }

    /* Waits for the period by the monotonic clock, in one-second slices, so
     * an early wake-up never repeats the query. */
    static void pause_s(unsigned seconds)
    {
        const uint64_t end = bbc_circle_now_ns() + (uint64_t)seconds * 1000000000ull;

        while (bbc_circle_now_ns() < end && s_enabled &&
               bbc_clock_source(&s_clock) != BBC_CLOCK_HAND) {
            CScheduler::Get()->MsSleep(1000);
        }
    }

    /* One query to the configured server: resolve, send up to TRIES times,
     * and wait for a reply that answers it. */
    int exchange(uint64_t *utc, char *why, size_t cap)
    {
        char host[BBC_CONFIG_NTP_SERVER_MAX + 1];
        uint8_t quad[4];
        unsigned port = NTP_PORT;
        CIPAddress ip;

        bbc_snprintf(host, sizeof(host), "%s", s_server);
        char *colon = strchr(host, ':');

        if (colon != nullptr) {
            *colon = '\0';
            port = 0;
            for (const char *p = colon + 1; *p >= '0' && *p <= '9' && port <= MAX_PORT; p++) {
                port = port * 10u + (unsigned)(*p - '0');
            }
            if (port == 0 || port > MAX_PORT) {
                bbc_snprintf(why, cap, "bad port for %s", host);
                return 0;
            }
        }
        if (bbc_config_parse_ip(host, quad) == 0) {
            ip.Set(quad);
        } else {
            CDNSClient dns(m_net);

            if (!dns.Resolve(host, &ip)) {
                bbc_snprintf(why, cap, "cannot find %s", host);
                return 0;
            }
        }
        CSocket socket(m_net, IPPROTO_UDP);

        if (socket.Connect(ip, (u16)port) != 0) {
            bbc_snprintf(why, cap, "cannot reach %s", host);
            return 0;
        }
        /* Matches the reply to the query; scrambled so the server learns
         * nothing about the uptime. */
        uint64_t marker = bbc_circle_now_ns() + 0x9e3779b97f4a7c15ull;

        marker = (marker ^ (marker >> 30)) * 0xbf58476d1ce4e5b9ull;
        marker = (marker ^ (marker >> 27)) * 0x94d049bb133111ebull;
        marker ^= marker >> 31;
        marker |= 1u;
        uint8_t query[BBC_SNTP_PACKET], reply[BBC_SNTP_PACKET + 32];

        bbc_sntp_query(query, marker);
        for (unsigned attempt = 0; attempt < TRIES; attempt++) {
            if (socket.Send(query, sizeof(query), 0) != (int)sizeof(query)) {
                bbc_snprintf(why, cap, "send to %s failed", host);
                return 0;
            }
            const uint64_t give_up = bbc_circle_now_ns() + (uint64_t)REPLY_WAIT_MS * 1000000ull;

            while (bbc_circle_now_ns() < give_up) {
                int n = socket.Receive(reply, sizeof(reply), MSG_DONTWAIT);

                if (n < 0) {
                    bbc_snprintf(why, cap, "receive from %s failed", host);
                    return 0;
                }
                if (n == 0) {
                    CScheduler::Get()->MsSleep(POLL_MS);
                    continue;
                }
                bbc_sntp_result_t r = bbc_sntp_parse(reply, (size_t)n, marker, utc);

                if (r == BBC_SNTP_OK) {
                    return 1;
                }
                if (r != BBC_SNTP_NO_MATCH) {
                    bbc_snprintf(why, cap, "%s: %s", host, bbc_sntp_result_text(r));
                    return 0;
                }
                CScheduler::Get()->Yield();
            }
        }
        bbc_snprintf(why, cap, "no reply from %s", host);
        return 0;
    }

    /* The first time, the machine's clock is corrected too, by the live
     * loop between fields. After that only the board clock moves, so a
     * running program never sees the time step. */
    static void apply(uint64_t utc)
    {
        char text[80];
        /* Claims the source before the board clock moves, so a hand setting
         * made while the query was in flight is never overwritten. */
        int first = bbc_clock_note_network(&s_clock);

        if (first < 0) {
            return;
        }
        CTimer::Get()->SetTime((unsigned)utc, FALSE);
        if (first) {
            bbc_clock_mark_pending(&s_clock);
            bbc_circle_notice(BBC_NOTICE_NETWORK, "Clock set from the network");
        }
        bbc_snprintf(text, sizeof(text), "clock set, %lu s since 1970", (unsigned long)utc);
        log_line(text);
    }

    static void failed(const char *why)
    {
        char text[120];

        bbc_snprintf(text, sizeof(text), "clock not set: %s", why);
        log_line(text);
        bbc_circle_notice(BBC_NOTICE_NETWORK, "Clock not set from the network");
        if (s_mode == BBC_NTP_ON) {
            bbc_circle_problem(BBC_PROB_NTP_FAILED, why);
        }
    }

    CNetSubSystem *m_net;
};

/* Starts the task when it is wanted and none is running. It ends when the
 * setting goes off or the clock is set by hand. Switching the setting on
 * again asks here; a clock set by hand stays set until the next boot. */
static void start_task(void)
{
    if (bbc_sntp_gate_try_start(&s_gate, s_enabled, bbc_net_subsystem() != nullptr,
                                bbc_clock_source(&s_clock) == BBC_CLOCK_HAND)) {
        new ntp_task(bbc_net_subsystem());
    }
}

static void network_ready(void)
{
    start_task();
}

void bbc_ntp_configure(const bbc_config_net_t &net, int network_wanted,
                       const bbc_remote_settings &settings)
{
    s_tz = net.tz;
    s_mode = net.ntp;
    bbc_snprintf(s_server, sizeof(s_server), "%s", net.ntp_server);
    s_enabled = net.ntp != BBC_NTP_OFF;
    if (!s_enabled || (net.ntp == BBC_NTP_AUTO && !network_wanted)) {
        return;
    }
    if (s_registered) {
        start_task();
        return;
    }
    s_registered = 1;
    bbc_net_require(settings, network_ready);
}

bbc_clock_state_t *bbc_ntp_clock(void)
{
    return &s_clock;
}

uint64_t bbc_ntp_machine_time(void)
{
    uint64_t utc = bbc_circle_wall_clock();

    if (bbc_clock_source(&s_clock) == BBC_CLOCK_DEFAULT || utc == 0) {
        return 0;
    }
    return bbc_clock_local(utc, &s_tz);
}

void bbc_ntp_set_board_clock(void *, const unsigned f[6])
{
    uint64_t local;

    if (bbc_clock_civil_to_unix(f, &local) == 0) {
        bbc_circle_set_wall_clock(bbc_clock_utc(local, &s_tz));
    }
}

int bbc_ntp_take_correction(void)
{
    return bbc_clock_take_pending(&s_clock);
}
