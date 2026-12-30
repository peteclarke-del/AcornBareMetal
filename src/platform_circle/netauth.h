#ifndef BBC_CIRCLE_NETAUTH_H
#define BBC_CIRCLE_NETAUTH_H

/* The failed-login table the control port and the remote display share, keyed
 * by IPv4 address. */

#include <stdint.h>

#include <circle/net/ipaddress.h>

/* How long a send to a viewer may wait for a peer that does not read. */
#define BBC_NET_SEND_TIMEOUT_US 30000000u

uint32_t bbc_net_address_key(const CIPAddress &ip);
bool bbc_net_blocked(uint32_t key);
void bbc_net_login_failed(uint32_t key);
void bbc_net_login_ok(uint32_t key);

#endif
