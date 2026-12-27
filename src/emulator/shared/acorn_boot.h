#ifndef ACORN_BOOT_H
#define ACORN_BOOT_H

#include <stddef.h>
#include <stdint.h>

#include "mmc_volume.h"

/* Holds SHIFT through a BREAK until the filing system has taken the boot.
 *
 * On BREAK the MOS reads SHIFT early and passes it to the filing system's
 * boot service call, which then reads the disc catalogue. The first disc
 * controller command after the reset is therefore the sign that SHIFT has
 * been seen; it is held a few more fields as slack, then released. A ceiling
 * releases it when no command ever arrives.
 *
 * The state is pure: the machine feeds it the controller's command count once
 * per field and does the key presses itself. */

#define ACORN_BOOT_GRACE_FIELDS 2u
#define ACORN_BOOT_CEILING_FIELDS 200u

typedef enum
{
    ACORN_BOOT_IDLE = 0,
    ACORN_BOOT_HOLD, /* waiting for the first disc command */
    ACORN_BOOT_GRACE /* command seen, holding a little longer */
} acorn_boot_phase_t;

typedef struct
{
    uint8_t phase;
    uint8_t owns_shift; /* the boot pressed SHIFT and must release it */
    uint16_t fields;
    uint32_t commands; /* controller command count at the request */
} acorn_boot_t;

/* Why a boot is refused. */
#define ACORN_BOOT_NO_DISC (-1)
#define ACORN_BOOT_NO_OPTION (-2)
#define ACORN_BOOT_NO_FS (-3)

/* The boot option (0 to 3) in a disc image's catalogue, or -1 when it cannot
 * be told. adfs selects the ADFS old-map layout; otherwise it is DFS. */
int acorn_boot_option(const uint8_t *data, size_t size, int adfs);

/* The boot option of the disc an MMB mounts in drive 0 (MMFS boots that one),
 * or -1 when it cannot be read. */
int acorn_boot_mmb_option(const mmc_backing_t *mmb);

/* A short sentence for a refusal code. */
const char *acorn_boot_reason(int code);

/* Start a boot. shift_down says SHIFT was already held by the user, in which
 * case the boot neither presses nor releases it. commands is the controller's
 * count after the reset. Returns 1 when the caller must press SHIFT. */
int acorn_boot_begin(acorn_boot_t *b, int shift_down, uint32_t commands);

/* One completed field. Returns 1 when the caller must release SHIFT now. */
int acorn_boot_step(acorn_boot_t *b, uint32_t commands);

/* The user pressed SHIFT during the boot: their release is theirs to send. */
void acorn_boot_user_shift(acorn_boot_t *b);

/* End the boot early (reset, power cycle, teardown). Returns 1 when SHIFT is
 * still held by the boot and must be released. */
int acorn_boot_abort(acorn_boot_t *b);

static inline int acorn_boot_active(const acorn_boot_t *b)
{
    return b->phase != ACORN_BOOT_IDLE;
}

#endif
