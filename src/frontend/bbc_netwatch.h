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
    unsigned rx_frames; /* frames received since the link came up, if known */
} bbc_nw_input_t;

/* When the watchdog acts. Times in microseconds so tests can shrink them. */
typedef struct
{
    uint64_t first_us;    /* wait in WAIT_ADDRESS before the first DHCP restart */
    uint64_t step_us;     /* wait before the second restart; doubles each time */
    uint64_t cap_us;      /* longest wait between restarts */
    unsigned phy_every;   /* the Nth restart also renegotiates the link, once per outage */
    uint64_t log_fast_us; /* "still waiting" interval for the first minute */
    uint64_t log_slow_us; /* and after it */
    uint64_t log_fast_for_us;
} bbc_nw_policy_t;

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
    bbc_nw_policy_t policy;
    int dhcp;            /* the address comes from DHCP; 0 for a static one */
    uint64_t wait_from_us; /* start of the present stretch without an address */
    unsigned attempts;   /* DHCP restarts in this stretch of waiting for an address */
    uint64_t next_try_us;
    uint64_t next_log_us;
    uint64_t timeout_us; /* 0 = no timeout */
    int timed_out;       /* the timeout has been reported */
    int failed;          /* the device cannot start; nothing to wait for */
    int phy_done;        /* the link was renegotiated in this outage */
} bbc_nw_t;

typedef struct
{
    bbc_nw_state_t from, to;
    int recovered;          /* UP reached again after a loss */
    unsigned restarts;      /* DHCP restarts it took, for UP */
    uint64_t elapsed_us;    /* since watching began, or since the loss */
} bbc_nw_event_t;

void bbc_nw_init(bbc_nw_t *nw, uint64_t now_us);

void bbc_nw_default_policy(bbc_nw_policy_t *p);

/* Turn watching on or off. Off is NW_OFF and reports nothing. */
void bbc_nw_set_enabled(bbc_nw_t *nw, int on, uint64_t now_us);

/* Record why the device is missing (shown by the menu). */
void bbc_nw_set_error(bbc_nw_t *nw, const char *text);

/* The same, for a failure that will not clear by itself: the boot wait gives
 * up at once. */
void bbc_nw_set_failed(bbc_nw_t *nw, const char *text);

/* Feed one poll. Returns 1 when the state changed and fills ev. */
int bbc_nw_update(bbc_nw_t *nw, const bbc_nw_input_t *in, uint64_t now_us, bbc_nw_event_t *ev);

/* The log line for a change, for example
 * "network up: 192.168.0.16/24 gw 192.168.0.1 dns 192.168.0.1 lease 86400 s, 1000 Mbit full duplex, after 14 s". */
void bbc_nw_event_text(const bbc_nw_t *nw, const bbc_nw_event_t *ev, char *out, size_t cap);

/* One line for the menu: "up 3 min", "waiting for an address 42 s". */
void bbc_nw_status_text(const bbc_nw_t *nw, uint64_t now_us, char *out, size_t cap);

/* What the watchdog should do now. Each call that returns a bit schedules the
 * next one, so call it every poll and act on what it returns. */
#define NW_ACT_LOG 1  /* write a "still waiting" line */
#define NW_ACT_DHCP 2 /* restart the DHCP exchange */
#define NW_ACT_PHY 4  /* renegotiate the link, once per outage (only with DHCP) */
unsigned bbc_nw_next_action(bbc_nw_t *nw, uint64_t now_us);

/* The text for a "still waiting" line. */
void bbc_nw_waiting_text(const bbc_nw_t *nw, uint64_t now_us, char *out, size_t cap);

/* Static addressing: the watchdog watches the link and the lease only. */
void bbc_nw_set_dhcp(bbc_nw_t *nw, int dhcp);

/* Ask to be told once when the network has been down this long. */
void bbc_nw_set_timeout(bbc_nw_t *nw, uint64_t timeout_us);
int bbc_nw_timeout_due(bbc_nw_t *nw, uint64_t now_us);

/* The wait for the network at boot. */
typedef enum
{
    NW_BOOT_CONTINUE = 0,
    NW_BOOT_UP,
    NW_BOOT_TIMEOUT,
    NW_BOOT_SKIPPED,
    NW_BOOT_FAILED
} bbc_nw_boot_t;

/* The status line while waiting ("Waiting for the network, 7 s") is left in
 * text. A key press passes skipped = 1. */
bbc_nw_boot_t bbc_nw_boot_wait(const bbc_nw_t *nw, uint64_t now_us, uint64_t limit_us, int skipped,
                               char *text, size_t cap);

/* The notice for a wait that ended without the network. */
void bbc_nw_boot_text(const bbc_nw_t *nw, bbc_nw_boot_t result, uint64_t limit_us, char *out, size_t cap);

#endif
