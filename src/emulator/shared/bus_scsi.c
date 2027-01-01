#include "bus_scsi.h"

#include <stdlib.h>
#include <string.h>

typedef enum
{
    PH_FREE,
    PH_SELECTION,
    PH_COMMAND,
    PH_READ,
    PH_WRITE,
    PH_STATUS,
    PH_MESSAGE
} phase_t;

typedef struct
{
    bus_scsi_backing_t b;
    uint8_t dsc[BUS_SCSI_DSC_SIZE];
    int writable;
    int present;
} lun_t;

struct bus_scsi
{
    lun_t lun[BUS_SCSI_LUNS];
    phase_t phase;
    int selected, message_phase, command_phase, input_phase, busy, request;
    int irq_armed, irq_pending;
    uint8_t command[10];
    uint8_t buf[BUS_SCSI_SECTOR];
    unsigned status, message;
    unsigned blocks, next_sector, offset, length;
    uint8_t last_write;
    unsigned sense_code, sense_sector;
    unsigned current;        /* the unit the command in hand is for */
    int pending;             /* P_READ or P_WRITE: the backing is not ready */
};

enum
{
    P_NONE,
    P_READ,
    P_WRITE
};

#define SENSE_BAD_COMMAND 0x20u
#define SENSE_BAD_ADDRESS 0x21u
#define SENSE_BAD_UNIT 0x25u
#define SENSE_PROTECTED 0x27u
#define SENSE_IO_ERROR 0x21u

bus_scsi_t *bus_scsi_create(void)
{
    return (bus_scsi_t *)calloc(1, sizeof(bus_scsi_t));
}

void bus_scsi_destroy(bus_scsi_t *s)
{
    if (s == NULL)
    {
        return;
    }
    for (unsigned i = 0; i < BUS_SCSI_LUNS; i++)
    {
        if (s->lun[i].present && s->lun[i].b.close != NULL)
        {
            s->lun[i].b.close(s->lun[i].b.ctx);
        }
    }
    free(s);
}

int bus_scsi_units(const bus_scsi_t *s)
{
    int n = 0;

    for (unsigned i = 0; i < BUS_SCSI_LUNS; i++)
    {
        n += s->lun[i].present != 0;
    }
    return n;
}

int bus_scsi_attach(bus_scsi_t *s, unsigned lun, const bus_scsi_backing_t *b,
                    const uint8_t *dsc, size_t dsc_size, int writable)
{
    lun_t *l;

    if (lun >= BUS_SCSI_LUNS || b == NULL || b->size < BUS_SCSI_SECTOR ||
        b->read == NULL || (dsc != NULL && dsc_size < 22u))
    {
        return -1;
    }
    l = &s->lun[lun];
    if (l->present && l->b.close != NULL)
    {
        l->b.close(l->b.ctx);
    }
    memset(l, 0, sizeof(*l));
    l->b = *b;
    l->writable = writable != 0 && b->write != NULL;
    if (dsc != NULL)
    {
        memcpy(l->dsc, dsc, dsc_size < sizeof(l->dsc) ? dsc_size : sizeof(l->dsc));
    }
    else
    {
        uint64_t cyl = 1u + ((b->size - 1u) / (256u * 33u * 255u));

        cyl = cyl > 65535u ? 65535u : cyl;
        l->dsc[13] = (uint8_t)(cyl >> 8);
        l->dsc[14] = (uint8_t)cyl;
        l->dsc[15] = 255;
    }
    l->present = 1;
    return 0;
}

/* The line to the host ----------------------------------------------------*/

static int host_irq(const bus_scsi_t *s)
{
    return s->irq_pending != 0 && bus_scsi_units(s) > 0;
}

static void set_request(bus_scsi_t *s, int active)
{
    s->request = active != 0;
    if (s->irq_armed && active)
    {
        s->irq_pending = 1;
    }
}

static void bus_free(bus_scsi_t *s)
{
    s->selected = 0;
    s->message_phase = 0;
    s->command_phase = 0;
    s->input_phase = 0;
    s->busy = 0;
    set_request(s, 0);
    s->phase = PH_FREE;
}

/* Phases ------------------------------------------------------------------*/

static void status_phase(bus_scsi_t *s, int good)
{
    s->phase = PH_STATUS;
    s->input_phase = 1;
    s->command_phase = 1;
    s->message_phase = 0;
    set_request(s, 1);
    s->status = good ? 0x00u : 0x02u;
    s->message = 0;
}

static void fail(bus_scsi_t *s, unsigned code, unsigned sector, int addressed)
{
    s->sense_code = code | (addressed ? 0x80u : 0u);
    s->sense_sector = sector;
    status_phase(s, 0);
}

static void read_phase(bus_scsi_t *s, unsigned length)
{
    s->phase = PH_READ;
    s->input_phase = 1;
    s->command_phase = 0;
    s->message_phase = 0;
    set_request(s, 1);
    s->offset = 0;
    s->length = length;
    s->status = 0;
    s->message = 0;
}

static void write_phase(bus_scsi_t *s, unsigned length)
{
    s->phase = PH_WRITE;
    s->input_phase = 0;
    s->command_phase = 0;
    s->message_phase = 0;
    set_request(s, 1);
    s->offset = 0;
    s->length = length;
    s->status = 0;
    s->message = 0;
}

/* A 6-byte command's 21-bit address, or a 10-byte command's 32-bit one. */
static unsigned command_sector(const bus_scsi_t *s)
{
    if (s->command[0] >= 0x20u)
    {
        return ((unsigned)s->command[2] << 24) | ((unsigned)s->command[3] << 16) |
               ((unsigned)s->command[4] << 8) | s->command[5];
    }
    return ((unsigned)(s->command[1] & 0x1Fu) << 16) |
           ((unsigned)s->command[2] << 8) | s->command[3];
}

static const lun_t *current_unit(const bus_scsi_t *s)
{
    return s->lun[s->current].present ? &s->lun[s->current] : NULL;
}

static int in_range(const lun_t *u, unsigned sector, unsigned blocks)
{
    return ((uint64_t)sector + blocks) * BUS_SCSI_SECTOR <= u->b.size;
}

/* Fetch the next sector into the buffer and offer it. The backing may answer
 * busy, in which case run() asks again and REQ stays low meanwhile. */
static void read_block(bus_scsi_t *s)
{
    const lun_t *u = current_unit(s);
    int rc = u->b.read(u->b.ctx, (uint64_t)s->next_sector * BUS_SCSI_SECTOR,
                       s->buf, BUS_SCSI_SECTOR);

    if (rc == BUS_SCSI_BUSY)
    {
        s->pending = P_READ;
        set_request(s, 0);
        return;
    }
    s->pending = P_NONE;
    if (rc != 0)
    {
        fail(s, SENSE_IO_ERROR, s->next_sector, 1);
        return;
    }
    s->next_sector++;
    s->offset = 0;
    s->length = BUS_SCSI_SECTOR;
    set_request(s, 1);
}

static void write_block(bus_scsi_t *s)
{
    const lun_t *u = current_unit(s);
    int rc = u->b.write(u->b.ctx, (uint64_t)s->next_sector * BUS_SCSI_SECTOR,
                        s->buf, BUS_SCSI_SECTOR);

    if (rc == BUS_SCSI_BUSY)
    {
        s->pending = P_WRITE;
        set_request(s, 0);
        return;
    }
    s->pending = P_NONE;
    if (rc != 0)
    {
        fail(s, SENSE_IO_ERROR, s->next_sector, 1);
        return;
    }
    s->next_sector++;
    if (--s->blocks == 0u)
    {
        status_phase(s, 1);
        return;
    }
    s->offset = 0;
    s->length = BUS_SCSI_SECTOR;
    set_request(s, 1);
}

static void execute_command(bus_scsi_t *s)
{
    unsigned sector = command_sector(s);
    const lun_t *u;
    unsigned allocation;

    s->current = s->command[1] >> 5;
    u = current_unit(s);
    if (u == NULL && s->command[0] != 0x03u && s->command[0] != 0x12u)
    {
        fail(s, SENSE_BAD_UNIT, 0, 0);
        return;
    }
    switch (s->command[0])
    {
    case 0x00: /* TEST UNIT READY */
    case 0x01: /* REZERO UNIT */
    case 0x1B: /* START STOP */
        status_phase(s, 1);
        break;
    case 0x03: /* REQUEST SENSE */
        allocation = s->command[4] != 0u ? s->command[4] : 4u;
        allocation = allocation > 4u ? 4u : allocation;
        memset(s->buf, 0, allocation);
        s->buf[0] = (uint8_t)s->sense_code;
        s->buf[1] = (uint8_t)((s->sense_sector >> 16) | (s->current << 5));
        s->buf[2] = (uint8_t)(s->sense_sector >> 8);
        s->buf[3] = (uint8_t)s->sense_sector;
        s->sense_code = 0;
        s->sense_sector = 0;
        s->blocks = 1;
        read_phase(s, allocation);
        break;
    case 0x08: /* READ(6) */
        s->blocks = s->command[4] != 0u ? s->command[4] : 256u;
        if (!in_range(u, sector, s->blocks))
        {
            fail(s, SENSE_BAD_ADDRESS, sector, 1);
            break;
        }
        s->next_sector = sector;
        read_phase(s, 0);
        set_request(s, 0);
        read_block(s);
        break;
    case 0x0A: /* WRITE(6) */
        s->blocks = s->command[4] != 0u ? s->command[4] : 256u;
        if (!u->writable)
        {
            fail(s, SENSE_PROTECTED, sector, 1);
        }
        else if (!in_range(u, sector, s->blocks))
        {
            fail(s, SENSE_BAD_ADDRESS, sector, 1);
        }
        else
        {
            s->next_sector = sector;
            write_phase(s, BUS_SCSI_SECTOR);
        }
        break;
    case 0x0F: /* TRANSLATE */
        s->buf[0] = s->command[3];
        s->buf[1] = s->command[2];
        s->buf[2] = s->command[1] & 0x1Fu;
        s->buf[3] = 0;
        s->blocks = 1;
        read_phase(s, 4);
        break;
    case 0x12: /* INQUIRY */
        allocation = s->command[4] != 0u ? s->command[4] : 36u;
        allocation = allocation > 36u ? 36u : allocation;
        memset(s->buf, ' ', sizeof(s->buf));
        memset(s->buf, 0, 8);
        s->buf[0] = u != NULL ? 0x00u : 0x7Fu;
        s->buf[4] = 31;
        memcpy(&s->buf[8], "Acorn   ", 8);
        memcpy(&s->buf[16], "SCSI hard disc  ", 16);
        memcpy(&s->buf[32], "1.0 ", 4);
        s->blocks = 1;
        read_phase(s, allocation);
        break;
    case 0x15: /* MODE SELECT */
        s->blocks = 1;
        write_phase(s, s->command[4]);
        if (s->length == 0u)
        {
            status_phase(s, 1);
        }
        break;
    case 0x1A: /* MODE SENSE */
        allocation = s->command[4] != 0u ? s->command[4] : 22u;
        allocation = allocation > BUS_SCSI_DSC_SIZE ? BUS_SCSI_DSC_SIZE
                                                    : allocation;
        memcpy(s->buf, u->dsc, allocation);
        s->blocks = 1;
        read_phase(s, allocation);
        break;
    case 0x2F: /* VERIFY(10), used by ADFS as a range check */
        if ((uint64_t)sector * BUS_SCSI_SECTOR < u->b.size)
        {
            status_phase(s, 1);
        }
        else
        {
            fail(s, SENSE_BAD_ADDRESS, sector, 1);
        }
        break;
    default:
        fail(s, SENSE_BAD_COMMAND, 0, 0);
        break;
    }
}

/* The data port -----------------------------------------------------------*/

static void write_data(bus_scsi_t *s, uint8_t value)
{
    s->last_write = value;
    switch (s->phase)
    {
    case PH_FREE:
        if (s->selected)
        {
            s->busy = 1;
            s->phase = PH_SELECTION;
        }
        break;
    case PH_SELECTION:
        if (!s->selected)
        {
            s->phase = PH_COMMAND;
            s->input_phase = 0;
            s->command_phase = 1;
            s->message_phase = 0;
            s->offset = 0;
            s->length = 6;
        }
        break;
    case PH_COMMAND:
        if (s->offset < sizeof(s->command))
        {
            s->command[s->offset] = value;
        }
        if (s->offset == 0u && value >= 0x20u && value <= 0x3Fu)
        {
            s->length = 10;
        }
        s->offset++;
        s->length--;
        set_request(s, 0);
        if (s->length == 0u)
        {
            execute_command(s);
        }
        break;
    case PH_WRITE:
        if (s->pending != P_NONE || s->length == 0u)
        {
            break;
        }
        if (s->offset < sizeof(s->buf))
        {
            s->buf[s->offset] = value;
        }
        s->offset++;
        s->length--;
        set_request(s, 0);
        if (s->length != 0u)
        {
            break;
        }
        if (s->command[0] == 0x0Au)
        {
            write_block(s);
        }
        else
        {
            status_phase(s, 1);
        }
        break;
    default:
        bus_free(s);
        break;
    }
}

static unsigned read_data(bus_scsi_t *s)
{
    unsigned value;

    switch (s->phase)
    {
    case PH_STATUS:
        value = s->status;
        set_request(s, 0);
        s->phase = PH_MESSAGE;
        s->message_phase = 1;
        set_request(s, 1);
        return value;
    case PH_MESSAGE:
        value = s->message;
        set_request(s, 0);
        bus_free(s);
        return value;
    case PH_READ:
        if (s->pending != P_NONE || s->length == 0u)
        {
            return 0xFF;
        }
        value = s->buf[s->offset++];
        s->length--;
        set_request(s, 0);
        if (s->length == 0u)
        {
            if (s->command[0] == 0x08u && --s->blocks != 0u)
            {
                read_block(s);
            }
            else
            {
                status_phase(s, 1);
            }
        }
        return value;
    default:
        if (s->phase != PH_FREE)
        {
            bus_free(s);
        }
        return s->last_write;
    }
}

/* Registers ---------------------------------------------------------------*/

static uint8_t scsi_read(void *ctx, unsigned addr, uint64_t now, int effects)
{
    bus_scsi_t *s = (bus_scsi_t *)ctx;
    unsigned status;

    (void)now;
    if (addr == 0xFC44u)
    {
        return 0xFF;
    }
    if ((addr & 3u) == 0u)
    {
        return effects != 0 ? (uint8_t)read_data(s) : 0xFFu;
    }
    if ((addr & 3u) != 1u)
    {
        return 0xFF;
    }
    /* REQ reads high when idle: ADFS waits on it while it enters the filing
     * system. It drops only while the backing store is fetching. */
    status = s->pending != P_NONE ? 0u : 0x20u;
    status |= s->command_phase ? 0x80u : 0u;
    status |= s->input_phase ? 0x40u : 0u;
    status |= s->request ? 0x20u : 0u;
    status |= host_irq(s) ? 0x10u : 0u;
    status |= s->busy ? 0x02u : 0u;
    status |= s->message_phase ? 0x01u : 0u;
    return (uint8_t)status;
}

static void scsi_write(void *ctx, unsigned addr, uint8_t value, uint64_t now)
{
    bus_scsi_t *s = (bus_scsi_t *)ctx;

    (void)now;
    if (addr == 0xFC44u)
    {
        return;
    }
    switch (addr & 3u)
    {
    case 0:
        s->selected = 1;
        write_data(s, value);
        break;
    case 2:
        s->selected = 0;
        write_data(s, value);
        break;
    case 3:
        s->selected = 1;
        s->irq_armed = (value & 1u) != 0u;
        if (!s->irq_armed)
        {
            s->irq_pending = 0;
        }
        else if (s->request)
        {
            s->irq_pending = 1;
        }
        break;
    default:
        break;
    }
}

static void scsi_run(void *ctx, uint64_t now)
{
    bus_scsi_t *s = (bus_scsi_t *)ctx;

    (void)now;
    if (s->pending == P_READ)
    {
        read_block(s);
    }
    else if (s->pending == P_WRITE)
    {
        write_block(s);
    }
}

static int scsi_irq(void *ctx, uint64_t now)
{
    (void)now;
    return host_irq((const bus_scsi_t *)ctx);
}

/* A block waits on the backing until a run finds it ready; the interrupt
 * line changes only at a register access. */
static uint64_t scsi_due(void *ctx, uint64_t now)
{
    const bus_scsi_t *s = (const bus_scsi_t *)ctx;

    return s->pending != P_NONE ? now + 1u : UINT64_MAX;
}

static void scsi_reset(void *ctx, int cold)
{
    bus_scsi_t *s = (bus_scsi_t *)ctx;

    (void)cold;
    s->sense_code = 0;
    s->sense_sector = 0;
    s->pending = P_NONE;
    s->irq_armed = 0;
    s->irq_pending = 0;
    bus_free(s);
}

static void scsi_destroy(void *ctx)
{
    bus_scsi_destroy((bus_scsi_t *)ctx);
}

void bus_scsi_device(bus_scsi_t *s, bus1m_device_t *out)
{
    *out = (bus1m_device_t){0};
    out->id = "harddisc";
    out->fred_lo = 0xFC40u;
    out->fred_hi = 0xFC44u;
    out->read = scsi_read;
    out->write = scsi_write;
    out->run = scsi_run;
    out->irq = scsi_irq;
    out->due = scsi_due;
    out->reset = scsi_reset;
    out->destroy = scsi_destroy;
    out->ctx = s;
}
