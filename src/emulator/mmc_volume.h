#ifndef MMC_VOLUME_H
#define MMC_VOLUME_H

/* Virtual SD card holding one file, BEEB.MMB, in the root of a FAT32 volume.
 *
 * The card is an MBR with one FAT32 (LBA) partition, 1 sector to a cluster,
 * generated block by block on demand. The file is contiguous from cluster 3,
 * so a file block maps straight onto its offset in the backing store. Writes
 * to the MBR, boot sectors, FATs and directory are accepted only when they
 * leave the block unchanged; writes to the file go to the backing store;
 * writes anywhere else are rejected. */

#include <stddef.h>
#include <stdint.h>

#include "sdcard.h"

#define MMC_VOLUME_MIN_SIZE 512u
#define MMC_VOLUME_MAX_SIZE 0x7FFFFFFFu

/* Backing store of the file. Callbacks return 0 on success, SDCARD_BUSY
 * when the data is not ready and the same call should be repeated, or -1. */
typedef struct
{
    void *ctx;
    int (*read)(void *ctx, uint64_t offset, uint8_t *buf, size_t len);
    int (*write)(void *ctx, uint64_t offset, const uint8_t *buf, size_t len);
    uint64_t size;
} mmc_backing_t;

typedef struct
{
    mmc_backing_t file;
    uint32_t file_clusters;
    uint32_t clusters;
    uint32_t fat_sectors;
    uint32_t data_start;
    uint32_t total;
} mmc_volume_t;

/* Returns 0, or -1 when the file size is outside the supported range. */
int mmc_volume_init(mmc_volume_t *vol, const mmc_backing_t *file);

/* Card size in 512-byte blocks, MBR and gap included. */
uint32_t mmc_volume_blocks(const mmc_volume_t *vol);

int mmc_volume_read_block(void *vol, uint32_t lba, uint8_t *buf);
int mmc_volume_write_block(void *vol, uint32_t lba, const uint8_t *buf);

/* Block device for sdcard_init(); the volume must outlive the card. */
void mmc_volume_device(mmc_volume_t *vol, sdcard_dev_t *dev);

#endif
