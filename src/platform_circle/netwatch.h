#ifndef BBC_CIRCLE_NETWATCH_H
#define BBC_CIRCLE_NETWATCH_H

/* Watches the network device and the address and keeps the state in
 * bbc_netwatch.c. Every change goes to the serial port and ACORN.LOG. */

#include <stddef.h>

#include <circle/netdevice.h>

class CNetSubSystem;

/* Start watching. net is NULL when the subsystem could not start, with the
 * reason in error. A static address is not restarted, only watched. */
void bbc_netwatch_start(CNetSubSystem *net, TNetDeviceType type, int dhcp, const char *error);

/* One line for the menu about the live state. */
void bbc_netwatch_status(char *out, size_t cap);

/* 1 once the network has held an address, 0 before and while lost. */
int bbc_netwatch_up(void);

#endif
