#ifndef BBC_CIRCLE_CONTROL_H
#define BBC_CIRCLE_CONTROL_H

/* The control port: a text protocol on TCP port 6500 for debugging the
 * running machine, moving files on the card and sending BASIC. It is off
 * unless the settings switch it on and give a password (or allow open
 * access). Connections are scheduler tasks beside the live loop, which
 * runs the machine through bbc_control_field. */

extern "C" {
#include "acorn_machine.h"
#include "bbc_config.h"
#include "ctl_proto.h"
}

#include <circle/net/ipaddress.h>

#include "remote.h"

#define BBC_CONTROL_PORT 6500u

/* The failed-login table the control port and the remote display share, keyed
 * by IPv4 address. */
uint32_t bbc_net_address_key(const CIPAddress &ip);
bool bbc_net_blocked(uint32_t key);
void bbc_net_login_failed(uint32_t key);
void bbc_net_login_ok(uint32_t key);

/* Put back files an interrupted put or replace left behind. Runs once, before
 * the first read of the settings. */
void bbc_control_recover(void);

/* Apply the settings: opens the listener once the network is up, or says
 * why it will not. Safe to call again after a change. */
void bbc_control_configure(const bbc_config_control_t &control,
                           const bbc_remote_settings &net);

/* The machine the control port works on; NULL while there is none. */
void bbc_control_set_machine(acorn_machine_t *machine, const char *name);

/* Machine control (reset, media) for the control port; the live loop owns
 * the rules, such as refusing while its menu is open. */
void bbc_control_set_media(const ctl_media_ops_t *media);

/* Reset the machine the port drives, holding CTRL or SHIFT as asked. */
int bbc_control_reset(ctl_reset_t kind);

/* The control port is switched on, so the live loop must run the machine
 * through bbc_control_field. */
int bbc_control_enabled(void);

/* Run one field, unless a client has stopped the machine. Returns 1 when
 * the machine ran. */
int bbc_control_field(void);

/* Screen capture for the control port. */
void bbc_control_set_screen(const ctl_screen_ops_t *screen);
/* The menu the control port can read and drive. */
void bbc_control_set_menu(const ctl_menu_ops_t *menu);
/* The settings the control port can read and change. */
void bbc_control_set_config(const ctl_config_ops_t *config);

/* The 5-second figures the live loop keeps; the port reads them on demand. */
void bbc_control_set_health(const ctl_health_t *health);

/* Clients that have logged in, for the status bar. */
unsigned bbc_control_clients(void);

/* Give up waits that ran out. Called while the machine is not being run
 * (menu open, BREAK held) so a timed wait still answers on time. */
void bbc_control_tick(void);

/* A client asked for a restart of the board. The live loop saves what is
 * pending and restarts. */
int bbc_control_reboot_due(void);

/* The stick a client drives a joystick port (0 or 1) with: 1 and the stick,
 * or 0 when no client does. */
int bbc_control_joy(int port, joy_stick_t *out);

/* One line for the menu. */
void bbc_control_describe(char *out, size_t cap);

#endif
