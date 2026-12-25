#pragma once
#include "opcode_tables.h"
#include <stdbool.h>
#include <stdio.h>
#include <string.h>

/* Instructions recognised by the CPU but not currently offered by the
 * assembler. They are disassembly-only, never accepted as new source syntax. */
static const op_t disasm_extras[] = {
    {"SBC", AM_IMM, OP_CPU_6502, 0xEB, 2},
    {"JAM", AM_IMP, OP_CPU_6502, 0x02, 1},
    {"JAM", AM_IMP, OP_CPU_6502, 0x12, 1},
    {"JAM", AM_IMP, OP_CPU_6502, 0x22, 1},
    {"JAM", AM_IMP, OP_CPU_6502, 0x32, 1},
    {"JAM", AM_IMP, OP_CPU_6502, 0x42, 1},
    {"JAM", AM_IMP, OP_CPU_6502, 0x52, 1},
    {"JAM", AM_IMP, OP_CPU_6502, 0x62, 1},
    {"JAM", AM_IMP, OP_CPU_6502, 0x72, 1},
    {"JAM", AM_IMP, OP_CPU_6502, 0x92, 1},
    {"JAM", AM_IMP, OP_CPU_6502, 0xB2, 1},
    {"JAM", AM_IMP, OP_CPU_6502, 0xD2, 1},
    {"JAM", AM_IMP, OP_CPU_6502, 0xF2, 1},
    {"NOP", AM_IMP, OP_CPU_6502, 0x1A, 1},
    {"NOP", AM_IMP, OP_CPU_6502, 0x3A, 1},
    {"NOP", AM_IMP, OP_CPU_6502, 0x5A, 1},
    {"NOP", AM_IMP, OP_CPU_6502, 0x7A, 1},
    {"NOP", AM_IMP, OP_CPU_6502, 0xDA, 1},
    {"NOP", AM_IMP, OP_CPU_6502, 0xFA, 1},
    {"NOP", AM_IMM, OP_CPU_6502, 0x80, 2},
    {"NOP", AM_IMM, OP_CPU_6502, 0x82, 2},
    {"NOP", AM_IMM, OP_CPU_6502, 0x89, 2},
    {"NOP", AM_IMM, OP_CPU_6502, 0xC2, 2},
    {"NOP", AM_IMM, OP_CPU_6502, 0xE2, 2},
    {"NOP", AM_ZP, OP_CPU_6502, 0x04, 2},
    {"NOP", AM_ZP, OP_CPU_6502, 0x44, 2},
    {"NOP", AM_ZP, OP_CPU_6502, 0x64, 2},
    {"NOP", AM_ZPX, OP_CPU_6502, 0x14, 2},
    {"NOP", AM_ZPX, OP_CPU_6502, 0x34, 2},
    {"NOP", AM_ZPX, OP_CPU_6502, 0x54, 2},
    {"NOP", AM_ZPX, OP_CPU_6502, 0x74, 2},
    {"NOP", AM_ZPX, OP_CPU_6502, 0xD4, 2},
    {"NOP", AM_ZPX, OP_CPU_6502, 0xF4, 2},
    {"NOP", AM_ABS, OP_CPU_6502, 0x0C, 3},
    {"NOP", AM_ABSX, OP_CPU_6502, 0x1C, 3},
    {"NOP", AM_ABSX, OP_CPU_6502, 0x3C, 3},
    {"NOP", AM_ABSX, OP_CPU_6502, 0x5C, 3},
    {"NOP", AM_ABSX, OP_CPU_6502, 0x7C, 3},
    {"NOP", AM_ABSX, OP_CPU_6502, 0xDC, 3},
    {"NOP", AM_ABSX, OP_CPU_6502, 0xFC, 3},
};

/* Exact CPU-specific descriptors take precedence over inherited instructions.
 * In particular, the 65816 does not inherit Rockwell bit instructions. */
static inline op_t opcode_decode(unsigned cpu, uint8_t opcode,
                                 bool allow_undoc, bool stp_on_db) {
    if (cpu==OP_CPU_6502 && opcode==0xDB && stp_on_db)
        return (op_t){"STP", AM_IMP, OP_CPU_6502, 0xDB, 1};
    unsigned mask=cpu==OP_CPU_65816 ? OP_CPU_65816|OP_CPU_65C02 :
                  cpu==OP_CPU_65C02 ? OP_CPU_65C02 : OP_CPU_6502;
    /* The shared official table puts 65816-specific entries last. */
    for (size_t i=sizeof g_ops/sizeof *g_ops; i>0; --i)
        if (g_ops[i-1].opcode==opcode && (g_ops[i-1].cpu_mask&mask))
            return g_ops[i-1];
    if (cpu==OP_CPU_65C02)
        for(size_t i=0;i<sizeof g_cmos_nops/sizeof *g_cmos_nops;i++)
            if(g_cmos_nops[i].opcode==opcode) return g_cmos_nops[i];
    if (cpu==OP_CPU_6502 && allow_undoc && opcode==0xeb) return disasm_extras[0];
    if (cpu==OP_CPU_6502 && allow_undoc)
        for (size_t i=0;i<sizeof g_ops_undoc/sizeof *g_ops_undoc;++i)
            if (g_ops_undoc[i].opcode==opcode) return g_ops_undoc[i];
    if (cpu!=OP_CPU_6502 || allow_undoc)
        for (size_t i=0;i<sizeof disasm_extras/sizeof *disasm_extras;++i)
            if (disasm_extras[i].opcode==opcode &&
                disasm_extras[i].cpu_mask==cpu) return disasm_extras[i];
    return (op_t){NULL, AM_NONE, 0, opcode, 1};
}

typedef uint8_t (*opcode_read_fn)(uint32_t, void *);

/* Fetch only this instruction's bytes, wrapping within its program bank.
 * Prefix '&' is the editor's BBC-style notation; '$' is the simulator's. */
static inline int opcode_disasm(unsigned cpu, uint16_t pc, uint8_t bank,
                                 opcode_read_fn rd, void *ud,
                                 char *out, size_t out_sz, bool m8, bool x8,
                                 bool allow_undoc, bool stp_on_db, char prefix) {
    uint32_t base=cpu==OP_CPU_65816 ? (uint32_t)bank<<16 : 0;
    uint8_t opcode=rd(base|pc,ud);
    op_t op=opcode_decode(cpu,opcode,allow_undoc,stp_on_db);
    if(!op.mn) {
        if(prefix=='&') snprintf(out,out_sz,".byte &%02X",opcode);
        else snprintf(out,out_sz,"???");
        return 1;
    }
    unsigned len=op.bytes;
    if(cpu==OP_CPU_65816 && op.am==AM_IMM) {
        switch(opcode) {
        case 0x09:case 0x29:case 0x49:case 0x69:case 0x89:case 0xA9:
        case 0xC9:case 0xE9: if(!m8) len=3; break;
        case 0xA0:case 0xA2:case 0xC0:case 0xE0: if(!x8) len=3; break;
        }
    }
    unsigned b1=0,b2=0,b3=0;
    if(len>=2) b1=rd(base|(uint16_t)(pc+1),ud);
    if(len>=3) b2=rd(base|(uint16_t)(pc+2),ud);
    if(len>=4) b3=rd(base|(uint16_t)(pc+3),ud);
    unsigned w=b1|(b2<<8);
    char operand[64]="";
    switch(op.am) {
    case AM_ACC: snprintf(operand,sizeof operand,"A"); break;
    case AM_IMM:
        if(len==3) snprintf(operand,sizeof operand,"#%c%04X",prefix,w);
        else snprintf(operand,sizeof operand,"#%c%02X",prefix,b1);
        break;
    case AM_ZP: snprintf(operand,sizeof operand,"%c%02X",prefix,b1); break;
    case AM_ZPX: snprintf(operand,sizeof operand,"%c%02X,X",prefix,b1); break;
    case AM_ZPY: snprintf(operand,sizeof operand,"%c%02X,Y",prefix,b1); break;
    case AM_ABS: snprintf(operand,sizeof operand,"%c%04X",prefix,w); break;
    case AM_ABSX: snprintf(operand,sizeof operand,"%c%04X,X",prefix,w); break;
    case AM_ABSY: snprintf(operand,sizeof operand,"%c%04X,Y",prefix,w); break;
    case AM_IND: snprintf(operand,sizeof operand,"(%c%04X)",prefix,w); break;
    case AM_INDX: snprintf(operand,sizeof operand,"(%c%02X,X)",prefix,b1); break;
    case AM_INDY: snprintf(operand,sizeof operand,"(%c%02X),Y",prefix,b1); break;
    case AM_ZPIND: snprintf(operand,sizeof operand,"(%c%02X)",prefix,b1); break;
    case AM_ABSINDX: snprintf(operand,sizeof operand,"(%c%04X,X)",prefix,w); break;
    case AM_REL: snprintf(operand,sizeof operand,"%c%04X",prefix,(unsigned)(uint16_t)(pc+2+(int8_t)b1)); break;
    case AM_ZPREL: snprintf(operand,sizeof operand,"%c%02X,%c%04X",prefix,b1,prefix,(unsigned)(uint16_t)(pc+3+(int8_t)b2)); break;
    case AM_LONG: case AM_LONGX:
        snprintf(operand,sizeof operand,prefix=='&'?"$%02X%04X%s":"$%02X:%04X%s",b3,w,op.am==AM_LONGX?",X":""); break;
    case AM_SR: snprintf(operand,sizeof operand,"$%02X,S",b1); break;
    case AM_SRINY: snprintf(operand,sizeof operand,"($%02X,S),Y",b1); break;
    case AM_INDL: snprintf(operand,sizeof operand,"[$%02X]",b1); break;
    case AM_INDLY: snprintf(operand,sizeof operand,"[$%02X],Y",b1); break;
    case AM_ABSL: snprintf(operand,sizeof operand,"[$%04X]",w); break;
    case AM_RELL: snprintf(operand,sizeof operand,"$%04X",(unsigned)(uint16_t)(pc+3+(int16_t)w)); break;
    case AM_BLK: snprintf(operand,sizeof operand,"$%02X,$%02X",b2,b1); break;
    default: break;
    }
    snprintf(out,out_sz,"%s%s%s",op.mn,operand[0]?" ":"",operand);
    return (int)len;
}
