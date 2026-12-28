#ifndef BBC_CIRCLE_NTP_H
#define BBC_CIRCLE_NTP_H

/* Sets the board clock from an SNTP server once the network holds an
 * address, then every hour. The Master 128 clock is seeded from it. The
 * exchange runs in a scheduler task and never holds up the live loop. */

#include <stdint.h>

#include "remote.h"

extern "C" {
#include "bbc_clock.h"
#include "bbc_config.h"
}

/* Apply the ntp, ntp_server and timezone settings. The network is brought up
 * for it when ntp is on, or when it is left out and network_wanted is set
 * (the remote display or the control port). Safe to call again when the
 * settings change. */
void bbc_ntp_configure(const bbc_config_net_t &net, int network_wanted,
                       const bbc_remote_settings &settings);

/* Where the clock came from, shared with the control port. */
bbc_clock_state_t *bbc_ntp_clock(void);

/* Local time for the Master 128 clock as seconds since 1970, or 0 while the
 * default applies. */
uint64_t bbc_ntp_machine_time(void);

/* A clock set by hand through the control port: set the board clock to match
 * the local fields f (year, month, day, hour, minute, second). */
void bbc_ntp_set_board_clock(void *ctx, const unsigned f[6]);

/* 1 once, when the network time has arrived and the machine's clock has not
 * yet been corrected to it. */
int bbc_ntp_take_correction(void);

#endif
