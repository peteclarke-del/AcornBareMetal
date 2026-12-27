#include "bbc_machine_internal.h"

#include <stdlib.h>

/* Cassette bit rate from the ACIA divider: /16 is 1200 baud, /64 is 300. */
static uint32_t cassette_baud(const bbc_machine_t *m)
{
    return (m->acia_control & 0x03u) == 0x02u ? 300u : 1200u;
}

/* Tape tick of the sampling point in bit j of the current frame, 0.6 of
 * the way in: past the first full cycle of a 1200 Hz zero and clear of
 * the half-cycle edges of a 2400 Hz one. */
static uint64_t cassette_sample_time(const bbc_machine_t *m, unsigned bit)
{
    return m->cas_rx_start +
           (uint64_t)(10u * bit + 6u) * 1600000u / cassette_baud(m);
}

void bbc_cassette_tick(bbc_machine_t *m)
{
    unsigned format = (m->acia_control >> 2) & 7u;
    unsigned data_bits = format >= 4u ? 8u : 7u;
    unsigned frame_bits = data_bits +
                          ((format < 4u || format >= 6u) ? 1u : 0u);

    m->tape_time += 8u;
    uint64_t edge;

    while (tape_src_peek(m->tape_src, &edge) && edge <= m->tape_time)
    {
        tape_src_advance(m->tape_src);
        /* 2400 Hz half-cycles are 3333 ticks, 1200 Hz ones 6667. */
        m->tape_tone = edge - m->tape_last_edge < 5000u ? 1 : 0;
        /* Serial ULA carrier detect: about 50 ms of unbroken high tone
         * raises DCD, the first low-tone half-cycle drops it. */
        if (m->tape_tone == 0)
        {
            m->tape_high_run = 0;
            bbc_acia_set_dcd(m, 0);
        }
        else if (m->tape_high_run < 240u && ++m->tape_high_run == 240u)
        {
            bbc_acia_set_dcd(m, 1);
        }
        if (m->tape_tone == 0 && m->cas_rx_active == 0)
        {
            m->cas_rx_active = 1;
            m->cas_rx_start = m->tape_last_edge;
            m->cas_rx_bit = 1u;
            m->cas_rx_shift = 0u;
        }
        m->tape_last_edge = edge;
    }
    if (m->cas_rx_pending != 0 && m->tape_time >= m->cas_rx_due)
    {
        m->cas_rx_pending = 0;
        if ((m->acia_control & 0x03u) != 0x03u)
        {
            bbc_acia_receive_frame(m, m->cas_rx_byte, m->cas_rx_errors);
        }
    }
    if (m->cas_rx_active != 0 &&
        m->tape_time >= cassette_sample_time(m, m->cas_rx_bit))
    {
        if (m->cas_rx_bit <= frame_bits)
        {
            m->cas_rx_shift |= (unsigned)m->tape_tone << (m->cas_rx_bit - 1u);
            m->cas_rx_bit++;
        }
        else
        {
            /* Stop bit: the byte latches at the end of the frame. */
            m->cas_rx_active = 0;
            m->cas_rx_pending = 1;
            m->cas_rx_byte = (uint8_t)(m->cas_rx_shift &
                                       ((1u << data_bits) - 1u));
            m->cas_rx_errors = bbc_acia_frame_errors(
                (m->acia_control >> 2) & 7u, m->cas_rx_shift,
                m->tape_tone);
            m->cas_rx_due = m->cas_rx_start +
                            (uint64_t)(frame_bits + 2u) * 16000000u /
                                cassette_baud(m);
        }
    }
}

/* Next output bit: the frame being shifted, else a byte waiting in TDR,
 * else idle mark. TDR empties at the bit boundary that loads it. A byte
 * written to an idle transmitter waits at least one bit time, so TDRE does
 * not come back before the MOS has fetched its next byte. */
static int cassette_next_bit(bbc_machine_t *m)
{
    if (m->cas_tx_active == 0 && m->acia_pending != 0 &&
        m->cycles - m->acia_pending_cycle >= 2000000u / cassette_baud(m))
    {
        unsigned format = (m->acia_control >> 2) & 7u;
        unsigned data_bits = format >= 4u ? 8u : 7u;
        unsigned value = m->acia_pending_byte & ((1u << data_bits) - 1u);
        unsigned bits = 1u + data_bits;

        m->cas_tx_frame = value << 1;
        if (m->cassette_motor != 0)
        {
            tape_writer_baud(&m->tape_wr, cassette_baud(m));
            tape_writer_frame(&m->tape_wr, value, data_bits,
                              (format < 4u || format >= 6u)
                                  ? ((format & 1u) != 0u ? 2 : 1)
                                  : 0,
                              (format < 2u || format == 4u) ? 2u : 1u);
        }
        if (format < 4u || format >= 6u)
        {
            unsigned ones = 0;
            for (unsigned v = value; v != 0u; v >>= 1)
            {
                ones += v & 1u;
            }
            /* Odd formats are 1, 3 and 7; parity makes the count odd. */
            if (((ones & 1u) != 0u) != ((format & 1u) != 0u))
            {
                m->cas_tx_frame |= 1u << bits;
            }
            bits++;
        }
        m->cas_tx_frame |= 1u << bits;
        bits++;
        if (format < 2u || format == 4u)
        {
            m->cas_tx_frame |= 1u << bits;
            bits++;
        }
        m->cas_tx_bits = bits;
        m->cas_tx_active = 1;
        m->acia_pending = 0;
        m->acia_status |= 0x02u;
    }
    if (m->cas_tx_active != 0)
    {
        int bit = (int)(m->cas_tx_frame & 1u);
        m->cas_tx_frame >>= 1;
        if (--m->cas_tx_bits == 0u)
        {
            m->cas_tx_active = 0;
        }
        return bit;
    }
    if (m->cassette_motor != 0)
    {
        tape_writer_baud(&m->tape_wr, cassette_baud(m));
        tape_writer_idle(&m->tape_wr, 1);
    }
    return 1;
}

void bbc_cassette_out_tick(bbc_machine_t *m)
{
    m->tape_out_u += 24u;
    while (m->tape_out_u >= m->tape_out_next_u)
    {
        if (m->tape_out_next_u != 0u)
        {
            m->tape_out_level ^= 1;
            if (m->cassette_motor != 0)
            {
                tape_edges_push(&m->tape_out, (m->tape_out_next_u + 1u) / 3u);
            }
        }
        if (m->cas_tx_halves == 0u)
        {
            m->cas_tx_bit = cassette_next_bit(m);
            m->cas_tx_halves = (m->cas_tx_bit != 0 ? 4u : 2u) *
                               (cassette_baud(m) == 300u ? 4u : 1u);
        }
        m->cas_tx_halves--;
        m->tape_out_next_u += m->cas_tx_bit != 0 ? 10000u : 20000u;
    }
}
