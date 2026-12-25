#include "bbc_netwatch.h"

#include <stdio.h>
#include <string.h>

static void ip_text(const uint8_t *ip, char *out, size_t cap)
{
    snprintf(out, cap, "%u.%u.%u.%u", ip[0], ip[1], ip[2], ip[3]);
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

void bbc_nw_init(bbc_nw_t *nw, uint64_t now_us)
{
    memset(nw, 0, sizeof *nw);
    nw->state = NW_OFF;
    nw->since_us = nw->start_us = now_us;
}

void bbc_nw_set_enabled(bbc_nw_t *nw, int on, uint64_t now_us)
{
    if (on && nw->state == NW_OFF)
    {
        nw->state = NW_NO_DEVICE;
        nw->since_us = nw->start_us = nw->down_us = now_us;
    }
    else if (!on)
    {
        nw->state = NW_OFF;
        nw->since_us = now_us;
    }
}

void bbc_nw_set_error(bbc_nw_t *nw, const char *text)
{
    snprintf(nw->last_error, sizeof nw->last_error, "%s", text ? text : "");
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
    if (ev)
    {
        ev->from = from;
        ev->to = to;
        ev->recovered = recovered;
        ev->elapsed_us = now_us - base;
    }
    return 1;
}

static void append(char *out, size_t cap, const char *fmt, ...) __attribute__((format(printf, 3, 4)));

static void append(char *out, size_t cap, const char *fmt, ...)
{
    size_t n = strlen(out);
    if (n >= cap)
        return;
    __builtin_va_list ap;
    __builtin_va_start(ap, fmt);
    vsnprintf(out + n, cap - n, fmt, ap);
    __builtin_va_end(ap);
}

static void duration_text(uint64_t us, char *out, size_t cap)
{
    unsigned s = (unsigned)(us / 1000000u);
    if (s < 120)
        snprintf(out, cap, "%u s", s);
    else if (s < 7200)
        snprintf(out, cap, "%u min", s / 60);
    else
        snprintf(out, cap, "%u h", s / 3600);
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
        snprintf(out, cap, "network not used");
        break;
    case NW_NO_DEVICE:
        snprintf(out, cap, "no network device, %s%s%s", t, nw->last_error[0] ? ": " : "", nw->last_error);
        break;
    case NW_LINK_DOWN:
        snprintf(out, cap, "no link, %s", t);
        break;
    case NW_WAIT_ADDRESS:
        snprintf(out, cap, "waiting for an address, %s", t);
        break;
    case NW_UP:
        snprintf(out, cap, "up %s", t);
        break;
    default:
        snprintf(out, cap, "?");
        break;
    }
}
