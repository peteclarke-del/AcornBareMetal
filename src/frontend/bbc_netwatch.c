#include "bbc_netwatch.h"

#include "format.h"

#include <stdarg.h>
#include <string.h>

static void ip_text(const uint8_t *ip, char *out, size_t cap)
{
    bbc_snprintf(out, cap, "%u.%u.%u.%u", ip[0], ip[1], ip[2], ip[3]);
}

static int mask_bits(const uint8_t *m)
{
    int n = 0;
    for (int i = 0; i < 4; i++)
        for (int b = 7; b >= 0; b--)
            if (m[i] & (1u << b))
                n++;
            else
                return n;
    return n;
}

static int is_zero(const uint8_t *a)
{
    return (a[0] | a[1] | a[2] | a[3]) == 0;
}

#define SEC 1000000u

void bbc_nw_default_policy(bbc_nw_policy_t *p)
{
    p->first_us = 8 * SEC;
    p->step_us = 8 * SEC;
    p->cap_us = 30 * SEC;
    p->phy_every = 3;
    p->log_fast_us = 10 * SEC;
    p->log_slow_us = 30 * SEC;
    p->log_fast_for_us = 60 * SEC;
}

void bbc_nw_init(bbc_nw_t *nw, uint64_t now_us)
{
    memset(nw, 0, sizeof *nw);
    bbc_nw_default_policy(&nw->policy);
    nw->dhcp = 1;
    nw->state = NW_OFF;
    nw->since_us = nw->start_us = now_us;
}

void bbc_nw_set_enabled(bbc_nw_t *nw, int on, uint64_t now_us)
{
    if (on && nw->state == NW_OFF)
    {
        nw->state = NW_NO_DEVICE;
        nw->since_us = nw->start_us = nw->down_us = nw->wait_from_us = now_us;
        nw->next_log_us = now_us + nw->policy.log_fast_us;
    }
    else if (!on)
    {
        nw->state = NW_OFF;
        nw->since_us = now_us;
    }
}

void bbc_nw_set_error(bbc_nw_t *nw, const char *text)
{
    bbc_snprintf(nw->last_error, sizeof nw->last_error, "%s", text ? text : "");
}

void bbc_nw_set_failed(bbc_nw_t *nw, const char *text)
{
    bbc_nw_set_error(nw, text);
    nw->failed = 1;
}

static bbc_nw_state_t classify(const bbc_nw_input_t *in)
{
    if (!in->device)
        return NW_NO_DEVICE;
    if (!in->link)
        return NW_LINK_DOWN;
    return in->bound ? NW_UP : NW_WAIT_ADDRESS;
}

int bbc_nw_update(bbc_nw_t *nw, const bbc_nw_input_t *in, uint64_t now_us, bbc_nw_event_t *ev)
{
    if (nw->state == NW_OFF)
        return 0;

    bbc_nw_state_t to = classify(in);
    bbc_nw_state_t from = nw->state;

    nw->last = *in;
    if (to == from)
    {
        if (to == NW_UP)
            nw->held = *in;
        return 0;
    }

    int recovered = 0;
    uint64_t base = nw->start_us;
    if (to == NW_UP)
    {
        recovered = nw->recovering;
        if (recovered)
            base = nw->down_us;
        if (!nw->up_us)
            nw->up_us = now_us;
        nw->recovering = 0;
        nw->phy_done = 0;
        nw->held = *in;
        nw->last_error[0] = 0;
    }
    else if (from == NW_UP)
    {
        nw->recovering = 1;
        nw->down_us = now_us;
    }
    else if (nw->recovering)
        base = nw->down_us;

    nw->state = to;
    nw->since_us = now_us;
    nw->changes++;
    unsigned restarts = nw->attempts;
    nw->attempts = 0;
    nw->next_try_us = now_us + nw->policy.first_us;
    if (from == NW_UP)
    {
        nw->wait_from_us = now_us;
        nw->next_log_us = now_us + nw->policy.log_fast_us;
        nw->timed_out = 0;
    }
    if (ev)
    {
        ev->from = from;
        ev->to = to;
        ev->recovered = recovered;
        ev->restarts = restarts;
        ev->elapsed_us = now_us - base;
    }
    return 1;
}
static void append(char *out, size_t cap, const char *fmt, ...);

static void append(char *out, size_t cap, const char *fmt, ...)
{
    size_t n = strlen(out);
    if (n >= cap)
        return;
    va_list ap;
    va_start(ap, fmt);
    bbc_vsnprintf(out + n, cap - n, fmt, ap);
    va_end(ap);
}

static void duration_text(uint64_t us, char *out, size_t cap)
{
    unsigned s = (unsigned)(us / 1000000u);
    if (s < 120)
        bbc_snprintf(out, cap, "%u s", s);
    else if (s < 7200)
        bbc_snprintf(out, cap, "%u min", s / 60);
    else
        bbc_snprintf(out, cap, "%u h", s / 3600);
}

void bbc_nw_event_text(const bbc_nw_t *nw, const bbc_nw_event_t *ev, char *out, size_t cap)
{
    char t[24], a[16];
    const bbc_nw_input_t *in = &nw->last;

    if (!cap)
        return;
    out[0] = 0;
    duration_text(ev->elapsed_us, t, sizeof t);

    switch (ev->to)
    {
    case NW_NO_DEVICE:
        append(out, cap, "network device gone");
        if (nw->last_error[0])
            append(out, cap, ": %s", nw->last_error);
        break;
    case NW_LINK_DOWN:
        append(out, cap, "network link down");
        if (ev->from == NW_UP)
        {
            ip_text(nw->held.ip, a, sizeof a);
            append(out, cap, ", lost %s", a);
        }
        break;
    case NW_WAIT_ADDRESS:
        append(out, cap, "network link up");
        if (in->speed_mbit)
            append(out, cap, " %u Mbit", in->speed_mbit);
        if (in->full_duplex >= 0)
            append(out, cap, " %s duplex", in->full_duplex ? "full" : "half");
        append(out, cap, ", %s for an address (%s)", ev->from == NW_UP ? "lease lost, waiting" : "waiting", t);
        break;
    case NW_UP:
        ip_text(in->ip, a, sizeof a);
        append(out, cap, "network up: %s", a);
        if (!is_zero(in->mask))
            append(out, cap, "/%d", mask_bits(in->mask));
        if (!is_zero(in->gateway))
        {
            ip_text(in->gateway, a, sizeof a);
            append(out, cap, " gw %s", a);
        }
        if (!is_zero(in->dns))
        {
            ip_text(in->dns, a, sizeof a);
            append(out, cap, " dns %s", a);
        }
        if (in->lease_s == BBC_NW_LEASE_INFINITE)
            append(out, cap, " lease none");
        else if (in->lease_s)
            append(out, cap, " lease %u s", in->lease_s);
        if (in->speed_mbit)
            append(out, cap, ", %u Mbit", in->speed_mbit);
        if (in->full_duplex >= 0)
            append(out, cap, " %s duplex", in->full_duplex ? "full" : "half");
        append(out, cap, ", %s %s", ev->recovered ? "recovered after" : "after", t);
        if (ev->restarts)
            append(out, cap, " and %u DHCP restart%s", ev->restarts, ev->restarts == 1 ? "" : "s");
        break;
    default:
        break;
    }
}

void bbc_nw_status_text(const bbc_nw_t *nw, uint64_t now_us, char *out, size_t cap)
{
    char t[24];

    if (!cap)
        return;
    duration_text(now_us - nw->since_us, t, sizeof t);
    switch (nw->state)
    {
    case NW_OFF:
        bbc_snprintf(out, cap, "network not used");
        break;
    case NW_NO_DEVICE:
        bbc_snprintf(out, cap, "no network device, %s", t);
        break;
    case NW_LINK_DOWN:
        bbc_snprintf(out, cap, "no link, %s", t);
        break;
    case NW_WAIT_ADDRESS:
        bbc_snprintf(out, cap, "waiting for an address, %s", t);
        break;
    case NW_UP:
        bbc_snprintf(out, cap, "up %s", t);
        break;
    default:
        bbc_snprintf(out, cap, "?");
        break;
    }
    if (nw->state != NW_UP && nw->state != NW_OFF && nw->last_error[0])
        append(out, cap, ": %s", nw->last_error);
}

void bbc_nw_set_dhcp(bbc_nw_t *nw, int dhcp)
{
    nw->dhcp = dhcp != 0;
}

void bbc_nw_set_timeout(bbc_nw_t *nw, uint64_t timeout_us)
{
    nw->timeout_us = timeout_us;
}

int bbc_nw_timeout_due(bbc_nw_t *nw, uint64_t now_us)
{
    if (nw->state == NW_OFF || nw->state == NW_UP || nw->timed_out || !nw->timeout_us)
        return 0;
    if (now_us - nw->wait_from_us < nw->timeout_us)
        return 0;
    nw->timed_out = 1;
    return 1;
}

static uint64_t restart_delay(const bbc_nw_policy_t *p, unsigned attempts)
{
    uint64_t d = p->step_us;
    for (unsigned i = 1; i < attempts && d < p->cap_us; i++)
        d *= 2;
    return d < p->cap_us ? d : p->cap_us;
}

unsigned bbc_nw_next_action(bbc_nw_t *nw, uint64_t now_us)
{
    unsigned act = 0;

    if (nw->state == NW_OFF || nw->state == NW_UP)
        return 0;

    if (now_us >= nw->next_log_us)
    {
        act |= NW_ACT_LOG;
        uint64_t gap = now_us - nw->wait_from_us < nw->policy.log_fast_for_us ? nw->policy.log_fast_us
                                                                               : nw->policy.log_slow_us;
        nw->next_log_us = now_us + gap;
    }

    if (nw->state == NW_WAIT_ADDRESS && nw->dhcp && now_us >= nw->next_try_us)
    {
        nw->attempts++;
        act |= NW_ACT_DHCP;
        if (!nw->phy_done && nw->policy.phy_every && nw->attempts >= nw->policy.phy_every &&
            nw->last.rx_frames == 0)
        {
            nw->phy_done = 1;
            act |= NW_ACT_PHY;
        }
        nw->next_try_us = now_us + restart_delay(&nw->policy, nw->attempts);
    }
    return act;
}

void bbc_nw_waiting_text(const bbc_nw_t *nw, uint64_t now_us, char *out, size_t cap)
{
    char t[24];

    if (!cap)
        return;
    duration_text(now_us - nw->wait_from_us, t, sizeof t);
    switch (nw->state)
    {
    case NW_NO_DEVICE:
        bbc_snprintf(out, cap, "network still waiting for a device, %s", t);
        break;
    case NW_LINK_DOWN:
        bbc_snprintf(out, cap, "network still waiting for a link, %s", t);
        break;
    default:
        bbc_snprintf(out, cap, "network still waiting for an address, %s, %u DHCP restart%s", t, nw->attempts,
                 nw->attempts == 1 ? "" : "s");
        break;
    }
    if (nw->last_error[0])
        bbc_snprintf(out + strlen(out), cap - strlen(out), " (%s)", nw->last_error);
}

bbc_nw_boot_t bbc_nw_boot_wait(const bbc_nw_t *nw, uint64_t now_us, uint64_t limit_us, int skipped,
                               char *text, size_t cap)
{
    uint64_t waited = now_us - nw->start_us;

    if (cap)
        bbc_snprintf(text, cap, "Waiting for the network, %u s", (unsigned)(waited / SEC));
    if (nw->state == NW_UP)
        return NW_BOOT_UP;
    if (nw->failed)
        return NW_BOOT_FAILED;
    if (skipped)
        return NW_BOOT_SKIPPED;
    if (waited >= limit_us)
        return NW_BOOT_TIMEOUT;
    return NW_BOOT_CONTINUE;
}

void bbc_nw_boot_text(const bbc_nw_t *nw, bbc_nw_boot_t result, uint64_t limit_us, char *out, size_t cap)
{
    switch (result)
    {
    case NW_BOOT_TIMEOUT:
        bbc_snprintf(out, cap, "Network not up after %u s, starting anyway", (unsigned)(limit_us / SEC));
        break;
    case NW_BOOT_SKIPPED:
        bbc_snprintf(out, cap, "Network wait skipped");
        break;
    case NW_BOOT_FAILED:
        bbc_snprintf(out, cap, "Network unavailable%s%s, starting anyway", nw->last_error[0] ? ": " : "",
                     nw->last_error);
        break;
    default:
        bbc_snprintf(out, cap, "%s", "");
        break;
    }
}
