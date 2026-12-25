#ifndef BBC_NETWATCH_H
#define BBC_NETWATCH_H

/* The state of the network: no device, link down, waiting for an address,
 * address held, address lost. The platform layer reads the device now and
 * then and passes what it saw to bbc_nw_update(); this file works out what
 * changed and words it for the log. No I/O, no clock: time is passed in. */

#include <stddef.h>
#include <stdint.h>

#define BBC_NW_LEASE_INFINITE 0xffffffffu

typedef enum
{
    NW_OFF = 0,     /* the network is not wanted */
    NW_NO_DEVICE,   /* no network device yet, or it failed to start */
    NW_LINK_DOWN,   /* a device, but no link */
    NW_WAIT_ADDRESS, /* link up, no address yet (or none again) */
    NW_UP,          /* address held */
    NW_STATES
} bbc_nw_state_t;

/* What the platform layer saw at one poll. */
typedef struct
{
    int device;
    int link;
    unsigned speed_mbit; /* 0 unknown */
    int full_duplex;     /* -1 unknown */
    int bound;
    uint8_t ip[4], mask[4], gateway[4], dns[4];
    unsigned lease_s; /* 0 unknown, BBC_NW_LEASE_INFINITE for none */
} bbc_nw_input_t;

typedef struct
{
    bbc_nw_state_t state;
    uint64_t since_us;  /* when the state was entered */
    uint64_t start_us;  /* when watching began */
    uint64_t up_us;     /* when the address was first held, 0 if never */
    uint64_t down_us;   /* when the network last stopped being up or began waiting */
    unsigned changes;
    int recovering;     /* waiting again after having been up */
    bbc_nw_input_t last; /* the latest poll */
    bbc_nw_input_t held; /* the poll when the address was last held */
    char last_error[48];
} bbc_nw_t;

typedef struct
{
    bbc_nw_state_t from, to;
    int recovered;          /* UP reached again after a loss */
    uint64_t elapsed_us;    /* since watching began, or since the loss */
} bbc_nw_event_t;

void bbc_nw_init(bbc_nw_t *nw, uint64_t now_us);

/* Turn watching on or off. Off is NW_OFF and reports nothing. */
void bbc_nw_set_enabled(bbc_nw_t *nw, int on, uint64_t now_us);

/* Record why the device is missing (shown by the menu). */
void bbc_nw_set_error(bbc_nw_t *nw, const char *text);

/* Feed one poll. Returns 1 when the state changed and fills ev. */
int bbc_nw_update(bbc_nw_t *nw, const bbc_nw_input_t *in, uint64_t now_us, bbc_nw_event_t *ev);

/* The log line for a change, for example
 * "network up: 192.168.0.16/24 gw 192.168.0.1 dns 192.168.0.1 lease 86400 s, 1000 Mbit full duplex, after 14 s". */
void bbc_nw_event_text(const bbc_nw_t *nw, const bbc_nw_event_t *ev, char *out, size_t cap);

/* One line for the menu: "up 3 min", "waiting for an address 42 s". */
void bbc_nw_status_text(const bbc_nw_t *nw, uint64_t now_us, char *out, size_t cap);

#endif
