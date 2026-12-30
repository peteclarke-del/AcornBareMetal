#ifndef CTL_SESSION_H
#define CTL_SESSION_H

/* The machine side of the control protocol: the operations a ctl_proto
 * connection needs, over one acorn_machine, plus the pause state and the
 * field step that both the firmware's live loop and the host test server
 * run. The machine can be swapped (or absent) between fields. */

#include "acorn_machine.h"
#include "bbc_clock.h"
#include "ctl_proto.h"

typedef struct
{
    acorn_machine_t *machine;
    acorn_debug_t *debug;
    ctl_hub_t hub;
    int paused;
    acorn_stop_t last_stop;
    const char *machine_name; /* "modelb", "electron", ... */
    const char *fw;
    const char *build;
    const char *caps;
    char held_key[8]; /* a key a reset holds down, and for how long */
    int held_fields;
    /* Keys and mouse buttons clients hold down, let go on release. */
#define CTL_CLIENT_KEYS 16
    char client_keys[CTL_CLIENT_KEYS][24];
    unsigned mouse_mask;
    /* Sticks a client drives, by port, and whether it does. */
    joy_stick_t joy[2];
    int joy_driven[2];
    /* Where the clock came from. The platform may point clock at the state
     * the network task writes; init points it at clock_own. */
    bbc_clock_state_t clock_own;
    bbc_clock_state_t *clock;
    /* Called with the fields of a clock set by hand, to set the board clock
     * too. NULL where there is none. */
    void (*board_clock)(void *ctx, const unsigned f[6]);
    void *board_ctx;
} ctl_session_t;

/* The stick a client drives a port with: 1 and the stick, or 0 when none
 * does. */
int ctl_session_joy(const ctl_session_t *s, int port, joy_stick_t *out);

void ctl_session_init(ctl_session_t *s, const char *fw, const char *caps);
/* Use a new machine (NULL for none); a stopped machine is released. */
void ctl_session_set_machine(ctl_session_t *s, acorn_machine_t *machine,
                             const char *name);

/* Give back everything clients held: resume a stopped machine, clear
 * breakpoints, watchpoints, trace and profile, let go of keys, mouse buttons
 * and driven joysticks, and free the debug table. Run when the last client
 * leaves and when the control port is switched off. */
void ctl_session_release(ctl_session_t *s);

/* Fill every operation but now_ms and shot; user is the session. */
void ctl_session_fill_ops(ctl_ops_t *ops);

/* Reset the machine; CTRL and SHIFT stay held for a while so the start-up
 * code sees them. */
int ctl_session_reset(ctl_session_t *s, ctl_reset_t kind);

/* Run one field unless stopped. Returns 1 when the machine ran, 0 when it
 * is stopped (or stops during the field; clients are told) or absent. */
int ctl_session_field(ctl_session_t *s);

/* True when a stop is held or one is pending: the frame on screen is old. */
int ctl_session_paused(const ctl_session_t *s);

#endif
