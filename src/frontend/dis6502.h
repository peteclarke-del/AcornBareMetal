#ifndef DIS6502_H
#define DIS6502_H

#include <stddef.h>
#include <stdint.h>

/* 6502 disassembler for the debugger. Numbers are written the BBC way, with
 * an ampersand: "LDA &1234,X", "LDA #&12", "JMP (&1234)". */

typedef enum
{
    DIS_NMOS,  /* the documented 151 opcodes; the rest decode as "???" */
    DIS_65C12  /* the Master 128: 65C02 without the Rockwell bit opcodes */
} dis_cpu_t;

typedef enum
{
    DIS_FLOW_NONE,
    DIS_FLOW_BRANCH, /* conditional or BRA: target is the destination */
    DIS_FLOW_JUMP,   /* JMP abs; target is the destination */
    DIS_FLOW_CALL,   /* JSR; target is the destination */
    DIS_FLOW_RETURN, /* RTS, RTI */
    DIS_FLOW_INDIRECT, /* JMP (abs) and JMP (abs,X): destination not known */
    DIS_FLOW_BREAK   /* BRK */
} dis_flow_t;

typedef struct
{
    int length;      /* instruction bytes, 1 to 3 */
    dis_flow_t flow;
    int target;      /* destination address, or -1 */
} dis_info_t;

/* Instruction length of an opcode alone, for walking code without text. */
int dis6502_length(dis_cpu_t cpu, uint8_t opcode);

/* Decode the instruction at pc from bytes[0..2] (bytes past the instruction
 * are ignored). The text is written to out, truncated to cap. info may be
 * NULL. Returns the instruction length. */
int dis6502(dis_cpu_t cpu, uint16_t pc, const uint8_t *bytes, char *out,
            size_t cap, dis_info_t *info);

#endif
