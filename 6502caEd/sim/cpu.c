/* cpu.c — instruction-timed 6502/65C02/65816 emulation core
 *
 * Instruction totals follow the selected CPU family. Bus accesses are
 * ordered within an instruction but peripherals tick at its boundary.
 * Undocumented 6502 opcodes are included (NOPs, LAX, SAX, etc.).
 * 65816 data instructions use width-aware addressing and arithmetic.
 */
#include "cpu.h"
#include <string.h>
#include <stdio.h>

/* ---------------------------------------------------------------------------
 * Helpers
 * ------------------------------------------------------------------------- */
#define LO(v)    ((v) & 0xFF)
#define HI(v)    (((v) >> 8) & 0xFF)
#define WORD(lo,hi) ((uint16_t)((lo) | ((hi) << 8)))

/* Read helpers */
static uint8_t fetch8(cpu_state_t *c, cpu_read_fn rd, void *ud) {
    uint8_t v = rd(cpu_program_address(c), ud);
    c->PC = (uint16_t)(c->PC + 1);
    return v;
}
static uint16_t fetch16(cpu_state_t *c, cpu_read_fn rd, void *ud) {
    uint8_t lo=fetch8(c,rd,ud), hi=fetch8(c,rd,ud);
    return WORD(lo,hi);
}
static uint16_t bank_word(uint32_t addr, cpu_read_fn rd, void *ud) {
    uint8_t lo=rd(addr,ud), hi=rd((addr&0xff0000)|(uint16_t)(addr+1),ud);
    return WORD(lo,hi);
}
static uint16_t rd16(cpu_state_t *c, uint32_t addr, cpu_read_fn rd, void *ud) {
    (void)c;
    uint8_t lo = rd(addr & 0xFFFFFF, ud);
    uint8_t hi = rd((addr + 1) & 0xFFFFFF, ud);
    return WORD(lo, hi);
}
/* 6502 page-crossing bug: high byte wraps within page */
static uint16_t rd16_bug(uint32_t addr, cpu_read_fn rd, void *ud) {
    uint8_t lo = rd(addr & 0xFFFF, ud);
    uint8_t hi = rd(((addr + 1) & 0xFF) | (addr & 0xFF00), ud);
    return WORD(lo, hi);
}

/* Stack operations (6502/65C02: SP always in page 1) */
static void push8(cpu_state_t *c, uint8_t v, cpu_write_fn wr, void *ud) {
    wr(0x100 | LO(c->SP), v, ud);
    c->SP = ((c->SP - 1) & 0xFF) | (c->type == CPU_65816 ? 0x100 : 0);
}
static void push16(cpu_state_t *c, uint16_t v, cpu_write_fn wr, void *ud) {
    push8(c, HI(v), wr, ud);
    push8(c, LO(v), wr, ud);
}
static uint8_t pop8(cpu_state_t *c, cpu_read_fn rd, void *ud) {
    c->SP = ((c->SP + 1) & 0xFF) | (c->type == CPU_65816 ? 0x100 : 0);
    return rd(0x100 | LO(c->SP), ud);
}
static uint16_t pop16(cpu_state_t *c, cpu_read_fn rd, void *ud) {
    uint8_t lo = pop8(c, rd, ud);
    uint8_t hi = pop8(c, rd, ud);
    return WORD(lo, hi);
}

/* 65816 stack — full 16-bit SP */
static void push8_816(cpu_state_t *c, uint8_t v, cpu_write_fn wr, void *ud) {
    wr(c->SP & 0xFFFF, v, ud);
    c->SP--;
}
static void push16_816(cpu_state_t *c, uint16_t v, cpu_write_fn wr, void *ud) {
    push8_816(c, HI(v), wr, ud);
    push8_816(c, LO(v), wr, ud);
}
static uint8_t pop8_816(cpu_state_t *c, cpu_read_fn rd, void *ud) {
    c->SP++;
    return rd(c->SP & 0xFFFF, ud);
}
static uint16_t pop16_816(cpu_state_t *c, cpu_read_fn rd, void *ud) {
    uint8_t lo = pop8_816(c, rd, ud);
    uint8_t hi = pop8_816(c, rd, ud);
    return WORD(lo, hi);
}

/* Flag helpers */
static void set_nz8(cpu_state_t *c, uint8_t v) {
    c->P = (c->P & ~(FLAG_N | FLAG_Z))
         | (v & 0x80 ? FLAG_N : 0)
         | (v == 0   ? FLAG_Z : 0);
}
static void set_nz16(cpu_state_t *c, uint16_t v) {
    c->P = (c->P & ~(FLAG_N | FLAG_Z))
         | (v & 0x8000 ? FLAG_N : 0)
         | (v == 0     ? FLAG_Z : 0);
}

/* ADC/SBC helpers */
/* Binary and packed-BCD ADC/SBC. Carry means no borrow for SBC. */
static void arithmetic(cpu_state_t *c, uint16_t op, bool wide, bool sub) {
    unsigned mask = wide ? 0xffff : 0xff, sign = (mask + 1) >> 1;
    unsigned a = c->A & mask, b = op & mask, carry = !!(c->P & FLAG_C);
    int bin = sub ? (int)a - (int)b - (int)(1-carry) : (int)(a+b+carry);
    unsigned result = bin & mask, flag_result = result;
    bool cout = sub ? bin >= 0 : (unsigned)bin > mask;
    bool overflow = sub ? ((a^b)&(a^result)&sign)!=0 : (~(a^b)&(a^result)&sign)!=0;
    if (c->P & FLAG_D) {
        unsigned adjusted = 0, intermediate = 0;
        /* Work from least significant decimal digit to most significant. */
        int chain = sub ? 1-(int)carry : (int)carry;
        for (unsigned shift=0; shift < (wide ? 16u : 8u); shift+=4) {
            int da=(a>>shift)&15, db=(b>>shift)&15;
            int digit = sub ? da-db-chain : da+db+chain;
            intermediate = adjusted | ((unsigned)(digit & 15)<<shift);
            if (sub) { chain = digit < 0; if (chain) digit -= 6; }
            else { chain = digit > 9; if (chain) digit += 6; }
            adjusted |= ((unsigned)(digit & 15)<<shift);
        }
        cout = sub ? !chain : !!chain;
        if (!sub) overflow = (~(a^b)&(a^intermediate)&sign)!=0;
        result = adjusted;
        /* WDC 65C02 SBC applies a low-digit correction to the entire
         * binary difference. For invalid BCD digits this can borrow again
         * from the upper digit; NMOS and 65816 isolate the digit correction.
         * Valid packed decimal operands produce the same result on all. */
        if (sub && c->type == CPU_65C02) {
            int corrected = bin;
            if ((int)(a & 15) - (int)(b & 15) - (int)(1-carry) < 0)
                corrected -= 6;
            if (bin < 0) corrected -= 0x60;
            result = (unsigned)corrected & mask;
        }
        /* NMOS exposes binary Z and pre-adjust N on ADC, binary N/Z on SBC. */
        if (c->type == CPU_6502) {
            flag_result = (sub ? (unsigned)bin : intermediate) & mask;
        } else flag_result = result;
    }
    bool zero = (c->type == CPU_6502 && (c->P & FLAG_D)) ? ((bin & mask)==0) : flag_result==0;
    c->P = (c->P & ~(FLAG_N|FLAG_Z|FLAG_C|FLAG_V)) |
           (flag_result & sign ? FLAG_N : 0) | (zero ? FLAG_Z : 0) |
           (cout ? FLAG_C : 0) | (overflow ? FLAG_V : 0);
    c->A = (c->A & ~mask) | result;
}
static void adc8(cpu_state_t *c, uint8_t op) { arithmetic(c,op,false,false); }
static void sbc8(cpu_state_t *c, uint8_t op) { arithmetic(c,op,false,true); }

/* CMP helpers */
static void cmp8(cpu_state_t *c, uint8_t reg, uint8_t op) {
    int r = (int)reg - (int)op;
    c->P = (c->P & ~(FLAG_N | FLAG_Z | FLAG_C))
         | (r & 0x80 ? FLAG_N : 0)
         | ((r & 0xFF) == 0 ? FLAG_Z : 0)
         | (r >= 0   ? FLAG_C : 0);
}
static void cmp16(cpu_state_t *c, uint16_t reg, uint16_t op) {
    int32_t r = (int32_t)reg - (int32_t)op;
    c->P = (c->P & ~(FLAG_N | FLAG_Z | FLAG_C))
         | (r & 0x8000 ? FLAG_N : 0)
         | ((r & 0xFFFF) == 0 ? FLAG_Z : 0)
         | (r >= 0 ? FLAG_C : 0);
}

/* Operand phase of a memory read-modify-write. NMOS rewrites the old
 * byte; the shared WDC 65C02 model reads it a second time (the first
 * value is latched). These are observable accesses, not extra cycles:
 * the existing instruction totals already include the modify cycle. */
static uint8_t rmw_read8(cpu_state_t *c, uint32_t ea, cpu_read_fn rd,
                         cpu_write_fn wr, void *ud) {
    uint8_t old=rd(ea,ud);
    if (c->type==CPU_6502 || (c->type==CPU_65816 && c->emulation))
        wr(ea,old,ud);
    else if (c->type==CPU_65C02)
        (void)rd(ea,ud);
    return old;
}

/* 65816 data addressing: direct page and stack are in bank zero;
 * absolute/indirect data use DBR, and long operands carry their own bank. */
typedef struct { uint32_t addr; bool bank_zero; } ea816_t;
static uint16_t dp816(cpu_state_t *c, unsigned off, unsigned index) {
    if (c->emulation && !(c->D & 255) && index)
        return c->D | ((off+index)&255);
    return (uint16_t)(c->D+off+index);
}
static uint32_t dp_pointer(cpu_state_t *c, uint16_t ptr, bool long_ptr,
                           cpu_read_fn rd, void *ud) {
    bool page_wrap=c->emulation && !(c->D&255) && !long_ptr;
    uint16_t next=page_wrap ? ((ptr&0xff00)|((ptr+1)&255)) : (uint16_t)(ptr+1);
    uint32_t v=rd(ptr,ud);
    v|=(uint32_t)rd(next,ud)<<8;
    if (long_ptr) v|=(uint32_t)rd((uint16_t)(ptr+2),ud)<<16;
    return v;
}
/* Addressing mode codes correspond to the low five bits of group-1 opcodes. */
static ea816_t address816(cpu_state_t *c, unsigned mode, bool store, bool x8,
                          cpu_read_fn rd, void *ud, int *cycles) {
    ea816_t e={0,false};
    uint32_t db=(uint32_t)c->DBR<<16, base, index;
    unsigned off;
    int dp_penalty=(c->D&255)!=0;
    switch(mode) {
    case 1: off=fetch8(c,rd,ud); e.addr=db+dp_pointer(c,dp816(c,off,c->X),false,rd,ud); *cycles=6+dp_penalty; break;
    case 3: e.addr=(uint16_t)(c->SP+fetch8(c,rd,ud)); e.bank_zero=true; *cycles=4; break;
    case 5: e.addr=dp816(c,fetch8(c,rd,ud),0); e.bank_zero=true; *cycles=3+dp_penalty; break;
    case 7: e.addr=dp_pointer(c,dp816(c,fetch8(c,rd,ud),0),true,rd,ud); *cycles=6+dp_penalty; break;
    case 13: e.addr=db+fetch16(c,rd,ud); *cycles=4; break;
    case 15: base=fetch16(c,rd,ud); e.addr=base+((uint32_t)fetch8(c,rd,ud)<<16); *cycles=5; break;
    case 17: base=dp_pointer(c,dp816(c,fetch8(c,rd,ud),0),false,rd,ud);
        e.addr=db+base+c->Y; *cycles=5+dp_penalty+(store||!x8||((base&255)+c->Y>255)); break;
    case 18: e.addr=db+dp_pointer(c,dp816(c,fetch8(c,rd,ud),0),false,rd,ud); *cycles=5+dp_penalty; break;
    case 19: base=bank_word((uint16_t)(c->SP+fetch8(c,rd,ud)),rd,ud);
        e.addr=db+base+c->Y; *cycles=7; break;
    case 21: case 22: index=mode==21?c->X:c->Y;
        e.addr=dp816(c,fetch8(c,rd,ud),index); e.bank_zero=true; *cycles=4+dp_penalty; break;
    case 23: e.addr=dp_pointer(c,dp816(c,fetch8(c,rd,ud),0),true,rd,ud)+c->Y; *cycles=6+dp_penalty; break;
    case 25: case 29: base=fetch16(c,rd,ud); index=mode==25?c->Y:c->X;
        e.addr=db+base+index; *cycles=4+(store||!x8||((base&255)+index>255)); break;
    case 31: base=fetch16(c,rd,ud); e.addr=base+((uint32_t)fetch8(c,rd,ud)<<16)+c->X; *cycles=5; break;
    }
    e.addr &= 0xffffff;
    return e;
}
static uint32_t next816(ea816_t e) {
    return (e.addr+1)&(e.bank_zero?0xffff:0xffffff);
}
static uint16_t read816(ea816_t e, bool wide, cpu_read_fn rd, void *ud) {
    uint16_t v=rd(e.addr,ud);
    if (wide) v|=(uint16_t)rd(next816(e),ud)<<8;
    return v;
}
static void write816(ea816_t e, bool wide, uint16_t v, cpu_write_fn wr, void *ud) {
    wr(e.addr,LO(v),ud);
    if (wide) wr(next816(e),HI(v),ud);
}
/* 65816 native modify cycles are internal (VDA/VPA inactive).
 * Emulation mode retains the NMOS double-write operand sequence.
 * Wide native RMW writes the high byte first, unlike ordinary stores. */
static uint16_t rmw_read816(cpu_state_t *c, ea816_t e, bool wide,
                            cpu_read_fn rd, cpu_write_fn wr, void *ud) {
    if (c->emulation) return rmw_read8(c,e.addr,rd,wr,ud);
    return read816(e,wide,rd,ud);
}
static void rmw_write816(ea816_t e, bool wide, uint16_t v,
                         cpu_write_fn wr, void *ud) {
    if (wide) wr(next816(e),HI(v),ud);
    wr(e.addr,LO(v),ud);
}
static void nz816(cpu_state_t *c, uint16_t v, bool wide) {
    if (wide) set_nz16(c,v); else set_nz8(c,(uint8_t)v);
}
static void set_a816(cpu_state_t *c, uint16_t v, bool wide) {
    c->A=wide?v:(c->A&0xff00)|(v&255);
    nz816(c,v,wide);
}
static const char *group_mode816(uint8_t op) {
    if (op==0x89) return NULL;
    switch(op&31) {
    case 1:return "(zpx)"; case 3:return "srel"; case 5:return "zp";
    case 7:return "[zp]"; case 9:return "imm"; case 13:return "abs";
    case 15:return "long"; case 17:return "(zp)y"; case 18:return "(zp)";
    case 19:return "(sr),y"; case 21:return "zpx"; case 23:return "[zp]y";
    case 25:return "absy"; case 29:return "absx"; case 31:return "longx";
    default:return NULL;
    }
}
static int alu816(cpu_state_t *c, uint8_t op, bool m8, bool x8,
                  cpu_read_fn rd, cpu_write_fn wr, void *ud) {
    bool wide=!m8;
    int cycles=2;
    unsigned mode=op&31, family=op>>5;
    uint16_t v, a=c->A;
    ea816_t e={0,false};
    if (group_mode816(op)) {
        if (mode==9) v=wide?fetch16(c,rd,ud):fetch8(c,rd,ud);
        else {
            e=address816(c,mode,family==4,x8,rd,ud,&cycles);
            if (family==4) { write816(e,wide,a,wr,ud); return cycles+wide; }
            v=read816(e,wide,rd,ud);
        }
        switch(family) {
        case 0: set_a816(c,a|v,wide); break;
        case 1: set_a816(c,a&v,wide); break;
        case 2: set_a816(c,a^v,wide); break;
        case 3: arithmetic(c,v,wide,false); break;
        case 5: set_a816(c,v,wide); break;
        case 6: if (wide) cmp16(c,a,v); else cmp8(c,LO(a),LO(v)); break;
        case 7: arithmetic(c,v,wide,true); break;
        }
        return cycles+wide;
    }
    /* Index loads, stores and comparisons use X width, not M width. */
    uint16_t *reg=NULL;
    bool store=false, compare=false;
    switch(op) {
    case 0xa2: case 0xa6: case 0xb6: case 0xae: case 0xbe: reg=&c->X; break;
    case 0xa0: case 0xa4: case 0xb4: case 0xac: case 0xbc: reg=&c->Y; break;
    case 0x86: case 0x96: case 0x8e: reg=&c->X; store=true; break;
    case 0x84: case 0x94: case 0x8c: reg=&c->Y; store=true; break;
    case 0xe0: case 0xe4: case 0xec: reg=&c->X; compare=true; break;
    case 0xc0: case 0xc4: case 0xcc: reg=&c->Y; compare=true; break;
    }
    if (reg) {
        wide=!x8;
        switch(op) {
        case 0xa2: case 0xa0: case 0xe0: case 0xc0: mode=9; break;
        case 0xb6: case 0x96: mode=22; break;
        case 0xb4: case 0x94: mode=21; break;
        case 0xbe: mode=25; break;
        case 0xbc: mode=29; break;
        default: mode=(op&8)?13:5; break;
        }
        if (mode==9) v=wide?fetch16(c,rd,ud):fetch8(c,rd,ud);
        else {
            e=address816(c,mode,store,x8,rd,ud,&cycles);
            if (store) { write816(e,wide,*reg,wr,ud); return cycles+wide; }
            v=read816(e,wide,rd,ud);
        }
        if (compare) { if(wide) cmp16(c,*reg,v); else cmp8(c,LO(*reg),LO(v)); }
        else { *reg=v; nz816(c,v,wide); }
        return cycles+wide;
    }
    switch(op) {
    case 0xaa: c->X=x8?LO(a):a; nz816(c,c->X,!x8); return 2;
    case 0xa8: c->Y=x8?LO(a):a; nz816(c,c->Y,!x8); return 2;
    case 0xba: c->X=x8?LO(c->SP):c->SP; nz816(c,c->X,!x8); return 2;
    case 0x8a: set_a816(c,c->X,wide); return 2;
    case 0x98: set_a816(c,c->Y,wide); return 2;
    case 0x9a: c->SP=c->emulation?(0x100|LO(c->X)):c->X; return 2;
    case 0xe8: case 0xca: case 0xc8: case 0x88:
        reg=(op==0xe8||op==0xca)?&c->X:&c->Y;
        *reg=(uint16_t)(*reg+((op==0xe8||op==0xc8)?1:-1));
        if (x8) *reg &= 255;
        nz816(c,*reg,!x8); return 2;
    case 0x64: case 0x74: case 0x9c: case 0x9e:
        mode=op==0x64?5:op==0x74?21:op==0x9c?13:29;
        e=address816(c,mode,true,x8,rd,ud,&cycles);
        write816(e,wide,0,wr,ud); return cycles+wide;
    case 0x89: case 0x24: case 0x34: case 0x2c: case 0x3c:
        if(op==0x89) v=wide?fetch16(c,rd,ud):fetch8(c,rd,ud);
        else {
            mode=op==0x24?5:op==0x34?21:op==0x2c?13:29;
            e=address816(c,mode,false,x8,rd,ud,&cycles); v=read816(e,wide,rd,ud);
            c->P=(c->P&~(FLAG_N|FLAG_V)) | ((v>>(wide?8:0))&(FLAG_N|FLAG_V));
        }
        c->P=(c->P&~FLAG_Z)|((a&v)?0:FLAG_Z); return cycles+wide;
    case 0x04: case 0x0c: case 0x14: case 0x1c:
        e=address816(c,(op&8)?13:5,true,x8,rd,ud,&cycles);
        v=rmw_read816(c,e,wide,rd,wr,ud);
        c->P=(c->P&~FLAG_Z)|((a&v)?0:FLAG_Z);
        rmw_write816(e,wide,(op&16)?v&~a:v|a,wr,ud); return cycles+2+2*wide;
    }
    /* Accumulator and memory increment/decrement and shift/rotate. */
    bool acc=op==0x1a||op==0x3a||op==0x0a||op==0x2a||op==0x4a||op==0x6a;
    if (!acc && !((mode==6||mode==14||mode==22||mode==30) &&
                  (family<4||family>=6))) return 0;
    if (acc) v=wide?a:LO(a);
    else {
        mode=mode==6?5:mode==14?13:mode==22?21:29;
        e=address816(c,mode,true,x8,rd,ud,&cycles); v=rmw_read816(c,e,wide,rd,wr,ud);
    }
    unsigned sign=wide?0x8000:0x80, mask=wide?0xffff:0xff;
    bool carry=(c->P&FLAG_C)!=0, out=false;
    if(op==0x1a||(!acc&&family==7)) v++;
    else if(op==0x3a||(!acc&&family==6)) v--;
    else {
        switch(family) {
        case 0: out=(v&sign)!=0; v<<=1; break;
        case 1: out=(v&sign)!=0; v=(v<<1)|carry; break;
        case 2: out=v&1; v>>=1; break;
        case 3: out=v&1; v=(v>>1)|(carry?sign:0); break;
        }
        c->P=(c->P&~FLAG_C)|(out?FLAG_C:0);
    }
    v &= mask;
    if(acc) { set_a816(c,v,wide); return 2; }
    rmw_write816(e,wide,v,wr,ud); nz816(c,v,wide);
    return cycles+2+2*wide;
}

/* ASL/LSR/ROL/ROR on memory byte */
static uint8_t do_asl(cpu_state_t *c, uint8_t v) {
    uint8_t r = v << 1;
    c->P = (c->P & ~(FLAG_N | FLAG_Z | FLAG_C))
         | (v & 0x80 ? FLAG_C : 0)
         | (r & 0x80 ? FLAG_N : 0)
         | (r == 0   ? FLAG_Z : 0);
    return r;
}
static uint8_t do_lsr(cpu_state_t *c, uint8_t v) {
    uint8_t r = v >> 1;
    c->P = (c->P & ~(FLAG_N | FLAG_Z | FLAG_C))
         | (v & 0x01 ? FLAG_C : 0)
         | (r & 0x80 ? FLAG_N : 0)
         | (r == 0   ? FLAG_Z : 0);
    return r;
}
static uint8_t do_rol(cpu_state_t *c, uint8_t v) {
    uint8_t r = (v << 1) | (c->P & FLAG_C ? 1 : 0);
    c->P = (c->P & ~(FLAG_N | FLAG_Z | FLAG_C))
         | (v & 0x80 ? FLAG_C : 0)
         | (r & 0x80 ? FLAG_N : 0)
         | (r == 0   ? FLAG_Z : 0);
    return r;
}
static uint8_t do_ror(cpu_state_t *c, uint8_t v) {
    uint8_t r = (v >> 1) | (c->P & FLAG_C ? 0x80 : 0);
    c->P = (c->P & ~(FLAG_N | FLAG_Z | FLAG_C))
         | (v & 0x01 ? FLAG_C : 0)
         | (r & 0x80 ? FLAG_N : 0)
         | (r == 0   ? FLAG_Z : 0);
    return r;
}

/* BIT */
static void do_bit8(cpu_state_t *c, uint8_t v) {
    c->P = (c->P & ~(FLAG_N | FLAG_V | FLAG_Z))
         | (v & 0x80 ? FLAG_N : 0)
         | (v & 0x40 ? FLAG_V : 0)
         | ((v & (c->A & 0xFF)) == 0 ? FLAG_Z : 0);
}

/* Branch: returns extra cycles for taken + page cross */
static int do_branch(cpu_state_t *c, bool taken, int8_t offset) {
    if (!taken) return 0;
    uint16_t old_pc = c->PC & 0xFFFF;
    uint16_t new_pc = (uint16_t)(old_pc + offset);
    c->PC = new_pc;
    return 1 + ((c->type != CPU_65816 || c->emulation) && (old_pc & 0xFF00) != (new_pc & 0xFF00) ? 1 : 0);
}

/* Effective address helpers — returns extra cycles for page cross */
static uint16_t addr_zpx(cpu_state_t *c, uint8_t zp) {
    return (uint8_t)(zp + (c->X & 0xFF));
}
static uint16_t addr_zpy(cpu_state_t *c, uint8_t zp) {
    return (uint8_t)(zp + (c->Y & 0xFF));
}
static int addr_absx(cpu_state_t *c, uint16_t base, uint16_t *ea) {
    *ea = base + (c->X & 0xFF);
    return ((base & 0xFF00) != (*ea & 0xFF00)) ? 1 : 0;
}
static int addr_absy(cpu_state_t *c, uint16_t base, uint16_t *ea) {
    *ea = base + (c->Y & 0xFF);
    return ((base & 0xFF00) != (*ea & 0xFF00)) ? 1 : 0;
}

/* ---------------------------------------------------------------------------
 * Interrupt handling
 * ------------------------------------------------------------------------- */
static void do_irq(cpu_state_t *c, cpu_read_fn rd, cpu_write_fn wr, void *ud,
                   uint16_t vec, bool brk) {
    if (c->type == CPU_65816 && !c->emulation) {
        push8_816(c, c->PBR, wr, ud);
        push16_816(c, (uint16_t)c->PC, wr, ud);
        push8_816(c, c->P, wr, ud);
    } else {
        push16(c, (uint16_t)c->PC, wr, ud);
        push8(c, (c->P & ~FLAG_B) | FLAG_U | (brk ? FLAG_B : 0), wr, ud);
    }
    c->P |= FLAG_I;
    if (c->type != CPU_6502) c->P &= ~FLAG_D;
    if (c->type == CPU_65816) {
        c->PBR = 0;
    }
    c->PC = rd16(c, vec, rd, ud);
}

/* ---------------------------------------------------------------------------
 * cpu_init
 * ------------------------------------------------------------------------- */
void cpu_init(cpu_state_t *cpu, cpu_type_t type) {
    memset(cpu, 0, sizeof(*cpu));
    cpu->type = type;
    cpu->halt_on_unsupported = true;
    cpu->SP   = 0xFF;
    cpu->P    = FLAG_U | FLAG_I;
    if (type == CPU_65816) {
        cpu->emulation = true; /* boot in emulation mode */
        cpu->P |= FLAG_X;
        cpu->SP = 0x01FF;
    }
}

/* ---------------------------------------------------------------------------
 * cpu_reset
 * ------------------------------------------------------------------------- */
void cpu_reset(cpu_state_t *cpu, cpu_read_fn rd, void *ud) {
    cpu->SP = (cpu->type == CPU_65816) ? 0x01FF : 0xFF;
    cpu->P  = FLAG_U | FLAG_I;
    cpu->irq = cpu->nmi = cpu->reset = false;
    cpu->_nmi_pending = cpu->_nmi_prev = false;
    cpu->unsupported = false;
    bool preserve_stp_on_db = cpu->stp_on_db;
    cpu->stopped = cpu->waiting = cpu->jammed = false;
    cpu->stp_on_db = preserve_stp_on_db;
    if (cpu->type == CPU_65816) {
        cpu->emulation = true;
        cpu->P |= FLAG_X;
        cpu->X &= 0xff; cpu->Y &= 0xff;
        cpu->D = 0;
        cpu->DBR = 0;
        cpu->PBR = 0;
    }
    uint8_t lo = rd(0xFFFC, ud);
    uint8_t hi = rd(0xFFFD, ud);
    cpu->PC = WORD(lo, hi);
    cpu->cycles = 0;  /* start fresh */
}

/* ---------------------------------------------------------------------------
 * cpu_step — execute one instruction, return cycles consumed
 * ------------------------------------------------------------------------- */
/* All undocumented NMOS instruction families explicitly advertised by the assembler. */
static int nmos_extra(cpu_state_t *c,uint8_t op,cpu_read_fn rd,cpu_write_fn wr,void *ud) {
    unsigned family=op>>5, mode=op&31;
    uint16_t ea=0,base;
    int cyc=0,extra=0;
    if(op==0xdb && c->stp_on_db) return 0;
    switch(op) {
    /* Deterministic representative NMOS model. XAA uses a fixed $EE
     * internal mask; actual unstable opcodes differ between chips. */
    case 0x0b: case 0x2b: {
        uint8_t v=LO(c->A)&fetch8(c,rd,ud);
        c->A=v;set_nz8(c,v);c->P=(c->P&~FLAG_C)|((v&0x80)?FLAG_C:0);
        return 2;
    }
    case 0x4b: c->A=do_lsr(c,LO(c->A)&fetch8(c,rd,ud));return 2;
    case 0x6b: {
        uint8_t a=LO(c->A)&fetch8(c,rd,ud);
        uint8_t v=(a>>1)|((c->P&FLAG_C)?0x80:0);
        set_nz8(c,v);
        c->P=(c->P&~(FLAG_C|FLAG_V))|(((v^(v<<1))&0x40)?FLAG_V:0);
        if(c->P&FLAG_D) {
            if((a&15)+(a&1)>5) v=(v&0xf0)|((v+6)&15);
            if((a&0xf0)+(a&0x10)>0x50) {v+=0x60;c->P|=FLAG_C;}
        } else if(v&0x40) c->P|=FLAG_C;
        c->A=v;return 2;
    }
    case 0x8b: c->A=(LO(c->A)|0xee)&LO(c->X)&fetch8(c,rd,ud);set_nz8(c,LO(c->A));return 2;
    case 0xcb: {
        unsigned a=LO(c->A&c->X),v=fetch8(c,rd,ud);
        c->X=(uint8_t)(a-v);set_nz8(c,LO(c->X));
        c->P=(c->P&~FLAG_C)|(a>=v?FLAG_C:0);return 2;
    }
    case 0xbb: {
        base=fetch16(c,rd,ud);extra=addr_absy(c,base,&ea);
        uint8_t v=rd(ea,ud)&LO(c->SP);c->A=c->X=c->SP=v;set_nz8(c,v);return 4+extra;
    }
    case 0x93: case 0x9f: case 0x9b: case 0x9c: case 0x9e: {
        if(op==0x93) base=rd16_bug(fetch8(c,rd,ud),rd,ud);
        else base=fetch16(c,rd,ud);
        extra=op==0x9c?addr_absx(c,base,&ea):addr_absy(c,base,&ea);
        uint8_t v=op==0x9c?LO(c->Y):op==0x9e?LO(c->X):LO(c->A&c->X);
        if(op==0x9b)c->SP=v;
        v&=(uint8_t)(HI(base)+1);
        if(extra) ea=WORD(LO(ea),v);
        wr(ea,v,ud);return op==0x93?6:5;
    }
    case 0x02:case 0x12:case 0x22:case 0x32:case 0x42:case 0x52:
    case 0x62:case 0x72:case 0x92:case 0xb2:case 0xd2:case 0xf2:
        c->jammed=c->stopped=true; c->PC=(uint16_t)(c->PC-1); return 2;
    case 0x1a:case 0x3a:case 0x5a:case 0x7a:case 0xda:case 0xfa:return 2;
    case 0x80:case 0x82:case 0x89:case 0xc2:case 0xe2: fetch8(c,rd,ud);return 2;
    case 0x04:case 0x44:case 0x64:rd(fetch8(c,rd,ud),ud);return 3;
    case 0x14:case 0x34:case 0x54:case 0x74:case 0xd4:case 0xf4:rd(addr_zpx(c,fetch8(c,rd,ud)),ud);return 4;
    case 0x0c:rd(fetch16(c,rd,ud),ud);return 4;
    case 0x1c:case 0x3c:case 0x5c:case 0x7c:case 0xdc:case 0xfc:
        base=fetch16(c,rd,ud);extra=addr_absx(c,base,&ea);rd(ea,ud);return 4+extra;
    }
    bool lax=op==0xa3||op==0xa7||op==0xab||op==0xaf||op==0xb3||op==0xb7||op==0xbf;
    bool sax=op==0x83||op==0x87||op==0x8f||op==0x97;
    bool rmw=(family<4||family>=6)&&(mode==3||mode==7||mode==15||mode==19||mode==23||mode==27||mode==31);
    if(!lax&&!sax&&!rmw)return 0;
    if(op==0xab){uint8_t v=fetch8(c,rd,ud);c->A=c->X=v;set_nz8(c,v);return 2;}
    switch(mode){
    case 3:ea=rd16_bug(addr_zpx(c,fetch8(c,rd,ud)),rd,ud);cyc=6;break;
    case 7:ea=fetch8(c,rd,ud);cyc=3;break;
    case 15:ea=fetch16(c,rd,ud);cyc=4;break;
    case 19:base=rd16_bug(fetch8(c,rd,ud),rd,ud);extra=addr_absy(c,base,&ea);cyc=5;break;
    case 23:ea=(lax||sax)?addr_zpy(c,fetch8(c,rd,ud)):addr_zpx(c,fetch8(c,rd,ud));cyc=4;break;
    case 27:base=fetch16(c,rd,ud);extra=addr_absy(c,base,&ea);cyc=4;break;
    case 31:base=fetch16(c,rd,ud);extra=lax?addr_absy(c,base,&ea):addr_absx(c,base,&ea);cyc=4;break;
    default:return 0;
    }
    if(sax){wr(ea,LO(c->A&c->X),ud);return cyc;}
    uint8_t v=rmw?rmw_read8(c,ea,rd,wr,ud):rd(ea,ud);
    if(lax){c->A=c->X=v;set_nz8(c,v);return cyc+extra;}
    switch(family){
    case 0:v=do_asl(c,v);wr(ea,v,ud);c->A=LO(c->A|v);set_nz8(c,LO(c->A));break;
    case 1:v=do_rol(c,v);wr(ea,v,ud);c->A=LO(c->A&v);set_nz8(c,LO(c->A));break;
    case 2:v=do_lsr(c,v);wr(ea,v,ud);c->A=LO(c->A^v);set_nz8(c,LO(c->A));break;
    case 3:v=do_ror(c,v);wr(ea,v,ud);adc8(c,v);break;
    case 6:v--;wr(ea,v,ud);cmp8(c,LO(c->A),v);break;
    case 7:v++;wr(ea,v,ud);sbc8(c,v);break;
    }
    return cyc+2+(mode==19||mode==27||mode==31);
}

static int unsupported(cpu_state_t *c,uint8_t op) {
    if(c->halt_on_unsupported){
        c->unsupported=true;c->unsupported_opcode=op;c->stopped=true;
        c->PC=(uint16_t)(c->PC-1);
    }
    c->cycles+=2;return 2;
}

static const uint8_t nmos_legal[32]={0x63,0x67,0x63,0x63,0x73,0x77,0x63,0x63,0x63,0x77,0x63,0x63,0x63,0x77,0x63,0x63,0x72,0x75,0x73,0x27,0x77,0x77,0x73,0x77,0x73,0x77,0x63,0x63,0x73,0x77,0x63,0x63};
static const uint8_t cmos_legal[32]={0x73,0x77,0x77,0x77,0x73,0x77,0x77,0x77,0x63,0x77,0x67,0x67,0x73,0x77,0x77,0x77,0x73,0x77,0x77,0x77,0x77,0x77,0x77,0x77,0x73,0x7f,0x67,0x6f,0x73,0x77,0x67,0x67};

int cpu_step(cpu_state_t *cpu, cpu_read_fn rd, cpu_write_fn wr, void *ud) {
    cpu_state_t *c = cpu;

    /* RESET overrides every halt state, including STP/WAI/JAM. */
    if (c->reset) {
        /* A hardware reset event consumes cycles on the existing timeline.
         * The explicit UI/API reset still starts a fresh counter. */
        uint64_t before=c->cycles;
        cpu_reset(c,rd,ud);
        c->cycles=before+7;
        return 7;
    }
    if (c->jammed) { c->stopped=true; c->cycles++; return 1; }
    if (c->stopped) { c->cycles++; return 1; }
    c->unsupported=false;
    if (c->nmi && !c->_nmi_prev) c->_nmi_pending=true;
    c->_nmi_prev=c->nmi;
    if (c->waiting) {
        if (c->irq || c->_nmi_pending) c->waiting=false;
        else { c->cycles++; return 1; }
    }

    if (c->_nmi_pending) {
        c->_nmi_pending = false;
        uint16_t vec = (c->type == CPU_65816 && !c->emulation) ? 0xFFEA : 0xFFFA;
        do_irq(c, rd, wr, ud, vec, false);
        int n = c->type==CPU_65816 && !c->emulation ? 8 : 7;
        c->cycles += n; return n;
    }
    if (c->irq && !(c->P & FLAG_I)) {
        uint16_t vec = (c->type == CPU_65816 && !c->emulation) ? 0xFFEE : 0xFFFE;
        do_irq(c, rd, wr, ud, vec, false);
        int n = c->type==CPU_65816 && !c->emulation ? 8 : 7;
        c->cycles += n; return n;
    }

    /* ---- Fetch ---- */
    uint8_t op = fetch8(c,rd,ud);
    if(c->type==CPU_6502){
        int extra=nmos_extra(c,op,rd,wr,ud);
        if(extra){c->cycles+=extra;return extra;}
        if(!(nmos_legal[op>>3]&(1u<<(op&7))) && op!=0xeb && !(op==0xdb&&c->stp_on_db))
            return unsupported(c,op);
    } else if(c->type==CPU_65C02) {
        /* Rockwell/WDC bit instructions. */
        if((op&15)==7 || (op&15)==15){
            uint8_t zp=fetch8(c,rd,ud),mask=1u<<((op>>4)&7);
            uint8_t v=(op&15)==7?rmw_read8(c,zp,rd,wr,ud):rd(zp,ud);
            int n=5;
            if((op&15)==7){wr(zp,op&0x80?v|mask:v&~mask,ud);}
            else {int8_t off=fetch8(c,rd,ud);n+=do_branch(c,!!(v&mask)==!!(op&0x80),off);}
            c->cycles+=n;return n;
        }
        if(!(cmos_legal[op>>3]&(1u<<(op&7))) && op!=0xcb && op!=0xdb) {
            /* WDC W65C02S reserved NOPs (length and instruction timing).
             * Address-only dummy accesses are not fully modelled. */
            int n=0,bytes=1;
            switch(op) {
            case 0x02:case 0x22:case 0x42:case 0x62:case 0x82:case 0xc2:case 0xe2:n=2;bytes=2;break;
            case 0x44:n=3;bytes=2;break;
            case 0x54:case 0xd4:case 0xf4:n=4;bytes=2;break;
            case 0x5c:n=8;bytes=3;break;
            case 0xdc:case 0xfc:n=4;bytes=3;break;
            default:if((op&15)==3||(op&15)==11)n=1;break;
            }
            if(!n)return unsupported(c,op);
            for(int i=1;i<bytes;i++)(void)fetch8(c,rd,ud);
            c->cycles+=n;return n;
        }
    }
    int cyc = 2; /* minimum */
    int page_cycles = 0; /* separate from opcode's base cycle assignment */

    /* ---- 65816 accumulator and index widths ---- */
    bool m8 = true, x8 = true; /* 8-bit A/X/Y in emulation/6502 */
    if (c->type == CPU_65816 && !c->emulation) {
        m8 = (c->P & FLAG_M) != 0;
        x8 = (c->P & FLAG_X) != 0;
    }

    if (c->type == CPU_65816) {
        int handled=alu816(c,op,m8,x8,rd,wr,ud);
        if (handled) { c->cycles+=handled; return handled; }
    }
    /* ---- Main decode ---- */
    /* We use a large switch. Addressing mode reads are inlined.
     * For readability, macros capture common patterns. */

#define IMM8   fetch8(c,rd,ud)
#define IMM16  fetch16(c,rd,ud)
#define ZP     (uint16_t)(IMM8)
#define ZPX    addr_zpx(c, IMM8)
#define ZPY    addr_zpy(c, IMM8)
#define ABS    IMM16
#define ABSX_r ({ uint16_t _b = ABS; uint16_t _ea; page_cycles += addr_absx(c, _b, &_ea); _ea; })
#define ABSY_r ({ uint16_t _b = ABS; uint16_t _ea; page_cycles += addr_absy(c, _b, &_ea); _ea; })
#define ABSX_w ({ uint16_t _b = ABS; uint16_t _ea; addr_absx(c, _b, &_ea); _ea; })
#define ABSY_w ({ uint16_t _b = ABS; uint16_t _ea; addr_absy(c, _b, &_ea); _ea; })
/* Zero-page indirect X: (ZP,X) */
#define ZPIX   ({ uint8_t _zp = ZPX; rd16_bug(_zp, rd, ud); })
/* Zero-page indirect Y: (ZP),Y */
#define ZPIY_r ({ uint8_t _zp = IMM8; uint16_t _base = rd16_bug(_zp, rd, ud); \
                  uint16_t _ea; page_cycles += addr_absy(c, _base, &_ea); _ea; })
#define ZPIY_w ({ uint8_t _zp = IMM8; uint16_t _base = rd16_bug(_zp, rd, ud); \
                  uint16_t _ea; addr_absy(c, _base, &_ea); _ea; })
/* 65C02: (ZP) — zero-page indirect, no index */
#define ZPI    ({ uint8_t _zp = IMM8; rd16_bug(_zp, rd, ud); })

    switch (op) {

    /* ------------------------------------------------------------------ */
    /* LDA */
    case 0xA9: { /* LDA imm */
        if (!m8) { uint16_t v=IMM16; set_nz16(c,v); c->A=v; cyc=3; }
        else     { uint8_t  v=IMM8;  set_nz8(c,v);  c->A=(c->A&0xFF00)|v; cyc=2; }
    } break;
    case 0xA5: { /* LDA zp */
        uint16_t ea = ZP;
        if (!m8) { uint16_t v=rd16(c,ea,rd,ud); set_nz16(c,v); c->A=v; cyc=4; }
        else     { uint8_t  v=rd(ea,ud); set_nz8(c,v); c->A=(c->A&0xFF00)|v; cyc=3; }
    } break;
    case 0xB5: { uint8_t v = rd(ZPX,ud); set_nz8(c,v); c->A=(c->A&0xFF00)|v; cyc=4; } break;
    case 0xAD: { /* LDA abs */
        uint16_t ea = ABS;
        if (!m8) { uint16_t v=rd16(c,ea,rd,ud); set_nz16(c,v); c->A=v; cyc=5; }
        else     { uint8_t  v=rd(ea,ud); set_nz8(c,v); c->A=(c->A&0xFF00)|v; cyc=4; }
    } break;
    case 0xBD: { uint8_t v = rd(ABSX_r,ud); set_nz8(c,v); c->A=(c->A&0xFF00)|v; cyc=4; } break;
    case 0xB9: { uint8_t v = rd(ABSY_r,ud); set_nz8(c,v); c->A=(c->A&0xFF00)|v; cyc=4; } break;
    case 0xA1: { uint8_t v = rd(ZPIX,ud);   set_nz8(c,v); c->A=(c->A&0xFF00)|v; cyc=6; } break;
    case 0xB1: { uint8_t v = rd(ZPIY_r,ud); set_nz8(c,v); c->A=(c->A&0xFF00)|v; cyc=5; } break;
    case 0xB2: { /* 65C02 (ZP) */
        if (c->type == CPU_6502) { /* NOP on 6502 */ cyc=2; break; }
        uint8_t v = rd(ZPI,ud); set_nz8(c,v); c->A=(c->A&0xFF00)|v; cyc=5; } break;

    /* LDX */
    case 0xA2: { /* LDX imm */
        if (!x8) { uint16_t v=IMM16; set_nz16(c,v); c->X=v; cyc=3; }
        else     { uint8_t  v=IMM8;  set_nz8(c,v);  c->X=(c->X&0xFF00)|v; cyc=2; }
    } break;
    case 0xA6: { uint8_t v = rd(ZP,ud); set_nz8(c,v); c->X=(c->X&0xFF00)|v; cyc=3; } break;
    case 0xB6: { uint8_t v = rd(ZPY,ud); set_nz8(c,v); c->X=(c->X&0xFF00)|v; cyc=4; } break;
    case 0xAE: { uint8_t v = rd(ABS,ud); set_nz8(c,v); c->X=(c->X&0xFF00)|v; cyc=4; } break;
    case 0xBE: { uint8_t v = rd(ABSY_r,ud); set_nz8(c,v); c->X=(c->X&0xFF00)|v; cyc=4; } break;

    /* LDY */
    case 0xA0: { /* LDY imm */
        if (!x8) { uint16_t v=IMM16; set_nz16(c,v); c->Y=v; cyc=3; }
        else     { uint8_t  v=IMM8;  set_nz8(c,v);  c->Y=(c->Y&0xFF00)|v; cyc=2; }
    } break;
    case 0xA4: { uint8_t v = rd(ZP,ud); set_nz8(c,v); c->Y=(c->Y&0xFF00)|v; cyc=3; } break;
    case 0xB4: { uint8_t v = rd(ZPX,ud); set_nz8(c,v); c->Y=(c->Y&0xFF00)|v; cyc=4; } break;
    case 0xAC: { uint8_t v = rd(ABS,ud); set_nz8(c,v); c->Y=(c->Y&0xFF00)|v; cyc=4; } break;
    case 0xBC: { uint8_t v = rd(ABSX_r,ud); set_nz8(c,v); c->Y=(c->Y&0xFF00)|v; cyc=4; } break;

    /* ------------------------------------------------------------------ */
    /* STA */
    case 0x85: { /* STA zp */
        uint16_t ea = ZP;
        if (!m8) { wr(ea,LO(c->A),ud); wr((uint16_t)(ea+1),HI(c->A),ud); cyc=4; }
        else     { wr(ea,LO(c->A),ud); cyc=3; }
    } break;
    case 0x95: wr(ZPX,LO(c->A), ud); cyc=4; break;
    case 0x8D: { /* STA abs */
        uint16_t ea = ABS;
        if (!m8) { wr(ea,LO(c->A),ud); wr((uint16_t)(ea+1),HI(c->A),ud); cyc=5; }
        else     { wr(ea,LO(c->A),ud); cyc=4; }
    } break;
    case 0x9D: wr(ABSX_w,LO(c->A),ud); cyc=5; break;
    case 0x99: wr(ABSY_w,LO(c->A),ud); cyc=5; break;
    case 0x81: wr(ZPIX,LO(c->A),ud); cyc=6; break;
    case 0x91: wr(ZPIY_w,LO(c->A),ud); cyc=6; break;
    case 0x92: { /* 65C02 (ZP) */
        if (c->type == CPU_6502) { cyc=2; break; }
        wr(ZPI,LO(c->A),ud); cyc=5; } break;

    /* STX */
    case 0x86: wr(ZP, LO(c->X),ud); cyc=3; break;
    case 0x96: wr(ZPY,LO(c->X),ud); cyc=4; break;
    case 0x8E: wr(ABS,LO(c->X),ud); cyc=4; break;

    /* STY */
    case 0x84: wr(ZP, LO(c->Y),ud); cyc=3; break;
    case 0x94: wr(ZPX,LO(c->Y),ud); cyc=4; break;
    case 0x8C: wr(ABS,LO(c->Y),ud); cyc=4; break;

    /* STZ (65C02) */
    case 0x64: if (c->type==CPU_6502){cyc=2;break;} wr(ZP, 0,ud); cyc=3; break;
    case 0x74: if (c->type==CPU_6502){cyc=2;break;} wr(ZPX,0,ud); cyc=4; break;
    case 0x9C: if (c->type==CPU_6502){cyc=2;break;} wr(ABS,0,ud); cyc=4; break;
    case 0x9E: if (c->type==CPU_6502){cyc=2;break;} wr(ABSX_w,0,ud); cyc=5; break;

    /* ------------------------------------------------------------------ */
    /* Transfer */
    case 0xAA: set_nz8(c,LO(c->A)); c->X=(c->X&0xFF00)|LO(c->A); cyc=2; break;/*TAX*/
    case 0xA8: set_nz8(c,LO(c->A)); c->Y=(c->Y&0xFF00)|LO(c->A); cyc=2; break;/*TAY*/
    case 0xBA: set_nz8(c,LO(c->SP));c->X=(c->X&0xFF00)|LO(c->SP);cyc=2; break;/*TSX*/
    case 0x8A: set_nz8(c,LO(c->X)); c->A=(c->A&0xFF00)|LO(c->X); cyc=2; break;/*TXA*/
    case 0x9A: c->SP=(c->SP&0xFF00)|LO(c->X); cyc=2; break;                    /*TXS*/
    case 0x98: set_nz8(c,LO(c->Y)); c->A=(c->A&0xFF00)|LO(c->Y); cyc=2; break;/*TYA*/

    /* ------------------------------------------------------------------ */
    /* Stack */
    case 0x48: { /* PHA */
        if (c->type == CPU_65816 && !c->emulation) {
            if (!m8) { push16_816(c,c->A,wr,ud); cyc=4; }
            else     { push8_816(c,LO(c->A),wr,ud); cyc=3; }
        } else { push8(c,LO(c->A),wr,ud); cyc=3; }
    } break;
    case 0x08: { /* PHP */
        if (c->type == CPU_65816 && !c->emulation)
            push8_816(c, c->P, wr, ud);
        else
            push8(c, c->P | FLAG_U | FLAG_B, wr, ud);
        cyc = 3;
    } break;
    case 0x68: { /* PLA */
        if (c->type == CPU_65816 && !c->emulation) {
            if (!m8) { uint16_t v=pop16_816(c,rd,ud); set_nz16(c,v); c->A=v; cyc=5; }
            else     { uint8_t  v=pop8_816(c,rd,ud);  set_nz8(c,v); c->A=(c->A&0xFF00)|v; cyc=4; }
        } else {
            uint8_t v=pop8(c,rd,ud); set_nz8(c,v); c->A=(c->A&0xFF00)|v; cyc=4;
        }
    } break;
    case 0x28: { /* PLP */
        if (c->type == CPU_65816 && !c->emulation) {
            c->P = pop8_816(c, rd, ud);
            /* In native mode, M and X can be 0; don't force them */
        } else {
            c->P = (pop8(c, rd, ud) | FLAG_U) & ~FLAG_B;
        }
        cyc = 4;
    } break;
    /* 65C02 extras */
    case 0xDA: { /* PHX (65C02+) */
        if (c->type==CPU_6502){cyc=2;break;}
        if (c->type==CPU_65816 && !c->emulation) {
            if (!x8) { push16_816(c,c->X,wr,ud); cyc=4; }
            else     { push8_816(c,LO(c->X),wr,ud); cyc=3; }
        } else { push8(c,LO(c->X),wr,ud); cyc=3; }
    } break;
    case 0x5A: { /* PHY (65C02+) */
        if (c->type==CPU_6502){cyc=2;break;}
        if (c->type==CPU_65816 && !c->emulation) {
            if (!x8) { push16_816(c,c->Y,wr,ud); cyc=4; }
            else     { push8_816(c,LO(c->Y),wr,ud); cyc=3; }
        } else { push8(c,LO(c->Y),wr,ud); cyc=3; }
    } break;
    case 0xFA: { /* PLX (65C02+) */
        if (c->type==CPU_6502){cyc=2;break;}
        if (c->type==CPU_65816 && !c->emulation) {
            if (!x8) { uint16_t v=pop16_816(c,rd,ud); set_nz16(c,v); c->X=v; cyc=5; }
            else     { uint8_t  v=pop8_816(c,rd,ud);  set_nz8(c,v); c->X=(c->X&0xFF00)|v; cyc=4; }
        } else { uint8_t v=pop8(c,rd,ud); set_nz8(c,v); c->X=(c->X&0xFF00)|v; cyc=4; }
    } break;
    case 0x7A: { /* PLY (65C02+) */
        if (c->type==CPU_6502){cyc=2;break;}
        if (c->type==CPU_65816 && !c->emulation) {
            if (!x8) { uint16_t v=pop16_816(c,rd,ud); set_nz16(c,v); c->Y=v; cyc=5; }
            else     { uint8_t  v=pop8_816(c,rd,ud);  set_nz8(c,v); c->Y=(c->Y&0xFF00)|v; cyc=4; }
        } else { uint8_t v=pop8(c,rd,ud); set_nz8(c,v); c->Y=(c->Y&0xFF00)|v; cyc=4; }
    } break;

    /* ------------------------------------------------------------------ */
    /* ALU — AND */
    case 0x29: { uint8_t v=IMM8;      c->A&=v; set_nz8(c,LO(c->A)); cyc=2; } break;
    case 0x25: { uint8_t v=rd(ZP,ud); c->A&=v; set_nz8(c,LO(c->A)); cyc=3; } break;
    case 0x35: { uint8_t v=rd(ZPX,ud);c->A&=v; set_nz8(c,LO(c->A)); cyc=4; } break;
    case 0x2D: { uint8_t v=rd(ABS,ud);c->A&=v; set_nz8(c,LO(c->A)); cyc=4; } break;
    case 0x3D: { uint8_t v=rd(ABSX_r,ud);c->A&=v; set_nz8(c,LO(c->A)); cyc=4; } break;
    case 0x39: { uint8_t v=rd(ABSY_r,ud);c->A&=v; set_nz8(c,LO(c->A)); cyc=4; } break;
    case 0x21: { uint8_t v=rd(ZPIX,ud);  c->A&=v; set_nz8(c,LO(c->A)); cyc=6; } break;
    case 0x31: { uint8_t v=rd(ZPIY_r,ud);c->A&=v; set_nz8(c,LO(c->A)); cyc=5; } break;
    case 0x32: if(c->type==CPU_6502){cyc=2;break;} { uint8_t v=rd(ZPI,ud); c->A&=v; set_nz8(c,LO(c->A)); cyc=5; } break;

    /* ORA */
    case 0x09: { uint8_t v=IMM8;      c->A|=v; set_nz8(c,LO(c->A)); cyc=2; } break;
    case 0x05: { uint8_t v=rd(ZP,ud); c->A|=v; set_nz8(c,LO(c->A)); cyc=3; } break;
    case 0x15: { uint8_t v=rd(ZPX,ud);c->A|=v; set_nz8(c,LO(c->A)); cyc=4; } break;
    case 0x0D: { uint8_t v=rd(ABS,ud);c->A|=v; set_nz8(c,LO(c->A)); cyc=4; } break;
    case 0x1D: { uint8_t v=rd(ABSX_r,ud);c->A|=v; set_nz8(c,LO(c->A)); cyc=4; } break;
    case 0x19: { uint8_t v=rd(ABSY_r,ud);c->A|=v; set_nz8(c,LO(c->A)); cyc=4; } break;
    case 0x01: { uint8_t v=rd(ZPIX,ud);  c->A|=v; set_nz8(c,LO(c->A)); cyc=6; } break;
    case 0x11: { uint8_t v=rd(ZPIY_r,ud);c->A|=v; set_nz8(c,LO(c->A)); cyc=5; } break;
    case 0x12: if(c->type==CPU_6502){cyc=2;break;} { uint8_t v=rd(ZPI,ud); c->A|=v; set_nz8(c,LO(c->A)); cyc=5; } break;

    /* EOR */
    case 0x49: { uint8_t v=IMM8;      c->A^=v; set_nz8(c,LO(c->A)); cyc=2; } break;
    case 0x45: { uint8_t v=rd(ZP,ud); c->A^=v; set_nz8(c,LO(c->A)); cyc=3; } break;
    case 0x55: { uint8_t v=rd(ZPX,ud);c->A^=v; set_nz8(c,LO(c->A)); cyc=4; } break;
    case 0x4D: { uint8_t v=rd(ABS,ud);c->A^=v; set_nz8(c,LO(c->A)); cyc=4; } break;
    case 0x5D: { uint8_t v=rd(ABSX_r,ud);c->A^=v; set_nz8(c,LO(c->A)); cyc=4; } break;
    case 0x59: { uint8_t v=rd(ABSY_r,ud);c->A^=v; set_nz8(c,LO(c->A)); cyc=4; } break;
    case 0x41: { uint8_t v=rd(ZPIX,ud);  c->A^=v; set_nz8(c,LO(c->A)); cyc=6; } break;
    case 0x51: { uint8_t v=rd(ZPIY_r,ud);c->A^=v; set_nz8(c,LO(c->A)); cyc=5; } break;
    case 0x52: if(c->type==CPU_6502){cyc=2;break;} { uint8_t v=rd(ZPI,ud); c->A^=v; set_nz8(c,LO(c->A)); cyc=5; } break;

    /* ------------------------------------------------------------------ */
    /* ADC */
    case 0x69: adc8(c,IMM8);      cyc=2; break;
    case 0x65: adc8(c,rd(ZP,ud)); cyc=3; break;
    case 0x75: adc8(c,rd(ZPX,ud));cyc=4; break;
    case 0x6D: adc8(c,rd(ABS,ud));cyc=4; break;
    case 0x7D: adc8(c,rd(ABSX_r,ud)); cyc=4; break;
    case 0x79: adc8(c,rd(ABSY_r,ud)); cyc=4; break;
    case 0x61: adc8(c,rd(ZPIX,ud));   cyc=6; break;
    case 0x71: adc8(c,rd(ZPIY_r,ud)); cyc=5; break;
    case 0x72: if(c->type==CPU_6502){cyc=2;break;} adc8(c,rd(ZPI,ud)); cyc=5; break;

    /* SBC */
    case 0xE9: sbc8(c,IMM8);      cyc=2; break;
    case 0xE5: sbc8(c,rd(ZP,ud)); cyc=3; break;
    case 0xF5: sbc8(c,rd(ZPX,ud));cyc=4; break;
    case 0xED: sbc8(c,rd(ABS,ud));cyc=4; break;
    case 0xFD: sbc8(c,rd(ABSX_r,ud)); cyc=4; break;
    case 0xF9: sbc8(c,rd(ABSY_r,ud)); cyc=4; break;
    case 0xE1: sbc8(c,rd(ZPIX,ud));   cyc=6; break;
    case 0xF1: sbc8(c,rd(ZPIY_r,ud)); cyc=5; break;
    case 0xF2: if(c->type==CPU_6502){cyc=2;break;} sbc8(c,rd(ZPI,ud)); cyc=5; break;
    /* EB: undocumented SBC IMM on 6502 (same as E9) */
    case 0xEB:
        if(c->type==CPU_65816){c->A=(uint16_t)((c->A<<8)|(c->A>>8));set_nz8(c,LO(c->A));cyc=3;}
        else if(c->type==CPU_6502){sbc8(c,IMM8);cyc=2;} else return unsupported(c,op);
        break;

    /* ------------------------------------------------------------------ */
    /* CMP */
    case 0xC9: { /* CMP imm */
        if (!m8) { uint16_t v=IMM16; cmp16(c,c->A,v); cyc=3; }
        else     { cmp8(c,LO(c->A),IMM8); cyc=2; }
    } break;
    case 0xC5: cmp8(c,LO(c->A),rd(ZP,ud)); cyc=3; break;
    case 0xD5: cmp8(c,LO(c->A),rd(ZPX,ud));cyc=4; break;
    case 0xCD: cmp8(c,LO(c->A),rd(ABS,ud));cyc=4; break;
    case 0xDD: cmp8(c,LO(c->A),rd(ABSX_r,ud)); cyc=4; break;
    case 0xD9: cmp8(c,LO(c->A),rd(ABSY_r,ud)); cyc=4; break;
    case 0xC1: cmp8(c,LO(c->A),rd(ZPIX,ud));   cyc=6; break;
    case 0xD1: cmp8(c,LO(c->A),rd(ZPIY_r,ud)); cyc=5; break;
    case 0xD2: if(c->type==CPU_6502){cyc=2;break;} cmp8(c,LO(c->A),rd(ZPI,ud)); cyc=5; break;
    /* CPX */
    case 0xE0: { /* CPX imm */
        if (!x8) { uint16_t v=IMM16; cmp16(c,c->X,v); cyc=3; }
        else     { cmp8(c,LO(c->X),IMM8); cyc=2; }
    } break;
    case 0xE4: cmp8(c,LO(c->X),rd(ZP,ud)); cyc=3; break;
    case 0xEC: cmp8(c,LO(c->X),rd(ABS,ud));cyc=4; break;
    /* CPY */
    case 0xC0: { /* CPY imm */
        if (!x8) { uint16_t v=IMM16; cmp16(c,c->Y,v); cyc=3; }
        else     { cmp8(c,LO(c->Y),IMM8); cyc=2; }
    } break;
    case 0xC4: cmp8(c,LO(c->Y),rd(ZP,ud)); cyc=3; break;
    case 0xCC: cmp8(c,LO(c->Y),rd(ABS,ud));cyc=4; break;

    /* ------------------------------------------------------------------ */
    /* INC/DEC */
    case 0xE6: { uint16_t ea=ZP;  uint8_t v=rmw_read8(c,ea,rd,wr,ud)+1; wr(ea,v,ud); set_nz8(c,v); cyc=5; } break;
    case 0xF6: { uint16_t ea=ZPX; uint8_t v=rmw_read8(c,ea,rd,wr,ud)+1; wr(ea,v,ud); set_nz8(c,v); cyc=6; } break;
    case 0xEE: { uint16_t ea=ABS; uint8_t v=rmw_read8(c,ea,rd,wr,ud)+1; wr(ea,v,ud); set_nz8(c,v); cyc=6; } break;
    case 0xFE: { uint16_t ea=ABSX_w; uint8_t v=rmw_read8(c,ea,rd,wr,ud)+1; wr(ea,v,ud); set_nz8(c,v); cyc=7; } break;
    case 0xC6: { uint16_t ea=ZP;  uint8_t v=rmw_read8(c,ea,rd,wr,ud)-1; wr(ea,v,ud); set_nz8(c,v); cyc=5; } break;
    case 0xD6: { uint16_t ea=ZPX; uint8_t v=rmw_read8(c,ea,rd,wr,ud)-1; wr(ea,v,ud); set_nz8(c,v); cyc=6; } break;
    case 0xCE: { uint16_t ea=ABS; uint8_t v=rmw_read8(c,ea,rd,wr,ud)-1; wr(ea,v,ud); set_nz8(c,v); cyc=6; } break;
    case 0xDE: { uint16_t ea=ABSX_w; uint8_t v=rmw_read8(c,ea,rd,wr,ud)-1; wr(ea,v,ud); set_nz8(c,v); cyc=7; } break;
    /* INX/INY/DEX/DEY */
    case 0xE8: { uint8_t v=LO(c->X)+1; c->X=(c->X&0xFF00)|v; set_nz8(c,v); cyc=2; } break;
    case 0xC8: { uint8_t v=LO(c->Y)+1; c->Y=(c->Y&0xFF00)|v; set_nz8(c,v); cyc=2; } break;
    case 0xCA: { uint8_t v=LO(c->X)-1; c->X=(c->X&0xFF00)|v; set_nz8(c,v); cyc=2; } break;
    case 0x88: { uint8_t v=LO(c->Y)-1; c->Y=(c->Y&0xFF00)|v; set_nz8(c,v); cyc=2; } break;
    /* INC/DEC A (65C02) */
    case 0x1A: if(c->type==CPU_6502){cyc=2;break;} { uint8_t v=LO(c->A)+1; c->A=(c->A&0xFF00)|v; set_nz8(c,v); cyc=2; } break;
    case 0x3A: if(c->type==CPU_6502){cyc=2;break;} { uint8_t v=LO(c->A)-1; c->A=(c->A&0xFF00)|v; set_nz8(c,v); cyc=2; } break;

    /* ------------------------------------------------------------------ */
    /* Shifts */
    case 0x0A: { uint8_t v=do_asl(c,LO(c->A)); c->A=(c->A&0xFF00)|v; cyc=2; } break;
    case 0x06: { uint16_t ea=ZP;  wr(ea,do_asl(c,rmw_read8(c,ea,rd,wr,ud)),ud); cyc=5; } break;
    case 0x16: { uint16_t ea=ZPX; wr(ea,do_asl(c,rmw_read8(c,ea,rd,wr,ud)),ud); cyc=6; } break;
    case 0x0E: { uint16_t ea=ABS; wr(ea,do_asl(c,rmw_read8(c,ea,rd,wr,ud)),ud); cyc=6; } break;
    case 0x1E: { uint16_t ea=(c->type==CPU_65C02)?ABSX_r:ABSX_w; wr(ea,do_asl(c,rmw_read8(c,ea,rd,wr,ud)),ud); cyc=c->type==CPU_65C02?6:7; } break;

    case 0x4A: { uint8_t v=do_lsr(c,LO(c->A)); c->A=(c->A&0xFF00)|v; cyc=2; } break;
    case 0x46: { uint16_t ea=ZP;  wr(ea,do_lsr(c,rmw_read8(c,ea,rd,wr,ud)),ud); cyc=5; } break;
    case 0x56: { uint16_t ea=ZPX; wr(ea,do_lsr(c,rmw_read8(c,ea,rd,wr,ud)),ud); cyc=6; } break;
    case 0x4E: { uint16_t ea=ABS; wr(ea,do_lsr(c,rmw_read8(c,ea,rd,wr,ud)),ud); cyc=6; } break;
    case 0x5E: { uint16_t ea=(c->type==CPU_65C02)?ABSX_r:ABSX_w; wr(ea,do_lsr(c,rmw_read8(c,ea,rd,wr,ud)),ud); cyc=c->type==CPU_65C02?6:7; } break;

    case 0x2A: { uint8_t v=do_rol(c,LO(c->A)); c->A=(c->A&0xFF00)|v; cyc=2; } break;
    case 0x26: { uint16_t ea=ZP;  wr(ea,do_rol(c,rmw_read8(c,ea,rd,wr,ud)),ud); cyc=5; } break;
    case 0x36: { uint16_t ea=ZPX; wr(ea,do_rol(c,rmw_read8(c,ea,rd,wr,ud)),ud); cyc=6; } break;
    case 0x2E: { uint16_t ea=ABS; wr(ea,do_rol(c,rmw_read8(c,ea,rd,wr,ud)),ud); cyc=6; } break;
    case 0x3E: { uint16_t ea=(c->type==CPU_65C02)?ABSX_r:ABSX_w; wr(ea,do_rol(c,rmw_read8(c,ea,rd,wr,ud)),ud); cyc=c->type==CPU_65C02?6:7; } break;

    case 0x6A: { uint8_t v=do_ror(c,LO(c->A)); c->A=(c->A&0xFF00)|v; cyc=2; } break;
    case 0x66: { uint16_t ea=ZP;  wr(ea,do_ror(c,rmw_read8(c,ea,rd,wr,ud)),ud); cyc=5; } break;
    case 0x76: { uint16_t ea=ZPX; wr(ea,do_ror(c,rmw_read8(c,ea,rd,wr,ud)),ud); cyc=6; } break;
    case 0x6E: { uint16_t ea=ABS; wr(ea,do_ror(c,rmw_read8(c,ea,rd,wr,ud)),ud); cyc=6; } break;
    case 0x7E: { uint16_t ea=(c->type==CPU_65C02)?ABSX_r:ABSX_w; wr(ea,do_ror(c,rmw_read8(c,ea,rd,wr,ud)),ud); cyc=c->type==CPU_65C02?6:7; } break;

    /* ------------------------------------------------------------------ */
    /* BIT */
    case 0x24: do_bit8(c,rd(ZP,ud));  cyc=3; break;
    case 0x2C: do_bit8(c,rd(ABS,ud)); cyc=4; break;
    /* 65C02 extras */
    case 0x89: if(c->type==CPU_6502){cyc=2;break;} { uint8_t v=IMM8; c->P=(c->P&~FLAG_Z)|((v&LO(c->A))?0:FLAG_Z); cyc=2; } break;
    case 0x34: if(c->type==CPU_6502){cyc=2;break;} do_bit8(c,rd(ZPX,ud)); cyc=4; break;
    case 0x3C: if(c->type==CPU_6502){cyc=2;break;} do_bit8(c,rd(ABSX_r,ud)); cyc=4; break;

    /* TRB/TSB (65C02) */
    case 0x14: if(c->type==CPU_6502){cyc=2;break;} { uint16_t ea=ZP; uint8_t v=rmw_read8(c,ea,rd,wr,ud); c->P=(c->P&~FLAG_Z)|((v&LO(c->A))?0:FLAG_Z); wr(ea,v&~LO(c->A),ud); cyc=5; } break; /* TRB zp */
    case 0x04: if(c->type==CPU_6502){cyc=2;break;} { uint16_t ea=ZP; uint8_t v=rmw_read8(c,ea,rd,wr,ud); c->P=(c->P&~FLAG_Z)|((v&LO(c->A))?0:FLAG_Z); wr(ea,v|LO(c->A),ud); cyc=5; } break;  /* TSB zp */
    case 0x1C: if(c->type==CPU_6502){cyc=2;break;} { uint16_t ea=ABS; uint8_t v=rmw_read8(c,ea,rd,wr,ud); c->P=(c->P&~FLAG_Z)|((v&LO(c->A))?0:FLAG_Z); wr(ea,v&~LO(c->A),ud); cyc=6; } break;
    case 0x0C: if(c->type==CPU_6502){cyc=2;break;} { uint16_t ea=ABS; uint8_t v=rmw_read8(c,ea,rd,wr,ud); c->P=(c->P&~FLAG_Z)|((v&LO(c->A))?0:FLAG_Z); wr(ea,v|LO(c->A),ud); cyc=6; } break;

    /* ------------------------------------------------------------------ */
    /* Flag ops */
    case 0x18: c->P &= ~FLAG_C; cyc=2; break; /* CLC */
    case 0x38: c->P |=  FLAG_C; cyc=2; break; /* SEC */
    case 0x58: c->P &= ~FLAG_I; cyc=2; break; /* CLI */
    case 0x78: c->P |=  FLAG_I; cyc=2; break; /* SEI */
    case 0xD8: c->P &= ~FLAG_D; cyc=2; break; /* CLD */
    case 0xF8: c->P |=  FLAG_D; cyc=2; break; /* SED */
    case 0xB8: c->P &= ~FLAG_V; cyc=2; break; /* CLV */

    /* ------------------------------------------------------------------ */
    /* Branches */
    case 0x90: { int8_t o=IMM8; cyc=2+do_branch(c,!(c->P&FLAG_C),o); } break; /* BCC */
    case 0xB0: { int8_t o=IMM8; cyc=2+do_branch(c, (c->P&FLAG_C),o); } break; /* BCS */
    case 0xF0: { int8_t o=IMM8; cyc=2+do_branch(c, (c->P&FLAG_Z),o); } break; /* BEQ */
    case 0xD0: { int8_t o=IMM8; cyc=2+do_branch(c,!(c->P&FLAG_Z),o); } break; /* BNE */
    case 0x30: { int8_t o=IMM8; cyc=2+do_branch(c, (c->P&FLAG_N),o); } break; /* BMI */
    case 0x10: { int8_t o=IMM8; cyc=2+do_branch(c,!(c->P&FLAG_N),o); } break; /* BPL */
    case 0x70: { int8_t o=IMM8; cyc=2+do_branch(c, (c->P&FLAG_V),o); } break; /* BVS */
    case 0x50: { int8_t o=IMM8; cyc=2+do_branch(c,!(c->P&FLAG_V),o); } break; /* BVC */
    /* BRA (65C02) */
    case 0x80: if(c->type==CPU_6502){cyc=2;break;} { int8_t o=IMM8; cyc=2+do_branch(c,true,o); } break;

    /* ------------------------------------------------------------------ */
    /* JMP */
    case 0x4C: c->PC=ABS; cyc=3; break; /* JMP abs */
    case 0x6C: { /* JMP (ind) — 6502 page wrap bug */
        uint16_t ptr=ABS;
        c->PC = (c->type==CPU_6502 ? rd16_bug(ptr,rd,ud) : bank_word(ptr,rd,ud));
        cyc=c->type==CPU_65C02?6:5; } break;
    case 0x7C: if(c->type==CPU_6502){cyc=2;break;} /* JMP (abs,X) 65C02 */
        { uint16_t ptr=(uint16_t)(ABS+c->X); c->PC=bank_word(((uint32_t)c->PBR<<16)|ptr,rd,ud); cyc=6; } break;

    /* JSR / RTS / RTI */
    case 0x20: { /* JSR abs */
        uint16_t dst = ABS;
        if (c->type == CPU_65816 && !c->emulation)
            push16_816(c, (uint16_t)(c->PC-1), wr, ud);
        else
            push16(c, (uint16_t)(c->PC-1), wr, ud);
        c->PC = dst;
        cyc = 6;
    } break;
    case 0x60: { /* RTS */
        uint16_t dst;
        if (c->type == CPU_65816 && !c->emulation)
            dst = pop16_816(c, rd, ud);
        else
            dst = pop16(c, rd, ud);
        c->PC = (uint16_t)(dst+1);
        cyc = 6;
    } break;
    case 0x40: { /* RTI */
        if (c->type == CPU_65816 && !c->emulation) {
            c->P   = pop8_816(c, rd, ud);
            c->PC  = pop16_816(c, rd, ud);
            c->PBR = pop8_816(c, rd, ud);
        } else {
            c->P  = (pop8(c, rd, ud) | FLAG_U) & ~FLAG_B;
            c->PC = pop16(c, rd, ud);
        }
        cyc = (c->type==CPU_65816 && !c->emulation) ? 7 : 6;
    } break;

    case 0xDC: { /* JML [abs] */
        if (c->type != CPU_65816) break;
        uint16_t ptr=ABS;
        c->PC=bank_word(ptr,rd,ud);
        c->PBR=rd((uint16_t)(ptr+2),ud); cyc=6;
    } break;
    case 0xFC: { /* JSR (abs,X) */
        if (c->type != CPU_65816) break;
        uint16_t ptr=(uint16_t)(ABS+c->X);
        uint16_t dst=bank_word(((uint32_t)c->PBR<<16)|ptr,rd,ud);
        /* W65C816S section 7.1: this instruction uses a full-width
         * stack during the two pushes, even in emulation mode.
         * The normal post-instruction invariant restores page one. */
        push16_816(c,(uint16_t)(c->PC-1),wr,ud);
        c->PC=dst; cyc=8;
    } break;
    /* BRK */
    case 0x00: {
        (void)IMM8; /* BRK signature/padding byte */
        uint16_t vec = (c->type==CPU_65816&&!c->emulation) ? 0xFFE6 : 0xFFFE;
        do_irq(c,rd,wr,ud,vec,true);
        cyc=(c->type==CPU_65816&&!c->emulation)?8:7;
    } break;

    case 0x02: /* COP */
        if(c->type!=CPU_65816) return unsupported(c,op);
        (void)IMM8;
        do_irq(c,rd,wr,ud,c->emulation?0xfff4:0xffe4,true);
        cyc=c->emulation?7:8;break;
    case 0x42: /* WDM signature byte */
        if(c->type!=CPU_65816) return unsupported(c,op);
        (void)IMM8;cyc=2;break;
    case 0x62: { /* PER: push PC after operand plus signed displacement */
        if(c->type!=CPU_65816) return unsupported(c,op);
        int16_t off=(int16_t)IMM16;
        uint16_t target=(uint16_t)(c->PC+off);
        push16_816(c,target,wr,ud);cyc=6;
    } break;
    /* NOP */
    case 0xEA: cyc=2; break;

    /* ------------------------------------------------------------------ */
    /* Undocumented 6502 opcodes */

    /* ================================================================== */
    /* 65816 / 65C02 extended opcodes                                      */
    /* ================================================================== */

    /* XCE ($FB) — Exchange Carry with Emulation bit */
    case 0xFB: {
        if (c->type != CPU_65816) { cyc=2; break; }
        bool old_e = c->emulation;
        bool old_c = (c->P & FLAG_C) != 0;
        c->emulation = old_c;
        if (old_c) {
            /* switching to emulation: force M=X=1, SP high byte = $01 */
            c->P |= FLAG_M | FLAG_X;
            c->SP = 0x0100 | (c->SP & 0xFF);
        }
        if (old_e) c->P |= FLAG_C; else c->P &= ~FLAG_C;
        cyc = 2;
    } break;

    /* REP ($C2) — Reset bits in P */
    case 0xC2: {
        uint8_t mask = IMM8;
        if (c->type != CPU_65816) { cyc=3; break; }
        c->P &= ~mask;
        if (c->emulation) c->P |= FLAG_M | FLAG_X; /* can't clear in emu */
        cyc = 3;
    } break;

    /* SEP ($E2) — Set bits in P */
    case 0xE2: {
        uint8_t mask = IMM8;
        if (c->type != CPU_65816) { cyc=3; break; }
        c->P |= mask;
        cyc = 3;
    } break;

    /* TCD ($5B) — Transfer 16-bit A to Direct Page */
    case 0x5B: {
        if (c->type != CPU_65816) { cyc=2; break; }
        c->D = c->A; /* full 16-bit A */
        set_nz16(c, c->D);
        cyc = 2;
    } break;

    /* TDC ($7B) — Transfer Direct Page to 16-bit A */
    case 0x7B: {
        if (c->type != CPU_65816) { cyc=2; break; }
        c->A = c->D;
        set_nz16(c, c->A);
        cyc = 2;
    } break;

    /* TCS ($1B) — Transfer 16-bit A to Stack Pointer */
    case 0x1B: {
        if (c->type != CPU_65816) { cyc=2; break; }
        if (c->emulation) c->SP = 0x0100 | (c->A & 0xFF);
        else c->SP = c->A;
        cyc = 2;
    } break;

    /* TSC ($3B) — Transfer Stack Pointer to 16-bit A */
    case 0x3B: {
        if (c->type != CPU_65816) { cyc=2; break; }
        c->A = c->SP;
        set_nz16(c, c->A);
        cyc = 2;
    } break;

    /* TXS — already handled above but 65816 native allows 16-bit */
    /* TXY ($9B) — Transfer X to Y */
    case 0x9B: {
        if (c->type != CPU_65816) { cyc=2; break; }
        bool x8 = c->emulation || (c->P & FLAG_X);
        c->Y = x8 ? (c->X & 0xFF) : c->X;
        if (x8) set_nz8(c,(uint8_t)c->Y); else set_nz16(c,c->Y);
        cyc = 2;
    } break;

    /* TYX ($BB) — Transfer Y to X */
    case 0xBB: {
        if (c->type != CPU_65816) { cyc=2; break; }
        bool x8 = c->emulation || (c->P & FLAG_X);
        c->X = x8 ? (c->Y & 0xFF) : c->Y;
        if (x8) set_nz8(c,(uint8_t)c->X); else set_nz16(c,c->X);
        cyc = 2;
    } break;

    /* PHB ($8B) — Push Data Bank Register */
    case 0x8B: {
        if (c->type != CPU_65816) { cyc=3; break; }
        push8_816(c, c->DBR, wr, ud);
        cyc = 3;
    } break;

    /* PLB ($AB) — Pull Data Bank Register */
    case 0xAB: {
        if (c->type != CPU_65816) { cyc=4; break; }
        c->DBR = pop8_816(c, rd, ud);
        set_nz8(c, c->DBR);
        cyc = 4;
    } break;

    /* PHD ($0B) — Push Direct Page Register */
    case 0x0B: {
        if (c->type != CPU_65816) { cyc=4; break; }
        push16_816(c, c->D, wr, ud);
        cyc = 4;
    } break;

    /* PLD ($2B) — Pull Direct Page Register */
    case 0x2B: {
        if (c->type != CPU_65816) { cyc=5; break; }
        c->D = pop16_816(c, rd, ud);
        set_nz16(c, c->D);
        cyc = 5;
    } break;

    /* PHK ($4B) — Push Program Bank Register */
    case 0x4B: {
        if (c->type != CPU_65816) { cyc=3; break; }
        push8_816(c, c->PBR, wr, ud);
        cyc = 3;
    } break;

    /* RTL ($6B) — Return from Subroutine Long */
    case 0x6B: {
        if (c->type != CPU_65816) { cyc=6; break; }
        uint16_t lo = pop16_816(c, rd, ud);
        uint8_t  bank = pop8_816(c, rd, ud);
        c->PC  = (lo + 1) & 0xFFFF;
        c->PBR = bank;
        cyc = 6;
    } break;

    /* BRL ($82) — Branch Long (16-bit relative) */
    case 0x82: {
        if (c->type != CPU_65816) { cyc=4; break; }
        int16_t off = (int16_t)((uint16_t)IMM16);
        c->PC = (uint16_t)(c->PC + off);
        cyc = 4;
    } break;

    /* PEA ($F4) — Push Effective Absolute Address */
    case 0xF4: {
        if (c->type != CPU_65816) { cyc=5; break; }
        uint16_t addr = (uint16_t)IMM16;
        push16_816(c, addr, wr, ud);
        cyc = 5;
    } break;

    /* PEI ($D4) — Push Effective Indirect Address */
    case 0xD4: {
        if (c->type != CPU_65816) { cyc=6; break; }
        uint8_t dp = IMM8;
        uint16_t addr = bank_word((uint16_t)(c->D + dp), rd, ud);
        push16_816(c, addr, wr, ud);
        cyc = 6 + ((c->D & 255) != 0);
    } break;

    /* MVN ($54) — Block Move Negative (forward, incrementing) */
    case 0x54: {
        if (c->type != CPU_65816) { cyc=1; break; }
        uint8_t dst_bank = IMM8;
        uint8_t src_bank = IMM8;
        c->DBR = dst_bank;
        uint8_t byte = rd(((uint32_t)src_bank << 16) | c->X, ud);
        wr(((uint32_t)dst_bank << 16) | c->Y, byte, ud);
        c->X = (c->X + 1) & 0xFFFF;
        c->Y = (c->Y + 1) & 0xFFFF;
        c->A = (c->A - 1) & 0xFFFF;
        if (c->A != 0xFFFF) c->PC -= 3; /* repeat until A wraps */
        cyc = 7;
    } break;

    /* MVP ($44) — Block Move Positive (backward, decrementing) */
    case 0x44: {
        if (c->type != CPU_65816) { cyc=1; break; }
        uint8_t dst_bank = IMM8;
        uint8_t src_bank = IMM8;
        c->DBR = dst_bank;
        uint8_t byte = rd(((uint32_t)src_bank << 16) | c->X, ud);
        wr(((uint32_t)dst_bank << 16) | c->Y, byte, ud);
        c->X = (c->X - 1) & 0xFFFF;
        c->Y = (c->Y - 1) & 0xFFFF;
        c->A = (c->A - 1) & 0xFFFF;
        if (c->A != 0xFFFF) c->PC -= 3;
        cyc = 7;
    } break;

    /* JSL ($22) — Jump to Subroutine Long */
    case 0x22: {
        if (c->type != CPU_65816) { cyc=8; break; }
        uint16_t lo  = (uint16_t)IMM16;
        uint8_t  bank = IMM8;
        /* push PBR then PC-1 */
        push8_816(c, c->PBR, wr, ud);
        push16_816(c, (uint16_t)(c->PC - 1), wr, ud);
        c->PBR = bank;
        c->PC  = lo;
        cyc = 8;
    } break;

    /* JML ($5C) — Jump Long */
    case 0x5C: {
        if (c->type != CPU_65816) { cyc=4; break; }
        uint16_t lo  = (uint16_t)IMM16;
        uint8_t  bank = IMM8;
        c->PC  = lo;
        c->PBR = bank;
        cyc = 4;
    } break;

    /* STP ($DB) — Stop the Clock */
    case 0xDB: {
        if (c->type == CPU_65816 || c->type == CPU_65C02 || c->stp_on_db) {
            c->stopped = true;
            c->PC--; /* stay on STP */
        }
        cyc = 3;
    } break;

    /* WAI ($CB) — Wait for Interrupt */
    case 0xCB: {
        if (c->type == CPU_65816 || c->type == CPU_65C02) {
            c->waiting = true;
        }
        cyc = 3;
    } break;



    /* LDA long absolute ($AF) - 65816 only */
    case 0xAF: {
        if (c->type != CPU_65816) { cyc=4; break; }
        uint16_t lo   = (uint16_t)IMM16;
        uint8_t  bank = IMM8;
        uint32_t ea   = ((uint32_t)bank << 16) | lo;
        if (!m8) { uint16_t v = (uint16_t)(rd(ea,ud) | (rd(ea+1,ud)<<8)); set_nz16(c,v); c->A=v; cyc=6; }
        else     { uint8_t  v = rd(ea,ud); set_nz8(c,v); c->A=(c->A&0xFF00)|v; cyc=5; }
    } break;

    /* STA long absolute ($8F) - 65816 only */
    case 0x8F: {
        if (c->type != CPU_65816) { cyc=5; break; }
        uint16_t lo   = (uint16_t)IMM16;
        uint8_t  bank = IMM8;
        uint32_t ea   = ((uint32_t)bank << 16) | lo;
        wr(ea, LO(c->A), ud);
        if (!m8) wr(ea+1, HI(c->A), ud);
        cyc = m8 ? 5 : 6;
    } break;

        default:
        return unsupported(c,op);
    }

#undef IMM8
#undef IMM16
#undef ZP
#undef ZPX
#undef ZPY
#undef ABS
#undef ABSX_r
#undef ABSY_r
#undef ABSX_w
#undef ABSY_w
#undef ZPIX
#undef ZPIY_r
#undef ZPIY_w
#undef ZPI

    if (c->type==CPU_65816) {
        if (c->emulation) { c->P |= FLAG_M|FLAG_X; c->SP=0x100|(c->SP&0xff); }
        if (c->P & FLAG_X) { c->X &= 0xff; c->Y &= 0xff; }
    }
    c->PC = (uint16_t)c->PC;
    if (c->type==CPU_65C02 && (c->P&FLAG_D) &&
        ((op&0xe0)==0x60 || (op&0xe0)==0xe0) &&
        ((op&0x1f)==1 || (op&0x1f)==5 || (op&0x1f)==9 || (op&0x1f)==13 ||
         (op&0x1f)==17 || (op&0x1f)==18 || (op&0x1f)==21 ||
         (op&0x1f)==25 || (op&0x1f)==29)) cyc++;
    cyc += page_cycles;
    c->cycles += cyc;
    return cyc;
}

/* ---------------------------------------------------------------------------
 * cpu_flags_str
 * ------------------------------------------------------------------------- */
void cpu_flags_str(uint8_t P, cpu_type_t type, bool emulation, char *out) {
    /* NV-BDIZC for 6502/65C02, NVMXDIZC for 65816 native */
    const char *names = (type == CPU_65816 && !emulation)
                        ? "NVMXDIZC"
                        : "NV-BDIZC";
    for (int i = 0; i < 8; i++) {
        out[i] = (P & (0x80 >> i)) ? names[i] : '.';
    }
    out[8] = 0;
}

/* ---------------------------------------------------------------------------
 * cpu_disasm — minimal disassembler
 * ------------------------------------------------------------------------- */
#include "../core/opcode_disasm.h"

int cpu_disasm_ex(cpu_type_t type, uint32_t addr, uint8_t bank,
                  cpu_read_fn rd, void *ud, char *buf, size_t buf_len,
                  bool m8, bool x8, bool allow_undoc, bool stp_on_db) {
    unsigned mask=type==CPU_65816 ? OP_CPU_65816 :
                  type==CPU_65C02 ? OP_CPU_65C02 : OP_CPU_6502;
    return opcode_disasm(mask,(uint16_t)addr,bank,rd,ud,buf,buf_len,
                         m8,x8,allow_undoc,stp_on_db,'$');
}
int cpu_disasm(cpu_type_t type, uint32_t addr, uint8_t bank,
               cpu_read_fn rd, void *ud, char *buf, size_t buf_len,
               bool m8, bool x8) {
    return cpu_disasm_ex(type,addr,bank,rd,ud,buf,buf_len,m8,x8,false,false);
}
