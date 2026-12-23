#include "mmc_volume.h"
#include "sdcard.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define MMB_SMALL (8192u + 3u * 204800u)
#define MMB_MAX 104660992u

static int failures;

#define CHECK(cond)                                                            \
    do                                                                         \
    {                                                                          \
        if (!(cond))                                                           \
        {                                                                      \
            printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);             \
            failures++;                                                        \
        }                                                                      \
    } while (0)

static uint8_t pattern(uint64_t o)
{
    return (uint8_t)(((o * 2654435761u) >> 13) ^ (o >> 9));
}

/* In-memory backing store. */
typedef struct
{
    uint8_t *data;
    uint64_t size;
    int fail;
} mem_t;

static int mem_read(void *ctx, uint64_t off, uint8_t *buf, size_t len)
{
    mem_t *m = ctx;

    if (off + len > m->size)
        return -1;
    memcpy(buf, m->data + off, len);
    return 0;
}

static int mem_write(void *ctx, uint64_t off, const uint8_t *buf, size_t len)
{
    mem_t *m = ctx;

    if (m->fail || off + len > m->size)
        return -1;
    memcpy(m->data + off, buf, len);
    return 0;
}

/* Generated backing store, so the largest MMB needs no allocation. */
static int gen_read(void *ctx, uint64_t off, uint8_t *buf, size_t len)
{
    (void)ctx;
    for (size_t i = 0; i < len; i++)
        buf[i] = pattern(off + i);
    return 0;
}

typedef struct
{
    mem_t mem;
    mmc_volume_t vol;
    sdcard_t card;
} rig_t;

static void rig_init(rig_t *r, uint64_t size)
{
    mmc_backing_t b;
    sdcard_dev_t dev;

    r->mem.data = malloc(size);
    r->mem.size = size;
    r->mem.fail = 0;
    for (uint64_t i = 0; i < size; i++)
        r->mem.data[i] = pattern(i);
    b.ctx = &r->mem;
    b.read = mem_read;
    b.write = mem_write;
    b.size = size;
    CHECK(mmc_volume_init(&r->vol, &b) == 0);
    mmc_volume_device(&r->vol, &dev);
    sdcard_init(&r->card, &dev);
}

/* One clock as MMFS produces it: SCLK low, then high with MOSI held. */
static int xfer_bit(sdcard_t *c, int mosi)
{
    sdcard_clock(c, 0, mosi);
    return sdcard_clock(c, 1, mosi);
}

static uint8_t xfer(sdcard_t *c, uint8_t out)
{
    uint8_t in = 0;

    for (int i = 7; i >= 0; i--)
        in = (uint8_t)((in << 1) | xfer_bit(c, (out >> i) & 1));
    return in;
}

static uint8_t rd(sdcard_t *c)
{
    return xfer(c, 0xFF);
}

static void send_cmd(sdcard_t *c, unsigned idx, uint32_t arg, uint8_t crc)
{
    xfer(c, (uint8_t)(0x40 | idx));
    xfer(c, (uint8_t)(arg >> 24));
    xfer(c, (uint8_t)(arg >> 16));
    xfer(c, (uint8_t)(arg >> 8));
    xfer(c, (uint8_t)arg);
    xfer(c, crc);
}

/* waitresp_up: poll one bit at a time for the start bit, then 7 more. */
static int wait_r1(sdcard_t *c)
{
    for (int i = 0; i < 255; i++)
    {
        if (!xfer_bit(c, 1))
        {
            uint8_t v = 0;

            for (int b = 0; b < 7; b++)
                v = (uint8_t)((v << 1) | xfer_bit(c, 1));
            return v;
        }
    }
    return -1;
}

static int cmd(sdcard_t *c, unsigned idx, uint32_t arg)
{
    send_cmd(c, idx, arg, 0xFF);
    return wait_r1(c);
}

static int acmd41(sdcard_t *c)
{
    cmd(c, 55, 0);
    return cmd(c, 41, 0x40000000);
}

static void init_card(sdcard_t *c)
{
    for (int i = 0; i < 10; i++)
        xfer(c, 0xFF);
    CHECK(cmd(c, 0, 0) == 0x01);
    CHECK(cmd(c, 8, 0x1AA) == 0x01);
    CHECK(rd(c) == 0x00 && rd(c) == 0x00 && rd(c) == 0x01 && rd(c) == 0xAA);
    CHECK(acmd41(c) == 0x01);
    CHECK(acmd41(c) == 0x00);
    CHECK(cmd(c, 58, 0) == 0x00);
    CHECK(rd(c) == 0xC0);
    rd(c);
    rd(c);
    rd(c);
    CHECK(cmd(c, 16, 512) == 0x00);
}

static int wait_token(sdcard_t *c)
{
    for (int i = 0; i < 100; i++)
        if (rd(c) == 0xFE)
            return 0;
    return -1;
}

static uint16_t crc16(const uint8_t *p, size_t n)
{
    uint16_t crc = 0;

    while (n--)
    {
        crc ^= (uint16_t)(*p++ << 8);
        for (int i = 0; i < 8; i++)
            crc = (uint16_t)((crc & 0x8000) ? (crc << 1) ^ 0x1021 : crc << 1);
    }
    return crc;
}

static int read_data(sdcard_t *c, uint8_t *buf, size_t len)
{
    uint8_t crc[2];

    if (wait_token(c) != 0)
        return -1;
    for (size_t i = 0; i < len; i++)
        buf[i] = rd(c);
    crc[0] = rd(c);
    crc[1] = rd(c);
    return ((crc[0] << 8) | crc[1]) == crc16(buf, len) ? 0 : -2;
}

static int read_block(sdcard_t *c, uint32_t lba, uint8_t *buf)
{
    if (cmd(c, 17, lba) != 0)
        return -3;
    return read_data(c, buf, 512);
}

/* Returns the data response byte masked to 5 bits, or -1. */
static int write_block(sdcard_t *c, uint32_t lba, const uint8_t *buf)
{
    int resp;

    if (cmd(c, 24, lba) != 0)
        return -2;
    xfer(c, 0xFE);
    for (int i = 0; i < 512; i++)
        xfer(c, buf[i]);
    xfer(c, 0xFF);
    xfer(c, 0xFF);
    resp = rd(c) & 0x1F;
    for (int i = 0; i < 100; i++)
        if (rd(c) == 0xFF)
            return resp;
    return -1;
}

static uint32_t file_lba(const mmc_volume_t *v, uint32_t block)
{
    return 2048u + v->data_start + 1u + block;
}

static void test_init_and_reads(void)
{
    rig_t r;
    uint8_t blk[512];
    uint8_t ref[512];

    rig_init(&r, MMB_SMALL);
    sdcard_t *c = &r.card;

    /* Not yet initialised. */
    for (int i = 0; i < 10; i++)
        xfer(c, 0xFF);
    CHECK(cmd(c, 0, 0) == 0x01);
    CHECK(cmd(c, 17, 0) == 0x05);
    CHECK(cmd(c, 1, 0) == 0x05);
    init_card(c);

    CHECK(cmd(c, 2, 0) == 0x04);
    CHECK(cmd(c, 9, 0) == 0x00);
    CHECK(read_data(c, blk, 16) == 0 && blk[0] == 0x40);
    CHECK(cmd(c, 10, 0) == 0x00);
    CHECK(read_data(c, blk, 16) == 0);
    CHECK(cmd(c, 16, 256) == 0x40);
    CHECK(cmd(c, 17, mmc_volume_blocks(&r.vol)) == 0x40);

    CHECK(read_block(c, 0, blk) == 0);
    CHECK(blk[510] == 0x55 && blk[511] == 0xAA && blk[450] == 0x0C);

    CHECK(read_block(c, file_lba(&r.vol, 0), blk) == 0);
    CHECK(memcmp(blk, r.mem.data, 512) == 0);
    CHECK(read_block(c, file_lba(&r.vol, 17), blk) == 0);
    CHECK(memcmp(blk, r.mem.data + 17 * 512, 512) == 0);

    /* Block bytes through direct volume access agree with the card. */
    CHECK(mmc_volume_read_block(&r.vol, 2048, ref) == 0);
    CHECK(read_block(c, 2048, blk) == 0);
    CHECK(memcmp(blk, ref, 512) == 0 && memcmp(blk, "\xEB\x58\x90", 3) == 0);

    /* Free space reads as zeros. */
    CHECK(read_block(c, file_lba(&r.vol, r.vol.file_clusters), blk) == 0);
    for (int i = 0; i < 512; i++)
        CHECK(blk[i] == 0);

    free(r.mem.data);
}

/* The same stream clocked in groups of 1, 7, 8, 3 and 13 bits. */
static void test_clock_groups(void)
{
    static const int groups[] = {1, 7, 8, 3, 13, 5, 1, 1, 8};
    rig_t r;
    uint8_t ref[518];
    uint8_t got[518 + 4];
    int nbits;

    rig_init(&r, MMB_SMALL);
    init_card(&r.card);
    send_cmd(&r.card, 17, file_lba(&r.vol, 5), 0xFF);
    for (int i = 0; i < 518; i++)
        ref[i] = rd(&r.card);

    free(r.mem.data);
    rig_init(&r, MMB_SMALL);
    init_card(&r.card);
    send_cmd(&r.card, 17, file_lba(&r.vol, 5), 0xFF);
    memset(got, 0, sizeof got);
    nbits = 0;
    for (int g = 0; nbits < 518 * 8; g++)
    {
        int n = groups[g % 9];

        for (int i = 0; i < n && nbits < 518 * 8; i++, nbits++)
            got[nbits >> 3] =
                (uint8_t)(got[nbits >> 3] |
                          (xfer_bit(&r.card, 1) << (7 - (nbits & 7))));
    }
    CHECK(memcmp(ref, got, 518) == 0);
    CHECK(ref[0] == 0xFF && ref[1] == 0x00 && ref[2] == 0xFF && ref[3] == 0xFE);
    free(r.mem.data);
}

static void test_writes(void)
{
    rig_t r;
    uint8_t blk[512];
    uint8_t back[512];
    uint32_t lba;

    rig_init(&r, MMB_SMALL);
    sdcard_t *c = &r.card;
    init_card(c);
    lba = file_lba(&r.vol, 9);

    for (int i = 0; i < 512; i++)
        blk[i] = (uint8_t)(i * 3 + 1);
    CHECK(write_block(c, lba, blk) == 0x05);
    CHECK(memcmp(r.mem.data + 9 * 512, blk, 512) == 0);
    CHECK(read_block(c, lba, back) == 0 && memcmp(back, blk, 512) == 0);

    /* Neighbours untouched. */
    for (int i = 0; i < 512; i++)
        CHECK(r.mem.data[8 * 512 + i] == pattern(8 * 512 + i));

    /* Backend failure. */
    r.mem.fail = 1;
    CHECK(write_block(c, lba, back) == 0x0D);
    r.mem.fail = 0;

    /* Write protect. */
    r.card.dev.write_protect = 1;
    memset(blk, 0xA5, sizeof blk);
    CHECK(write_block(c, lba, blk) == 0x0D);
    CHECK(memcmp(r.mem.data + 9 * 512, blk, 512) != 0);
    r.card.dev.write_protect = 0;

    /* Metadata: unchanged accepted, changed rejected, free space rejected. */
    CHECK(mmc_volume_read_block(&r.vol, 0, back) == 0);
    CHECK(write_block(c, 0, back) == 0x05);
    back[100] ^= 1;
    CHECK(write_block(c, 0, back) == 0x0D);
    CHECK(mmc_volume_read_block(&r.vol, 2048 + 32, back) == 0);
    back[8] ^= 0xFF;
    CHECK(write_block(c, 2048 + 32, back) == 0x0D);
    CHECK(write_block(c, file_lba(&r.vol, r.vol.file_clusters), blk) == 0x0D);
    CHECK(cmd(c, 24, mmc_volume_blocks(&r.vol)) == 0x40);

    free(r.mem.data);
}

static void test_multi(void)
{
    rig_t r;
    uint8_t blk[512];
    uint32_t lba;

    rig_init(&r, MMB_SMALL);
    sdcard_t *c = &r.card;
    init_card(c);
    lba = file_lba(&r.vol, 20);

    CHECK(cmd(c, 18, lba) == 0);
    for (int n = 0; n < 3; n++)
    {
        CHECK(read_data(c, blk, 512) == 0);
        CHECK(memcmp(blk, r.mem.data + (20 + n) * 512, 512) == 0);
    }
    CHECK(cmd(c, 12, 0) == 0);
    for (int i = 0; i < 20; i++)
        rd(c);
    CHECK(read_block(c, lba, blk) == 0);

    CHECK(cmd(c, 25, lba) == 0);
    for (int n = 0; n < 2; n++)
    {
        int resp;

        xfer(c, 0xFC);
        for (int i = 0; i < 512; i++)
            xfer(c, (uint8_t)(n + 0x40));
        xfer(c, 0xFF);
        xfer(c, 0xFF);
        resp = rd(c) & 0x1F;
        CHECK(resp == 0x05);
        while (rd(c) != 0xFF)
            ;
    }
    xfer(c, 0xFD);
    for (int i = 0; i < 10; i++)
        rd(c);
    CHECK(r.mem.data[20 * 512] == 0x40 && r.mem.data[21 * 512 + 511] == 0x41);
    CHECK(r.mem.data[22 * 512] == pattern(22 * 512));
    CHECK(cmd(c, 17, lba) == 0);

    free(r.mem.data);
}

static void test_geometry(void)
{
    mmc_volume_t v;
    mmc_backing_t b = {0};
    uint64_t sizes[] = {8192u + 204800u, MMB_SMALL, MMB_MAX};

    b.read = gen_read;
    for (unsigned i = 0; i < 3; i++)
    {
        b.size = sizes[i];
        CHECK(mmc_volume_init(&v, &b) == 0);
        CHECK(v.total - v.data_start >= 65525u);
        CHECK(v.file_clusters == (sizes[i] + 511) / 512);
        CHECK(v.file_clusters + 1 <= v.clusters);
    }
    b.size = 0;
    CHECK(mmc_volume_init(&v, &b) != 0);
}

static int dump(const char *dir, const char *name, uint64_t size, mem_t *mem)
{
    char path[512];
    mmc_volume_t v;
    mmc_backing_t b;
    uint8_t blk[512];
    FILE *f;

    b.ctx = mem;
    b.read = mem ? mem_read : gen_read;
    b.write = NULL;
    b.size = size;
    if (mmc_volume_init(&v, &b) != 0)
        return -1;

    snprintf(path, sizeof path, "%s/%s.img", dir, name);
    f = fopen(path, "wb");
    if (!f)
        return -1;
    for (uint32_t i = 0; i < mmc_volume_blocks(&v); i++)
    {
        if (mmc_volume_read_block(&v, i, blk) != 0 ||
            fwrite(blk, 512, 1, f) != 1)
        {
            fclose(f);
            return -1;
        }
    }
    fclose(f);

    snprintf(path, sizeof path, "%s/%s.mmb", dir, name);
    f = fopen(path, "wb");
    if (!f)
        return -1;
    for (uint64_t o = 0; o < size; o += 512)
    {
        size_t n = size - o < 512 ? (size_t)(size - o) : 512;

        b.read(b.ctx, o, blk, n);
        fwrite(blk, n, 1, f);
    }
    fclose(f);
    return 0;
}


/* Block store that answers busy a set number of times before each block. */
typedef struct
{
    uint8_t data[512];
    int delay;
    int left;
    int reads;
    int writes;
} slow_t;

static int slow_read(void *ctx, uint32_t lba, uint8_t *buf)
{
    slow_t *s = ctx;

    (void)lba;
    if (s->left > 0)
    {
        s->left--;
        return SDCARD_BUSY;
    }
    s->left = s->delay;
    s->reads++;
    memcpy(buf, s->data, 512);
    return 0;
}

static int slow_write(void *ctx, uint32_t lba, const uint8_t *buf)
{
    slow_t *s = ctx;

    (void)lba;
    if (s->left > 0)
    {
        s->left--;
        return SDCARD_BUSY;
    }
    s->left = s->delay;
    s->writes++;
    memcpy(s->data, buf, 512);
    return 0;
}

static void slow_init(sdcard_t *c, slow_t *s, int delay)
{
    sdcard_dev_t dev;

    memset(s, 0, sizeof *s);
    for (int i = 0; i < 512; i++)
        s->data[i] = pattern((uint64_t)i + 77u);
    s->delay = delay;
    s->left = delay;
    memset(&dev, 0, sizeof dev);
    dev.ctx = s;
    dev.read_block = slow_read;
    dev.write_block = slow_write;
    dev.blocks = 64;
    sdcard_init(c, &dev);
    init_card(c);
}

static void test_not_ready(void)
{
    sdcard_t c;
    slow_t s;
    uint8_t buf[512];
    int ffs = 0;
    int resp;
    int busy = 0;

    /* The card sends 0xFF until the block is ready, then the token. */
    slow_init(&c, &s, 40);
    CHECK(cmd(&c, 17, 3) == 0x00);
    for (;;)
    {
        uint8_t b = rd(&c);

        if (b == 0xFE)
            break;
        CHECK(b == 0xFF);
        if (++ffs > 100)
            break;
    }
    CHECK(ffs >= 40 && ffs <= 100);
    for (int i = 0; i < 512; i++)
        buf[i] = rd(&c);
    rd(&c);
    rd(&c);
    CHECK(memcmp(buf, s.data, 512) == 0);
    CHECK(s.reads == 1);

    /* The same through the byte-at-a-time token wait of read_block. */
    slow_init(&c, &s, 7);
    CHECK(read_block(&c, 1, buf) == 0);
    CHECK(memcmp(buf, s.data, 512) == 0);

    /* Multi-block reads wait for each block. */
    slow_init(&c, &s, 5);
    CHECK(cmd(&c, 18, 0) == 0x00);
    for (int n = 0; n < 3; n++)
    {
        CHECK(wait_token(&c) == 0);
        for (int i = 0; i < 514; i++)
            rd(&c);
    }
    CHECK(cmd(&c, 12, 0) == 0x00);
    CHECK(s.reads >= 3);

    /* A write is accepted at once; the line stays low until it is taken. */
    slow_init(&c, &s, 30);
    memset(buf, 0x5A, sizeof buf);
    CHECK(cmd(&c, 24, 5) == 0x00);
    xfer(&c, 0xFE);
    for (int i = 0; i < 512; i++)
        xfer(&c, buf[i]);
    xfer(&c, 0xFF);
    xfer(&c, 0xFF);
    resp = rd(&c) & 0x1F;
    CHECK(resp == 0x05);
    while (rd(&c) == 0x00 && busy < 200)
        busy++;
    CHECK(busy >= 30 && busy < 200);
    CHECK(s.writes == 1);
    CHECK(memcmp(s.data, buf, 512) == 0);
}

/* A write the host gives up on never reaches the store. */
static void test_abandoned_write(void)
{
    sdcard_t c;
    slow_t s;
    uint8_t before[512];

    /* Re-initialising after a token that was never sent: the 0xFF 0x7F
     * pair holds 0xFE at a bit offset, but not as a byte. */
    slow_init(&c, &s, 0);
    memcpy(before, s.data, 512);
    CHECK(cmd(&c, 24, 2) == 0x00);
    xfer(&c, 0xFF);
    xfer(&c, 0x7F);
    for (int i = 0; i < 700; i++)
        xfer(&c, 0xFF);
    CHECK(s.writes == 0);
    CHECK(memcmp(s.data, before, 512) == 0);

    /* The card still answers commands. */
    CHECK(cmd(&c, 17, 0) == 0x00);
    CHECK(wait_token(&c) == 0);

    /* A host reset in the middle of a block drops it. */
    slow_init(&c, &s, 0);
    memcpy(before, s.data, 512);
    CHECK(cmd(&c, 24, 2) == 0x00);
    xfer(&c, 0xFE);
    for (int i = 0; i < 100; i++)
        xfer(&c, 0x11);
    sdcard_abort(&c);
    for (int i = 0; i < 700; i++)
        xfer(&c, 0xFF);
    CHECK(s.writes == 0);
    CHECK(memcmp(s.data, before, 512) == 0);
    CHECK(cmd(&c, 17, 0) == 0x00);
    CHECK(wait_token(&c) == 0);

    /* Bit-granular matching: a token four bits late is not a token. */
    slow_init(&c, &s, 0);
    CHECK(cmd(&c, 24, 2) == 0x00);
    for (int i = 0; i < 4; i++)
        xfer_bit(&c, 1);
    xfer(&c, 0xFE);
    for (int i = 0; i < 700; i++)
        xfer(&c, 0xFF);
    CHECK(s.writes == 0);
}

int main(int argc, char **argv)
{
    test_init_and_reads();
    test_clock_groups();
    test_writes();
    test_multi();
    test_geometry();
    test_not_ready();
    test_abandoned_write();

    if (argc > 1)
    {
        rig_t r;

        rig_init(&r, MMB_SMALL);
        CHECK(dump(argv[1], "small", MMB_SMALL, &r.mem) == 0);
        free(r.mem.data);
        CHECK(dump(argv[1], "max", MMB_MAX, NULL) == 0);
    }

    if (failures)
    {
        printf("sdcard: %d failure(s)\n", failures);
        return 1;
    }
    printf("sdcard: all tests passed\n");
    return 0;
}
