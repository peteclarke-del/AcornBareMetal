#ifndef CTL_SESSION_H
#define CTL_SESSION_H

/* The machine side of the control protocol: the operations a ctl_proto
 * connection needs, over one acorn_machine, plus the pause state and the
 * field step that both the firmware's live loop and the host test server
 * run. The machine can be swapped (or absent) between fields. */

#include "acorn_machine.h"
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
    const char *caps;
    char held_key[8]; /* a key a reset holds down, and for how long */
    int held_fields;
} ctl_session_t;

void ctl_session_init(ctl_session_t *s, const char *fw, const char *caps);
/* Use a new machine (NULL for none); a stopped machine is released. */
void ctl_session_set_machine(ctl_session_t *s, acorn_machine_t *machine,
                             const char *name);

/* Clear every breakpoint and watchpoint and release a stopped machine, as
 * when the control port is switched off. */
void ctl_session_release(ctl_session_t *s);

/* Fill every operation but now_ms and shot; user is the session. */
void ctl_session_fill_ops(ctl_ops_t *ops);

/* Reset the machine; CTRL and SHIFT stay held for a while so the start-up
 * code sees them. */
int ctl_session_reset(ctl_session_t *s, ctl_reset_t kind);

/* The reset the host test server offers. */
extern const ctl_media_ops_t ctl_session_media;

/* Run one field unless stopped. Returns 1 when the machine ran, 0 when it
 * is stopped (or stops during the field; clients are told) or absent. */
int ctl_session_field(ctl_session_t *s);

/* True when a stop is held or one is pending: the frame on screen is old. */
int ctl_session_paused(const ctl_session_t *s);

#endif
