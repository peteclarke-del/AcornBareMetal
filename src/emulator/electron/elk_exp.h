#ifndef ELK_EXP_H
#define ELK_EXP_H

/* Devices on the Electron's 1 MHz expansion bus, &FC00 to &FDFF.
 *
 * The Plus 1 has an ADC at &FC70 for two analogue joysticks, a Centronics
 * printer port at &FC71 and a status register at &FC72: bit 7 printer busy,
 * bit 6 ADC conversion in progress, bits 5 and 4 the fire buttons (low when
 * pressed). Its ROM and the two cartridge sockets page in as sideways ROM
 * (slot 12, slots 2 and 3 for the front socket and 0 and 1 for the rear), so
 * the machine loads them as slot images. The printer is always ready; the
 * bytes written are collected.
 *
 * The Plus 3 puts a WD1770 at &FCC4 with a drive control latch at &FCC0, the
 * same bits as the B+'s disc interface: bits 0 and 1 select the drive, bit 2
 * the side, bit 3 single density and bit 5 low resets the chip. The chip's
 * INTRQ is wired to NMI; DRQ is only read from the status register.
 *
 * An SD interface on the edge connector (elk_sd.h) answers its registers
 * when its kind is set; the machine does not fit one with the Plus 1.
 *
 * The AP5 (elk_ap5.h) puts a 6522 at &FCB0 whose interrupt joins IRQ. A
 * second processor on its Tube connector answers at &FCE0 to &FCEF, the
 * eight registers twice, and its Q interrupt joins IRQ.
 * Time is counted in 2 MHz ticks. */

#include <stddef.h>
#include <stdint.h>

#include "elk_ap5.h"
#include "joy.h"
#include "bus1m.h"
#include "elk_sd.h"
#include "tube_run.h"
#include "wd1770.h"

#define ELK_EXP_PLUS1 0x01u
#define ELK_EXP_PLUS3 0x02u
#define ELK_EXP_AP5 0x04u
/* A First Byte joystick interface: stick 0 as bits at &FCC0. It shares
 * that address with the Plus 3 and the ElkSD128, which win. */
#define ELK_EXP_FIRSTBYTE 0x08u

#define ELK_EXP_PRINTER_MAX 4096u

typedef struct
{
    unsigned flags;
    unsigned irq_live;      /* the AP5 or a bus is fitted: elk_exp_irq has work */
    uint64_t irq_due;       /* tick from which irq_level is worked out again;
                               the machine clock never runs backwards */
    uint8_t irq_level;      /* what the AP5 and the bus add, held until then */
    uint8_t tube_irq;       /* the Tube's host interrupt level as of tube_irq_gen */
    unsigned tube_irq_gen;
    wd1770_t wdc;
    elk_ap5_t ap5;
    elk_sd_t sd;
    tube_t *tube;           /* second processor on the AP5, not owned */
    bus1m_t *bus;           /* 1 MHz bus devices behind the AP5, owned by the machine */
    uint8_t drive_control;

    joy_stick_t stick[2];   /* the two joysticks on the Plus 1 */
    uint8_t adc_data;
    uint64_t adc_done;      /* tick the conversion ends */
    uint8_t printer[ELK_EXP_PRINTER_MAX];
    size_t printer_size;
    size_t printer_strobes;
} elk_exp_t;

void elk_exp_init(elk_exp_t *e);
void elk_exp_reset(elk_exp_t *e, int cold);

/* Recompute what elk_exp_irq tests after the flags or the bus change. */
void elk_exp_refresh(elk_exp_t *e);

/* Read a bus address. Returns non-zero and sets *value when a device claims
 * it. 'effects' is zero for a debugger peek. */
int elk_exp_read(elk_exp_t *e, uint16_t addr, uint64_t now, int effects,
                 uint8_t *value);
void elk_exp_write(elk_exp_t *e, uint16_t addr, uint8_t value, uint64_t now);

/* Run timed devices up to 'now'; the level of the NMI line. */
int elk_exp_nmi(elk_exp_t *e, uint64_t now);

/* The level an expansion adds to the IRQ line. The AP5 and the bus devices
 * are brought up to date only when one has something due or is accessed. */
int elk_exp_irq(elk_exp_t *e, uint64_t now);

#endif
