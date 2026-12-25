#include "netwatch.h"

#include "circle_hal.h"
#include "format.h"

extern "C" {
#include "bbc_netwatch.h"
}

#include <circle/net/ipaddress.h>
#include <circle/net/netconfig.h>
#include <circle/net/netsubsystem.h>
#include <circle/sched/scheduler.h>
#include <circle/sched/task.h>
#include <circle/timer.h>

#include <string.h>

#define POLL_MS 500u

static bbc_nw_t s_nw;
static volatile int s_up;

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
    bbc_circle_write(line, (size_t)n);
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
        }
        if (bbc_nw_update(&s_nw, &in, now_us(), &ev)) {
            bbc_nw_event_text(&s_nw, &ev, text, sizeof text);
            log_line(text);
            s_up = s_nw.state == NW_UP;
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

void bbc_netwatch_start(CNetSubSystem *net, TNetDeviceType type, int dhcp, const char *error)
{
    bbc_nw_init(&s_nw, now_us());
    bbc_nw_set_enabled(&s_nw, 1, now_us());
    bbc_nw_set_dhcp(&s_nw, dhcp);
    if (error != nullptr) {
        bbc_nw_set_error(&s_nw, error);
        log_line(error);
    }
    new netwatch_task(net, type);
}

void bbc_netwatch_status(char *out, size_t cap)
{
    bbc_nw_status_text(&s_nw, now_us(), out, cap);
}

int bbc_netwatch_up(void)
{
    return s_up;
}
