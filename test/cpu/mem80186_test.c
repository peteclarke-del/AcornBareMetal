#include "cpu80186_host.h"
#include "iop80186.h"
#include "mem80186.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* The 80186 second processor's memory map, port space and DMA channel. */

static int failures;

#define CHECK(cond)                                                     \
    do                                                                  \
    {                                                                   \
        if (!(cond))                                                    \
        {                                                               \
            printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);      \
            failures++;                                                 \
        }                                                               \
    } while (0)

int cpu80186_left;

static unsigned tube_reg_written = 99;
static uint8_t tube_value_written;
static uint8_t tube_in[8];

unsigned int copro_80186_tube_read(uint16_t reg)
{
    return tube_in[reg & 7];
}

void copro_80186_tube_write(uint16_t reg, uint8_t data)
{
    tube_reg_written = reg;
    tube_value_written = data;
}

static uint8_t *ram;

static void fresh(unsigned kb)
{
    Cleari80186Ram(ram, kb);
}

static void test_sizes(void)
{
    /* The default is 896 KB; ROM space above it is read only. */
    fresh(0);
    write86(0xDFFFF, 0x11);
    write86(0xE0000, 0x22);
    CHECK(read86(0xDFFFF) == 0x11);
    CHECK(ram[0xE0000] == 0);

    /* Sizes round down to 64 KB, with a floor of 64 KB. */
    fresh(100);
    write86(0xFFFF, 1);
    write86(0x10000, 2);
    CHECK(ram[0xFFFF] == 1 && ram[0x10000] == 0);
    fresh(10);
    write86(0xFFFF, 3);
    CHECK(ram[0xFFFF] == 3);
    write86(0x10000, 4);
    CHECK(ram[0x10000] == 0);

    /* The top is 1 MB. */
    fresh(4096);
    write86(0xFFFFF, 5);
    CHECK(ram[0xFFFFF] == 5);

    /* Addresses wrap at 1 MB. */
    fresh(0);
    write86(0x100005, 6);
    CHECK(ram[5] == 6 && read86(0x100005) == 6);
}

/* With less than 768 KB the upper RAM shows twice: 80000 to BFFFF is the
 * same as 40000 to 7FFFF for 512 KB, and the alias starts at the end of RAM
 * for 576 to 704 KB. */
static void test_upper_alias(void)
{
    fresh(512);
    write86(0x80000, 0xA1);
    write86(0xBFFFF, 0xA2);
    CHECK(ram[0x40000] == 0xA1);
    CHECK(ram[0x7FFFF] == 0xA2);
    CHECK(read86(0x80000) == 0xA1 && read86(0xBFFFF) == 0xA2);
    /* The lower RAM below 80000 is unchanged. */
    write86(0x7FFFF, 0xA3);
    CHECK(read86(0xBFFFF) == 0xA3);

    fresh(640);
    write86(0x60000, 0xB1);
    CHECK(read86(0xA0000) == 0xB1);
    write86(0xA0001, 0xB2);
    CHECK(ram[0x60001] == 0xB2);
    /* 90000 is still plain RAM below the 640 KB limit. */
    write86(0x90000, 0xB3);
    CHECK(ram[0x90000] == 0xB3);

    fresh(576);
    write86(0x90000, 0xC1);
    CHECK(ram[0x50000] == 0xC1);

    /* From 768 KB there is no alias. */
    fresh(768);
    write86(0xB0000, 0xD1);
    CHECK(ram[0xB0000] == 0xD1 && ram[0x70000] == 0);
}

static void test_words(void)
{
    fresh(0);
    writew86(0x1000, 0x1234);
    CHECK(ram[0x1000] == 0x34 && ram[0x1001] == 0x12);
    CHECK(readw86(0x1000) == 0x1234);
    /* A word may straddle the 1 MB wrap. */
    fresh(1024);
    writew86(0xFFFFF, 0xBEEF);
    CHECK(read86(0xFFFFF) == 0xEF && ram[0] == 0xBE);
    CHECK(readw86(0xFFFFF) == 0xBEEF);
}

static void test_rom(void)
{
    uint8_t rom[ROM_SIZE];

    for (size_t i = 0; i < sizeof rom; i++)
    {
        rom[i] = (uint8_t)(i ^ (i >> 8));
    }
    fresh(0);
    RomCopy(rom);
    /* The 16 KB image repeats through the top 64 KB. */
    for (uint32_t base = 0xF0000; base < 0x100000; base += ROM_SIZE)
    {
        CHECK(memcmp(ram + base, rom, ROM_SIZE) == 0);
    }
    CHECK(read86(0xFFFF0) == rom[0xFFF0 & (ROM_SIZE - 1)]);
    /* Writes do not reach it. */
    write86(0xFFFF0, (uint8_t)~rom[0x3FF0]);
    CHECK(read86(0xFFFF0) == rom[0x3FF0]);
}

static void test_ports(void)
{
    memset(tube_in, 0, sizeof tube_in);
    tube_in[3] = 0x5A;

    /* Tube registers sit at 80 to 8E, even addresses. */
    portout(0x84, 0x77);
    CHECK(tube_reg_written == 2 && tube_value_written == 0x77);
    portout(0x8E, 0x78);
    CHECK(tube_reg_written == 7);
    CHECK(portin(0x86) == 0x5A);
    CHECK(portin(0x81) == 0xFF); /* odd addresses are not the Tube */
    CHECK(portin(0x1234) == 0xFF);
    tube_reg_written = 99;
    portout(0x1234, 1);
    portout(0x90, 1);
    CHECK(tube_reg_written == 99);

    /* Word ports are two byte ports, low byte first. */
    tube_in[0] = 0x11;
    tube_in[1] = 0x22;
    CHECK(portin16(0x80) == (0xFF00 | 0x11)); /* 81 is not a register */
    portout16(0x82, 0x9988);
    CHECK(tube_reg_written == 1 && tube_value_written == 0x88);
}

/* A DMA transfer moves one byte per call between memory and a port, when
 * bit 1 of the enable register is set. */
static void test_dma(void)
{
    fresh(0);
    memset(tube_in, 0, sizeof tube_in);

    /* Port to memory: source below 100 is a port address. The source
     * segment bits 16 to 19 come from the low nibble of the segment byte. */
    portout(0xFFC0, 0x86); /* source 0086: tube register 3 */
    portout(0xFFC1, 0x00);
    portout(0xFFC2, 0x00);
    portout(0xFFC3, 0x00);
    portout(0xFFC4, 0x00); /* destination 2:0000 */
    portout(0xFFC5, 0x00);
    portout(0xFFC6, 0x02);
    portout(0xFFC7, 0x00);
    tube_in[3] = 0x42;
    x86_dma();
    CHECK(ram[0x20000] == 0); /* not enabled yet */
    portout(0xFFCA, 0x02);
    x86_dma();
    CHECK(ram[0x20000] == 0x42);
    tube_in[3] = 0x43;
    x86_dma();
    CHECK(ram[0x20001] == 0x43); /* the destination advances */

    /* Memory to port: the destination is the port, the source advances. */
    ram[0x11234] = 0x99;
    ram[0x11235] = 0x98;
    portout(0xFFC0, 0x34);
    portout(0xFFC1, 0x12);
    portout(0xFFC2, 0x01);
    portout(0xFFC3, 0x00);
    portout(0xFFC4, 0x84); /* tube register 2 */
    portout(0xFFC5, 0x00);
    x86_dma();
    CHECK(tube_reg_written == 2 && tube_value_written == 0x99);
    x86_dma();
    CHECK(tube_value_written == 0x98);

    /* The enable bit stops it again; other registers are unaffected. */
    portout(0xFFCA, 0x00);
    tube_value_written = 0;
    x86_dma();
    CHECK(tube_value_written == 0);
    portout(0xFFCB, 0x01);
    portout(0xFF28, 0x12);
}

int main(void)
{
    ram = malloc(ONE_MEG);
    test_sizes();
    test_upper_alias();
    test_words();
    test_rom();
    test_ports();
    test_dma();
    free(ram);
    if (failures != 0)
    {
        printf("%d failures\n", failures);
        return 1;
    }
    printf("mem80186 tests passed\n");
    return 0;
}
