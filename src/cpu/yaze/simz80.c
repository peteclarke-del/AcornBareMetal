/* Z80 instruction set simulator, as taken from PiTubeDirect (hoglet67). The
   debugger hooks are removed and the run loop is bounded by yaze_host.h.
   Original header follows. */

/* Z80 instruction set simulator.
   Copyright (C) 1995  Frank D. Cringle.

This file is part of yaze - yet another Z80 emulator.

Yaze is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License as published by the Free
Software Foundation; either version 2 of the License, or (at your
option) any later version.

This program is distributed in the hope that it will be useful, but
WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
General Public License for more details.

You should have received a copy of the GNU General Public License
along with this program; if not, write to the Free Software
Foundation, Inc., 59 Temple Place - Suite 330, Boston, MA 02111-1307, USA. */

// 08-Feb-2017 JGH: Same bugfixes as BeebEm
//   IN/OUT instructions use full 16-bit address, some were using wrong register
//   Block instructions loop 65536/256 times for BC=0/B=0
//   Block I/O decrements B between iterations
//   Block I/O was doing B=C-1 instead of B=B-1
//   Block instructions set flags closer to real hardware
//   Added repeated EDxx instructions
// Bugs:
//   BIT doesn't set flags as per real hardware


/* This file was generated from simz80.pl
   with the following choice of options */
   /*
static char *perl_params =
    "combine=0,"
    "optab=0,"
    "cb_inline=1,"
    "dfd_inline=1,"
    "ed_inline=1";
*/
#include "mem_mmu.h"
#include "simz80.h"
#include "yaze_host.h"

/* Z80 registers */
static WORD af[2];         /* accumulator and flags (2 banks) */
static unsigned int af_sel;         /* bank select for af */

/* two sets of 16-bit registers */

static struct ddregs {
   WORD bc;
   WORD de;
   WORD hl;
} regs[2];

//struct ddregs regs[2];      /* bc,de,hl */
static unsigned int regs_sel;         /* bank select for ddregs */

static WORD ir;         /* other Z80 registers */
static WORD ix;
static WORD iy;
static WORD sp;
static WORD pc;
static WORD IFF;
static WORD wz;         /* MEMPTR */
static uint8_t im;      /* interrupt mode */
static uint8_t qf;      /* F if the last instruction wrote it, else 0 */
static uint8_t pf;      /* the last instruction was LD A,I or LD A,R */
static uint8_t eif;     /* the last instruction was EI */
static uint8_t halted;

static const unsigned char partab[256] = {
   4,0,0,4,0,4,4,0,0,4,4,0,4,0,0,4,
   0,4,4,0,4,0,0,4,4,0,0,4,0,4,4,0,
   0,4,4,0,4,0,0,4,4,0,0,4,0,4,4,0,
   4,0,0,4,0,4,4,0,0,4,4,0,4,0,0,4,
   0,4,4,0,4,0,0,4,4,0,0,4,0,4,4,0,
   4,0,0,4,0,4,4,0,0,4,4,0,4,0,0,4,
   4,0,0,4,0,4,4,0,0,4,4,0,4,0,0,4,
   0,4,4,0,4,0,0,4,4,0,0,4,0,4,4,0,
   0,4,4,0,4,0,0,4,4,0,0,4,0,4,4,0,
   4,0,0,4,0,4,4,0,0,4,4,0,4,0,0,4,
   4,0,0,4,0,4,4,0,0,4,4,0,4,0,0,4,
   0,4,4,0,4,0,0,4,4,0,0,4,0,4,4,0,
   4,0,0,4,0,4,4,0,0,4,4,0,4,0,0,4,
   0,4,4,0,4,0,0,4,4,0,0,4,0,4,4,0,
   0,4,4,0,4,0,0,4,4,0,0,4,0,4,4,0,
   4,0,0,4,0,4,4,0,0,4,4,0,4,0,0,4,
};

#define parity(x)   partab[(x)&0xff]

/* Whether an unprefixed opcode, or the one after DD/FD, writes F. */
static int writes_f(unsigned op)
{
   switch (op >> 6) {
   case 0:
      switch (op & 7) {
      case 4: case 5: case 7: return 1;
      case 1: return (op & 8) != 0;
      default: return 0;
      }
   case 2: return 1;
   case 3: return (op & 7) == 6;
   default: return 0;
   }
}

/* Whether the instruction first (and then op) writes F. DD CB and FD CB
   arrive as first = 0xcb. */
static int q_writes(unsigned first, unsigned op)
{
   switch (first) {
   case 0xcb:
      return (op & 0xc0) == 0 || (op & 0xc0) == 0x40;
   case 0xed:
      if (op >= 0xa0)
         return op <= 0xbb && (op & 7) < 4;
      if (op < 0x40 || op > 0x7f)
         return 0;
      switch (op & 7) {
      case 0: case 2: case 4: return 1;
      case 7: return op == 0x57 || op == 0x5f || op == 0x67 || op == 0x6f;
      default: return 0;
      }
   case 0xdd: case 0xfd:
      return writes_f(op);
   default:
      return writes_f(first);
   }
}

#define POP(x)   do {            \
   WORD y=GetBYTE_pp(SP);\
   x = (WORD) (y | (GetBYTE_pp(SP) << 8));      \
} while (0)

#define PUSH(x) do {            \
   mm_PutBYTE(SP, (uint8_t)((x) >> 8));                 \
   mm_PutBYTE(SP, (uint8_t)x);                        \
} while (0)

#define JPC(cond) do { WZ = GetWORD(PC); PC = (cond) ? WZ : PC+2; } while (0)

#define CALLC(cond) {                     \
    FASTREG adrr = GetWORD(PC);               \
    WZ = adrr;                       \
    if (cond) {                        \
   PUSH(PC+2);                     \
   PC = adrr;                     \
    }                           \
    else                        \
   PC += 2;                     \
}

/* load Z80 registers into (we hope) host registers */
#define LOAD_STATE()                     \
    PC = pc;                        \
    AF = af[af_sel];                     \
    BC = regs[regs_sel].bc;                  \
    DE = regs[regs_sel].de;                  \
    HL = regs[regs_sel].hl;                  \
    IX = ix;                        \
    IY = iy;                        \
    SP = sp

/* load Z80 registers into (we hope) host registers */
#define DECLARE_STATE()                     \
    FASTREG PC = pc;                     \
    FASTREG AF = af[af_sel];                  \
    FASTREG BC = regs[regs_sel].bc;               \
    FASTREG DE = regs[regs_sel].de;               \
    FASTREG HL = regs[regs_sel].hl;               \
    FASTREG IX = ix;                     \
    FASTREG IY = iy;                     \
    FASTREG SP = sp

/* save Z80 registers back into memory */
#define SAVE_STATE()                     \
    pc = (WORD)PC;                        \
    af[af_sel] = (WORD)AF;                     \
    regs[regs_sel].bc = (WORD)BC;                  \
    regs[regs_sel].de = (WORD)DE;                  \
    regs[regs_sel].hl = (WORD)HL;                  \
    ix = (WORD)IX;                        \
    iy = (WORD)IY;                        \
    sp = (WORD)SP

#define SET_FLAG_INC(temp)\
      AF = (uint32_t)((AF & (uint32_t)~0xfe) | (temp & 0xa8) |\
         (uint32_t)(((temp & 0xff) == 0) << 6) |\
         (uint32_t)(((temp & 0xf) == 0) << 4) |\
         (uint32_t)((temp == 0x80) << 2))

#define SET_FLAG_DEC(temp) \
      AF = (AF & (uint32_t)~0xfe) | (temp & 0xa8) |\
         (uint32_t)(((temp & 0xff) == 0) << 6) |\
         (uint32_t)(((temp & 0xf) == 0xf) << 4) |\
         (uint32_t)((temp == 0x7f) << 2) | 2;\

#define SET_FLAG_CP(temp,sum,cbits) \
      AF = (AF & (uint32_t)~0xff) | ((sum) & 0x80) |\
         (uint32_t)((((sum) & 0xff) == 0) << 6) | ((temp) & 0x28) |\
         (uint32_t)((((cbits) >> 6) ^ ((cbits) >> 5)) & 4) | 2 |\
         ((cbits) & 0x10) | (uint32_t)(((cbits) >> 8) & 1)

#define SET_FLAG_SBC(sum,cbits) \
      AF = (((sum) & 0xff) << 8) | ((sum) & 0xa8) |\
         (uint32_t)((((sum) & 0xff) == 0) << 6) | ((cbits) & 0x10) |\
         (uint32_t)((((cbits) >> 6) ^ ((cbits) >> 5)) & 4) | 2 |\
         (uint32_t)(((cbits) >> 8) & 1)

#define SET_FLAG_ADC(sum,cbits) \
      AF = ((sum & 0xff) << 8) | (sum & 0xa8) |\
         (uint32_t)(((sum & 0xff) == 0) << 6) | (cbits & 0x10) |\
         (uint32_t)(((cbits >> 6) ^ (cbits >> 5)) & 4) |\
         (uint32_t)((cbits >> 8) & 1);

/*****************************************************
 * CPU Debug Interface
 *****************************************************/


/**********************************************************
 * Z80 emulation
 **********************************************************/

FASTWORK
simz80_execute(int tube_cycles)
{
    FASTREG PC = pc;
    FASTREG AF = af[af_sel];
    FASTREG BC = regs[regs_sel].bc;
    FASTREG DE = regs[regs_sel].de;
    FASTREG HL = regs[regs_sel].hl;
    FASTREG SP = sp;
    FASTREG IX = ix;
    FASTREG IY = iy;
    FASTWORK temp, acu, sum, cbits;
    FASTWORK op, adr;
    FASTREG WZ = wz;
    FASTREG RC = 0;         /* instruction fetches since the last save */
    FASTREG QF = qf, PF = pf, EIF = eif;
    FASTREG FO, CONT = 0;

 (void)tube_cycles;
 if (halted) {
    qf = 0;
    return (PC&0xffff)|0x10000;
 }
 do {
   CONT = 0;
   EIF = 0;
   PF = 0;
   RC++;
   op = 0;
   switch(FO = GetBYTE_pp(PC)) {
   case 0x00:         /* NOP */
      break;
   case 0x01:         /* LD BC,nnnn */
      BC = GetWORD(PC);
      PC += 2;
      break;
   case 0x02:         /* LD (BC),A */
      PutBYTE(BC, hreg(AF));
      WZ = ((BC + 1) & 0xff) | (AF & 0xff00);
      break;
   case 0x03:         /* INC BC */
      ++BC;
      break;
   case 0x04:         /* INC B */
      BC += 0x100;
      temp = hreg(BC);
      SET_FLAG_INC(temp);
      break;
   case 0x05:         /* DEC B */
      BC -= 0x100;
      temp = hreg(BC);
      SET_FLAG_DEC(temp);
      break;
   case 0x06:         /* LD B,nn */
      Sethreg(BC, GetBYTE_pp(PC));
      break;
   case 0x07:         /* RLCA */
      AF = ((AF >> 7) & 0x0128) | ((AF << 1) & ~0x1ffu) |
         (AF & 0xc4) | ((AF >> 15) & 1);
      break;
   case 0x08:         /* EX AF,AF' */
      af[af_sel] = (WORD)AF;
      af_sel = 1 - af_sel;
      AF = af[af_sel];
      break;
   case 0x09:         /* ADD HL,BC */
      HL &= 0xffff;
      BC &= 0xffff;
      WZ = HL + 1;
      sum = HL + BC;
      cbits = (HL ^ BC ^ sum) >> 8;
      HL = sum;
      AF = (AF & ~0x3bu) | ((sum >> 8) & 0x28) |
         (cbits & 0x10) | ((cbits >> 8) & 1);
      break;
   case 0x0A:         /* LD A,(BC) */
      WZ = BC + 1;
      Sethreg(AF, GetBYTE(BC));
      break;
   case 0x0B:         /* DEC BC */
      --BC;
      break;
   case 0x0C:         /* INC C */
      temp = lreg(BC)+1;
      Setlreg(BC, temp);
      SET_FLAG_INC(temp);
      break;
   case 0x0D:         /* DEC C */
      temp = lreg(BC)-1;
      Setlreg(BC, temp);
      SET_FLAG_DEC(temp);
      break;
   case 0x0E:         /* LD C,nn */
      Setlreg(BC, GetBYTE_pp(PC));
      break;
   case 0x0F:         /* RRCA */
      temp = hreg(AF);
      sum = temp >> 1;
      AF = ((temp & 1) << 15) | (sum << 8) |
         (sum & 0x28) | (AF & 0xc4) | (temp & 1);
      break;
   case 0x10:         /* DJNZ dd */
      if ((BC -= 0x100) & 0xff00) { PC += (WORD)((signed char) GetBYTE(PC) + 1); WZ = PC; } else PC += 1;
      break;
   case 0x11:         /* LD DE,nnnn */
      DE = GetWORD(PC);
      PC += 2;
      break;
   case 0x12:         /* LD (DE),A */
      PutBYTE(DE, hreg(AF));
      WZ = ((DE + 1) & 0xff) | (AF & 0xff00);
      break;
   case 0x13:         /* INC DE */
      ++DE;
      break;
   case 0x14:         /* INC D */
      DE += 0x100;
      temp = hreg(DE);
      SET_FLAG_INC(temp);
      break;
   case 0x15:         /* DEC D */
      DE -= 0x100;
      temp = hreg(DE);
      SET_FLAG_DEC(temp);
      break;
   case 0x16:         /* LD D,nn */
      Sethreg(DE, GetBYTE_pp(PC));
      break;
   case 0x17:         /* RLA */
      AF = ((AF << 8) & 0x0100) | ((AF >> 7) & 0x28) | ((AF << 1) & ~0x01ffu) |
         (AF & 0xc4) | ((AF >> 15) & 1);
      break;
   case 0x18:         /* JR dd */
      if (1) { PC += (WORD)((signed char) GetBYTE(PC) + 1); WZ = PC; } else PC += 1;
      break;
   case 0x19:         /* ADD HL,DE */
      HL &= 0xffff;
      DE &= 0xffff;
      WZ = HL + 1;
      sum = HL + DE;
      cbits = (HL ^ DE ^ sum) >> 8;
      HL = sum;
      AF = (AF & ~0x3bu) | ((sum >> 8) & 0x28) |
         (cbits & 0x10) | ((cbits >> 8) & 1);
      break;
   case 0x1A:         /* LD A,(DE) */
      WZ = DE + 1;
      Sethreg(AF, GetBYTE(DE));
      break;
   case 0x1B:         /* DEC DE */
      --DE;
      break;
   case 0x1C:         /* INC E */
      temp = lreg(DE)+1;
      Setlreg(DE, temp);
      SET_FLAG_INC(temp);
      break;
   case 0x1D:         /* DEC E */
      temp = lreg(DE)-1;
      Setlreg(DE, temp);
      SET_FLAG_DEC(temp);
      break;
   case 0x1E:         /* LD E,nn */
      Setlreg(DE, GetBYTE_pp(PC));
      break;
   case 0x1F:         /* RRA */
      temp = hreg(AF);
      sum = temp >> 1;
      AF = ((AF & 1) << 15) | (sum << 8) |
         (sum & 0x28) | (AF & 0xc4) | (temp & 1);
      break;
   case 0x20:         /* JR NZ,dd */
      if (!TSTFLAG(Z)) { PC += (uint32_t)((signed char) GetBYTE(PC) + 1); WZ = PC; } else PC += 1;
      break;
   case 0x21:         /* LD HL,nnnn */
      HL = GetWORD(PC);
      PC += 2;
      break;
   case 0x22:         /* LD (nnnn),HL */
      temp = GetWORD(PC); WZ = temp + 1;
      PutWORD(temp, HL);
      PC += 2;
      break;
   case 0x23:         /* INC HL */
      ++HL;
      break;
   case 0x24:         /* INC H */
      HL += 0x100;
      temp = hreg(HL);
      SET_FLAG_INC(temp);
      break;
   case 0x25:         /* DEC H */
      HL -= 0x100;
      temp = hreg(HL);
      SET_FLAG_DEC(temp)
      break;
   case 0x26:         /* LD H,nn */
      Sethreg(HL, GetBYTE_pp(PC));
      break;
   case 0x27:         /* DAA */
      acu = hreg(AF);
      temp = ldig(acu);
      cbits = TSTFLAG(C);
      if (TSTFLAG(N)) {   /* last operation was a subtract */
         int hd = cbits || acu > 0x99;
         if (TSTFLAG(H) || (temp > 9)) { /* adjust low digit */
            if (temp > 5)
               SETFLAG(H, 0u);
            acu -= 6;
            acu &= 0xff;
         }
         if (hd)      /* adjust high digit */
            acu -= 0x160;
      }
      else {         /* last operation was an add */
         if (TSTFLAG(H) || (temp > 9)) { /* adjust low digit */
            SETFLAG(H, (uint32_t)(temp > 9));
            acu += 6;
         }
         if (cbits || ((acu & 0x1f0) > 0x90)) /* adjust high digit */
            acu += 0x60;
      }
      cbits |= (acu >> 8) & 1;
      acu &= 0xff;
      AF = (acu << 8) | (acu & 0xa8) | (uint32_t)((acu == 0) << 6) |
         (AF & 0x12) | partab[acu] | cbits;
      break;
   case 0x28:         /* JR Z,dd */
      if (TSTFLAG(Z)) { PC += (uint32_t)((signed char) GetBYTE(PC) + 1); WZ = PC; } else PC += 1;
      break;
   case 0x29:         /* ADD HL,HL */
      HL &= 0xffff;
      WZ = HL + 1;
      sum = HL + HL;
      cbits = (/*HL ^ HL ^ */sum) >> 8;
      HL = sum;
      AF = (AF & ~0x3bu) | ((sum >> 8) & 0x28) |
         (cbits & 0x10) | ((cbits >> 8) & 1);
      break;
   case 0x2A:         /* LD HL,(nnnn) */
      temp = GetWORD(PC); WZ = temp + 1;
      HL = GetWORD(temp);
      PC += 2;
      break;
   case 0x2B:         /* DEC HL */
      --HL;
      break;
   case 0x2C:         /* INC L */
      temp = lreg(HL)+1;
      Setlreg(HL, temp);
      SET_FLAG_INC(temp);
      break;
   case 0x2D:         /* DEC L */
      temp = lreg(HL)-1;
      Setlreg(HL, temp);
      SET_FLAG_DEC(temp);
      break;
   case 0x2E:         /* LD L,nn */
      Setlreg(HL, GetBYTE_pp(PC));
      break;
   case 0x2F:         /* CPL */
      AF = (~AF & ~0xffu) | (AF & 0xc5) | ((~AF >> 8) & 0x28) | 0x12;
      break;
   case 0x30:         /* JR NC,dd */
      if (!TSTFLAG(C)) { PC += (uint32_t)((signed char) GetBYTE(PC) + 1); WZ = PC; } else PC += 1;
      break;
   case 0x31:         /* LD SP,nnnn */
      SP = GetWORD(PC);
      PC += 2;
      break;
   case 0x32:         /* LD (nnnn),A */
      temp = GetWORD(PC); WZ = temp + 1;
      PutBYTE(temp, hreg(AF));
      WZ = ((temp + 1) & 0xff) | (AF & 0xff00);
      PC += 2;
      break;
   case 0x33:         /* INC SP */
      ++SP;
      break;
   case 0x34:         /* INC (HL) */
      temp = GetBYTE(HL)+1;
      PutBYTE(HL, temp);
      SET_FLAG_INC(temp);
      break;
   case 0x35:         /* DEC (HL) */
      temp = GetBYTE(HL)-1;
      PutBYTE(HL, temp);
      SET_FLAG_DEC(temp);
      break;
   case 0x36:         /* LD (HL),nn */
      PutBYTE(HL, GetBYTE_pp(PC));
      break;
   case 0x37:         /* SCF */
      AF = (AF&~0x3bu)|((((AF>>8)|(AF^QF))&0x28))|1;
      break;
   case 0x38:         /* JR C,dd */
      if (TSTFLAG(C)) { PC += (uint32_t)((signed char) GetBYTE(PC) + 1); WZ = PC; } else PC += 1;
      break;
   case 0x39:         /* ADD HL,SP */
      HL &= 0xffff;
      SP &= 0xffff;
      WZ = HL + 1;
      sum = HL + SP;
      cbits = (HL ^ SP ^ sum) >> 8;
      HL = sum;
      AF = (AF & ~0x3bu) | ((sum >> 8) & 0x28) |
         (cbits & 0x10) | ((cbits >> 8) & 1);
      break;
   case 0x3A:         /* LD A,(nnnn) */
      temp = GetWORD(PC); WZ = temp + 1;
      Sethreg(AF, GetBYTE(temp));
      PC += 2;
      break;
   case 0x3B:         /* DEC SP */
      --SP;
      break;
   case 0x3C:         /* INC A */
      AF += 0x100;
      temp = hreg(AF);
      SET_FLAG_INC(temp);
      break;
   case 0x3D:         /* DEC A */
      AF -= 0x100;
      temp = hreg(AF);
      SET_FLAG_DEC(temp);
      break;
   case 0x3E:         /* LD A,nn */
      Sethreg(AF, GetBYTE_pp(PC));
      break;
   case 0x3F:         /* CCF */
      AF = (AF&~0x3bu)|((((AF>>8)|(AF^QF))&0x28))|((AF&1)<<4)|(~AF&1);
      break;
   case 0x40:         /* LD B,B */
      /* nop */
      break;
   case 0x41:         /* LD B,C */
      BC = (BC & 255) | ((BC & 255) << 8);
      break;
   case 0x42:         /* LD B,D */
      BC = (BC & 255) | (DE & ~255u);
      break;
   case 0x43:         /* LD B,E */
      BC = (BC & 255) | ((DE & 255) << 8);
      break;
   case 0x44:         /* LD B,H */
      BC = (BC & 255) | (HL & ~255u);
      break;
   case 0x45:         /* LD B,L */
      BC = (BC & 255) | ((HL & 255) << 8);
      break;
   case 0x46:         /* LD B,(HL) */
      Sethreg(BC, GetBYTE(HL));
      break;
   case 0x47:         /* LD B,A */
      BC = (BC & 255) | (AF & ~255u);
      break;
   case 0x48:         /* LD C,B */
      BC = (BC & ~255u) | ((BC >> 8) & 255);
      break;
   case 0x49:         /* LD C,C */
      /* nop */
      break;
   case 0x4A:         /* LD C,D */
      BC = (BC & ~255u) | ((DE >> 8) & 255);
      break;
   case 0x4B:         /* LD C,E */
      BC = (BC & ~255u) | (DE & 255);
      break;
   case 0x4C:         /* LD C,H */
      BC = (BC & ~255u) | ((HL >> 8) & 255);
      break;
   case 0x4D:         /* LD C,L */
      BC = (BC & ~255u) | (HL & 255);
      break;
   case 0x4E:         /* LD C,(HL) */
      Setlreg(BC, GetBYTE(HL));
      break;
   case 0x4F:         /* LD C,A */
      BC = (BC & ~255u) | ((AF >> 8) & 255);
      break;
   case 0x50:         /* LD D,B */
      DE = (DE & 255) | (BC & ~255u);
      break;
   case 0x51:         /* LD D,C */
      DE = (DE & 255) | ((BC & 255) << 8);
      break;
   case 0x52:         /* LD D,D */
      /* nop */
      break;
   case 0x53:         /* LD D,E */
      DE = (DE & 255) | ((DE & 255) << 8);
      break;
   case 0x54:         /* LD D,H */
      DE = (DE & 255) | (HL & ~255u);
      break;
   case 0x55:         /* LD D,L */
      DE = (DE & 255) | ((HL & 255) << 8);
      break;
   case 0x56:         /* LD D,(HL) */
      Sethreg(DE, GetBYTE(HL));
      break;
   case 0x57:         /* LD D,A */
      DE = (DE & 255) | (AF & ~255u);
      break;
   case 0x58:         /* LD E,B */
      DE = (DE & ~255u) | ((BC >> 8) & 255);
      break;
   case 0x59:         /* LD E,C */
      DE = (DE & ~255u) | (BC & 255);
      break;
   case 0x5A:         /* LD E,D */
      DE = (DE & ~255u) | ((DE >> 8) & 255);
      break;
   case 0x5B:         /* LD E,E */
      /* nop */
      break;
   case 0x5C:         /* LD E,H */
      DE = (DE & ~255u) | ((HL >> 8) & 255);
      break;
   case 0x5D:         /* LD E,L */
      DE = (DE & ~255u) | (HL & 255);
      break;
   case 0x5E:         /* LD E,(HL) */
      Setlreg(DE, GetBYTE(HL));
      break;
   case 0x5F:         /* LD E,A */
      DE = (DE & ~255u) | ((AF >> 8) & 255);
      break;
   case 0x60:         /* LD H,B */
      HL = (HL & 255) | (BC & ~255u);
      break;
   case 0x61:         /* LD H,C */
      HL = (HL & 255) | ((BC & 255) << 8);
      break;
   case 0x62:         /* LD H,D */
      HL = (HL & 255) | (DE & ~255u);
      break;
   case 0x63:         /* LD H,E */
      HL = (HL & 255) | ((DE & 255) << 8);
      break;
   case 0x64:         /* LD H,H */
      /* nop */
      break;
   case 0x65:         /* LD H,L */
      HL = (HL & 255) | ((HL & 255) << 8);
      break;
   case 0x66:         /* LD H,(HL) */
      Sethreg(HL, GetBYTE(HL));
      break;
   case 0x67:         /* LD H,A */
      HL = (HL & 255) | (AF & ~255u);
      break;
   case 0x68:         /* LD L,B */
      HL = (HL & ~255u) | ((BC >> 8) & 255);
      break;
   case 0x69:         /* LD L,C */
      HL = (HL & ~255u) | (BC & 255);
      break;
   case 0x6A:         /* LD L,D */
      HL = (HL & ~255u) | ((DE >> 8) & 255);
      break;
   case 0x6B:         /* LD L,E */
      HL = (HL & ~255u) | (DE & 255);
      break;
   case 0x6C:         /* LD L,H */
      HL = (HL & ~255u) | ((HL >> 8) & 255);
      break;
   case 0x6D:         /* LD L,L */
      /* nop */
      break;
   case 0x6E:         /* LD L,(HL) */
      Setlreg(HL, GetBYTE(HL));
      break;
   case 0x6F:         /* LD L,A */
      HL = (HL & ~255u) | ((AF >> 8) & 255);
      break;
   case 0x70:         /* LD (HL),B */
      PutBYTE(HL, hreg(BC));
      break;
   case 0x71:         /* LD (HL),C */
      PutBYTE(HL, lreg(BC));
      break;
   case 0x72:         /* LD (HL),D */
      PutBYTE(HL, hreg(DE));
      break;
   case 0x73:         /* LD (HL),E */
      PutBYTE(HL, lreg(DE));
      break;
   case 0x74:         /* LD (HL),H */
      PutBYTE(HL, hreg(HL));
      break;
   case 0x75:         /* LD (HL),L */
      PutBYTE(HL, lreg(HL));
      break;
   case 0x76:         /* HALT */
      halted = 1;
      break;
   case 0x77:         /* LD (HL),A */
      PutBYTE(HL, hreg(AF));
      break;
   case 0x78:         /* LD A,B */
      AF = (AF & 255) | (BC & ~255u);
      break;
   case 0x79:         /* LD A,C */
      AF = (AF & 255) | ((BC & 255) << 8);
      break;
   case 0x7A:         /* LD A,D */
      AF = (AF & 255) | (DE & ~255u);
      break;
   case 0x7B:         /* LD A,E */
      AF = (AF & 255) | ((DE & 255) << 8);
      break;
   case 0x7C:         /* LD A,H */
      AF = (AF & 255) | (HL & ~255u);
      break;
   case 0x7D:         /* LD A,L */
      AF = (AF & 255) | ((HL & 255) << 8);
      break;
   case 0x7E:         /* LD A,(HL) */
      Sethreg(AF, GetBYTE(HL));
      break;
   case 0x7F:         /* LD A,A */
      /* nop */
      break;
   case 0x80:         /* ADD A,B */
      temp = hreg(BC);
      acu = hreg(AF);
      sum = acu + temp;
      cbits = acu ^ temp ^ sum;
      SET_FLAG_ADC(sum,cbits);
      break;
   case 0x81:         /* ADD A,C */
      temp = lreg(BC);
      acu = hreg(AF);
      sum = acu + temp;
      cbits = acu ^ temp ^ sum;
      SET_FLAG_ADC(sum,cbits);
      break;
   case 0x82:         /* ADD A,D */
      temp = hreg(DE);
      acu = hreg(AF);
      sum = acu + temp;
      cbits = acu ^ temp ^ sum;
      SET_FLAG_ADC(sum,cbits);
      break;
   case 0x83:         /* ADD A,E */
      temp = lreg(DE);
      acu = hreg(AF);
      sum = acu + temp;
      cbits = acu ^ temp ^ sum;
      SET_FLAG_ADC(sum,cbits);
      break;
   case 0x84:         /* ADD A,H */
      temp = hreg(HL);
      acu = hreg(AF);
      sum = acu + temp;
      cbits = acu ^ temp ^ sum;
      SET_FLAG_ADC(sum,cbits);
      break;
   case 0x85:         /* ADD A,L */
      temp = lreg(HL);
      acu = hreg(AF);
      sum = acu + temp;
      cbits = acu ^ temp ^ sum;
      SET_FLAG_ADC(sum,cbits);
      break;
   case 0x86:         /* ADD A,(HL) */
      temp = GetBYTE(HL);
      acu = hreg(AF);
      sum = acu + temp;
      cbits = acu ^ temp ^ sum;
      SET_FLAG_ADC(sum,cbits);
      break;
   case 0x87:         /* ADD A,A */
      temp = hreg(AF);
      acu = hreg(AF);
      sum = acu + temp;
      cbits = acu ^ temp ^ sum;
      SET_FLAG_ADC(sum,cbits);
      break;
   case 0x88:         /* ADC A,B */
      temp = hreg(BC);
      acu = hreg(AF);
      sum = acu + temp + TSTFLAG(C);
      cbits = acu ^ temp ^ sum;
      SET_FLAG_ADC(sum,cbits);
      break;
   case 0x89:         /* ADC A,C */
      temp = lreg(BC);
      acu = hreg(AF);
      sum = acu + temp + TSTFLAG(C);
      cbits = acu ^ temp ^ sum;
      SET_FLAG_ADC(sum,cbits);
      break;
   case 0x8A:         /* ADC A,D */
      temp = hreg(DE);
      acu = hreg(AF);
      sum = acu + temp + TSTFLAG(C);
      cbits = acu ^ temp ^ sum;
      SET_FLAG_ADC(sum,cbits);
      break;
   case 0x8B:         /* ADC A,E */
      temp = lreg(DE);
      acu = hreg(AF);
      sum = acu + temp + TSTFLAG(C);
      cbits = acu ^ temp ^ sum;
      SET_FLAG_ADC(sum,cbits);
      break;
   case 0x8C:         /* ADC A,H */
      temp = hreg(HL);
      acu = hreg(AF);
      sum = acu + temp + TSTFLAG(C);
      cbits = acu ^ temp ^ sum;
      SET_FLAG_ADC(sum,cbits);
      break;
   case 0x8D:         /* ADC A,L */
      temp = lreg(HL);
      acu = hreg(AF);
      sum = acu + temp + TSTFLAG(C);
      cbits = acu ^ temp ^ sum;
      SET_FLAG_ADC(sum,cbits);
      break;
   case 0x8E:         /* ADC A,(HL) */
      temp = GetBYTE(HL);
      acu = hreg(AF);
      sum = acu + temp + TSTFLAG(C);
      cbits = acu ^ temp ^ sum;
      SET_FLAG_ADC(sum,cbits);
      break;
   case 0x8F:         /* ADC A,A */
      temp = hreg(AF);
      acu = hreg(AF);
      sum = acu + temp + TSTFLAG(C);
      cbits = acu ^ temp ^ sum;
      SET_FLAG_ADC(sum,cbits);
      break;
   case 0x90:         /* SUB B */
      temp = hreg(BC);
      acu = hreg(AF);
      sum = acu - temp;
      cbits = acu ^ temp ^ sum;
      SET_FLAG_SBC(sum,cbits);
      break;
   case 0x91:         /* SUB C */
      temp = lreg(BC);
      acu = hreg(AF);
      sum = acu - temp;
      cbits = acu ^ temp ^ sum;
      SET_FLAG_SBC(sum,cbits);
      break;
   case 0x92:         /* SUB D */
      temp = hreg(DE);
      acu = hreg(AF);
      sum = acu - temp;
      cbits = acu ^ temp ^ sum;
      SET_FLAG_SBC(sum,cbits);
      break;
   case 0x93:         /* SUB E */
      temp = lreg(DE);
      acu = hreg(AF);
      sum = acu - temp;
      cbits = acu ^ temp ^ sum;
      SET_FLAG_SBC(sum,cbits);
      break;
   case 0x94:         /* SUB H */
      temp = hreg(HL);
      acu = hreg(AF);
      sum = acu - temp;
      cbits = acu ^ temp ^ sum;
      SET_FLAG_SBC(sum,cbits);
      break;
   case 0x95:         /* SUB L */
      temp = lreg(HL);
      acu = hreg(AF);
      sum = acu - temp;
      cbits = acu ^ temp ^ sum;
      SET_FLAG_SBC(sum,cbits);
      break;
   case 0x96:         /* SUB (HL) */
      temp = GetBYTE(HL);
      acu = hreg(AF);
      sum = acu - temp;
      cbits = acu ^ temp ^ sum;
      SET_FLAG_SBC(sum,cbits);
      break;
   case 0x97:         /* SUB A */
      temp = hreg(AF);
      acu = hreg(AF);
      sum = acu - temp;
      cbits = acu ^ temp ^ sum;
      SET_FLAG_SBC(sum,cbits);
      break;
   case 0x98:         /* SBC A,B */
      temp = hreg(BC);
      acu = hreg(AF);
      sum = acu - temp - TSTFLAG(C);
      cbits = acu ^ temp ^ sum;
      SET_FLAG_SBC(sum,cbits);
      break;
   case 0x99:         /* SBC A,C */
      temp = lreg(BC);
      acu = hreg(AF);
      sum = acu - temp - TSTFLAG(C);
      cbits = acu ^ temp ^ sum;
      SET_FLAG_SBC(sum,cbits);
      break;
   case 0x9A:         /* SBC A,D */
      temp = hreg(DE);
      acu = hreg(AF);
      sum = acu - temp - TSTFLAG(C);
      cbits = acu ^ temp ^ sum;
      SET_FLAG_SBC(sum,cbits);
      break;
   case 0x9B:         /* SBC A,E */
      temp = lreg(DE);
      acu = hreg(AF);
      sum = acu - temp - TSTFLAG(C);
      cbits = acu ^ temp ^ sum;
      SET_FLAG_SBC(sum,cbits);
      break;
   case 0x9C:         /* SBC A,H */
      temp = hreg(HL);
      acu = hreg(AF);
      sum = acu - temp - TSTFLAG(C);
      cbits = acu ^ temp ^ sum;
      SET_FLAG_SBC(sum,cbits);
      break;
   case 0x9D:         /* SBC A,L */
      temp = lreg(HL);
      acu = hreg(AF);
      sum = acu - temp - TSTFLAG(C);
      cbits = acu ^ temp ^ sum;
      SET_FLAG_SBC(sum,cbits);
      break;
   case 0x9E:         /* SBC A,(HL) */
      temp = GetBYTE(HL);
      acu = hreg(AF);
      sum = acu - temp - TSTFLAG(C);
      cbits = acu ^ temp ^ sum;
      SET_FLAG_SBC(sum,cbits);
      break;
   case 0x9F:         /* SBC A,A */
      temp = hreg(AF);
      acu = hreg(AF);
      sum = acu - temp - TSTFLAG(C);
      cbits = acu ^ temp ^ sum;
      SET_FLAG_SBC(sum,cbits);
      break;
   case 0xA0:         /* AND B */
      sum = ((AF & (BC)) >> 8) & 0xff;
      AF = (sum << 8) | (sum & 0xa8) |
         (uint32_t)((sum == 0) << 6) | 0x10 | partab[sum];
      break;
   case 0xA1:         /* AND C */
      sum = ((AF >> 8) & BC) & 0xff;
      AF = (sum << 8) | (sum & 0xa8) | 0x10 |
         (uint32_t)((sum == 0) << 6) | partab[sum];
      break;
   case 0xA2:         /* AND D */
      sum = ((AF & (DE)) >> 8) & 0xff;
      AF = (sum << 8) | (sum & 0xa8) |
         (uint32_t)((sum == 0) << 6) | 0x10 | partab[sum];
      break;
   case 0xA3:         /* AND E */
      sum = ((AF >> 8) & DE) & 0xff;
      AF = (sum << 8) | (sum & 0xa8) | 0x10 |
         (uint32_t)((sum == 0) << 6) | partab[sum];
      break;
   case 0xA4:         /* AND H */
      sum = ((AF & (HL)) >> 8) & 0xff;
      AF = (sum << 8) | (sum & 0xa8) |
         (uint32_t)((sum == 0) << 6) | 0x10 | partab[sum];
      break;
   case 0xA5:         /* AND L */
      sum = ((AF >> 8) & HL) & 0xff;
      AF = (sum << 8) | (sum & 0xa8) | 0x10 |
         (uint32_t)((sum == 0) << 6) | partab[sum];
      break;
   case 0xA6:         /* AND (HL) */
      sum = ((AF >> 8) & GetBYTE(HL)) & 0xff;
      AF = (sum << 8) | (sum & 0xa8) | 0x10 |
         (uint32_t)((sum == 0) << 6) | partab[sum];
      break;
   case 0xA7:         /* AND A */
      sum = ((AF /*& (AF)*/) >> 8) & 0xff;
      AF = (sum << 8) | (sum & 0xa8) |
         (uint32_t)((sum == 0) << 6) | 0x10 | partab[sum];
      break;
   case 0xA8:         /* XOR B */
      sum = ((AF ^ (BC)) >> 8) & 0xff;
      AF = (sum << 8) | (sum & 0xa8) | ((uint32_t)(sum == 0) << 6) | partab[sum];
      break;
   case 0xA9:         /* XOR C */
      sum = ((AF >> 8) ^ BC) & 0xff;
      AF = (sum << 8) | (sum & 0xa8) | (uint32_t)((sum == 0) << 6) | partab[sum];
      break;
   case 0xAA:         /* XOR D */
      sum = ((AF ^ (DE)) >> 8) & 0xff;
      AF = (sum << 8) | (sum & 0xa8) | (uint32_t)((sum == 0) << 6) | partab[sum];
      break;
   case 0xAB:         /* XOR E */
      sum = ((AF >> 8) ^ DE) & 0xff;
      AF = (sum << 8) | (sum & 0xa8) | (uint32_t)((sum == 0) << 6) | partab[sum];
      break;
   case 0xAC:         /* XOR H */
      sum = ((AF ^ (HL)) >> 8) & 0xff;
      AF = (sum << 8) | (sum & 0xa8) | (uint32_t)((sum == 0) << 6) | partab[sum];
      break;
   case 0xAD:         /* XOR L */
      sum = ((AF >> 8) ^ HL) & 0xff;
      AF = (sum << 8) | (sum & 0xa8) | (uint32_t)((sum == 0) << 6) | partab[sum];
      break;
   case 0xAE:         /* XOR (HL) */
      sum = ((AF >> 8) ^ GetBYTE(HL)) & 0xff;
      AF = (sum << 8) | (sum & 0xa8) | (uint32_t)((sum == 0) << 6) | partab[sum];
      break;
   case 0xAF:         /* XOR A */
      sum = 0;//((AF ^ (AF)) >> 8) & 0xff;
      // this is a false positive from cppcheck
      // cppcheck-suppress badBitmaskCheck
      AF = /*(sum << 8) | (sum & 0xa8) | */(1 << 6) | partab[sum];
      break;
   case 0xB0:         /* OR B */
      sum = ((AF | (BC)) >> 8) & 0xff;
      AF = (sum << 8) | (sum & 0xa8) | (uint32_t)((sum == 0) << 6) | partab[sum];
      break;
   case 0xB1:         /* OR C */
      sum = ((AF >> 8) | BC) & 0xff;
      AF = (sum << 8) | (sum & 0xa8) | (uint32_t)((sum == 0) << 6) | partab[sum];
      break;
   case 0xB2:         /* OR D */
      sum = ((AF | (DE)) >> 8) & 0xff;
      AF = (sum << 8) | (sum & 0xa8) | (uint32_t)((sum == 0) << 6) | partab[sum];
      break;
   case 0xB3:         /* OR E */
      sum = ((AF >> 8) | DE) & 0xff;
      AF = (sum << 8) | (sum & 0xa8) | (uint32_t)((sum == 0) << 6) | partab[sum];
      break;
   case 0xB4:         /* OR H */
      sum = ((AF | (HL)) >> 8) & 0xff;
      AF = (sum << 8) | (sum & 0xa8) | (uint32_t)((sum == 0) << 6) | partab[sum];
      break;
   case 0xB5:         /* OR L */
      sum = ((AF >> 8) | HL) & 0xff;
      AF = (sum << 8) | (sum & 0xa8) | (uint32_t)((sum == 0) << 6) | partab[sum];
      break;
   case 0xB6:         /* OR (HL) */
      sum = ((AF >> 8) | GetBYTE(HL)) & 0xff;
      AF = (sum << 8) | (sum & 0xa8) | (uint32_t)((sum == 0) << 6) | partab[sum];
      break;
   case 0xB7:         /* OR A */
      sum = ((AF /*| (AF)*/) >> 8) & 0xff;
      AF = (sum << 8) | (sum & 0xa8) | (uint32_t)((sum == 0) << 6) | partab[sum];
      break;
   case 0xB8:         /* CP B */
      temp = hreg(BC);
      AF = (AF & (uint32_t)~0x28) | (temp & 0x28);
      acu = hreg(AF);
      sum = acu - temp;
      cbits = acu ^ temp ^ sum;
      SET_FLAG_CP(temp,sum,cbits);
      break;
   case 0xB9:         /* CP C */
      temp = lreg(BC);
      AF = (AF & (uint32_t)~0x28) | (temp & 0x28);
      acu = hreg(AF);
      sum = acu - temp;
      cbits = acu ^ temp ^ sum;
      SET_FLAG_CP(temp,sum,cbits);
      break;
   case 0xBA:         /* CP D */
      temp = hreg(DE);
      AF = (AF & (uint32_t)~0x28) | (temp & 0x28);
      acu = hreg(AF);
      sum = acu - temp;
      cbits = acu ^ temp ^ sum;
      SET_FLAG_CP(temp,sum,cbits);
      break;
   case 0xBB:         /* CP E */
      temp = lreg(DE);
      AF = (AF & (uint32_t)~0x28) | (temp & 0x28);
      acu = hreg(AF);
      sum = acu - temp;
      cbits = acu ^ temp ^ sum;
      SET_FLAG_CP(temp,sum,cbits);
      break;
   case 0xBC:         /* CP H */
      temp = hreg(HL);
      AF = (AF & (uint32_t)~0x28) | (temp & 0x28);
      acu = hreg(AF);
      sum = acu - temp;
      cbits = acu ^ temp ^ sum;
      SET_FLAG_CP(temp,sum,cbits);
      break;
   case 0xBD:         /* CP L */
      temp = lreg(HL);
      AF = (AF & (uint32_t)~0x28) | (temp & 0x28);
      acu = hreg(AF);
      sum = acu - temp;
      cbits = acu ^ temp ^ sum;
      SET_FLAG_CP(temp,sum,cbits);
      break;
   case 0xBE:         /* CP (HL) */
      temp = GetBYTE(HL);
      AF = (AF & (uint32_t)~0x28) | (temp & 0x28);
      acu = hreg(AF);
      sum = acu - temp;
      cbits = acu ^ temp ^ sum;
      SET_FLAG_CP(temp,sum,cbits);
      break;
   case 0xBF:         /* CP A */
      temp = hreg(AF);
      AF = (AF & (uint32_t)~0x28) | (temp & 0x28);
      acu = hreg(AF);
      sum = acu - temp;
      cbits = acu ^ temp ^ sum;
      SET_FLAG_CP(temp,sum,cbits);
      break;
   case 0xC0:         /* RET NZ */
      if (!TSTFLAG(Z)) { POP(PC); WZ = PC; }
      break;
   case 0xC1:         /* POP BC */
      POP(BC);
      break;
   case 0xC2:         /* JP NZ,nnnn */
      JPC(!TSTFLAG(Z));
      break;
   case 0xC3:         /* JP nnnn */
      JPC(1);
      break;
   case 0xC4:         /* CALL NZ,nnnn */
      CALLC(!TSTFLAG(Z));
      break;
   case 0xC5:         /* PUSH BC */
      PUSH(BC);
      break;
   case 0xC6:         /* ADD A,nn */
      temp = GetBYTE_pp(PC);
      acu = hreg(AF);
      sum = acu + temp;
      cbits = acu ^ temp ^ sum;
      SET_FLAG_ADC(sum,cbits);
      break;
   case 0xC7:         /* RST 0 */
      PUSH(PC); PC = 0; WZ = PC;
      break;
   case 0xC8:         /* RET Z */
      if (TSTFLAG(Z)) { POP(PC); WZ = PC; }
      break;
   case 0xC9:         /* RET */
      POP(PC);
      WZ = PC;
      break;
   case 0xCA:         /* JP Z,nnnn */
      JPC(TSTFLAG(Z));
      break;
   case 0xCB:         /* CB prefix */
      RC++;
      adr = HL;
      switch ((op = GetBYTE(PC)) & 7) {
          /*
           * Use default to suppress compiler warning: "warning:
           * 'acu' may be used uninitialized in this function"
           */
      default:
      case 0: ++PC; acu = hreg(BC); break;
      case 1: ++PC; acu = lreg(BC); break;
      case 2: ++PC; acu = hreg(DE); break;
      case 3: ++PC; acu = lreg(DE); break;
      case 4: ++PC; acu = hreg(HL); break;
      case 5: ++PC; acu = lreg(HL); break;
      case 6: ++PC; acu = GetBYTE(adr);  break;
      case 7: ++PC; acu = hreg(AF); break;
      }
      switch (op & 0xc0) {
          /*
           * Use default to suppress compiler warning: "warning:
           * 'temp' may be used uninitialized in this function"
           */
      default:
      case 0x00:      /* shift/rotate */
         switch (op & 0x38) {
         /*
          * Use default to suppress compiler warning: "warning:
          * 'temp' may be used uninitialized in this function"
          */
         default:
         case 0x00:   /* RLC */
            temp = (acu << 1) | (acu >> 7);
            cbits = temp & 1;
            goto cbshflg1;
         case 0x08:   /* RRC */
            temp = (acu >> 1) | (acu << 7);
            cbits = temp & 0x80;
            goto cbshflg1;
         case 0x10:   /* RL */
            temp = (acu << 1) | TSTFLAG(C);
            cbits = acu & 0x80;
            goto cbshflg1;
         case 0x18:   /* RR */
            temp = (acu >> 1) | (uint32_t)(TSTFLAG(C) << 7);
            cbits = acu & 1;
            goto cbshflg1;
         case 0x20:   /* SLA */
            temp = acu << 1;
            cbits = acu & 0x80;
            goto cbshflg1;
         case 0x28:   /* SRA */
            temp = (acu >> 1) | (acu & 0x80);
            cbits = acu & 1;
            goto cbshflg1;
         case 0x30:   /* SLIA */
            temp = (acu << 1) | 1;
            cbits = acu & 0x80;
            goto cbshflg1;
         case 0x38:   /* SRL */
            temp = acu >> 1;
            cbits = acu & 1;
         cbshflg1:
            AF = (AF & (uint32_t)~0xff) | (temp & 0xa8) |
               ((temp & 0xff)?0:(1<< 6)) |
               parity(temp) | (cbits ?1:0);
         }
         break;
      case 0x40:      /* BIT */
         if (acu & (1 << ((op >> 3) & 7)))
            AF = (AF & (uint32_t)~0xfe) | 0x10 |
            (uint32_t)(((op & 0x38) == 0x38) << 7);
         else
            AF = (AF & (uint32_t)~0xfe) | 0x54;
         AF |= (((op&7) != 6 ? acu : WZ >> 8)) & 0x28;
         temp = acu;
         break;
      case 0x80:      /* RES */
         temp = acu & (uint32_t)~(1 << ((op >> 3) & 7));
         break;
      case 0xc0:      /* SET */
         temp = acu | (1 << ((op >> 3) & 7));
         break;
      }
      switch (op & 7) {
      case 0: Sethreg(BC, temp); break;
      case 1: Setlreg(BC, temp); break;
      case 2: Sethreg(DE, temp); break;
      case 3: Setlreg(DE, temp); break;
      case 4: Sethreg(HL, temp); break;
      case 5: Setlreg(HL, temp); break;
      case 6: PutBYTE(adr, temp);  break;
      case 7: Sethreg(AF, temp); break;
      }
      break;
   case 0xCC:         /* CALL Z,nnnn */
      CALLC(TSTFLAG(Z));
      break;
   case 0xCD:         /* CALL nnnn */
      CALLC(1);
      break;
   case 0xCE:         /* ADC A,nn */
      temp = GetBYTE_pp(PC);
      acu = hreg(AF);
      sum = acu + temp + TSTFLAG(C);
      cbits = acu ^ temp ^ sum;
      SET_FLAG_ADC(sum,cbits);
      break;
   case 0xCF:         /* RST 8 */
      PUSH(PC); PC = 8; WZ = PC;
      break;
   case 0xD0:         /* RET NC */
      if (!TSTFLAG(C)) { POP(PC); WZ = PC; }
      break;
   case 0xD1:         /* POP DE */
      POP(DE);
      break;
   case 0xD2:         /* JP NC,nnnn */
      JPC(!TSTFLAG(C));
      break;
   case 0xD3:         /* OUT (nn),A */
      temp = GetBYTE_pp(PC);
      Output(temp | (AF & 0xff00), hreg(AF));
      WZ = ((temp + 1) & 0xff) | (AF & 0xff00);
      break;
   case 0xD4:         /* CALL NC,nnnn */
      CALLC(!TSTFLAG(C));
      break;
   case 0xD5:         /* PUSH DE */
      PUSH(DE);
      break;
   case 0xD6:         /* SUB nn */
      temp = GetBYTE_pp(PC);
      acu = hreg(AF);
      sum = acu - temp;
      cbits = acu ^ temp ^ sum;
      SET_FLAG_SBC(sum,cbits);
      break;
   case 0xD7:         /* RST 10H */
      PUSH(PC); PC = 0x10; WZ = PC;
      break;
   case 0xD8:         /* RET C */
      if (TSTFLAG(C)) { POP(PC); WZ = PC; }
      break;
   case 0xD9:         /* EXX */
      regs[regs_sel].bc = (WORD)BC;
      regs[regs_sel].de = (WORD)DE;
      regs[regs_sel].hl = (WORD)HL;
      regs_sel = 1 - regs_sel;
      BC = regs[regs_sel].bc;
      DE = regs[regs_sel].de;
      HL = regs[regs_sel].hl;
      break;
   case 0xDA:         /* JP C,nnnn */
      JPC(TSTFLAG(C));
      break;
   case 0xDB:         /* IN A,(nn) */
      temp = GetBYTE_pp(PC) | (AF & 0xff00);
      WZ = temp + 1;
      Sethreg(AF, Input(temp));
      break;
   case 0xDC:         /* CALL C,nnnn */
      CALLC(TSTFLAG(C));
      break;
   case 0xDD:         /* DD prefix */
      RC++;
      switch (op = GetBYTE_pp(PC)) {
      case 0x09:         /* ADD IX,BC */
         IX &= 0xffff;
         BC &= 0xffff;
         WZ = IX + 1;
         sum = IX + BC;
         cbits = (IX ^ BC ^ sum) >> 8;
         IX = sum;
         AF = (AF & ~0x3bu) | ((sum >> 8) & 0x28) |
            (cbits & 0x10) | ((cbits >> 8) & 1);
         break;
      case 0x19:         /* ADD IX,DE */
         IX &= 0xffff;
         DE &= 0xffff;
         WZ = IX + 1;
         sum = IX + DE;
         cbits = (IX ^ DE ^ sum) >> 8;
         IX = sum;
         AF = (AF & ~0x3bu) | ((sum >> 8) & 0x28) |
            (cbits & 0x10) | ((cbits >> 8) & 1);
         break;
      case 0x21:         /* LD IX,nnnn */
         IX = GetWORD(PC);
         PC += 2;
         break;
      case 0x22:         /* LD (nnnn),IX */
         temp = GetWORD(PC); WZ = temp + 1;
         PutWORD(temp, IX);
         PC += 2;
         break;
      case 0x23:         /* INC IX */
         ++IX;
         break;
      case 0x24:         /* INC IXH */
         IX += 0x100;
         temp = hreg(IX);
         SET_FLAG_INC(temp);
         break;
      case 0x25:         /* DEC IXH */
         IX -= 0x100;
         temp = hreg(IX);
         SET_FLAG_DEC(temp);
         break;
      case 0x26:         /* LD IXH,nn */
         Sethreg(IX, GetBYTE_pp(PC));
         break;
      case 0x29:         /* ADD IX,IX */
         IX &= 0xffff;
         WZ = IX + 1;
         sum = IX + IX;
         cbits = (/*IX ^ IX ^ */sum) >> 8;
         IX = sum;
         AF = (AF & ~0x3bu) | ((sum >> 8) & 0x28) |
            (cbits & 0x10) | ((cbits >> 8) & 1);
         break;
      case 0x2A:         /* LD IX,(nnnn) */
         temp = GetWORD(PC); WZ = temp + 1;
         IX = GetWORD(temp);
         PC += 2;
         break;
      case 0x2B:         /* DEC IX */
         --IX;
         break;
      case 0x2C:         /* INC IXL */
         temp = lreg(IX)+1;
         Setlreg(IX, temp);
         SET_FLAG_INC(temp);
         break;
      case 0x2D:         /* DEC IXL */
         temp = lreg(IX)-1;
         Setlreg(IX, temp);
         SET_FLAG_DEC(temp);
         break;
      case 0x2E:         /* LD IXL,nn */
         Setlreg(IX, GetBYTE_pp(PC));
         break;
      case 0x34:         /* INC (IX+dd) */
         adr = IX + (uint32_t)((signed char) GetBYTE_pp(PC));
         WZ = adr;
         temp = GetBYTE(adr)+1;
         PutBYTE(adr, temp);
         SET_FLAG_INC(temp);
         break;
      case 0x35:         /* DEC (IX+dd) */
         adr = IX + (uint32_t)((signed char) GetBYTE_pp(PC));
         WZ = adr;
         temp = GetBYTE(adr)-1;
         PutBYTE(adr, temp);
         SET_FLAG_DEC(temp);
         break;
      case 0x36:         /* LD (IX+dd),nn */
         adr = IX + (uint32_t)((signed char) GetBYTE_pp(PC));
         WZ = adr;
         PutBYTE(adr, GetBYTE_pp(PC));
         break;
      case 0x39:         /* ADD IX,SP */
         IX &= 0xffff;
         SP &= 0xffff;
         WZ = IX + 1;
         sum = IX + SP;
         cbits = (IX ^ SP ^ sum) >> 8;
         IX = sum;
         AF = (AF & ~0x3bu) | ((sum >> 8) & 0x28) |
            (cbits & 0x10) | ((cbits >> 8) & 1);
         break;
      case 0x44:         /* LD B,IXH */
         Sethreg(BC, hreg(IX));
         break;
      case 0x45:         /* LD B,IXL */
         Sethreg(BC, lreg(IX));
         break;
      case 0x46:         /* LD B,(IX+dd) */
         adr = IX + (uint32_t)((signed char) GetBYTE_pp(PC));
         WZ = adr;
         Sethreg(BC, GetBYTE(adr));
         break;
      case 0x4C:         /* LD C,IXH */
         Setlreg(BC, hreg(IX));
         break;
      case 0x4D:         /* LD C,IXL */
         Setlreg(BC, lreg(IX));
         break;
      case 0x4E:         /* LD C,(IX+dd) */
         adr = IX + (uint32_t)((signed char) GetBYTE_pp(PC));
         WZ = adr;
         Setlreg(BC, GetBYTE(adr));
         break;
      case 0x54:         /* LD D,IXH */
         Sethreg(DE, hreg(IX));
         break;
      case 0x55:         /* LD D,IXL */
         Sethreg(DE, lreg(IX));
         break;
      case 0x56:         /* LD D,(IX+dd) */
         adr = IX + (uint32_t)((signed char) GetBYTE_pp(PC));
         WZ = adr;
         Sethreg(DE, GetBYTE(adr));
         break;
      case 0x5C:         /* LD E,H */
         Setlreg(DE, hreg(IX));
         break;
      case 0x5D:         /* LD E,L */
         Setlreg(DE, lreg(IX));
         break;
      case 0x5E:         /* LD E,(IX+dd) */
         adr = IX + (uint32_t)((signed char) GetBYTE_pp(PC));
         WZ = adr;
         Setlreg(DE, GetBYTE(adr));
         break;
      case 0x60:         /* LD IXH,B */
         Sethreg(IX, hreg(BC));
         break;
      case 0x61:         /* LD IXH,C */
         Sethreg(IX, lreg(BC));
         break;
      case 0x62:         /* LD IXH,D */
         Sethreg(IX, hreg(DE));
         break;
      case 0x63:         /* LD IXH,E */
         Sethreg(IX, lreg(DE));
         break;
      case 0x64:         /* LD IXH,IXH */
         /* nop */
         break;
      case 0x65:         /* LD IXH,IXL */
         Sethreg(IX, lreg(IX));
         break;
      case 0x66:         /* LD H,(IX+dd) */
         adr = IX + (uint32_t)((signed char) GetBYTE_pp(PC));
         WZ = adr;
         Sethreg(HL, GetBYTE(adr));
         break;
      case 0x67:         /* LD IXH,A */
         Sethreg(IX, hreg(AF));
         break;
      case 0x68:         /* LD IXL,B */
         Setlreg(IX, hreg(BC));
         break;
      case 0x69:         /* LD IXL,C */
         Setlreg(IX, lreg(BC));
         break;
      case 0x6A:         /* LD IXL,D */
         Setlreg(IX, hreg(DE));
         break;
      case 0x6B:         /* LD IXL,E */
         Setlreg(IX, lreg(DE));
         break;
      case 0x6C:         /* LD IXL,IXH */
         Setlreg(IX, hreg(IX));
         break;
      case 0x6D:         /* LD IXL,IXL */
         /* nop */
         break;
      case 0x6E:         /* LD L,(IX+dd) */
         adr = IX + (uint32_t)((signed char) GetBYTE_pp(PC));
         WZ = adr;
         Setlreg(HL, GetBYTE(adr));
         break;
      case 0x6F:         /* LD IXL,A */
         Setlreg(IX, hreg(AF));
         break;
      case 0x70:         /* LD (IX+dd),B */
         adr = IX + (uint32_t)((signed char) GetBYTE_pp(PC));
         WZ = adr;
         PutBYTE(adr, hreg(BC));
         break;
      case 0x71:         /* LD (IX+dd),C */
         adr = IX + (uint32_t)((signed char) GetBYTE_pp(PC));
         WZ = adr;
         PutBYTE(adr, lreg(BC));
         break;
      case 0x72:         /* LD (IX+dd),D */
         adr = IX + (uint32_t)((signed char) GetBYTE_pp(PC));
         WZ = adr;
         PutBYTE(adr, hreg(DE));
         break;
      case 0x73:         /* LD (IX+dd),E */
         adr = IX + (uint32_t)((signed char) GetBYTE_pp(PC));
         WZ = adr;
         PutBYTE(adr, lreg(DE));
         break;
      case 0x74:         /* LD (IX+dd),H */
         adr = IX + (uint32_t)((signed char) GetBYTE_pp(PC));
         WZ = adr;
         PutBYTE(adr, hreg(HL));
         break;
      case 0x75:         /* LD (IX+dd),L */
         adr = IX + (uint32_t)((signed char) GetBYTE_pp(PC));
         WZ = adr;
         PutBYTE(adr, lreg(HL));
         break;
      case 0x77:         /* LD (IX+dd),A */
         adr = IX + (uint32_t)((signed char) GetBYTE_pp(PC));
         WZ = adr;
         PutBYTE(adr, hreg(AF));
         break;
      case 0x7C:         /* LD A,IXH */
         Sethreg(AF, hreg(IX));
         break;
      case 0x7D:         /* LD A,IXL */
         Sethreg(AF, lreg(IX));
         break;
      case 0x7E:         /* LD A,(IX+dd) */
         adr = IX + (uint32_t)((signed char) GetBYTE_pp(PC));
         WZ = adr;
         Sethreg(AF, GetBYTE(adr));
         break;
      case 0x84:         /* ADD A,IXH */
         temp = hreg(IX);
         acu = hreg(AF);
         sum = acu + temp;
         cbits = acu ^ temp ^ sum;
         SET_FLAG_ADC(sum,cbits);
         break;
      case 0x85:         /* ADD A,IXL */
         temp = lreg(IX);
         acu = hreg(AF);
         sum = acu + temp;
         cbits = acu ^ temp ^ sum;
         SET_FLAG_ADC(sum,cbits);
         break;
      case 0x86:         /* ADD A,(IX+dd) */
         adr = IX + (uint32_t)((signed char) GetBYTE_pp(PC));
         WZ = adr;
         temp = GetBYTE(adr);
         acu = hreg(AF);
         sum = acu + temp;
         cbits = acu ^ temp ^ sum;
         SET_FLAG_ADC(sum,cbits);
         break;
      case 0x8C:         /* ADC A,IXH */
         temp = hreg(IX);
         acu = hreg(AF);
         sum = acu + temp + TSTFLAG(C);
         cbits = acu ^ temp ^ sum;
         SET_FLAG_ADC(sum,cbits);
         break;
      case 0x8D:         /* ADC A,IXL */
         temp = lreg(IX);
         acu = hreg(AF);
         sum = acu + temp + TSTFLAG(C);
         cbits = acu ^ temp ^ sum;
         SET_FLAG_ADC(sum,cbits);
         break;
      case 0x8E:         /* ADC A,(IX+dd) */
         adr = IX + (uint32_t)((signed char) GetBYTE_pp(PC));
         WZ = adr;
         temp = GetBYTE(adr);
         acu = hreg(AF);
         sum = acu + temp + TSTFLAG(C);
         cbits = acu ^ temp ^ sum;
         SET_FLAG_ADC(sum,cbits);
         break;
      case 0x94:         /* SUB IXH */
         temp = hreg(IX);
         acu = hreg(AF);
         sum = acu - temp;
         cbits = acu ^ temp ^ sum;
         SET_FLAG_SBC(sum,cbits);
         break;
      case 0x95:         /* SUB IXL */
         temp = lreg(IX);
         acu = hreg(AF);
         sum = acu - temp;
         cbits = acu ^ temp ^ sum;
         SET_FLAG_SBC(sum,cbits);
         break;
      case 0x96:         /* SUB (IX+dd) */
         adr = IX + (uint32_t)((signed char) GetBYTE_pp(PC));
         WZ = adr;
         temp = GetBYTE(adr);
         acu = hreg(AF);
         sum = acu - temp;
         cbits = acu ^ temp ^ sum;
         SET_FLAG_SBC(sum,cbits);
         break;
      case 0x9C:         /* SBC A,IXH */
         temp = hreg(IX);
         acu = hreg(AF);
         sum = acu - temp - TSTFLAG(C);
         cbits = acu ^ temp ^ sum;
         SET_FLAG_SBC(sum,cbits);
         break;
      case 0x9D:         /* SBC A,IXL */
         temp = lreg(IX);
         acu = hreg(AF);
         sum = acu - temp - TSTFLAG(C);
         cbits = acu ^ temp ^ sum;
         SET_FLAG_SBC(sum,cbits);
         break;
      case 0x9E:         /* SBC A,(IX+dd) */
         adr = IX + (uint32_t)((signed char) GetBYTE_pp(PC));
         WZ = adr;
         temp = GetBYTE(adr);
         acu = hreg(AF);
         sum = acu - temp - TSTFLAG(C);
         cbits = acu ^ temp ^ sum;
         SET_FLAG_SBC(sum,cbits);
         break;
      case 0xA4:         /* AND IXH */
         sum = ((AF & (IX)) >> 8) & 0xff;
         AF = (sum << 8) | (sum & 0xa8) |
            (uint32_t)((sum == 0) << 6) | 0x10 | partab[sum];
         break;
      case 0xA5:         /* AND IXL */
         sum = ((AF >> 8) & IX) & 0xff;
         AF = (sum << 8) | (sum & 0xa8) | 0x10 |
            (uint32_t)((sum == 0) << 6) | partab[sum];
         break;
      case 0xA6:         /* AND (IX+dd) */
         adr = IX + (uint32_t)((signed char) GetBYTE_pp(PC));
         WZ = adr;
         sum = ((AF >> 8) & GetBYTE(adr)) & 0xff;
         AF = (uint32_t)(sum << 8) | (sum & 0xa8) | 0x10 |
            (uint32_t)((sum == 0) << 6) | partab[sum];
         break;
      case 0xAC:         /* XOR IXH */
         sum = ((AF ^ (IX)) >> 8) & 0xff;
         AF = (sum << 8) | (sum & 0xa8) | (uint32_t)((sum == 0) << 6) | partab[sum];
         break;
      case 0xAD:         /* XOR IXL */
         sum = ((AF >> 8) ^ IX) & 0xff;
         AF = (sum << 8) | (sum & 0xa8) | (uint32_t)((sum == 0) << 6) | partab[sum];
         break;
      case 0xAE:         /* XOR (IX+dd) */
         adr = IX + (uint32_t)((signed char) GetBYTE_pp(PC));
         WZ = adr;
         sum = ((AF >> 8) ^ GetBYTE(adr)) & 0xff;
         AF = (sum << 8) | (sum & 0xa8) | (uint32_t)((sum == 0) << 6) | partab[sum];
         break;
      case 0xB4:         /* OR IXH */
         sum = ((AF | (IX)) >> 8) & 0xff;
         AF = (sum << 8) | (sum & 0xa8) | (uint32_t)((sum == 0) << 6) | partab[sum];
         break;
      case 0xB5:         /* OR IXL */
         sum = ((AF >> 8) | IX) & 0xff;
         AF = (sum << 8) | (sum & 0xa8) | (uint32_t)((sum == 0) << 6) | partab[sum];
         break;
      case 0xB6:         /* OR (IX+dd) */
         adr = IX + (uint32_t)((signed char) GetBYTE_pp(PC));
         WZ = adr;
         sum = ((AF >> 8) | GetBYTE(adr)) & 0xff;
         AF = (sum << 8) | (sum & 0xa8) | (uint32_t)((sum == 0) << 6) | partab[sum];
         break;
      case 0xBC:         /* CP IXH */
         temp = hreg(IX);
         AF = (AF & (uint32_t)~0x28) | (temp & 0x28);
         acu = hreg(AF);
         sum = acu - temp;
         cbits = acu ^ temp ^ sum;
         SET_FLAG_CP(temp,sum,cbits);
         break;
      case 0xBD:         /* CP IXL */
         temp = lreg(IX);
         AF = (AF & (uint32_t)~0x28) | (temp & 0x28);
         acu = hreg(AF);
         sum = acu - temp;
         cbits = acu ^ temp ^ sum;
         SET_FLAG_CP(temp,sum,cbits);
         break;
      case 0xBE:         /* CP (IX+dd) */
         adr = IX + (uint32_t)((signed char) GetBYTE_pp(PC));
         WZ = adr;
         temp = GetBYTE(adr);
         AF = (AF & (uint32_t)~0x28) | (temp & 0x28);
         acu = hreg(AF);
         sum = acu - temp;
         cbits = acu ^ temp ^ sum;
         SET_FLAG_CP(temp,sum,cbits);
         break;
      case 0xCB:         /* CB prefix */
         FO = 0xcb;
         adr = IX + (uint32_t)((signed char) GetBYTE_pp(PC));
         WZ = adr;
         op = GetBYTE_pp(PC);
         acu = GetBYTE(adr);
         switch (op & 0xc0) {
         /*
          * Use default to suppress compiler warning: "warning:
          * 'temp' may be used uninitialized in this function"
          */
         default:
         case 0x00:      /* shift/rotate */
            switch (op & 0x38) {
            /*
             * Use default: to suppress compiler warning
             * about 'temp' being used uninitialized
             */
            default:
            case 0x00:   /* RLC */
               temp = (uint32_t)(acu << 1) | (acu >> 7);
               cbits = temp & 1;
               goto cbshflg2;
            case 0x08:   /* RRC */
               temp = (acu >> 1) | (uint32_t)(acu << 7);
               cbits = temp & 0x80;
               goto cbshflg2;
            case 0x10:   /* RL */
               temp = (uint32_t)(acu << 1) | TSTFLAG(C);
               cbits = acu & 0x80;
               goto cbshflg2;
            case 0x18:   /* RR */
               temp = (acu >> 1) | (uint32_t)(TSTFLAG(C) << 7);
               cbits = acu & 1;
               goto cbshflg2;
            case 0x20:   /* SLA */
               temp = acu << 1;
               cbits = acu & 0x80;
               goto cbshflg2;
            case 0x28:   /* SRA */
               temp = (acu >> 1) | (acu & 0x80);
               cbits = acu & 1;
               goto cbshflg2;
            case 0x30:   /* SLIA */
               temp = (acu << 1) | 1;
               cbits = acu & 0x80;
               goto cbshflg2;
            case 0x38:   /* SRL */
               temp = acu >> 1;
               cbits = acu & 1;
            cbshflg2:
               AF = (AF & (uint32_t)~0xff) | (temp & 0xa8) |
                  ((temp & 0xff)?0:(1<< 6)) |
                  parity(temp) | (cbits?1:0);
            }
            break;
         case 0x40:      /* BIT */
            if (acu & (1 << ((op >> 3) & 7)))
               AF = (AF & (uint32_t)~0xfe) | 0x10 |
               (uint32_t)(((op & 0x38) == 0x38) << 7);
            else
               AF = (AF & (uint32_t)~0xfe) | 0x54;
            AF |= (WZ >> 8) & 0x28;
            temp = acu;
            break;
         case 0x80:      /* RES */
            temp = acu & (uint32_t)~(1 << ((op >> 3) & 7));
            break;
         case 0xc0:      /* SET */
            temp = acu | (1 << ((op >> 3) & 7));
            break;
         }
         if ((op & 0xc0) != 0x40) {
            PutBYTE(adr, temp);
            switch (op & 7) {
            case 0: Sethreg(BC, temp); break;
            case 1: Setlreg(BC, temp); break;
            case 2: Sethreg(DE, temp); break;
            case 3: Setlreg(DE, temp); break;
            case 4: Sethreg(HL, temp); break;
            case 5: Setlreg(HL, temp); break;
            case 7: Sethreg(AF, temp); break;
            }
         }
         break;
      case 0xE1:         /* POP IX */
         POP(IX);
         break;
      case 0xE3:         /* EX (SP),IX */
         temp = IX; POP(IX); PUSH(temp); WZ = IX;
         break;
      case 0xE5:         /* PUSH IX */
         PUSH(IX);
         break;
      case 0xE9:         /* JP (IX) */
         PC = IX;
         break;
      case 0xF9:         /* LD SP,IX */
         SP = IX;
         break;
      default: PC--; RC--; CONT = 1;      /* the prefix has no effect */
      }
      break;
   case 0xDE:         /* SBC A,nn */
      temp = GetBYTE_pp(PC);
      acu = hreg(AF);
      sum = acu - temp - TSTFLAG(C);
      cbits = acu ^ temp ^ sum;
      SET_FLAG_SBC(sum,cbits);
      break;
   case 0xDF:         /* RST 18H */
      PUSH(PC); PC = 0x18; WZ = PC;
      break;
   case 0xE0:         /* RET PO */
      if (!TSTFLAG(P)) { POP(PC); WZ = PC; }
      break;
   case 0xE1:         /* POP HL */
      POP(HL);
      break;
   case 0xE2:         /* JP PO,nnnn */
      JPC(!TSTFLAG(P));
      break;
   case 0xE3:         /* EX (SP),HL */
      temp = HL; POP(HL); PUSH(temp); WZ = HL;
      break;
   case 0xE4:         /* CALL PO,nnnn */
      CALLC(!TSTFLAG(P));
      break;
   case 0xE5:         /* PUSH HL */
      PUSH(HL);
      break;
   case 0xE6:         /* AND nn */
      sum = ((AF >> 8) & GetBYTE_pp(PC)) & 0xff;
      AF = (uint32_t)(sum << 8) | (sum & 0xa8) | 0x10 |
         (uint32_t)((sum == 0) << 6) | partab[sum];
      break;
   case 0xE7:         /* RST 20H */
      PUSH(PC); PC = 0x20; WZ = PC;
      break;
   case 0xE8:         /* RET PE */
      if (TSTFLAG(P)) { POP(PC); WZ = PC; }
      break;
   case 0xE9:         /* JP (HL) */
      PC = HL;
      break;
   case 0xEA:         /* JP PE,nnnn */
      JPC(TSTFLAG(P));
      break;
   case 0xEB:         /* EX DE,HL */
      temp = HL; HL = DE; DE = temp;
      break;
   case 0xEC:         /* CALL PE,nnnn */
      CALLC(TSTFLAG(P));
      break;
   case 0xED:         /* ED prefix */
      RC++;
      switch (op = GetBYTE_pp(PC)) {
      case 0x40:         /* IN B,(C) */
         WZ = BC + 1;
         temp = Input(BC);
         Sethreg(BC, temp);
         AF = (AF & (uint32_t)~0xfe) | (temp & 0xa8) |
            (uint32_t)(((temp & 0xff) == 0) << 6) |
            parity(temp);
         break;
      case 0x41:         /* OUT (C),B */
         WZ = BC + 1;
         Output(BC, hreg(BC));
         break;
      case 0x42:         /* SBC HL,BC */
         HL &= 0xffff;
         BC &= 0xffff;
         WZ = HL + 1;
         sum = HL - BC - TSTFLAG(C);
         cbits = (HL ^ BC ^ sum) >> 8;
         HL = sum;
         AF = (AF & (uint32_t)~0xff) | ((sum >> 8) & 0xa8) |
            (uint32_t)(((sum & 0xffff) == 0) << 6) |
            (((cbits >> 6) ^ (cbits >> 5)) & 4) |
            (cbits & 0x10) | 2 | ((cbits >> 8) & 1);
         break;
      case 0x43:         /* LD (nnnn),BC */
         temp = GetWORD(PC); WZ = temp + 1;
         PutWORD(temp, BC);
         PC += 2;
         break;
      case 0x44:         /* NEG */
      case 0x4C:
      case 0x54:
      case 0x5C:
      case 0x64:
      case 0x6C:
      case 0x74:
      case 0x7C:
         temp = hreg(AF);
         AF = (-(AF & 0xff00) & 0xff00);
         AF |= ((AF >> 8) & 0xa8) | (uint32_t)(((AF & 0xff00) == 0) << 6) |
            (uint32_t)(((temp & 0x0f) != 0) << 4) | (uint32_t)((temp == 0x80) << 2) |
            2 | (temp?1:0);
         break;
      case 0x45:         /* RETN */
      case 0x4D:         /* RETI - functionally identical to RETN */
      case 0x55:
      case 0x5D:
      case 0x65:
      case 0x6D:
      case 0x75:
      case 0x7D:
         IFF = (IFF & 2) ? 3 : 0;
         POP(PC);
         WZ = PC;
         break;
      case 0x46:         /* IM 0 */
      case 0x4E:
      case 0x66:
      case 0x6E:
         im = 0;
         break;
      case 0x47:         /* LD I,A */
         ir = (WORD)((ir & 255) | (AF & (uint32_t)~255));
         break;
      case 0x48:         /* IN C,(C) */
         WZ = BC + 1;
         temp = Input(BC);
         Setlreg(BC, temp);
         AF = (AF & (uint32_t)~0xfe) | (temp & 0xa8) |
            (uint32_t)(((temp & 0xff) == 0) << 6) |
            parity(temp);
         break;
      case 0x49:         /* OUT (C),C */
         WZ = BC + 1;
         Output(BC, lreg(BC));
         break;
      case 0x4A:         /* ADC HL,BC */
         HL &= 0xffff;
         BC &= 0xffff;
         WZ = HL + 1;
         sum = HL + BC + TSTFLAG(C);
         cbits = (HL ^ BC ^ sum) >> 8;
         HL = sum;
         AF = (AF & (uint32_t)~0xff) | ((sum >> 8) & 0xa8) |
            (uint32_t)(((sum & 0xffff) == 0) << 6) |
            (((cbits >> 6) ^ (cbits >> 5)) & 4) |
            (cbits & 0x10) | ((cbits >> 8) & 1);
         break;
      case 0x4B:         /* LD BC,(nnnn) */
         temp = GetWORD(PC); WZ = temp + 1;
         BC = GetWORD(temp);
         PC += 2;
         break;
      case 0x4F:         /* LD R,A */
         ir = (WORD)((ir & (WORD)~255) | ((AF >> 8) & 255));
         RC = 0;
         break;
      case 0x50:         /* IN D,(C) */
         WZ = BC + 1;
         temp = Input(BC);
         Sethreg(DE, temp);
         AF = (AF & (uint32_t)~0xfe) | (temp & 0xa8) |
            (uint32_t)(((temp & 0xff) == 0) << 6) |
            parity(temp);
         break;
      case 0x51:         /* OUT (C),D */
         WZ = BC + 1;
         Output(BC, hreg(DE));
         break;
      case 0x52:         /* SBC HL,DE */
         HL &= 0xffff;
         DE &= 0xffff;
         WZ = HL + 1;
         sum = HL - DE - TSTFLAG(C);
         cbits = (HL ^ DE ^ sum) >> 8;
         HL = sum;
         AF = (AF & (uint32_t)~0xff) | ((sum >> 8) & 0xa8) |
            (uint32_t)(((sum & 0xffff) == 0) << 6) |
            (((cbits >> 6) ^ (cbits >> 5)) & 4) |
            (cbits & 0x10) | 2 | ((cbits >> 8) & 1);
         break;
      case 0x53:         /* LD (nnnn),DE */
         temp = GetWORD(PC); WZ = temp + 1;
         PutWORD(temp, DE);
         PC += 2;
         break;
      case 0x56:         /* IM 1 */
      case 0x76:
         im = 1;
         break;
      case 0x57:         /* LD A,I */
         AF = (AF & 0x01) | (ir & (uint32_t)~255) | ((ir >> 8) & 0xa8) | (uint32_t)(((ir & ~255) == 0) << 6) | ((IFF & 2) << 1);
         PF = 1;
         break;
      case 0x58:         /* IN E,(C) */
         WZ = BC + 1;
         temp = Input(BC);
         Setlreg(DE, temp);
         AF = (AF & (uint32_t)~0xfe) | (temp & 0xa8) |
            (uint32_t)(((temp & 0xff) == 0) << 6) |
            parity(temp);
         break;
      case 0x59:         /* OUT (C),E */
         WZ = BC + 1;
         Output(BC, lreg(DE));
         break;
      case 0x5A:         /* ADC HL,DE */
         HL &= 0xffff;
         DE &= 0xffff;
         WZ = HL + 1;
         sum = HL + DE + TSTFLAG(C);
         cbits = (HL ^ DE ^ sum) >> 8;
         HL = sum;
         AF = (AF & (uint32_t)~0xff) | ((sum >> 8) & 0xa8) |
            (uint32_t)(((sum & 0xffff) == 0) << 6) |
            (((cbits >> 6) ^ (cbits >> 5)) & 4) |
            (cbits & 0x10) | ((cbits >> 8) & 1);
         break;
      case 0x5B:         /* LD DE,(nnnn) */
         temp = GetWORD(PC); WZ = temp + 1;
         DE = GetWORD(temp);
         PC += 2;
         break;
      case 0x5E:         /* IM 2 */
      case 0x7E:
         im = 2;
         break;
      case 0x5F:         /* LD A,R */
         temp = (ir & 0x80) | ((ir + RC) & 0x7f);
         AF = (AF & 0x01) | (uint32_t)(temp << 8) | (temp & 0xa8) | (uint32_t)((temp == 0) << 6) | (uint32_t)((IFF & 2) << 1);
         PF = 1;
         break;
      case 0x60:         /* IN H,(C) */
         WZ = BC + 1;
         temp = Input(BC);
         Sethreg(HL, temp);
         AF = (AF & (uint32_t)~0xfe) | (temp & 0xa8) |
            (uint32_t)(((temp & 0xff) == 0) << 6) |
            parity(temp);
         break;
      case 0x61:         /* OUT (C),H */
         WZ = BC + 1;
         Output(BC, hreg(HL));
         break;
      case 0x62:         /* SBC HL,HL */
         //HL &= 0xffff;
         WZ = HL + 1;
         sum = /*HL - HL*/0 - TSTFLAG(C);
         cbits = (/*HL ^ HL ^*/ sum) >> 8;
         HL = sum;
         AF = (AF & (uint32_t)~0xff) | ((sum >> 8) & 0xa8) |
            (uint32_t)(((sum & 0xffff) == 0) << 6) |
            (((cbits >> 6) ^ (cbits >> 5)) & 4) |
            (cbits & 0x10) | 2 | ((cbits >> 8) & 1);
         break;
      case 0x63:         /* LD (nnnn),HL */
         temp = GetWORD(PC); WZ = temp + 1;
         PutWORD(temp, HL);
         PC += 2;
         break;
      case 0x67:         /* RRD */
         WZ = HL + 1;
         temp = GetBYTE(HL);
         acu = hreg(AF);
         PutBYTE(HL, hdig(temp) | (ldig(acu) << 4));
         acu = (acu & 0xf0) | ldig(temp);
         AF = (acu << 8) | (acu & 0xa8) | (uint32_t)(((acu & 0xff) == 0) << 6) |
            partab[acu] | (AF & 1);
         break;
      case 0x68:         /* IN L,(C) */
         WZ = BC + 1;
         temp = Input(BC);
         Setlreg(HL, temp);
         AF = (AF & (uint32_t)~0xfe) | (temp & 0xa8) |
            (uint32_t)(((temp & 0xff) == 0) << 6) |
            parity(temp);
         break;
      case 0x69:         /* OUT (C),L */
         WZ = BC + 1;
         Output(BC, lreg(HL));
         break;
      case 0x6A:         /* ADC HL,HL */
         HL &= 0xffff;
         WZ = HL + 1;
         sum = HL + HL + TSTFLAG(C);
         cbits = (/*HL ^ HL ^ */sum) >> 8;
         HL = sum;
         AF = (AF & (uint32_t)~0xff) | ((sum >> 8) & 0xa8) |
            (uint32_t)(((sum & 0xffff) == 0) << 6) |
            (((cbits >> 6) ^ (cbits >> 5)) & 4) |
            (cbits & 0x10) | ((cbits >> 8) & 1);
         break;
      case 0x6B:         /* LD HL,(nnnn) */
         temp = GetWORD(PC); WZ = temp + 1;
         HL = GetWORD(temp);
         PC += 2;
         break;
      case 0x6F:         /* RLD */
         WZ = HL + 1;
         temp = GetBYTE(HL);
         acu = hreg(AF);
         PutBYTE(HL, (ldig(temp) << 4) | ldig(acu));
         acu = (acu & 0xf0) | hdig(temp);
         AF = (acu << 8) | (acu & 0xa8) | (uint32_t)(((acu & 0xff) == 0) << 6) |
            partab[acu] | (AF & 1);
         break;
      case 0x70:         /* IN F,(C) */
         WZ = BC + 1;
         temp = Input(BC);
         Setlreg(temp, temp);
         AF = (AF &(uint32_t) ~0xfe) | (temp & 0xa8) |
            (uint32_t)(((temp & 0xff) == 0) << 6) |
            parity(temp);
         break;
      case 0x71:         /* OUT (C),0 */
         WZ = BC + 1;
         Output(BC, 0);
         break;
      case 0x72:         /* SBC HL,SP */
         HL &= 0xffff;
         SP &= 0xffff;
         WZ = HL + 1;
         sum = HL - SP - TSTFLAG(C);
         cbits = (HL ^ SP ^ sum) >> 8;
         HL = sum;
         AF = (AF & (uint32_t)~0xff) | ((sum >> 8) & 0xa8) |
            (uint32_t)(((sum & 0xffff) == 0) << 6) |
            (((cbits >> 6) ^ (cbits >> 5)) & 4) |
            (cbits & 0x10) | 2 | ((cbits >> 8) & 1);
         break;
      case 0x73:         /* LD (nnnn),SP */
         temp = GetWORD(PC); WZ = temp + 1;
         PutWORD(temp, SP);
         PC += 2;
         break;
      case 0x78:         /* IN A,(C) */
         WZ = BC + 1;
         temp = Input(BC);
         Sethreg(AF, temp);
         AF = (AF & (uint32_t)~0xfe) | (temp & 0xa8) |
            (uint32_t)(((temp & 0xff) == 0) << 6) |
            parity(temp);
         break;
      case 0x79:         /* OUT (C),A */
         WZ = BC + 1;
         Output(BC, hreg(AF));
         break;
      case 0x7A:         /* ADC HL,SP */
         HL &= 0xffff;
         SP &= 0xffff;
         WZ = HL + 1;
         sum = HL + SP + TSTFLAG(C);
         cbits = (HL ^ SP ^ sum) >> 8;
         HL = sum;
         AF = (AF & (uint32_t)~0xff) | ((sum >> 8) & 0xa8) |
            (uint32_t)(((sum & 0xffff) == 0) << 6) |
            (((cbits >> 6) ^ (cbits >> 5)) & 4) |
            (cbits & 0x10) | ((cbits >> 8) & 1);
         break;
      case 0x7B:         /* LD SP,(nnnn) */
         temp = GetWORD(PC); WZ = temp + 1;
         SP = GetWORD(temp);
         PC += 2;
         break;
      case 0xA0:         /* LDI */
         acu = GetBYTE_pp(HL);
         PutBYTE_pp(DE, acu);
         acu += hreg(AF);
         AF = (AF & (uint32_t)~0x3e) | (acu & 8) | (uint32_t)((acu & 2) << 4) |
            (uint32_t)(((--BC & 0xffff) != 0) << 2);
         break;
      case 0xA1:         /* CPI */
         acu = hreg(AF);
         temp = GetBYTE_pp(HL);
         sum = acu - temp;
         cbits = acu ^ temp ^ sum;
         AF = (AF & (uint32_t)~0xfe) | (sum & 0x80) | ((sum & 0xff)?0:1<<6) |
            (uint32_t)(((sum - ((cbits&16)>>4))&2) << 4) | (cbits & 16) |
            ((sum - ((cbits >> 4) & 1)) & 8) |
            ((--BC & 0xffff)?(1<<2):0 ) | 2;
         if ((sum & 15) == 8 && (cbits & 16) != 0)
            AF &= (uint32_t)~8;
         break;
      case 0xA2:         /* INI */
         PutBYTE(HL, Input(BC)); ++HL;
         Sethreg(BC, hreg(BC) - 1);
//         SETFLAG(N, 1);
//         SETFLAG(Z, hreg(BC) == 0);
         temp = hreg(BC);
         AF = (AF & (uint32_t)~0xff) | (temp & 0xbb) |
            (uint32_t)(((temp & 0xff) == 0) << 6) |
            (uint32_t)((temp == 0x7f) << 2);   // Not exact, but close
         break;
      case 0xA3:         /* OUTI */
         Output(BC, GetBYTE(HL)); ++HL;
         Sethreg(BC, hreg(BC) - 1);
//         SETFLAG(N, 1);
//         SETFLAG(Z, hreg(BC) == 0);
         temp = hreg(BC);
         AF = (AF & (uint32_t)~0xff) | (temp & 0xbb) |
            (uint32_t)(((temp & 0xff) == 0) << 6) |
            (uint32_t)((temp == 0x7f) << 2);   // Not exact, but close
         break;
      case 0xA8:         /* LDD */
         acu = GetBYTE_mm(HL);
         PutBYTE_mm(DE, acu);
         acu += hreg(AF);
         AF = (AF & (uint32_t)~0x3e) | (acu & 8) | (uint32_t)((acu & 2) << 4) |
            (uint32_t)(((--BC & 0xffff) != 0) << 2);
         break;
      case 0xA9:         /* CPD */
         acu = hreg(AF);
         temp = GetBYTE_mm(HL);
         sum = acu - temp;
         cbits = acu ^ temp ^ sum;
         AF = (AF & (uint32_t)~0xfe) | (sum & 0x80) | ((sum & 0xff)?0:1<< 6) |
            (uint32_t)(((sum - ((cbits&16)>>4))&2) << 4) | (cbits & 16) |
            (uint32_t)((sum - ((cbits >> 4) & 1)) & 8) |
            ((--BC & 0xffff)?(1<<2):0) | 2;
         if ((sum & 15) == 8 && (cbits & 16) != 0)
            AF &= (uint32_t)~8;
         break;
      case 0xAA:         /* IND */
         PutBYTE(HL, Input(BC)); --HL;
         Sethreg(BC, hreg(BC) - 1);
//         SETFLAG(N, 1);
//         SETFLAG(Z, lreg(BC) == 0);
         temp = hreg(BC);
         AF = (AF & (uint32_t)~0xff) | (temp & 0xbb) |
            (uint32_t)(((temp & 0xff) == 0) << 6) |
            (uint32_t)((temp == 0x7f) << 2);   // Not exact, but close
         break;
      case 0xAB:         /* OUTD */
         Output(BC, GetBYTE(HL)); --HL;
         Sethreg(BC, hreg(BC) - 1);
//         SETFLAG(N, 1);
//         SETFLAG(Z, lreg(BC) == 0);
         temp = hreg(BC);
         AF = (AF & (uint32_t)~0xff) | (temp & 0xbb) |
            (uint32_t)(((temp & 0xff) == 0) << 6) |
            (uint32_t)((temp == 0x7f) << 2);   // Not exact, but close
         break;
      case 0xB0:         /* LDIR */
         BC &= 0xffff;
         if (BC == 0) BC |= 0x10000;
         do {
            acu = GetBYTE_pp(HL);
            PutBYTE_pp(DE, acu);
         } while (--BC);
         acu += hreg(AF);
         AF = (AF & (uint32_t)~0x3e) | (acu & 8) | (uint32_t)((acu & 2) << 4);
         break;
      case 0xB1:         /* CPIR */
         acu = hreg(AF);
         BC &= 0xffff;
         if (BC == 0) BC |= 0x10000;
         do {
            temp = GetBYTE_pp(HL);
            op = --BC != 0;
            sum = acu - temp;
         } while (op && sum != 0);
         cbits = acu ^ temp ^ sum;
         AF = (AF & (uint32_t)~0xfe) | (sum & 0x80) | (uint32_t)(!(sum & 0xff) << 6) |
            (((sum - ((cbits&16)>>4))&2) << 4) |
            (cbits & 16) | ((sum - ((cbits >> 4) & 1)) & 8) |
            op << 2 | 2;
         if ((sum & 15) == 8 && (cbits & 16) != 0)
            AF &= (uint32_t)~8;
         break;
      case 0xB2:         /* INIR */
         temp = hreg(BC);
         if (temp == 0) temp |= 0x100;
         do {
            PutBYTE(HL, Input(BC)); ++HL; BC-=0x100;
         } while (--temp);
//         Sethreg(BC, 0);
//         SETFLAG(N, 1);
//         SETFLAG(Z, 1);
         AF = (AF & (uint32_t)~0xff) | 0x42;   // Not exact, but close
         break;
      case 0xB3:         /* OTIR */
         temp = hreg(BC);
         if (temp == 0) temp |= 0x100;
         do {
            Output(BC, GetBYTE(HL)); ++HL; BC-=0x100;
         } while (--temp);
//         Sethreg(BC, 0);
//         SETFLAG(N, 1);
//         SETFLAG(Z, 1);
         AF = (AF & (uint32_t)~0xff) | 0x42;   // Not exact, but close
         break;
      case 0xB8:         /* LDDR */
         BC &= 0xffff;
         if (BC == 0) BC |= 0x10000;
         do {
            acu = GetBYTE_mm(HL);
            PutBYTE_mm(DE, acu);
         } while (--BC);
         acu += hreg(AF);
         AF = (AF & (uint32_t)~0x3e) | (acu & 8) | (uint32_t)((acu & 2) << 4);
         break;
      case 0xB9:         /* CPDR */
         acu = hreg(AF);
         BC &= 0xffff;
         if (BC == 0) BC |= 0x10000;
         do {
            temp = GetBYTE_mm(HL);
            op = --BC != 0;
            sum = acu - temp;
         } while (op && sum != 0);
         cbits = acu ^ temp ^ sum;
         AF = (AF & (uint32_t)~0xfe) | (sum & 0x80) | (uint32_t)(!(sum & 0xff) << 6) |
            (((sum - ((cbits&16)>>4))&2) << 4) |
            (cbits & 16) | ((sum - ((cbits >> 4) & 1)) & 8) |
            op << 2 | 2;
         if ((sum & 15) == 8 && (cbits & 16) != 0)
            AF &= (uint32_t)~8;
         break;
      case 0xBA:         /* INDR */
         temp = hreg(BC);
         if (temp == 0) temp |= 0x100;
         do {
            PutBYTE(HL, Input(BC)); --HL; BC-=0x100;
         } while (--temp);
//         Sethreg(BC, 0);
//         SETFLAG(N, 1);
//         SETFLAG(Z, 1);
         AF = (AF & (uint32_t)~0xff) | 0x42;   // Not exact, but close
         break;
      case 0xBB:         /* OTDR */
         temp = hreg(BC);
         if (temp == 0) temp |= 0x100;
         do {
            Output(BC, GetBYTE(HL)); --HL; BC-=0x100;
         } while (--temp);
//         Sethreg(BC, 0);
//         SETFLAG(N, 1);
//         SETFLAG(Z, 1);
         AF = (AF & (uint32_t)~0xff) | 0x42;   // Not exact, but close
         break;
      default: break;      /* two-byte no-operation */
      }
      break;
   case 0xEE:         /* XOR nn */
      sum = ((AF >> 8) ^ GetBYTE_pp(PC)) & 0xff;
      AF = (sum << 8) | (sum & 0xa8) | (uint32_t)((sum == 0) << 6) | partab[sum];
      break;
   case 0xEF:         /* RST 28H */
      PUSH(PC); PC = 0x28; WZ = PC;
      break;
   case 0xF0:         /* RET P */
      if (!TSTFLAG(S)) { POP(PC); WZ = PC; }
      break;
   case 0xF1:         /* POP AF */
      POP(AF);
      break;
   case 0xF2:         /* JP P,nnnn */
      JPC(!TSTFLAG(S));
      break;
   case 0xF3:         /* DI */
      IFF = 0;
      break;
   case 0xF4:         /* CALL P,nnnn */
      CALLC(!TSTFLAG(S));
      break;
   case 0xF5:         /* PUSH AF */
      PUSH(AF);
      break;
   case 0xF6:         /* OR nn */
      sum = ((AF >> 8) | GetBYTE_pp(PC)) & 0xff;
      AF = (sum << 8) | (sum & 0xa8) | (uint32_t)((sum == 0) << 6) | partab[sum];
      break;
   case 0xF7:         /* RST 30H */
      PUSH(PC); PC = 0x30; WZ = PC;
      break;
   case 0xF8:         /* RET M */
      if (TSTFLAG(S)) { POP(PC); WZ = PC; }
      break;
   case 0xF9:         /* LD SP,HL */
      SP = HL;
      break;
   case 0xFA:         /* JP M,nnnn */
      JPC(TSTFLAG(S));
      break;
   case 0xFB:         /* EI */
      IFF = 3;
      EIF = 1;
      break;
   case 0xFC:         /* CALL M,nnnn */
      CALLC(TSTFLAG(S));
      break;
   case 0xFD:         /* FD prefix */
      RC++;
      switch (op = GetBYTE_pp(PC)) {
      case 0x09:         /* ADD IY,BC */
         IY &= 0xffff;
         BC &= 0xffff;
         WZ = IY + 1;
         sum = IY + BC;
         cbits = (IY ^ BC ^ sum) >> 8;
         IY = sum;
         AF = (AF & ~0x3bu) | ((sum >> 8) & 0x28) |
            (cbits & 0x10) | ((cbits >> 8) & 1);
         break;
      case 0x19:         /* ADD IY,DE */
         IY &= 0xffff;
         DE &= 0xffff;
         WZ = IY + 1;
         sum = IY + DE;
         cbits = (IY ^ DE ^ sum) >> 8;
         IY = sum;
         AF = (AF & ~0x3bu) | ((sum >> 8) & 0x28) |
            (cbits & 0x10) | ((cbits >> 8) & 1);
         break;
      case 0x21:         /* LD IY,nnnn */
         IY = GetWORD(PC);
         PC += 2;
         break;
      case 0x22:         /* LD (nnnn),IY */
         temp = GetWORD(PC); WZ = temp + 1;
         PutWORD(temp, IY);
         PC += 2;
         break;
      case 0x23:         /* INC IY */
         ++IY;
         break;
      case 0x24:         /* INC IYH */
         IY += 0x100;
         temp = hreg(IY);
         SET_FLAG_INC(temp);
         break;
      case 0x25:         /* DEC IYH */
         IY -= 0x100;
         temp = hreg(IY);
         SET_FLAG_DEC(temp);
         break;
      case 0x26:         /* LD IYH,nn */
         Sethreg(IY, GetBYTE_pp(PC));
         break;
      case 0x29:         /* ADD IY,IY */
         IY &= 0xffff;
         WZ = IY + 1;
         sum = IY + IY;
         cbits = (/*IY ^ IY ^ */sum) >> 8;
         IY = sum;
         AF = (AF & ~0x3bu) | ((sum >> 8) & 0x28) |
            (cbits & 0x10) | ((cbits >> 8) & 1);
         break;
      case 0x2A:         /* LD IY,(nnnn) */
         temp = GetWORD(PC); WZ = temp + 1;
         IY = GetWORD(temp);
         PC += 2;
         break;
      case 0x2B:         /* DEC IY */
         --IY;
         break;
      case 0x2C:         /* INC IYL */
         temp = lreg(IY)+1;
         Setlreg(IY, temp);
         SET_FLAG_INC(temp);
         break;
      case 0x2D:         /* DEC IYL */
         temp = lreg(IY)-1;
         Setlreg(IY, temp);
         SET_FLAG_DEC(temp);
         break;
      case 0x2E:         /* LD IYL,nn */
         Setlreg(IY, GetBYTE_pp(PC));
         break;
      case 0x34:         /* INC (IY+dd) */
         adr = IY + (uint16_t)((signed char) GetBYTE_pp(PC));
         WZ = adr;
         temp = GetBYTE(adr)+1;
         PutBYTE(adr, temp);
         SET_FLAG_INC(temp);
         break;
      case 0x35:         /* DEC (IY+dd) */
         adr = IY + (uint16_t)((signed char) GetBYTE_pp(PC));
         WZ = adr;
         temp = GetBYTE(adr)-1;
         PutBYTE(adr, temp);
         SET_FLAG_DEC(temp);
         break;
      case 0x36:         /* LD (IY+dd),nn */
         adr = IY + (uint16_t)((signed char) GetBYTE_pp(PC));
         WZ = adr;
         PutBYTE(adr, GetBYTE_pp(PC));
         break;
      case 0x39:         /* ADD IY,SP */
         IY &= 0xffff;
         SP &= 0xffff;
         WZ = IY + 1;
         sum = IY + SP;
         cbits = (IY ^ SP ^ sum) >> 8;
         IY = sum;
         AF = (AF & ~0x3bu) | ((sum >> 8) & 0x28) |
            (cbits & 0x10) | ((cbits >> 8) & 1);
         break;
      case 0x44:         /* LD B,IYH */
         Sethreg(BC, hreg(IY));
         break;
      case 0x45:         /* LD B,IYL */
         Sethreg(BC, lreg(IY));
         break;
      case 0x46:         /* LD B,(IY+dd) */
         adr = IY + (uint16_t)((signed char) GetBYTE_pp(PC));
         WZ = adr;
         Sethreg(BC, GetBYTE(adr));
         break;
      case 0x4C:         /* LD C,IYH */
         Setlreg(BC, hreg(IY));
         break;
      case 0x4D:         /* LD C,IYL */
         Setlreg(BC, lreg(IY));
         break;
      case 0x4E:         /* LD C,(IY+dd) */
         adr = IY + (uint16_t)((signed char) GetBYTE_pp(PC));
         WZ = adr;
         Setlreg(BC, GetBYTE(adr));
         break;
      case 0x54:         /* LD D,IYH */
         Sethreg(DE, hreg(IY));
         break;
      case 0x55:         /* LD D,IYL */
         Sethreg(DE, lreg(IY));
         break;
      case 0x56:         /* LD D,(IY+dd) */
         adr = IY + (uint16_t)((signed char) GetBYTE_pp(PC));
         WZ = adr;
         Sethreg(DE, GetBYTE(adr));
         break;
      case 0x5C:         /* LD E,H */
         Setlreg(DE, hreg(IY));
         break;
      case 0x5D:         /* LD E,L */
         Setlreg(DE, lreg(IY));
         break;
      case 0x5E:         /* LD E,(IY+dd) */
         adr = IY + (uint16_t)((signed char) GetBYTE_pp(PC));
         WZ = adr;
         Setlreg(DE, GetBYTE(adr));
         break;
      case 0x60:         /* LD IYH,B */
         Sethreg(IY, hreg(BC));
         break;
      case 0x61:         /* LD IYH,C */
         Sethreg(IY, lreg(BC));
         break;
      case 0x62:         /* LD IYH,D */
         Sethreg(IY, hreg(DE));
         break;
      case 0x63:         /* LD IYH,E */
         Sethreg(IY, lreg(DE));
         break;
      case 0x64:         /* LD IYH,IYH */
         /* nop */
         break;
      case 0x65:         /* LD IYH,IYL */
         Sethreg(IY, lreg(IY));
         break;
      case 0x66:         /* LD H,(IY+dd) */
         adr = IY + (uint16_t)((signed char) GetBYTE_pp(PC));
         WZ = adr;
         Sethreg(HL, GetBYTE(adr));
         break;
      case 0x67:         /* LD IYH,A */
         Sethreg(IY, hreg(AF));
         break;
      case 0x68:         /* LD IYL,B */
         Setlreg(IY, hreg(BC));
         break;
      case 0x69:         /* LD IYL,C */
         Setlreg(IY, lreg(BC));
         break;
      case 0x6A:         /* LD IYL,D */
         Setlreg(IY, hreg(DE));
         break;
      case 0x6B:         /* LD IYL,E */
         Setlreg(IY, lreg(DE));
         break;
      case 0x6C:         /* LD IYL,IYH */
         Setlreg(IY, hreg(IY));
         break;
      case 0x6D:         /* LD IYL,IYL */
         /* nop */
         break;
      case 0x6E:         /* LD L,(IY+dd) */
         adr = IY + (uint16_t)((signed char) GetBYTE_pp(PC));
         WZ = adr;
         Setlreg(HL, GetBYTE(adr));
         break;
      case 0x6F:         /* LD IYL,A */
         Setlreg(IY, hreg(AF));
         break;
      case 0x70:         /* LD (IY+dd),B */
         adr = IY + (uint16_t)((signed char) GetBYTE_pp(PC));
         WZ = adr;
         PutBYTE(adr, hreg(BC));
         break;
      case 0x71:         /* LD (IY+dd),C */
         adr = IY + (uint16_t)((signed char) GetBYTE_pp(PC));
         WZ = adr;
         PutBYTE(adr, lreg(BC));
         break;
      case 0x72:         /* LD (IY+dd),D */
         adr = IY + (uint16_t)((signed char) GetBYTE_pp(PC));
         WZ = adr;
         PutBYTE(adr, hreg(DE));
         break;
      case 0x73:         /* LD (IY+dd),E */
         adr = IY + (uint16_t)((signed char) GetBYTE_pp(PC));
         WZ = adr;
         PutBYTE(adr, lreg(DE));
         break;
      case 0x74:         /* LD (IY+dd),H */
         adr = IY + (uint16_t)((signed char) GetBYTE_pp(PC));
         WZ = adr;
         PutBYTE(adr, hreg(HL));
         break;
      case 0x75:         /* LD (IY+dd),L */
         adr = IY + (uint16_t)((signed char) GetBYTE_pp(PC));
         WZ = adr;
         PutBYTE(adr, lreg(HL));
         break;
      case 0x77:         /* LD (IY+dd),A */
         adr = IY + (uint16_t)((signed char) GetBYTE_pp(PC));
         WZ = adr;
         PutBYTE(adr, hreg(AF));
         break;
      case 0x7C:         /* LD A,IYH */
         Sethreg(AF, hreg(IY));
         break;
      case 0x7D:         /* LD A,IYL */
         Sethreg(AF, lreg(IY));
         break;
      case 0x7E:         /* LD A,(IY+dd) */
         adr = IY + (uint16_t)((signed char) GetBYTE_pp(PC));
         WZ = adr;
         Sethreg(AF, GetBYTE(adr));
         break;
      case 0x84:         /* ADD A,IYH */
         temp = hreg(IY);
         acu = hreg(AF);
         sum = acu + temp;
         cbits = acu ^ temp ^ sum;
         SET_FLAG_ADC(sum,cbits);
         break;
      case 0x85:         /* ADD A,IYL */
         temp = lreg(IY);
         acu = hreg(AF);
         sum = acu + temp;
         cbits = acu ^ temp ^ sum;
         SET_FLAG_ADC(sum,cbits);
         break;
      case 0x86:         /* ADD A,(IY+dd) */
         adr = IY + (uint16_t)((signed char) GetBYTE_pp(PC));
         WZ = adr;
         temp = GetBYTE(adr);
         acu = hreg(AF);
         sum = acu + temp;
         cbits = acu ^ temp ^ sum;
         SET_FLAG_ADC(sum,cbits);
         break;
      case 0x8C:         /* ADC A,IYH */
         temp = hreg(IY);
         acu = hreg(AF);
         sum = acu + temp + TSTFLAG(C);
         cbits = acu ^ temp ^ sum;
         SET_FLAG_ADC(sum,cbits);
         break;
      case 0x8D:         /* ADC A,IYL */
         temp = lreg(IY);
         acu = hreg(AF);
         sum = acu + temp + TSTFLAG(C);
         cbits = acu ^ temp ^ sum;
         SET_FLAG_ADC(sum,cbits);
         break;
      case 0x8E:         /* ADC A,(IY+dd) */
         adr = IY + (uint16_t)((signed char) GetBYTE_pp(PC));
         WZ = adr;
         temp = GetBYTE(adr);
         acu = hreg(AF);
         sum = acu + temp + TSTFLAG(C);
         cbits = acu ^ temp ^ sum;
         SET_FLAG_ADC(sum,cbits);
         break;
      case 0x94:         /* SUB IYH */
         temp = hreg(IY);
         acu = hreg(AF);
         sum = acu - temp;
         cbits = acu ^ temp ^ sum;
         SET_FLAG_SBC(sum,cbits);
         break;
      case 0x95:         /* SUB IYL */
         temp = lreg(IY);
         acu = hreg(AF);
         sum = acu - temp;
         cbits = acu ^ temp ^ sum;
         SET_FLAG_SBC(sum,cbits);
         break;
      case 0x96:         /* SUB (IY+dd) */
         adr = IY + (uint16_t)((signed char) GetBYTE_pp(PC));
         WZ = adr;
         temp = GetBYTE(adr);
         acu = hreg(AF);
         sum = acu - temp;
         cbits = acu ^ temp ^ sum;
         SET_FLAG_SBC(sum,cbits);
         break;
      case 0x9C:         /* SBC A,IYH */
         temp = hreg(IY);
         acu = hreg(AF);
         sum = acu - temp - TSTFLAG(C);
         cbits = acu ^ temp ^ sum;
         SET_FLAG_SBC(sum,cbits);
         break;
      case 0x9D:         /* SBC A,IYL */
         temp = lreg(IY);
         acu = hreg(AF);
         sum = acu - temp - TSTFLAG(C);
         cbits = acu ^ temp ^ sum;
         SET_FLAG_SBC(sum,cbits);
         break;
      case 0x9E:         /* SBC A,(IY+dd) */
         adr = IY + (uint16_t)((signed char) GetBYTE_pp(PC));
         WZ = adr;
         temp = GetBYTE(adr);
         acu = hreg(AF);
         sum = acu - temp - TSTFLAG(C);
         cbits = acu ^ temp ^ sum;
         SET_FLAG_SBC(sum,cbits);
         break;
      case 0xA4:         /* AND IYH */
         sum = ((AF & (IY)) >> 8) & 0xff;
         AF = (uint32_t)(sum << 8) | (sum & 0xa8) |
            (uint32_t)((sum == 0) << 6) | 0x10 | partab[sum];
         break;
      case 0xA5:         /* AND IYL */
         sum = ((AF >> 8) & IY) & 0xff;
         AF = (uint32_t)(sum << 8) | (sum & 0xa8) | 0x10 |
            (uint32_t)((sum == 0) << 6) | partab[sum];
         break;
      case 0xA6:         /* AND (IY+dd) */
         adr = IY + (uint16_t)((signed char) GetBYTE_pp(PC));
         WZ = adr;
         sum = ((AF >> 8) & GetBYTE(adr)) & 0xff;
         AF = (uint32_t)(sum << 8) | (sum & 0xa8) | 0x10 |
            (uint32_t)((sum == 0) << 6) | partab[sum];
         break;
      case 0xAC:         /* XOR IYH */
         sum = ((AF ^ (IY)) >> 8) & 0xff;
         AF = (sum << 8) | (sum & 0xa8) | (uint32_t)((sum == 0) << 6) | partab[sum];
         break;
      case 0xAD:         /* XOR IYL */
         sum = ((AF >> 8) ^ IY) & 0xff;
         AF = (sum << 8) | (sum & 0xa8) | (uint32_t)((sum == 0) << 6) | partab[sum];
         break;
      case 0xAE:         /* XOR (IY+dd) */
         adr = IY + (uint16_t)((signed char) GetBYTE_pp(PC));
         WZ = adr;
         sum = ((AF >> 8) ^ GetBYTE(adr)) & 0xff;
         AF = (sum << 8) | (sum & 0xa8) | (uint32_t)((sum == 0) << 6) | partab[sum];
         break;
      case 0xB4:         /* OR IYH */
         sum = ((AF | (IY)) >> 8) & 0xff;
         AF = (sum << 8) | (sum & 0xa8) | (uint32_t)((sum == 0) << 6) | partab[sum];
         break;
      case 0xB5:         /* OR IYL */
         sum = ((AF >> 8) | IY) & 0xff;
         AF = (sum << 8) | (sum & 0xa8) | (uint32_t)((sum == 0) << 6) | partab[sum];
         break;
      case 0xB6:         /* OR (IY+dd) */
         adr = IY + (uint16_t)((signed char) GetBYTE_pp(PC));
         WZ = adr;
         sum = ((AF >> 8) | GetBYTE(adr)) & 0xff;
         AF = (sum << 8) | (sum & 0xa8) | (uint32_t)((sum == 0) << 6) | partab[sum];
         break;
      case 0xBC:         /* CP IYH */
         temp = hreg(IY);
         AF = (AF & (uint32_t)~0x28) | (temp & 0x28);
         acu = hreg(AF);
         sum = acu - temp;
         cbits = acu ^ temp ^ sum;
         SET_FLAG_CP(temp,sum,cbits);
         break;
      case 0xBD:         /* CP IYL */
         temp = lreg(IY);
         AF = (AF & (uint32_t)~0x28) | (temp & 0x28);
         acu = hreg(AF);
         sum = acu - temp;
         cbits = acu ^ temp ^ sum;
         SET_FLAG_CP(temp,sum,cbits);
         break;
      case 0xBE:         /* CP (IY+dd) */
         adr = IY + (uint16_t)((signed char) GetBYTE_pp(PC));
         WZ = adr;
         temp = GetBYTE(adr);
         AF = (AF & (uint32_t)~0x28) | (temp & 0x28);
         acu = hreg(AF);
         sum = acu - temp;
         cbits = acu ^ temp ^ sum;
         SET_FLAG_CP(temp,sum,cbits);
         break;
      case 0xCB:         /* CB prefix */
         FO = 0xcb;
         adr = IY + (uint32_t)((signed char) GetBYTE_pp(PC));
         WZ = adr;
         op = GetBYTE_pp(PC);
         acu = GetBYTE(adr);
         switch (op & 0xc0) {
         /*
          * Use default to suppress compiler warning: "warning:
          * 'temp' may be used uninitialized in this function"
          */
         default:
         case 0x00:      /* shift/rotate */
            switch (op & 0x38) {
            /*
             * Use default to suppress compiler warning:
             * "warning: 'temp' may be used uninitialized
             * in this function"
             */
            default:
            case 0x00:   /* RLC */
               temp = (acu << 1) | (acu >> 7);
               cbits = temp & 1;
               goto cbshflg3;
            case 0x08:   /* RRC */
               temp = (acu >> 1) | (acu << 7);
               cbits = temp & 0x80;
               goto cbshflg3;
            case 0x10:   /* RL */
               temp = (acu << 1) | TSTFLAG(C);
               cbits = acu & 0x80;
               goto cbshflg3;
            case 0x18:   /* RR */
               temp = (acu >> 1) | (uint32_t)(TSTFLAG(C) << 7);
               cbits = acu & 1;
               goto cbshflg3;
            case 0x20:   /* SLA */
               temp = acu << 1;
               cbits = acu & 0x80;
               goto cbshflg3;
            case 0x28:   /* SRA */
               temp = (acu >> 1) | (acu & 0x80);
               cbits = acu & 1;
               goto cbshflg3;
            case 0x30:   /* SLIA */
               temp = (acu << 1) | 1;
               cbits = acu & 0x80;
               goto cbshflg3;
            case 0x38:   /* SRL */
               temp = acu >> 1;
               cbits = acu & 1;
            cbshflg3:
               AF = (AF & (uint32_t)~0xff) | (temp & 0xa8) |
                  (uint32_t)((temp & 0xff)?0:(1 << 6)) |
                  parity(temp) | (cbits?1:0) ;
            }
            break;
         case 0x40:      /* BIT */
            if (acu & (1 << ((op >> 3) & 7)))
               AF = (AF & (uint32_t)~0xfe) | 0x10 |
               (uint32_t)(((op & 0x38) == 0x38) << 7);
            else
               AF = (AF & (uint32_t)~0xfe) | 0x54;
            AF |= (WZ >> 8) & 0x28;
            temp = acu;
            break;
         case 0x80:      /* RES */
            temp = acu & (uint32_t)~(1 << ((op >> 3) & 7));
            break;
         case 0xc0:      /* SET */
            temp = acu | (1 << ((op >> 3) & 7));
            break;
         }
         if ((op & 0xc0) != 0x40) {
            PutBYTE(adr, temp);
            switch (op & 7) {
            case 0: Sethreg(BC, temp); break;
            case 1: Setlreg(BC, temp); break;
            case 2: Sethreg(DE, temp); break;
            case 3: Setlreg(DE, temp); break;
            case 4: Sethreg(HL, temp); break;
            case 5: Setlreg(HL, temp); break;
            case 7: Sethreg(AF, temp); break;
            }
         }
         break;
      case 0xE1:         /* POP IY */
         POP(IY);
         break;
      case 0xE3:         /* EX (SP),IY */
         temp = IY; POP(IY); PUSH(temp); WZ = IY;
         break;
      case 0xE5:         /* PUSH IY */
         PUSH(IY);
         break;
      case 0xE9:         /* JP (IY) */
         PC = IY;
         break;
      case 0xF9:         /* LD SP,IY */
         SP = IY;
         break;
      default: PC--; RC--; CONT = 1;      /* the prefix has no effect */
      }
      break;
   case 0xFE:         /* CP nn */
      temp = GetBYTE_pp(PC);
      AF = (AF & (uint32_t)~0x28) | (temp & 0x28);
      acu = hreg(AF);
      sum = acu - temp;
      cbits = acu ^ temp ^ sum;
      SET_FLAG_CP(temp,sum,cbits);
      break;
   case 0xFF:         /* RST 38H */
      PUSH(PC); PC = 0x38; WZ = PC;
    }
    QF = !CONT && q_writes((unsigned)FO, (unsigned)op) ? (AF & 0xff) : 0;
    tubeUseCycles(1);
    } while (CONT || (!halted && tubeContinueRunning()));
/* make registers visible for debugging if interrupted */
    SAVE_STATE();
    wz = (WORD)WZ;
    ir = (WORD)((ir & 0xff80u) | ((ir + RC) & 0x7fu));
    qf = (uint8_t)QF;
    pf = (uint8_t)PF;
    eif = (uint8_t)EIF;
    return (PC&0xffff)|0x10000;   /* flag non-bios stop */
}

// Some extra functions for handling RST, IRQ and NMI

void simz80_reset() {
   pc = 0x0000;
   sp = 0x0000;
   ir = 0;
   IFF = 0;
   wz = 0;
   im = 0;
   qf = pf = eif = 0;
   halted = 0;
   af[0] = 0;
   af[1] = 0;
   af_sel = 0;
   regs_sel = 0;
}

void simz80_NMI()
{
   WORD SP = sp;
   halted = 0;
   IFF = (WORD)(IFF & ~1);
   PUSH(pc);
   pc = 0x0066;
   sp = SP;
}

void simz80_IRQ()
{
   WORD SP = sp;
   halted = 0;
   IFF = 0;
   PUSH(pc);
   pc = GetWORD(0xfffe);
   sp = SP;
}

int simz80_is_IRQ_enabled() {
   return (int)(IFF & 1) && !eif;
}

void simz80_get_state(simz80_state_t *st)
{
   st->pc = pc; st->sp = sp;
   st->af = af[af_sel]; st->af2 = af[1 - af_sel];
   st->bc = regs[regs_sel].bc; st->bc2 = regs[1 - regs_sel].bc;
   st->de = regs[regs_sel].de; st->de2 = regs[1 - regs_sel].de;
   st->hl = regs[regs_sel].hl; st->hl2 = regs[1 - regs_sel].hl;
   st->ix = ix; st->iy = iy; st->wz = wz;
   st->i = (uint8_t)(ir >> 8); st->r = (uint8_t)ir;
   st->iff1 = IFF & 1; st->iff2 = (IFF >> 1) & 1;
   st->im = im; st->q = qf; st->p = pf; st->ei = eif;
   st->halted = halted;
}

void simz80_set_state(const simz80_state_t *st)
{
   pc = st->pc; sp = st->sp;
   af_sel = 0; regs_sel = 0;
   af[0] = st->af; af[1] = st->af2;
   regs[0].bc = st->bc; regs[1].bc = st->bc2;
   regs[0].de = st->de; regs[1].de = st->de2;
   regs[0].hl = st->hl; regs[1].hl = st->hl2;
   ix = st->ix; iy = st->iy; wz = st->wz;
   ir = (WORD)((st->i << 8) | st->r);
   IFF = (WORD)((st->iff1 & 1) | ((st->iff2 & 1) << 1));
   im = st->im; qf = st->q; pf = st->p; eif = st->ei;
   halted = st->halted;
}
