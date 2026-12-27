#ifndef ACORN_STATUS_H
#define ACORN_STATUS_H

/* What a machine shows on its front panel: lock LEDs, the cassette deck, the
 * disc drives and the SD card. Filled from state the machine already keeps,
 * with no side effects. The io counts only ever move when a data byte or a
 * block moves, so a change between two snapshots is activity; io_write is the
 * direction of the last one. Drive "motor" is the drive-in-use light: the
 * 1770's motor line, and for the 8271 (which has none) a command running on
 * the selected unit. */

#include <stdint.h>

#define ACORN_STATUS_DRIVES 4
#define ACORN_STATUS_TAPE_NONE 0xFFFFu

#define ACORN_STATUS_HAS_CAPS 0x01u
#define ACORN_STATUS_HAS_SHIFT 0x02u
#define ACORN_STATUS_HAS_TAPE 0x04u
#define ACORN_STATUS_HAS_MMC 0x08u
/* A joystick interface is fitted. */
#define ACORN_STATUS_HAS_JOY 0x100u
/* Drive n is fitted: ACORN_STATUS_HAS_DRIVE0 << n. */
#define ACORN_STATUS_HAS_DRIVE0 0x10u

typedef struct
{
    uint32_t has;
    uint8_t caps;
    uint8_t shift;
    uint8_t tape_motor;
    uint16_t tape_pos_x10; /* percent x 10 of the capture played, or NONE */
    struct
    {
        uint8_t motor;
        uint8_t track;
        uint8_t side;
        uint8_t loaded;
        uint8_t io_write;
        uint32_t io_count;
    } drive[ACORN_STATUS_DRIVES];
    uint8_t mmc_loaded;
    uint8_t mmc_write;
    uint32_t mmc_io_count;
} acorn_status_t;

#endif
