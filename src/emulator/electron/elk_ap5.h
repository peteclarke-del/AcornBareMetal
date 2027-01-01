#ifndef ELK_AP5_H
#define ELK_AP5_H

/* The AP5 expansion: a 6522 VIA at &FCB0 with a user port, and a Tube
 * connector at &FCE0 with nothing fitted.
 *
 * The VIA runs from the 1 MHz bus clock. Port B and CB1/CB2 form the user
 * port. An SD card on it is wired as on the BBC user port: PB0 is MOSI, PB1
 * and CB1 are the clock and CB2 is MISO, so the same MMFS builds drive it by
 * bit banging or by the shift register. PA and the CA lines are free.
 * Time is counted in 2 MHz ticks. */

#include <stdint.h>

#include "mmc_volume.h"
#include "sdcard.h"
#include "via6522.h"

#define ELK_AP5_VIA 0xFCB0u
#define ELK_AP5_TUBE 0xFCE0u

typedef struct
{
    via6522_t via;
    uint8_t seen_pb, seen_clk, seen_cb2;

    int card_attached;
    mmc_volume_t vol;
    sdcard_t card;
} elk_ap5_t;

void elk_ap5_init(elk_ap5_t *a);
void elk_ap5_reset(elk_ap5_t *a);

/* Registers are 0 to 15. Run the VIA to 'now' first. */
void elk_ap5_run(elk_ap5_t *a, uint64_t now);
/* The CPU cycle by which the VIA's next flag or level change has happened
 * once it is run to it; UINT64_MAX when none is pending. */
uint64_t elk_ap5_due(const elk_ap5_t *a);
uint8_t elk_ap5_read(elk_ap5_t *a, unsigned reg, int effects);
void elk_ap5_write(elk_ap5_t *a, unsigned reg, uint8_t value);
int elk_ap5_irq(const elk_ap5_t *a);

int elk_ap5_attach_card(elk_ap5_t *a, const mmc_backing_t *backing,
                        int writable);
void elk_ap5_detach_card(elk_ap5_t *a);

#endif
