#include "dis6502.h"

#include <stdio.h>
#include <string.h>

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

static int dis(dis_cpu_t cpu, uint16_t pc, uint8_t a, uint8_t b, uint8_t c,
               char *text, dis_info_t *info)
{
    uint8_t bytes[3] = {a, b, c};

    return dis6502(cpu, pc, bytes, text, 32, info);
}

static void expect(dis_cpu_t cpu, uint8_t a, uint8_t b, uint8_t c,
                   const char *want, int length)
{
    char text[32];
    dis_info_t info;

    CHECK(dis(cpu, 0x2000, a, b, c, text, &info) == length);
    CHECK(info.length == length);
    if (strcmp(text, want) != 0)
    {
        printf("FAIL opcode %02X: \"%s\" want \"%s\"\n", a, text, want);
        failures++;
    }
}

static void test_modes(void)
{
    expect(DIS_NMOS, 0x00, 0, 0, "BRK", 1);
    expect(DIS_NMOS, 0x01, 0x12, 0, "ORA (&12,X)", 2);
    expect(DIS_NMOS, 0x0A, 0, 0, "ASL A", 1);
    expect(DIS_NMOS, 0x11, 0x12, 0, "ORA (&12),Y", 2);
    expect(DIS_NMOS, 0x15, 0x12, 0, "ORA &12,X", 2);
    expect(DIS_NMOS, 0x19, 0x34, 0x12, "ORA &1234,Y", 3);
    expect(DIS_NMOS, 0x1D, 0x34, 0x12, "ORA &1234,X", 3);
    expect(DIS_NMOS, 0x20, 0x34, 0x12, "JSR &1234", 3);
    expect(DIS_NMOS, 0x24, 0x70, 0, "BIT &70", 2);
    expect(DIS_NMOS, 0x4C, 0xCD, 0xAB, "JMP &ABCD", 3);
    expect(DIS_NMOS, 0x6C, 0xFC, 0xFF, "JMP (&FFFC)", 3);
    expect(DIS_NMOS, 0x96, 0x10, 0, "STX &10,Y", 2);
    expect(DIS_NMOS, 0xA0, 0xFF, 0, "LDY #&FF", 2);
    expect(DIS_NMOS, 0xA2, 0x01, 0, "LDX #&01", 2);
    expect(DIS_NMOS, 0xA9, 0x80, 0, "LDA #&80", 2);
    expect(DIS_NMOS, 0xB6, 0x10, 0, "LDX &10,Y", 2);
    expect(DIS_NMOS, 0xBE, 0x00, 0x30, "LDX &3000,Y", 3);
    expect(DIS_NMOS, 0x91, 0x70, 0, "STA (&70),Y", 2);
    expect(DIS_NMOS, 0xEA, 0, 0, "NOP", 1);
    expect(DIS_NMOS, 0xFE, 0xFF, 0x7F, "INC &7FFF,X", 3);
    expect(DIS_NMOS, 0x6E, 0x00, 0x02, "ROR &0200", 3);
}

static void test_nmos_coverage(void)
{
    int defined = 0;

    for (int op = 0; op < 256; op++)
    {
        char text[32];
        dis_info_t info;
        int len = dis(DIS_NMOS, 0, (uint8_t)op, 0, 0, text, &info);

        CHECK(len >= 1 && len <= 3);
        CHECK(len == dis6502_length(DIS_NMOS, (uint8_t)op));
        CHECK(text[0] != '\0');
        if (strcmp(text, "???") != 0)
        {
            defined++;
        }
        else
        {
            CHECK(len == 1);
        }
    }
    CHECK(defined == 151);
    expect(DIS_NMOS, 0x02, 0, 0, "???", 1);
    expect(DIS_NMOS, 0x1A, 0, 0, "???", 1);
    expect(DIS_NMOS, 0x80, 0, 0, "???", 1);
}

static void test_65c12(void)
{
    int added = 0;

    for (int op = 0; op < 256; op++)
    {
        char text[32];
        char nmos[32];

        dis(DIS_65C12, 0, (uint8_t)op, 0, 0, text, NULL);
        dis(DIS_NMOS, 0, (uint8_t)op, 0, 0, nmos, NULL);
        CHECK(strcmp(text, "???") != 0);
        if (strcmp(nmos, "???") == 0)
        {
            added += strncmp(text, "NOP", 3) != 0;
        }
        else
        {
            CHECK(strcmp(text, nmos) == 0);
        }
    }
    CHECK(added == 27);
    expect(DIS_65C12, 0x80, 0x10, 0, "BRA &2012", 2);
    expect(DIS_65C12, 0xDA, 0, 0, "PHX", 1);
    expect(DIS_65C12, 0x7A, 0, 0, "PLY", 1);
    expect(DIS_65C12, 0x64, 0x20, 0, "STZ &20", 2);
    expect(DIS_65C12, 0x9C, 0x00, 0x30, "STZ &3000", 3);
    expect(DIS_65C12, 0x9E, 0x00, 0x30, "STZ &3000,X", 3);
    expect(DIS_65C12, 0x04, 0x20, 0, "TSB &20", 2);
    expect(DIS_65C12, 0x1C, 0x00, 0x30, "TRB &3000", 3);
    expect(DIS_65C12, 0x1A, 0, 0, "INC A", 1);
    expect(DIS_65C12, 0x3A, 0, 0, "DEC A", 1);
    expect(DIS_65C12, 0x89, 0x01, 0, "BIT #&01", 2);
    expect(DIS_65C12, 0x3C, 0x00, 0x30, "BIT &3000,X", 3);
    expect(DIS_65C12, 0xB2, 0x70, 0, "LDA (&70)", 2);
    expect(DIS_65C12, 0x92, 0x70, 0, "STA (&70)", 2);
    expect(DIS_65C12, 0x7C, 0x00, 0x30, "JMP (&3000,X)", 3);
    /* Unused opcodes are NOPs of the right length. */
    expect(DIS_65C12, 0x03, 0, 0, "NOP", 1);
    expect(DIS_65C12, 0x07, 0, 0, "NOP", 1);
    expect(DIS_65C12, 0x02, 0x55, 0, "NOP #&55", 2);
    expect(DIS_65C12, 0x5C, 0x34, 0x12, "NOP &1234", 3);
}

static void test_flow(void)
{
    char text[32];
    dis_info_t info;

    dis(DIS_NMOS, 0x2000, 0xD0, 0xFE, 0, text, &info);
    CHECK(strcmp(text, "BNE &2000") == 0);
    CHECK(info.flow == DIS_FLOW_BRANCH && info.target == 0x2000);
    dis(DIS_NMOS, 0x2000, 0xF0, 0x7F, 0, text, &info);
    CHECK(info.target == 0x2081);
    dis(DIS_NMOS, 0x2000, 0x90, 0x80, 0, text, &info);
    CHECK(info.target == 0x1F82);
    dis(DIS_NMOS, 0x0000, 0xD0, 0xFC, 0, text, &info);
    CHECK(info.target == 0xFFFE);
    dis(DIS_NMOS, 0xFFFE, 0xD0, 0x10, 0, text, &info);
    CHECK(info.target == 0x0010);
    dis(DIS_NMOS, 0x2000, 0x20, 0x00, 0xFF, text, &info);
    CHECK(info.flow == DIS_FLOW_CALL && info.target == 0xFF00);
    dis(DIS_NMOS, 0x2000, 0x4C, 0x00, 0xC0, text, &info);
    CHECK(info.flow == DIS_FLOW_JUMP && info.target == 0xC000);
    dis(DIS_NMOS, 0x2000, 0x6C, 0x00, 0xC0, text, &info);
    CHECK(info.flow == DIS_FLOW_INDIRECT && info.target == -1);
    dis(DIS_NMOS, 0x2000, 0x60, 0, 0, text, &info);
    CHECK(info.flow == DIS_FLOW_RETURN);
    dis(DIS_NMOS, 0x2000, 0x40, 0, 0, text, &info);
    CHECK(info.flow == DIS_FLOW_RETURN);
    dis(DIS_NMOS, 0x2000, 0x00, 0, 0, text, &info);
    CHECK(info.flow == DIS_FLOW_BREAK);
    dis(DIS_NMOS, 0x2000, 0xEA, 0, 0, text, &info);
    CHECK(info.flow == DIS_FLOW_NONE && info.target == -1);
    /* Truncation keeps the buffer terminated; NULL info is allowed. */
    {
        uint8_t b[3] = {0x1D, 0x34, 0x12};
        char small[6];

        dis6502(DIS_NMOS, 0, b, small, sizeof small, NULL);
        CHECK(strlen(small) == 5);
    }
}

int main(void)
{
    test_modes();
    test_nmos_coverage();
    test_65c12();
    test_flow();
    if (failures != 0)
    {
        printf("%d failure(s)\n", failures);
        return 1;
    }
    printf("dis6502: all tests passed\n");
    return 0;
}
