#ifndef TUBE_ULA_H
#define TUBE_ULA_H

#include <stdint.h>

/* The Tube ULA: four register pairs between a host (BBC or Electron) and a
 * parasite processor. Each direction of each register is a ring with one
 * producer and one consumer, so the two sides can run on different cores
 * with no lock (the indexes are read and written with acquire and release
 * ordering). Status bits and interrupt lines are derived from the ring
 * indexes on every read; none is stored.
 *
 * Control bits (host register 0, set by a write with bit 7 set, cleared by
 * a write with bit 7 clear):
 *   bit 0 Q  host IRQ on register 4   bit 3 M  parasite NMI on register 3
 *   bit 1 I  parasite IRQ on reg 1    bit 4 V  register 3 carries two bytes
 *   bit 2 J  parasite IRQ on reg 4    bit 5 P  parasite held in reset
 * A write of &C0 or more (S and T set) resets the registers. */

#define TUBE_CTRL_Q 0x01
#define TUBE_CTRL_I 0x02
#define TUBE_CTRL_J 0x04
#define TUBE_CTRL_M 0x08
#define TUBE_CTRL_V 0x10
#define TUBE_CTRL_P 0x20

#define TUBE_R1_FIFO 24

typedef struct
{
    uint8_t buf[TUBE_R1_FIFO];
    uint8_t cap;
    uint8_t last;              /* last byte pushed; read back when empty */
    uint8_t drain;             /* consumer has taken part of a two-byte pair */
    unsigned head;             /* written by the consumer */
    unsigned tail;             /* written by the producer */
} tube_fifo_t;

typedef struct tube_ula
{
    tube_fifo_t h2p[4];        /* host to parasite, registers 1 to 4 */
    tube_fifo_t p2h[4];        /* parasite to host */
    uint8_t ctrl;              /* written by the host side only */
    unsigned reset_gen;        /* counts rises of P */
    uint8_t selected;          /* host register 6, write only */
    uint8_t nmi_prev;          /* parasite side, private */
    unsigned line_gen;         /* bumped after any change to a line's inputs */
} tube_ula_t;

void tube_ula_init(tube_ula_t *u);   /* once; also resets */
void tube_ula_reset(tube_ula_t *u);  /* power on: control clear, registers empty */

/* Host side, reg 0 to 7 (&FEE0 on the BBC, &FCE0 on the AP5). Register 6
 * is write only; a read gives register 4's status. effects 0 is a debugger
 * peek that changes nothing. */
uint8_t tube_ula_host_read(tube_ula_t *u, unsigned reg, int effects);
void tube_ula_host_write(tube_ula_t *u, unsigned reg, uint8_t value);
int tube_ula_host_irq(const tube_ula_t *u);       /* Q and register 4 data */
unsigned tube_ula_host_selected(const tube_ula_t *u);

/* Parasite side, reg 0 to 7 as the parasite's &FEF8 to &FEFF. */
uint8_t tube_ula_para_read(tube_ula_t *u, unsigned reg);
void tube_ula_para_write(tube_ula_t *u, unsigned reg, uint8_t value);
int tube_ula_para_irq(const tube_ula_t *u);       /* I with reg 1, J with reg 4 */
int tube_ula_para_nmi(tube_ula_t *u);             /* rising edge, consumed */
int tube_ula_para_nmi_level(const tube_ula_t *u); /* the line itself */
int tube_ula_para_reset(const tube_ula_t *u);     /* P is set */
unsigned tube_ula_para_reset_gen(const tube_ula_t *u);

/* The parasite's IRQ and NMI levels depend only on the control bits and the
 * ring indexes, and every write to those bumps line_gen afterwards. A worker
 * that keeps the levels reads the counter each cycle and, when it has moved,
 * takes an acquire fence and asks tube_ula_para_irq and _nmi_level again. */
static inline unsigned tube_ula_line_gen(const tube_ula_t *u)
{
    return __atomic_load_n(&u->line_gen, __ATOMIC_RELAXED);
}

#endif
