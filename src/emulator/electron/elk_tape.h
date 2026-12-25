#ifndef ELK_TAPE_H
#define ELK_TAPE_H

/* The Electron ULA's cassette interface at 1200 baud. Frames are a start bit
 * (low), eight data bits LSB first and a stop bit (high). A 0 bit is one cycle
 * of 1200 Hz and a 1 bit two cycles of 2400 Hz; the ULA adds and checks the
 * framing, so the CPU sees whole bytes through &FE04.
 *
 * Input follows a recorded edge list (tape.h). The receiver finds a frame by
 * the first 1200 Hz half cycle after high tone and reads each bit cell by
 * counting the transitions inside it. About 40 half cycles of unbroken high
 * tone, one frame of 1 bits, raise the high tone event. Output idles in high
 * tone and records the transition times for the harness. Time is counted in
 * 2 MHz ticks and the edges in 16 MHz units. */

#include "tape.h"
#include "tape_src.h"
#include "tape_write.h"

#include <stddef.h>
#include <stdint.h>

#define ELK_TAPE_EV_RX_BYTE 0x01u
#define ELK_TAPE_EV_HIGH_TONE 0x02u
#define ELK_TAPE_EV_TX_EMPTY 0x04u

typedef struct
{
    tape_src_t *src;
    uint64_t time;
    uint64_t prev_edge;
    uint64_t last_edge;
    unsigned high_run;
    int tone_flagged;
    int in_frame;
    uint64_t frame_start;
    unsigned cell;
    unsigned cell_edges;
    unsigned bits;
    uint8_t rx_byte;

    tape_edges_t out;
    tape_writer_t wr;
    int motor_was;
    int out_level0;
    int out_level;
    int out_recorded;
    uint64_t out_time;
    uint64_t out_next;
    int tx_hold_full;
    uint8_t tx_hold;
    unsigned tx_frame;      /* start, data and stop bits, bit 0 first */
    unsigned tx_bits;       /* bits of the frame still to send */
    int tx_bit;
    unsigned tx_halves;
} elk_tape_t;

void elk_tape_init(elk_tape_t *t);
void elk_tape_free(elk_tape_t *t);

/* Load a tape image (any format of tape_src.h; size 0 ejects). Returns 0, or
 * -1 with the reason in err (which may be NULL). */
int elk_tape_load(elk_tape_t *t, const uint8_t *data, size_t size, char *err,
                  size_t errcap);
void elk_tape_rewind(elk_tape_t *t);

/* Tell the tape where the motor relay is; a stop closes the recording. */
void elk_tape_motor(elk_tape_t *t, int motor);

/* UEF chunks of what was sent to the cassette port since the last
 * saved_done, once the motor has stopped; NULL when there are none. */
const uint8_t *elk_tape_saved(const elk_tape_t *t, size_t *len);
void elk_tape_saved_done(elk_tape_t *t);
void elk_tape_wind(elk_tape_t *t);
/* Put an opened tape in the deck (NULL ejects); the deck owns it. */
void elk_tape_set(elk_tape_t *t, tape_src_t *src);
int elk_tape_loaded(const elk_tape_t *t);

/* Stop receiving or sending: the motor went off or the mode changed. */
void elk_tape_idle(elk_tape_t *t);

/* Start recording output (a motor-on edge starts a fresh recording). */
void elk_tape_record_start(elk_tape_t *t);

/* One 2 MHz tick of the receiver. Returns ELK_TAPE_EV_* flags; the byte is
 * in t->rx_byte after ELK_TAPE_EV_RX_BYTE. */
unsigned elk_tape_rx_tick(elk_tape_t *t);

/* The CPU wrote &FE04 in output mode. */
void elk_tape_tx_write(elk_tape_t *t, uint8_t value);

/* One 2 MHz tick of the transmitter. Returns ELK_TAPE_EV_TX_EMPTY when the
 * holding register moved to the shifter. */
unsigned elk_tape_tx_tick(elk_tape_t *t, int motor);

const uint64_t *elk_tape_output(const elk_tape_t *t, size_t *count,
                                int *initial_level, uint64_t *duration);

#endif
