#ifndef SDCARD_H
#define SDCARD_H

/* SDHC card in SPI mode, driven one clock edge at a time.
 *
 * The caller reports the SCLK and MOSI levels with sdcard_clock() whenever
 * either changes and gets the MISO level back. MOSI is sampled on the
 * rising edge and MISO changes on the falling edge (SPI mode 0). Commands
 * are found by their start bit and responses are a bit stream, so any mix of
 * 1-bit, 7-bit and 8-bit clock groups works. Chip select is always active.
 * Data tokens are found as whole bytes, counted from the end of the command
 * or the previous block; a command byte where a token is due abandons the
 * write.
 * CRCs are not checked; read data carries a valid CRC16.
 *
 * Supported: CMD0, 1 (rejected), 8, 9, 10, 12, 16, 17, 18, 24, 25, 55, 58
 * and ACMD41. Anything else answers R1 with the illegal-command bit.
 * Block addresses are block numbers. There is no clock or randomness: the
 * card leaves idle on the second ACMD41. */

#include <stddef.h>
#include <stdint.h>

#define SDCARD_BLOCK 512u
#define SDCARD_OUT_MAX 528u

/* Block store behind the card. Callbacks return 0 on success, SDCARD_BUSY
 * when the block is not ready yet and a later call will do, or -1.
 *
 * A read that is busy leaves MISO high where the data token would come, as
 * a card does while it fetches a block, and is tried again at every byte
 * boundary. A busy write is acknowledged at once and holds MISO low until
 * the store takes it. Calls repeat with the same block, so a store may use
 * them to ask for the block and answer SDCARD_BUSY until it has it. */
#define SDCARD_BUSY 1

typedef struct
{
    void *ctx;
    int (*read_block)(void *ctx, uint32_t lba, uint8_t *buf);
    int (*write_block)(void *ctx, uint32_t lba, const uint8_t *buf);
    uint32_t blocks;
    int write_protect;
} sdcard_dev_t;

typedef struct
{
    sdcard_dev_t dev;

    int sclk;
    int miso;

    int in_state;
    uint8_t tok;
    unsigned tok_bits;
    uint8_t shift;
    unsigned shift_bits;
    uint8_t cmd[6];
    unsigned cmd_bits;
    uint8_t wbuf[SDCARD_BLOCK + 2];
    unsigned wcount;

    int idle;
    int app;
    int acmd41_count;
    int read_multi;
    int write_multi;
    uint32_t next_lba;
    int pend;
    uint32_t pend_lba;
    unsigned gap; /* bit clocks since the queued bytes ran out */

    uint32_t io_count; /* blocks moved; kept over a reset */
    uint8_t io_write;  /* the last block moved was a write */

    uint8_t out[SDCARD_OUT_MAX];
    unsigned out_len;
    unsigned out_pos;
} sdcard_t;

/* Power-up state: idle, nothing queued, clock low. The device is kept. */
void sdcard_reset(sdcard_t *card);
void sdcard_init(sdcard_t *card, const sdcard_dev_t *dev);

/* Apply new SCLK and MOSI levels (0 or non-zero); returns MISO. */
int sdcard_clock(sdcard_t *card, int sclk, int mosi);
int sdcard_miso(const sdcard_t *card);

/* Drop any transfer in progress, as when the host resets: a block being
 * written is never committed. The card stays initialised. */
void sdcard_abort(sdcard_t *card);

#endif
