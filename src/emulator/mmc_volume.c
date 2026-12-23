#include "mmc_volume.h"

#include <string.h>

#define PART_START 2048u
#define RESERVED 32u
#define FSINFO 1u
#define BACKUP_BOOT 6u
#define MIN_CLUSTERS 65536u
#define ROOT_CLUSTER 2u
#define FILE_CLUSTER 3u
#define EOC 0x0FFFFFFFu
#define VOLUME_ID 0x4D4D4256u

static void put16(uint8_t *p, uint16_t v)
{
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
}

static void put32(uint8_t *p, uint32_t v)
{
    put16(p, (uint16_t)v);
    put16(p + 2, (uint16_t)(v >> 16));
}

int mmc_volume_init(mmc_volume_t *v, const mmc_backing_t *file)
{
    uint32_t fc;

    if (file->size < MMC_VOLUME_MIN_SIZE || file->size > MMC_VOLUME_MAX_SIZE)
        return -1;
    memset(v, 0, sizeof *v);
    v->file = *file;
    fc = (uint32_t)((file->size + 511u) / 512u);
    v->file_clusters = fc;
    v->clusters = fc + 1 > MIN_CLUSTERS ? fc + 1 : MIN_CLUSTERS;
    v->fat_sectors = (v->clusters + 2 + 127u) / 128u;
    v->data_start = RESERVED + 2 * v->fat_sectors;
    v->total = v->data_start + v->clusters;
    return 0;
}

uint32_t mmc_volume_blocks(const mmc_volume_t *v)
{
    return PART_START + v->total;
}

static void gen_mbr(const mmc_volume_t *v, uint8_t *b)
{
    uint8_t *e = b + 446;

    put32(b + 440, VOLUME_ID);
    e[0] = 0x00;
    e[1] = 0xFE;
    e[2] = 0xFF;
    e[3] = 0xFF;
    e[4] = 0x0C;
    e[5] = 0xFE;
    e[6] = 0xFF;
    e[7] = 0xFF;
    put32(e + 8, PART_START);
    put32(e + 12, v->total);
    b[510] = 0x55;
    b[511] = 0xAA;
}

static void gen_boot(const mmc_volume_t *v, uint8_t *b)
{
    b[0] = 0xEB;
    b[1] = 0x58;
    b[2] = 0x90;
    memcpy(b + 3, "MSDOS5.0", 8);
    put16(b + 11, 512);
    b[13] = 1;
    put16(b + 14, RESERVED);
    b[16] = 2;
    b[21] = 0xF8;
    put16(b + 24, 63);
    put16(b + 26, 255);
    put32(b + 28, PART_START);
    put32(b + 32, v->total);
    put32(b + 36, v->fat_sectors);
    put32(b + 44, ROOT_CLUSTER);
    put16(b + 48, FSINFO);
    put16(b + 50, BACKUP_BOOT);
    b[64] = 0x80;
    b[66] = 0x29;
    put32(b + 67, VOLUME_ID);
    memcpy(b + 71, "NO NAME    ", 11);
    memcpy(b + 82, "FAT32   ", 8);
    b[510] = 0x55;
    b[511] = 0xAA;
}

static void gen_fsinfo(const mmc_volume_t *v, uint8_t *b)
{
    put32(b, 0x41615252);
    put32(b + 484, 0x61417272);
    put32(b + 488, v->clusters - 1 - v->file_clusters);
    put32(b + 492, FILE_CLUSTER + v->file_clusters);
    put32(b + 508, 0xAA550000);
}

static uint32_t fat_entry(const mmc_volume_t *v, uint32_t n)
{
    if (n == 0)
        return 0x0FFFFFF8;
    if (n == 1 || n == ROOT_CLUSTER)
        return EOC;
    if (n < FILE_CLUSTER + v->file_clusters)
        return n == FILE_CLUSTER + v->file_clusters - 1 ? EOC : n + 1;
    return 0;
}

static void gen_fat(const mmc_volume_t *v, uint32_t sector, uint8_t *b)
{
    for (uint32_t i = 0; i < 128; i++)
        put32(b + 4 * i, fat_entry(v, sector * 128 + i));
}

static void gen_root(const mmc_volume_t *v, uint8_t *b)
{
    memcpy(b, "BEEB    MMB", 11);
    b[11] = 0x20;
    put16(b + 14, 0x0000);
    put16(b + 16, 0x5821);
    put16(b + 18, 0x5821);
    put16(b + 20, (uint16_t)(FILE_CLUSTER >> 16));
    put16(b + 22, 0x0000);
    put16(b + 24, 0x5821);
    put16(b + 26, (uint16_t)FILE_CLUSTER);
    put32(b + 28, (uint32_t)v->file.size);
}

/* Fills buf for a metadata block and returns 1, returns 0 when the block is
 * file data (offset in *off) or free space (*off set to UINT64_MAX), and -1
 * when it is out of range. */
static int classify(const mmc_volume_t *v, uint32_t lba, uint8_t *buf,
                    uint64_t *off)
{
    uint32_t p;

    memset(buf, 0, 512);
    *off = UINT64_MAX;
    if (lba >= mmc_volume_blocks(v))
        return -1;
    if (lba < PART_START)
    {
        if (lba == 0)
            gen_mbr(v, buf);
        return 1;
    }
    p = lba - PART_START;
    if (p == 0 || p == BACKUP_BOOT)
        gen_boot(v, buf);
    else if (p == FSINFO || p == BACKUP_BOOT + 1)
        gen_fsinfo(v, buf);
    else if (p == 2 || p == BACKUP_BOOT + 2)
    {
        buf[510] = 0x55;
        buf[511] = 0xAA;
    }
    else if (p >= RESERVED && p < RESERVED + v->fat_sectors)
        gen_fat(v, p - RESERVED, buf);
    else if (p >= RESERVED + v->fat_sectors && p < v->data_start)
        gen_fat(v, p - RESERVED - v->fat_sectors, buf);
    else if (p == v->data_start)
        gen_root(v, buf);
    else if (p > v->data_start)
    {
        uint32_t n = p - v->data_start - 1;

        if (n < v->file_clusters)
            *off = (uint64_t)n * 512u;
        return 0;
    }
    return 1;
}

int mmc_volume_read_block(void *ctx, uint32_t lba, uint8_t *buf)
{
    const mmc_volume_t *v = ctx;
    uint64_t off;
    int kind = classify(v, lba, buf, &off);

    if (kind < 0)
        return -1;
    if (kind == 0 && off != UINT64_MAX)
    {
        size_t len = v->file.size - off < 512 ? (size_t)(v->file.size - off)
                                              : 512;

        int rc = v->file.read(v->file.ctx, off, buf, len);

        if (rc != 0)
            return rc == SDCARD_BUSY ? SDCARD_BUSY : -1;
    }
    return 0;
}

int mmc_volume_write_block(void *ctx, uint32_t lba, const uint8_t *buf)
{
    const mmc_volume_t *v = ctx;
    uint8_t ref[512];
    uint64_t off;
    int kind = classify(v, lba, ref, &off);

    if (kind < 0)
        return -1;
    if (kind == 1)
        return memcmp(ref, buf, 512) == 0 ? 0 : -1;
    if (off == UINT64_MAX || !v->file.write)
        return -1;
    {
        size_t len = v->file.size - off < 512 ? (size_t)(v->file.size - off)
                                              : 512;
        int rc;

        for (size_t i = len; i < 512; i++)
            if (buf[i] != 0)
                return -1;
        rc = v->file.write(v->file.ctx, off, buf, len);
        return rc == 0 || rc == SDCARD_BUSY ? rc : -1;
    }
}

void mmc_volume_device(mmc_volume_t *v, sdcard_dev_t *dev)
{
    memset(dev, 0, sizeof *dev);
    dev->ctx = v;
    dev->read_block = mmc_volume_read_block;
    dev->write_block = mmc_volume_write_block;
    dev->blocks = mmc_volume_blocks(v);
    dev->write_protect = v->file.write == NULL;
}
