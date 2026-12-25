#ifndef BBC_CIRCLE_NETWATCH_H
#define BBC_CIRCLE_NETWATCH_H

/* Watches the network device and the address and keeps the state in
 * bbc_netwatch.c. Every change goes to the serial port and ACORN.LOG. */

#include <stddef.h>

#include <circle/netdevice.h>

class CNetSubSystem;

/* Begin timing and put the state at "no device". Called before the network
 * task starts, so the boot wait counts from the request. */
void bbc_netwatch_init(void);

/* Say why there is no device (shown by the menu and the log). */
void bbc_netwatch_error(const char *text);

/* Start watching. net is NULL when the subsystem could not start, with the
 * reason in error. A static address is not restarted, only watched. */
void bbc_netwatch_start(CNetSubSystem *net, TNetDeviceType type, int dhcp, const char *error);

/* Hold the start until the network is up, the wait passes timeout_s seconds,
 * or skip() returns non-zero (a key press). The boot screen status line
 * counts the seconds. Posts the notice for a wait that ended without the
 * network. Returns a bbc_nw_boot_t. */
int bbc_netwatch_boot_wait(unsigned timeout_s, int (*skip)(void));

/* One line for the menu about the live state. */
void bbc_netwatch_status(char *out, size_t cap);

/* 1 once when ACORN.LOG should be saved: the network first came up, or a
 * wait or the watchdog gave up. Cleared by the call. */
int bbc_netwatch_log_due(void);

/* 1 once the network has held an address, 0 before and while lost. */
int bbc_netwatch_up(void);

#endif
