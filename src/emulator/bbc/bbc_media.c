#include "bbc_machine_internal.h"

#include <stdlib.h>
#include <string.h>

#include "disc_hfe.h"
#include "disc_open.h"


void bbc_machine_set_printer_ack(bbc_machine_t *machine, int enabled)
{
    if (machine == NULL)
    {
        return;
    }
    machine->printer_ack = enabled != 0;
    if (machine->printer_ack != 0 && machine->printer_pending != 0)
    {
        machine->printer_ack_pending = 1;
        machine->printer_ack_due = machine->cycles + 100u;
        machine->printer_pending = 0;
    }
}

/* The card sees MOSI on PB0 and the clock wire; its MISO goes to CB2. */
static void mmc_lines(void *ctx, uint8_t pb, int clk, int cb2)
{
    bbc_machine_t *m = (bbc_machine_t *)ctx;
    int miso = sdcard_clock(&m->mmc_card, clk, pb & 1u);

    (void)cb2;
    if (miso != m->uservia.cb2_ext)
    {
        bbc_machine_via_pin(m, BBC_VIA_PIN_CB2, miso);
    }
}

int bbc_machine_attach_mmb(bbc_machine_t *machine,
                           const mmc_backing_t *backing, int writable)
{
    sdcard_dev_t dev;
    bbc_user_port_t port;

    if (machine == NULL || backing == NULL)
    {
        return -1;
    }
    if (machine->msd_fitted != 0)
    {
        return sd_spi_attach_card(&machine->msd, backing, writable);
    }
    if (machine->amx_attached != 0)
    {
        return -1;
    }
    if (mmc_volume_init(&machine->mmc_vol, backing) != 0)
    {
        return -1;
    }
    mmc_volume_device(&machine->mmc_vol, &dev);
    dev.write_protect = writable == 0;
    sdcard_init(&machine->mmc_card, &dev);
    machine->mmc_attached = 1;
    machine->user_cb1_pinned = 1;
    machine->uservia.cb1_ext = 1u;
    bbc_user_port_sync(machine);
    memset(&port, 0, sizeof(port));
    port.ctx = machine;
    port.lines = mmc_lines;
    bbc_machine_set_user_port(machine, &port);
    bbc_machine_via_pin(machine, BBC_VIA_PIN_CB2,
                        sdcard_miso(&machine->mmc_card));
    return 0;
}

void bbc_machine_detach_mmb(bbc_machine_t *machine)
{
    if (machine != NULL)
    {
        sd_spi_detach_card(&machine->msd);
    }
    if (machine != NULL && machine->mmc_attached != 0)
    {
        machine->mmc_attached = 0;
        machine->user_cb1_pinned = 0;
        machine->uservia.cb1_ext = 0u;
        bbc_user_port_sync(machine);
        bbc_machine_set_user_port(machine, NULL);
        bbc_machine_via_pin(machine, BBC_VIA_PIN_CB2, 0);
    }
}

const uint8_t *bbc_machine_printer_bytes(const bbc_machine_t *machine,
                                         size_t *size_out)
{
    if (size_out != NULL)
    {
        *size_out = machine != NULL ? machine->printer_len : 0;
    }
    return machine != NULL ? machine->printer_bytes : NULL;
}

size_t bbc_machine_printer_strobes(const bbc_machine_t *machine)
{
    return machine != NULL ? machine->printer_strobes : 0;
}

int bbc_machine_insert_disc(bbc_machine_t *machine, int drive, uint8_t *data,
                            size_t size, int sides, bbc_disc_layout_t layout,
                            int writable)
{
    disc_image_t img;

    if (machine == NULL)
    {
        return -1;
    }
    int tracks = disc_open_tracks(&img, data, size);

    if (tracks < 0)
    {
        return -1;
    }
    if (tracks == 0)
    {
        return machine->model == BBC_MODEL_B
                   ? i8271_insert_image(&machine->fdc, drive, &img, writable)
                   : wd1770_insert_image(&machine->wdc, drive, &img, writable);
    }
    if (machine->model == BBC_MODEL_B)
    {
        return layout == BBC_DISC_DFS
                   ? i8271_insert(&machine->fdc, drive, data, size, sides,
                                  writable)
                   : -1;
    }
    return wd1770_insert_layout(&machine->wdc, drive, data, size, sides,
                                layout != BBC_DISC_DFS, writable);
}

const uint8_t *bbc_machine_disc_image(const bbc_machine_t *machine, int drive,
                                      size_t *size, int *adfs)
{
    if (machine == NULL || drive < 0 || drive >= I8271_DRIVES)
    {
        return NULL;
    }
    *adfs = machine->model != BBC_MODEL_B && machine->wdc.drive[drive].mfm != 0;
    if (machine->model == BBC_MODEL_B)
    {
        *size = machine->fdc.drive[drive].img.size;
        return machine->fdc.drive[drive].img.data;
    }
    *size = machine->wdc.drive[drive].img.size;
    return machine->wdc.drive[drive].img.data;
}

int bbc_machine_disc_head(const bbc_machine_t *machine, int drive,
                          uint8_t head[512], int *adfs)
{
    const disc_image_t *img;

    if (machine == NULL || drive < 0 || drive >= I8271_DRIVES)
    {
        return 0;
    }
    img = machine->model == BBC_MODEL_B ? &machine->fdc.drive[drive].img
                                        : &machine->wdc.drive[drive].img;
    *adfs = machine->model != BBC_MODEL_B && img->enc == DISC_MFM;
    if (img->data == NULL)
    {
        return 0;
    }
    return disc_image_head(img, head) == 0 ? 1 : -1;
}

void bbc_machine_set_disc_spare(bbc_machine_t *machine, int drive,
                                uint8_t *buf, size_t cap)
{
    if (machine != NULL)
    {
        i8271_set_spare(&machine->fdc, drive, buf, cap, disc_hfe_convert);
        wd1770_set_spare(&machine->wdc, drive, buf, cap, disc_hfe_convert);
    }
}

void bbc_machine_eject_disc(bbc_machine_t *machine, int drive)
{
    if (machine != NULL)
    {
        i8271_eject(&machine->fdc, drive);
        wd1770_eject(&machine->wdc, drive);
    }
}

int bbc_machine_take_disc_dirty(bbc_machine_t *machine, int drive)
{
    if (machine == NULL || drive < 0 || drive >= I8271_DRIVES)
    {
        return 0;
    }
    if (machine->model != BBC_MODEL_B)
    {
        return wd1770_take_dirty(&machine->wdc, drive);
    }
    /* The 8271 keeps its flag in its own drive state, not behind the shared
     * WD1770 helper. */
    return i8271_take_dirty(&machine->fdc, drive);
}
