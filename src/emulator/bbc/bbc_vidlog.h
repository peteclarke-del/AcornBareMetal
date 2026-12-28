#ifndef BBC_VIDLOG_H
#define BBC_VIDLOG_H

#include <stdint.h>

#include "bbc_crtc.h"

/* Video state at the start of a frame and every change to it during the
 * frame, stamped with the CPU cycle offset from the frame start. The log
 * lets the renderer replay the frame with each change applied where the
 * beam was. The display memory is kept as it was at the start, so a picture
 * is drawn from the registers and the bytes it began with: a program that
 * scrolls by moving the start address and then rewrites the old top row has
 * not yet changed what the beam showed. */

#define BBC_VIDLOG_EVENTS 4096

/* The display memory the picture is drawn from: the main bank from address 0
 * to &7FFF, and the shadow bank, which holds &3000 to &7FFF. */
#define BBC_VIDLOG_RAM 0x8000u
#define BBC_VIDLOG_SHADOW 0x5000u

typedef enum {
    BBC_VEV_CRTC,       /* reg: CRTC register, value */
    BBC_VEV_ULA,        /* video ULA control (&FE20) */
    BBC_VEV_PALETTE,    /* palette byte (&FE21), reg unused */
    BBC_VEV_LATCH,      /* screen wrap latch bit: reg 4 or 5, value 0 or 1 */
    BBC_VEV_SHADOW      /* display RAM bank: value 1 when shadow RAM shows */
} bbc_vev_kind_t;

typedef struct {
    uint32_t cycle;
    uint8_t kind;
    uint8_t reg;
    uint8_t value;
    uint8_t pad;
} bbc_videv_t;

typedef struct {
    uint8_t crtc[18];
    uint8_t ula_control;
    uint8_t palette[16];
    uint8_t latch[2];
    uint8_t shadow;
    uint8_t overflow;       /* more events than fit: the log is incomplete */
    uint8_t exact;          /* the CRTC counters were running at the start */
    bbc_crtc_t model;       /* counter state at the frame start */
    uint16_t ram_lo;        /* ram holds ram_lo to &7FFF */
    uint16_t shadow_lo;     /* shadow_ram holds shadow_lo to &7FFF */
    uint8_t ram[BBC_VIDLOG_RAM];
    uint8_t shadow_ram[BBC_VIDLOG_SHADOW];
    uint32_t count;
    bbc_videv_t ev[BBC_VIDLOG_EVENTS];
} bbc_vidlog_t;

#endif
