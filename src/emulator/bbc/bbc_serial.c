#include "bbc_machine_internal.h"

static uint8_t acia_status_value(const bbc_machine_t *m)
{
    return (uint8_t)((m->acia_status & (uint8_t)~0x8Cu) |
                     (m->serial_cts != 0 ? 0x08u : 0u) |
                     (m->acia_dcd_latched != 0 || m->acia_dcd_in != 0
                          ? 0x04u : 0u) |
                     (bbc_acia_irq(m) != 0 ? 0x80u : 0u));
}

uint8_t bbc_acia_read(bbc_machine_t *m, uint16_t addr)
{
    if ((addr & 1u) == 0u)
    {
        m->acia_status_read = 1;
        return acia_status_value(m);
    }
    if (m->acia_status_read != 0)
    {
        m->acia_dcd_latched = 0;
        m->acia_status_read = 0;
    }
    DEVTRACE(DEVTRACE_ACIA, DEVTRACE_RX, m->acia_rx_data, m->acia_status);
    m->acia_status &= (uint8_t)~(0x01u | 0x20u | 0x10u | 0x40u);
    if ((m->acia_status & 0x21u) == 0u && m->acia_dcd_latched == 0)
    {
        m->acia_irq_line = 0;
    }
    return m->acia_rx_data;
}

uint8_t bbc_acia_peek(const bbc_machine_t *m, uint16_t addr)
{
    return (addr & 1u) == 0u ? acia_status_value(m) : m->acia_rx_data;
}

void bbc_acia_write(bbc_machine_t *m, uint16_t addr, uint8_t value)
{
    if ((addr & 1u) == 0u)
    {
        m->acia_control = value;
        DEVTRACE(DEVTRACE_ACIA, DEVTRACE_CONTROL, value, 0);
        if ((value & 0x03u) == 0x03u)
        {
            m->acia_dcd_latched = 0;
            m->cas_tx_active = 0;
            m->acia_status = 0x02u;
            m->acia_rx_data = 0;
            m->acia_pending = 0;
            m->acia_irq_line = 0;
        }
        else
        {
            m->acia_status &= (uint8_t)~0x70u;
            if (m->acia_pending == 0)
            {
                m->acia_status |= 0x02u;
            }
            else
            {
                m->acia_status &= (uint8_t)~0x02u;
            }
        }
        return;
    }

    DEVTRACE(DEVTRACE_ACIA, DEVTRACE_TX, value, 0);
    if (m->serial_cts != 0 && (m->ula & 0x40u) != 0u)
    {
        if (m->serial_tx_len < sizeof(m->serial_tx))
        {
            m->serial_tx[m->serial_tx_len++] = value;
        }
        m->acia_status |= 0x02u;
    }
    else
    {
        m->acia_pending = 1;
        m->acia_pending_cycle = m->cycles;
        m->acia_pending_byte = value;
        m->acia_status &= (uint8_t)~0x02u;
    }
}

/* CPU cycles for one received frame: serial ULA receive rate (bits 5-3),
 * ACIA clock divider (control bits 1-0) and word format (bits 4-2). */
static uint64_t acia_frame_cycles(const bbc_machine_t *m)
{
    static const uint32_t rate64[8] = {19200u, 1200u, 4800u, 150u,
                                       9600u, 300u, 2400u, 75u};
    static const uint8_t frame_bits[8] = {11u, 11u, 10u, 10u,
                                          11u, 10u, 11u, 11u};
    uint32_t baud = rate64[(m->ula >> 3) & 7u];
    uint64_t cycles;

    if ((m->acia_control & 0x03u) == 0x00u)
    {
        baud *= 64u;
    }
    else if ((m->acia_control & 0x03u) == 0x01u)
    {
        baud *= 4u;
    }
    cycles = 2000000u * (uint64_t)frame_bits[(m->acia_control >> 2) & 7u] /
             baud;
    return cycles < 16u ? 16u : cycles;
}

void bbc_acia_set_dcd(bbc_machine_t *m, int level)
{
    if (level != 0 && m->acia_dcd_in == 0)
    {
        m->acia_dcd_latched = 1;
        if ((m->acia_control & 0x80u) != 0u)
        {
            m->acia_irq_line = 1;
        }
    }
    m->acia_dcd_in = level != 0;
}

/* Error bits of a received frame. `shift` holds the data bits then any
 * parity bit, first bit lowest; `stop_high` is the level of the stop bit.
 * Control bits 4-2 give the word format (MC6850 datasheet, control
 * register): 000-011 seven data bits with parity, 100 and 101 eight bits
 * without, 110 and 111 eight bits with parity, odd formats having bit 2
 * of the pair set. Returns ACIA_ST_PE and ACIA_ST_FE. */
uint8_t bbc_acia_frame_errors(unsigned format, unsigned shift, int stop_high)
{
    unsigned data_bits = format >= 4u ? 8u : 7u;
    uint8_t errors = stop_high != 0 ? 0u : ACIA_ST_FE;

    if (format < 4u || format >= 6u)
    {
        unsigned ones = 0u;
        unsigned v;

        for (v = shift & ((2u << data_bits) - 1u); v != 0u; v >>= 1)
        {
            ones += v & 1u;
        }
        if ((ones & 1u) != (format & 1u))
        {
            errors |= ACIA_ST_PE;
        }
    }
    return errors;
}

/* A frame reaches the receiver. A character still in RDR makes this one an
 * overrun and is lost; otherwise RDR takes it with its parity and framing
 * errors, which stay until RDR is read. */
void bbc_acia_receive_frame(bbc_machine_t *m, uint8_t value, uint8_t errors)
{
    if ((m->acia_status & 0x01u) != 0u)
    {
        m->acia_status |= 0x20u;
    }
    else
    {
        m->acia_rx_data = value;
        m->acia_status = (uint8_t)((m->acia_status &
                                    ~(ACIA_ST_PE | ACIA_ST_FE)) |
                                   errors | 0x01u);
    }
    if ((m->acia_control & 0x80u) != 0u)
    {
        m->acia_irq_line = 1;
    }
}

void bbc_acia_receive(bbc_machine_t *m, uint8_t value)
{
    bbc_acia_receive_frame(m, value, 0u);
}

/* Bytes from the far end arrive one frame apart while RS423 is selected
 * and the ACIA is out of reset. */
void bbc_serial_rx_run(bbc_machine_t *m)
{
    if (m->serial_rx_head == m->serial_rx_tail ||
        m->cycles < m->serial_rx_due ||
        (m->ula & 0x40u) == 0u || (m->acia_control & 0x03u) == 0x03u)
    {
        return;
    }
    bbc_acia_receive(m, m->serial_rx_queue[m->serial_rx_head]);
    m->serial_rx_head = (m->serial_rx_head + 1u) %
                        sizeof(m->serial_rx_queue);
    m->serial_rx_due = m->cycles + acia_frame_cycles(m);
}

void bbc_machine_set_serial_line(bbc_machine_t *machine, bbc_serial_line_t line,
                                 int asserted)
{
    if (machine == NULL)
    {
        return;
    }
    switch (line)
    {
    case BBC_SERIAL_LINE_RTS:
        machine->serial_rts = asserted != 0;
        break;
    case BBC_SERIAL_LINE_CTS:
        machine->serial_cts = asserted != 0;
        if (asserted != 0 && machine->acia_pending != 0)
        {
            if (machine->serial_tx_len < sizeof(machine->serial_tx))
            {
                machine->serial_tx[machine->serial_tx_len++] =
                    machine->acia_pending_byte;
            }
            machine->acia_pending = 0;
            machine->acia_status |= 0x02u;
        }
        break;
    case BBC_SERIAL_LINE_DCD:
        machine->serial_dcd = asserted != 0;
        break;
    case BBC_SERIAL_LINE_BREAK:
        machine->serial_break = asserted != 0;
        break;
    default:
        break;
    }
}

void bbc_machine_serial_rx(bbc_machine_t *machine, const uint8_t *data,
                           size_t size)
{
    size_t i;

    if (machine == NULL || data == NULL)
    {
        return;
    }
    if (machine->serial_rx_head == machine->serial_rx_tail)
    {
        machine->serial_rx_due = machine->cycles +
                                 acia_frame_cycles(machine);
    }
    for (i = 0; i < size; i++)
    {
        size_t next = (machine->serial_rx_tail + 1u) %
                      sizeof(machine->serial_rx_queue);
        if (next == machine->serial_rx_head)
        {
            break;
        }
        machine->serial_rx_queue[machine->serial_rx_tail] = data[i];
        machine->serial_rx_tail = next;
    }
}

const uint8_t *bbc_machine_serial_tx(const bbc_machine_t *machine,
                                     size_t *size_out)
{
    if (size_out != NULL)
    {
        *size_out = machine != NULL ? machine->serial_tx_len : 0;
    }
    return machine != NULL ? machine->serial_tx : NULL;
}
