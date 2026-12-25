#include "netwatch.h"

#include "bbc_notice.h"
#include "boot_screen.h"
#include "circle_hal.h"
#include "format.h"
#include "remote.h"

extern "C" {
#include "bbc_netwatch.h"
}

#include <circle/net/dhcpclient.h>
#include <circle/net/ipaddress.h>
#include <circle/net/netconfig.h>
#include <circle/net/netsubsystem.h>
#include <circle/sched/scheduler.h>
#include <circle/sched/task.h>
#include <circle/timer.h>

#include <string.h>

#define POLL_MS 500u
#define DOWN_NOTICE_S 60u /* the watchdog says so once when the network is still down */

static bbc_nw_t s_nw;
static volatile int s_up;
static volatile int s_log_due;
static int s_logged_up;

static uint64_t now_us(void)
{
    return bbc_circle_now_ns() / 1000u;
}

/* To the serial port and the log, not the screen. */
static void log_line(const char *text)
{
    char line[200];
    int n = bbc_snprintf(line, sizeof(line) - 2u, "net: %s", text);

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

/* The log, the serial port and the screen as the notice level says. */
static void notice(const char *text)
{
    char line[200];
    int n = bbc_snprintf(line, sizeof(line) - 2u, "net: %s", text);

    if (n < 0) {
        return;
    }
    if ((size_t)n > sizeof(line) - 3u) {
        n = (int)(sizeof(line) - 3u);
    }
    bbc_circle_notice(BBC_NOTICE_NETWORK, text);
    line[n++] = '\r';
    line[n++] = '\n';
    bbc_circle_serial_write(line, (size_t)n);
}

static void copy_ip(uint8_t *to, const CIPAddress *from)
{
    if (from != nullptr && from->IsSet()) {
        memcpy(to, from->Get(), 4);
    }
}

class netwatch_task : public CTask {
public:
    netwatch_task(CNetSubSystem *net, TNetDeviceType type)
        : CTask(0x8000u), m_net(net), m_type(type)
    {
    }

    void Run(void) override
    {
        for (;;) {
            poll();
            CScheduler::Get()->MsSleep(POLL_MS);
        }
    }

private:
    void poll(void)
    {
        bbc_nw_input_t in;
        bbc_nw_event_t ev;
        char text[200];
        CNetDevice *dev = m_net != nullptr ? CNetDevice::GetNetDevice(m_type) : nullptr;

        memset(&in, 0, sizeof in);
        in.full_duplex = -1;
        in.device = dev != nullptr;
        if (dev != nullptr) {
            in.link = dev->IsLinkUp();
            speed(dev->GetLinkSpeed(), &in);
        }
        if (in.link && m_net->IsRunning()) {
            CNetConfig *cfg = m_net->GetConfig();

            in.bound = 1;
            copy_ip(in.ip, cfg->GetIPAddress());
            copy_ip(in.gateway, cfg->GetDefaultGateway());
            copy_ip(in.dns, cfg->GetDNSServer());
            memcpy(in.mask, cfg->GetNetMask(), 4);
#ifdef CIRCLE_NET_WATCH
            CDHCPClient *dhcp = m_net->GetDHCPClient();

            if (dhcp != nullptr) {
                in.lease_s = dhcp->GetLeaseTime();
            }
#endif
        }
        uint64_t t = now_us();

        if (bbc_nw_update(&s_nw, &in, t, &ev)) {
            bbc_nw_event_text(&s_nw, &ev, text, sizeof text);
            log_line(text);
            s_up = s_nw.state == NW_UP;
            if (s_up) {
                announce_up();
                if (!s_logged_up) {
                    s_logged_up = 1;
                    s_log_due = 1;
                }
            }
        }
        act(bbc_nw_next_action(&s_nw, t), t);
        if (bbc_nw_timeout_due(&s_nw, t)) {
            const char *why = s_nw.state == NW_NO_DEVICE   ? "no device"
                              : s_nw.state == NW_LINK_DOWN ? "no link"
                                                           : "no address";

            bbc_snprintf(text, sizeof text, "Network still down after %u s: %s",
                         DOWN_NOTICE_S, why);
            notice(text);
            s_log_due = 1;
        }
    }

    /* The line on the screen when the address is held. */
    static void announce_up(void)
    {
        char text[100], ip[20];

        bbc_snprintf(ip, sizeof ip, "%u.%u.%u.%u", s_nw.last.ip[0], s_nw.last.ip[1],
                     s_nw.last.ip[2], s_nw.last.ip[3]);
        bbc_snprintf(text, sizeof text, "Network up: %s, %s.local", ip, bbc_net_hostname());
        notice(text);
        bbc_net_announce();
    }

    /* Retries while there is no address. Without the Circle patch these are
     * only logged. */
    void act(unsigned todo, uint64_t t)
    {
        char text[200];

        if (todo & NW_ACT_LOG) {
            bbc_nw_waiting_text(&s_nw, t, text, sizeof text);
            log_line(text);
        }
        if (todo & NW_ACT_DHCP) {
            bbc_snprintf(text, sizeof text, "restarting DHCP, try %u", s_nw.attempts);
            log_line(text);
#ifdef CIRCLE_NET_WATCH
            CDHCPClient *dhcp = m_net != nullptr ? m_net->GetDHCPClient() : nullptr;

            if (dhcp != nullptr) {
                dhcp->Restart();
            }
#endif
        }
        if (todo & NW_ACT_PHY) {
            log_line("restarting link negotiation");
#ifdef CIRCLE_NET_WATCH
            CNetDevice *dev = m_net != nullptr ? CNetDevice::GetNetDevice(m_type) : nullptr;

            if (dev != nullptr) {
                dev->RestartAutoNegotiation();
            }
#endif
        }
    }

    static void speed(TNetDeviceSpeed s, bbc_nw_input_t *in)
    {
        static const unsigned mbit[] = {10, 10, 100, 100, 1000, 1000};

        if (s < NetDeviceSpeedUnknown) {
            in->speed_mbit = mbit[s];
            in->full_duplex = (s & 1) ? 1 : 0;
        }
    }

    CNetSubSystem *m_net;
    TNetDeviceType m_type;
};

void bbc_netwatch_init(void)
{
    bbc_nw_init(&s_nw, now_us());
    bbc_nw_set_enabled(&s_nw, 1, now_us());
    bbc_nw_set_timeout(&s_nw, (uint64_t)DOWN_NOTICE_S * 1000000u);
}

void bbc_netwatch_error(const char *text)
{
    bbc_nw_set_failed(&s_nw, text);
    log_line(text);
}

void bbc_netwatch_start(CNetSubSystem *net, TNetDeviceType type, int dhcp, const char *error)
{
    bbc_nw_set_dhcp(&s_nw, dhcp);
    if (error != nullptr) {
        bbc_netwatch_error(error);
    }
    new netwatch_task(net, type);
}

int bbc_netwatch_boot_wait(unsigned timeout_s, int (*skip)(void))
{
    const uint64_t limit = (uint64_t)timeout_s * 1000000u;
    char text[64], shown[64] = "";
    bbc_nw_boot_t result;

    log_line("waiting for the network before starting");
    for (;;) {
        result = bbc_nw_boot_wait(&s_nw, now_us(), limit, skip(), text, sizeof text);
        if (result != NW_BOOT_CONTINUE) {
            break;
        }
        if (strcmp(text, shown) != 0) {
            bbc_boot_status(text);
            strcpy(shown, text);
        }
        CScheduler::Get()->MsSleep(100);
    }
    if (result == NW_BOOT_UP) {
        log_line("network up, starting");
    } else {
        bbc_nw_boot_text(&s_nw, result, limit, text, sizeof text);
        notice(text);
        s_log_due = 1;
    }
    return (int)result;
}

void bbc_netwatch_status(char *out, size_t cap)
{
    bbc_nw_status_text(&s_nw, now_us(), out, cap);
}

int bbc_netwatch_log_due(void)
{
    if (!s_log_due) {
        return 0;
    }
    s_log_due = 0;
    return 1;
}

int bbc_netwatch_up(void)
{
    return s_up;
}
