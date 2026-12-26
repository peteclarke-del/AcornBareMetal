#ifndef ELK_ULA_H
#define ELK_ULA_H

/* Register state of the Acorn Electron ULA: interrupts, ROM paging, display
 * mode, palette, screen start and the sound divider, and the line drawer.
 * Behaviour and constants follow the MAME Electron driver (BSD-3-Clause,
 * Wilbert Pol and Nigel Barnes) and the Electron Advanced User Guide.
 *
 * Registers sit at &FE00 to &FE0F:
 *   &FE00 read status, write interrupt enable
 *   &FE02, &FE03 screen start address
 *   &FE04 cassette data shift register
 *   &FE05 interrupt clear and ROM page
 *   &FE06 sound and cassette counter divider
 *   &FE07 mode, cassette, sound and caps lock LED
 *   &FE08 to &FE0F palette */

#include <stddef.h>
#include <stdint.h>

#define ELK_INT_IRQ 0x01u
#define ELK_INT_POWER_ON 0x02u
#define ELK_INT_DISPLAY_END 0x04u
#define ELK_INT_RTC 0x08u
#define ELK_INT_RECEIVE_FULL 0x10u
#define ELK_INT_TRANSMIT_EMPTY 0x20u
#define ELK_INT_HIGH_TONE 0x40u

#define ELK_LINE_PIXELS 640u
#define ELK_ACTIVE_LINES 256u

#define ELK_COMMS_CASSETTE_IN 0u
#define ELK_COMMS_SOUND 1u
#define ELK_COMMS_CASSETTE_OUT 2u

typedef struct
{
    uint8_t status;
    uint8_t enable;
    uint8_t rompage;
    uint8_t comms;
    uint8_t mode;
    uint8_t motor;
    uint8_t caps_led;
    uint8_t divider;
    uint8_t tape_byte;
    uint8_t palette[8];     /* as stored in the ULA: the written value inverted */
    uint8_t pen[16];        /* physical colour per logical colour, bit0 R, bit1 G, bit2 B */
    uint16_t start;         /* screen start address, 15 bits */
    uint16_t addr;          /* display address counter */
    uint8_t ra;             /* scan line within the character row */
} elk_ula_t;

/* Power-on (cold) or BREAK. A cold reset sets the power-on interrupt flag. */
void elk_ula_reset(elk_ula_t *u, int cold);

/* Read of &FE00: the status with bit 7 set. Clears the power-on flag. */
uint8_t elk_ula_read_status(elk_ula_t *u);

/* Write to register 'reg' (0 to 15). Returns non-zero when the write changed
 * what the sound or cassette hardware is doing. */
int elk_ula_write(elk_ula_t *u, unsigned reg, uint8_t value);

void elk_ula_raise(elk_ula_t *u, uint8_t mask);

/* Non-zero while the ULA holds the IRQ line low. */
int elk_ula_irq(const elk_ula_t *u);

/* Screen bytes the display wraps over, scan lines with pixels, scan lines per
 * character row, and bytes per scan line for a display mode (7 acts as 6). */
unsigned elk_mode_size(unsigned mode);
unsigned elk_mode_lines(unsigned mode);
unsigned elk_mode_row_lines(unsigned mode);
unsigned elk_mode_bytes(unsigned mode);

/* Latch the screen start at the top of the field. */
void elk_ula_field_start(elk_ula_t *u);

/* Draw pixels x0 up to x1 of scan line 'line' of the field into the 640
 * pixels of physical colour at 'out', from the 32 KB motherboard RAM, with
 * the mode and palette as they are now. x0 and x1 fall on screen byte
 * boundaries (8 pixels in the 80 byte modes, 16 in the 40 byte modes). */
void elk_ula_draw_span(elk_ula_t *u, const uint8_t *ram, unsigned line,
                       unsigned x0, unsigned x1, uint8_t *out);

/* Advance the address counter past the scan line just drawn. */
void elk_ula_end_line(elk_ula_t *u);

/* Draw a whole scan line, then advance the address counter. */
void elk_ula_draw_line(elk_ula_t *u, const uint8_t *ram, unsigned line,
                       uint8_t *out);

#endif
