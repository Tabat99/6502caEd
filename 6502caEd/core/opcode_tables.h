#pragma once
#include <stdint.h>
#include <stddef.h>
/* Shared assembler and disassembler opcode descriptors. */
typedef enum {
  AM_NONE = 0,
  AM_IMP,
  AM_ACC,
  AM_IMM,
  AM_ZP,
  AM_ZPX,
  AM_ZPY,
  AM_ABS,
  AM_ABSX,
  AM_ABSY,
  AM_IND,  // (abs) or (zp) 65c02
  AM_INDX, // (zp,X)
  AM_INDY, // (zp),Y
  AM_REL,
  AM_ZPIND,   // (zp) 65c02, distinguished from AM_IND for JMP (abs)
  AM_ABSINDX, // (abs,X) 65c02 JMP
  AM_ZPREL,   // zp,rel (BBR/BBS)
  AM_LONG,    // $AABBCC   24-bit absolute
  AM_LONGX,   // $AABBCC,X 24-bit absolute indexed X
  AM_SR,      // nn,S      stack-relative
  AM_SRINY,   // (nn,S),Y  stack-relative indirect indexed Y
  AM_INDL,    // [dp]      direct-page indirect long
  AM_INDLY,   // [dp],Y    direct-page indirect long indexed Y
  AM_ABSL,    // [abs]     absolute indirect long (JML)
  AM_RELL,    // long relative (BRL)
  AM_BLK,     // srcbank,dstbank  block move (MVN/MVP)
} addrmode_t;

typedef struct {
  const char *mn;
  addrmode_t am;
  uint8_t cpu_mask; // bit0=6502, bit1=65c02
  uint8_t opcode;
  uint8_t bytes;
} op_t;

#define OP_CPU_6502 (1u << 0)
#define OP_CPU_65C02 (1u << 1)
#define OP_CPU_65816 (1u << 2)

// Note: This table includes official 6502 instructions and the standard
// WDC/Rockwell 65C02 additions. It does NOT include undocumented/illegal
// opcodes.
static const op_t g_ops[] = {
    // WDC/Rockwell 65C02 bit operations (not inherited by 65816)
    {"RMB0", AM_ZP, OP_CPU_65C02, 0x07, 2},
    {"SMB0", AM_ZP, OP_CPU_65C02, 0x87, 2},
    {"BBR0", AM_ZPREL, OP_CPU_65C02, 0x0F, 3},
    {"BBS0", AM_ZPREL, OP_CPU_65C02, 0x8F, 3},
    {"RMB1", AM_ZP, OP_CPU_65C02, 0x17, 2},
    {"SMB1", AM_ZP, OP_CPU_65C02, 0x97, 2},
    {"BBR1", AM_ZPREL, OP_CPU_65C02, 0x1F, 3},
    {"BBS1", AM_ZPREL, OP_CPU_65C02, 0x9F, 3},
    {"RMB2", AM_ZP, OP_CPU_65C02, 0x27, 2},
    {"SMB2", AM_ZP, OP_CPU_65C02, 0xA7, 2},
    {"BBR2", AM_ZPREL, OP_CPU_65C02, 0x2F, 3},
    {"BBS2", AM_ZPREL, OP_CPU_65C02, 0xAF, 3},
    {"RMB3", AM_ZP, OP_CPU_65C02, 0x37, 2},
    {"SMB3", AM_ZP, OP_CPU_65C02, 0xB7, 2},
    {"BBR3", AM_ZPREL, OP_CPU_65C02, 0x3F, 3},
    {"BBS3", AM_ZPREL, OP_CPU_65C02, 0xBF, 3},
    {"RMB4", AM_ZP, OP_CPU_65C02, 0x47, 2},
    {"SMB4", AM_ZP, OP_CPU_65C02, 0xC7, 2},
    {"BBR4", AM_ZPREL, OP_CPU_65C02, 0x4F, 3},
    {"BBS4", AM_ZPREL, OP_CPU_65C02, 0xCF, 3},
    {"RMB5", AM_ZP, OP_CPU_65C02, 0x57, 2},
    {"SMB5", AM_ZP, OP_CPU_65C02, 0xD7, 2},
    {"BBR5", AM_ZPREL, OP_CPU_65C02, 0x5F, 3},
    {"BBS5", AM_ZPREL, OP_CPU_65C02, 0xDF, 3},
    {"RMB6", AM_ZP, OP_CPU_65C02, 0x67, 2},
    {"SMB6", AM_ZP, OP_CPU_65C02, 0xE7, 2},
    {"BBR6", AM_ZPREL, OP_CPU_65C02, 0x6F, 3},
    {"BBS6", AM_ZPREL, OP_CPU_65C02, 0xEF, 3},
    {"RMB7", AM_ZP, OP_CPU_65C02, 0x77, 2},
    {"SMB7", AM_ZP, OP_CPU_65C02, 0xF7, 2},
    {"BBR7", AM_ZPREL, OP_CPU_65C02, 0x7F, 3},
    {"BBS7", AM_ZPREL, OP_CPU_65C02, 0xFF, 3},
    {"COP", AM_IMM, OP_CPU_65816, 0x02, 2},
    {"JSR", AM_ABSINDX, OP_CPU_65816, 0xFC, 3},
    // ADC
    {"ADC", AM_IMM, OP_CPU_6502 | OP_CPU_65C02, 0x69, 2},
    {"ADC", AM_ZP, OP_CPU_6502 | OP_CPU_65C02, 0x65, 2},
    {"ADC", AM_ZPX, OP_CPU_6502 | OP_CPU_65C02, 0x75, 2},
    {"ADC", AM_ABS, OP_CPU_6502 | OP_CPU_65C02, 0x6D, 3},
    {"ADC", AM_ABSX, OP_CPU_6502 | OP_CPU_65C02, 0x7D, 3},
    {"ADC", AM_ABSY, OP_CPU_6502 | OP_CPU_65C02, 0x79, 3},
    {"ADC", AM_INDX, OP_CPU_6502 | OP_CPU_65C02, 0x61, 2},
    {"ADC", AM_INDY, OP_CPU_6502 | OP_CPU_65C02, 0x71, 2},
    {"ADC", AM_ZPIND, OP_CPU_65C02, 0x72, 2},

    // AND
    {"AND", AM_IMM, OP_CPU_6502 | OP_CPU_65C02, 0x29, 2},
    {"AND", AM_ZP, OP_CPU_6502 | OP_CPU_65C02, 0x25, 2},
    {"AND", AM_ZPX, OP_CPU_6502 | OP_CPU_65C02, 0x35, 2},
    {"AND", AM_ABS, OP_CPU_6502 | OP_CPU_65C02, 0x2D, 3},
    {"AND", AM_ABSX, OP_CPU_6502 | OP_CPU_65C02, 0x3D, 3},
    {"AND", AM_ABSY, OP_CPU_6502 | OP_CPU_65C02, 0x39, 3},
    {"AND", AM_INDX, OP_CPU_6502 | OP_CPU_65C02, 0x21, 2},
    {"AND", AM_INDY, OP_CPU_6502 | OP_CPU_65C02, 0x31, 2},
    {"AND", AM_ZPIND, OP_CPU_65C02, 0x32, 2},

    // ASL
    {"ASL", AM_ACC, OP_CPU_6502 | OP_CPU_65C02, 0x0A, 1},
    {"ASL", AM_ZP, OP_CPU_6502 | OP_CPU_65C02, 0x06, 2},
    {"ASL", AM_ZPX, OP_CPU_6502 | OP_CPU_65C02, 0x16, 2},
    {"ASL", AM_ABS, OP_CPU_6502 | OP_CPU_65C02, 0x0E, 3},
    {"ASL", AM_ABSX, OP_CPU_6502 | OP_CPU_65C02, 0x1E, 3},

    // Branches
    {"BCC", AM_REL, OP_CPU_6502 | OP_CPU_65C02, 0x90, 2},
    {"BCS", AM_REL, OP_CPU_6502 | OP_CPU_65C02, 0xB0, 2},
    {"BEQ", AM_REL, OP_CPU_6502 | OP_CPU_65C02, 0xF0, 2},
    {"BMI", AM_REL, OP_CPU_6502 | OP_CPU_65C02, 0x30, 2},
    {"BNE", AM_REL, OP_CPU_6502 | OP_CPU_65C02, 0xD0, 2},
    {"BPL", AM_REL, OP_CPU_6502 | OP_CPU_65C02, 0x10, 2},
    {"BVC", AM_REL, OP_CPU_6502 | OP_CPU_65C02, 0x50, 2},
    {"BVS", AM_REL, OP_CPU_6502 | OP_CPU_65C02, 0x70, 2},
    {"BRA", AM_REL, OP_CPU_65C02, 0x80, 2},

    // BIT
    {"BIT", AM_ZP, OP_CPU_6502 | OP_CPU_65C02, 0x24, 2},
    {"BIT", AM_ABS, OP_CPU_6502 | OP_CPU_65C02, 0x2C, 3},
    {"BIT", AM_IMM, OP_CPU_65C02, 0x89, 2},
    {"BIT", AM_ZPX, OP_CPU_65C02, 0x34, 2},
    {"BIT", AM_ABSX, OP_CPU_65C02, 0x3C, 3},

    // BRK/RTI/RTS
    {"BRK", AM_IMP, OP_CPU_6502 | OP_CPU_65C02, 0x00, 1},
    {"BRK", AM_IMM, OP_CPU_6502 | OP_CPU_65C02 | OP_CPU_65816, 0x00, 2},
    {"RTI", AM_IMP, OP_CPU_6502 | OP_CPU_65C02, 0x40, 1},
    {"RTS", AM_IMP, OP_CPU_6502 | OP_CPU_65C02, 0x60, 1},

    // CLC/CLD/CLI/CLV
    {"CLC", AM_IMP, OP_CPU_6502 | OP_CPU_65C02, 0x18, 1},
    {"CLD", AM_IMP, OP_CPU_6502 | OP_CPU_65C02, 0xD8, 1},
    {"CLI", AM_IMP, OP_CPU_6502 | OP_CPU_65C02, 0x58, 1},
    {"CLV", AM_IMP, OP_CPU_6502 | OP_CPU_65C02, 0xB8, 1},

    // CMP
    {"CMP", AM_IMM, OP_CPU_6502 | OP_CPU_65C02, 0xC9, 2},
    {"CMP", AM_ZP, OP_CPU_6502 | OP_CPU_65C02, 0xC5, 2},
    {"CMP", AM_ZPX, OP_CPU_6502 | OP_CPU_65C02, 0xD5, 2},
    {"CMP", AM_ABS, OP_CPU_6502 | OP_CPU_65C02, 0xCD, 3},
    {"CMP", AM_ABSX, OP_CPU_6502 | OP_CPU_65C02, 0xDD, 3},
    {"CMP", AM_ABSY, OP_CPU_6502 | OP_CPU_65C02, 0xD9, 3},
    {"CMP", AM_INDX, OP_CPU_6502 | OP_CPU_65C02, 0xC1, 2},
    {"CMP", AM_INDY, OP_CPU_6502 | OP_CPU_65C02, 0xD1, 2},
    {"CMP", AM_ZPIND, OP_CPU_65C02, 0xD2, 2},

    // CPX/CPY
    {"CPX", AM_IMM, OP_CPU_6502 | OP_CPU_65C02, 0xE0, 2},
    {"CPX", AM_ZP, OP_CPU_6502 | OP_CPU_65C02, 0xE4, 2},
    {"CPX", AM_ABS, OP_CPU_6502 | OP_CPU_65C02, 0xEC, 3},
    {"CPY", AM_IMM, OP_CPU_6502 | OP_CPU_65C02, 0xC0, 2},
    {"CPY", AM_ZP, OP_CPU_6502 | OP_CPU_65C02, 0xC4, 2},
    {"CPY", AM_ABS, OP_CPU_6502 | OP_CPU_65C02, 0xCC, 3},

    // DEC/INC (incl 65c02 acc)
    {"DEC", AM_ZP, OP_CPU_6502 | OP_CPU_65C02, 0xC6, 2},
    {"DEC", AM_ZPX, OP_CPU_6502 | OP_CPU_65C02, 0xD6, 2},
    {"DEC", AM_ABS, OP_CPU_6502 | OP_CPU_65C02, 0xCE, 3},
    {"DEC", AM_ABSX, OP_CPU_6502 | OP_CPU_65C02, 0xDE, 3},
    {"DEC", AM_ACC, OP_CPU_65C02, 0x3A, 1},
    {"INC", AM_ZP, OP_CPU_6502 | OP_CPU_65C02, 0xE6, 2},
    {"INC", AM_ZPX, OP_CPU_6502 | OP_CPU_65C02, 0xF6, 2},
    {"INC", AM_ABS, OP_CPU_6502 | OP_CPU_65C02, 0xEE, 3},
    {"INC", AM_ABSX, OP_CPU_6502 | OP_CPU_65C02, 0xFE, 3},
    {"INC", AM_ACC, OP_CPU_65C02, 0x1A, 1},

    // DEX/DEY/INX/INY
    {"DEX", AM_IMP, OP_CPU_6502 | OP_CPU_65C02, 0xCA, 1},
    {"DEY", AM_IMP, OP_CPU_6502 | OP_CPU_65C02, 0x88, 1},
    {"INX", AM_IMP, OP_CPU_6502 | OP_CPU_65C02, 0xE8, 1},
    {"INY", AM_IMP, OP_CPU_6502 | OP_CPU_65C02, 0xC8, 1},

    // EOR
    {"EOR", AM_IMM, OP_CPU_6502 | OP_CPU_65C02, 0x49, 2},
    {"EOR", AM_ZP, OP_CPU_6502 | OP_CPU_65C02, 0x45, 2},
    {"EOR", AM_ZPX, OP_CPU_6502 | OP_CPU_65C02, 0x55, 2},
    {"EOR", AM_ABS, OP_CPU_6502 | OP_CPU_65C02, 0x4D, 3},
    {"EOR", AM_ABSX, OP_CPU_6502 | OP_CPU_65C02, 0x5D, 3},
    {"EOR", AM_ABSY, OP_CPU_6502 | OP_CPU_65C02, 0x59, 3},
    {"EOR", AM_INDX, OP_CPU_6502 | OP_CPU_65C02, 0x41, 2},
    {"EOR", AM_INDY, OP_CPU_6502 | OP_CPU_65C02, 0x51, 2},
    {"EOR", AM_ZPIND, OP_CPU_65C02, 0x52, 2},

    // JMP/JSR
    {"JMP", AM_ABS, OP_CPU_6502 | OP_CPU_65C02, 0x4C, 3},
    {"JMP", AM_IND, OP_CPU_6502 | OP_CPU_65C02, 0x6C, 3},
    {"JMP", AM_ABSINDX, OP_CPU_65C02, 0x7C, 3},
    {"JSR", AM_ABS, OP_CPU_6502 | OP_CPU_65C02, 0x20, 3},

    // LDA
    {"LDA", AM_IMM, OP_CPU_6502 | OP_CPU_65C02, 0xA9, 2},
    {"LDA", AM_ZP, OP_CPU_6502 | OP_CPU_65C02, 0xA5, 2},
    {"LDA", AM_ZPX, OP_CPU_6502 | OP_CPU_65C02, 0xB5, 2},
    {"LDA", AM_ABS, OP_CPU_6502 | OP_CPU_65C02, 0xAD, 3},
    {"LDA", AM_ABSX, OP_CPU_6502 | OP_CPU_65C02, 0xBD, 3},
    {"LDA", AM_ABSY, OP_CPU_6502 | OP_CPU_65C02, 0xB9, 3},
    {"LDA", AM_INDX, OP_CPU_6502 | OP_CPU_65C02, 0xA1, 2},
    {"LDA", AM_INDY, OP_CPU_6502 | OP_CPU_65C02, 0xB1, 2},
    {"LDA", AM_ZPIND, OP_CPU_65C02, 0xB2, 2},

    // LDX
    {"LDX", AM_IMM, OP_CPU_6502 | OP_CPU_65C02, 0xA2, 2},
    {"LDX", AM_ZP, OP_CPU_6502 | OP_CPU_65C02, 0xA6, 2},
    {"LDX", AM_ZPY, OP_CPU_6502 | OP_CPU_65C02, 0xB6, 2},
    {"LDX", AM_ABS, OP_CPU_6502 | OP_CPU_65C02, 0xAE, 3},
    {"LDX", AM_ABSY, OP_CPU_6502 | OP_CPU_65C02, 0xBE, 3},

    // LDY
    {"LDY", AM_IMM, OP_CPU_6502 | OP_CPU_65C02, 0xA0, 2},
    {"LDY", AM_ZP, OP_CPU_6502 | OP_CPU_65C02, 0xA4, 2},
    {"LDY", AM_ZPX, OP_CPU_6502 | OP_CPU_65C02, 0xB4, 2},
    {"LDY", AM_ABS, OP_CPU_6502 | OP_CPU_65C02, 0xAC, 3},
    {"LDY", AM_ABSX, OP_CPU_6502 | OP_CPU_65C02, 0xBC, 3},

    // LSR
    {"LSR", AM_ACC, OP_CPU_6502 | OP_CPU_65C02, 0x4A, 1},
    {"LSR", AM_ZP, OP_CPU_6502 | OP_CPU_65C02, 0x46, 2},
    {"LSR", AM_ZPX, OP_CPU_6502 | OP_CPU_65C02, 0x56, 2},
    {"LSR", AM_ABS, OP_CPU_6502 | OP_CPU_65C02, 0x4E, 3},
    {"LSR", AM_ABSX, OP_CPU_6502 | OP_CPU_65C02, 0x5E, 3},

    // NOP
    {"NOP", AM_IMP, OP_CPU_6502 | OP_CPU_65C02, 0xEA, 1},

    // ORA
    {"ORA", AM_IMM, OP_CPU_6502 | OP_CPU_65C02, 0x09, 2},
    {"ORA", AM_ZP, OP_CPU_6502 | OP_CPU_65C02, 0x05, 2},
    {"ORA", AM_ZPX, OP_CPU_6502 | OP_CPU_65C02, 0x15, 2},
    {"ORA", AM_ABS, OP_CPU_6502 | OP_CPU_65C02, 0x0D, 3},
    {"ORA", AM_ABSX, OP_CPU_6502 | OP_CPU_65C02, 0x1D, 3},
    {"ORA", AM_ABSY, OP_CPU_6502 | OP_CPU_65C02, 0x19, 3},
    {"ORA", AM_INDX, OP_CPU_6502 | OP_CPU_65C02, 0x01, 2},
    {"ORA", AM_INDY, OP_CPU_6502 | OP_CPU_65C02, 0x11, 2},
    {"ORA", AM_ZPIND, OP_CPU_65C02, 0x12, 2},

    // PHA/PHP/PLA/PLP
    {"PHA", AM_IMP, OP_CPU_6502 | OP_CPU_65C02, 0x48, 1},
    {"PHP", AM_IMP, OP_CPU_6502 | OP_CPU_65C02, 0x08, 1},
    {"PLA", AM_IMP, OP_CPU_6502 | OP_CPU_65C02, 0x68, 1},
    {"PLP", AM_IMP, OP_CPU_6502 | OP_CPU_65C02, 0x28, 1},
    {"PHX", AM_IMP, OP_CPU_65C02, 0xDA, 1},
    {"PLX", AM_IMP, OP_CPU_65C02, 0xFA, 1},
    {"PHY", AM_IMP, OP_CPU_65C02, 0x5A, 1},
    {"PLY", AM_IMP, OP_CPU_65C02, 0x7A, 1},

    // ROL
    {"ROL", AM_ACC, OP_CPU_6502 | OP_CPU_65C02, 0x2A, 1},
    {"ROL", AM_ZP, OP_CPU_6502 | OP_CPU_65C02, 0x26, 2},
    {"ROL", AM_ZPX, OP_CPU_6502 | OP_CPU_65C02, 0x36, 2},
    {"ROL", AM_ABS, OP_CPU_6502 | OP_CPU_65C02, 0x2E, 3},
    {"ROL", AM_ABSX, OP_CPU_6502 | OP_CPU_65C02, 0x3E, 3},

    // ROR
    {"ROR", AM_ACC, OP_CPU_6502 | OP_CPU_65C02, 0x6A, 1},
    {"ROR", AM_ZP, OP_CPU_6502 | OP_CPU_65C02, 0x66, 2},
    {"ROR", AM_ZPX, OP_CPU_6502 | OP_CPU_65C02, 0x76, 2},
    {"ROR", AM_ABS, OP_CPU_6502 | OP_CPU_65C02, 0x6E, 3},
    {"ROR", AM_ABSX, OP_CPU_6502 | OP_CPU_65C02, 0x7E, 3},

    // SBC
    {"SBC", AM_IMM, OP_CPU_6502 | OP_CPU_65C02, 0xE9, 2},
    {"SBC", AM_ZP, OP_CPU_6502 | OP_CPU_65C02, 0xE5, 2},
    {"SBC", AM_ZPX, OP_CPU_6502 | OP_CPU_65C02, 0xF5, 2},
    {"SBC", AM_ABS, OP_CPU_6502 | OP_CPU_65C02, 0xED, 3},
    {"SBC", AM_ABSX, OP_CPU_6502 | OP_CPU_65C02, 0xFD, 3},
    {"SBC", AM_ABSY, OP_CPU_6502 | OP_CPU_65C02, 0xF9, 3},
    {"SBC", AM_INDX, OP_CPU_6502 | OP_CPU_65C02, 0xE1, 2},
    {"SBC", AM_INDY, OP_CPU_6502 | OP_CPU_65C02, 0xF1, 2},
    {"SBC", AM_ZPIND, OP_CPU_65C02, 0xF2, 2},

    // SEC/SED/SEI
    {"SEC", AM_IMP, OP_CPU_6502 | OP_CPU_65C02, 0x38, 1},
    {"SED", AM_IMP, OP_CPU_6502 | OP_CPU_65C02, 0xF8, 1},
    {"SEI", AM_IMP, OP_CPU_6502 | OP_CPU_65C02, 0x78, 1},

    // STA
    {"STA", AM_ZP, OP_CPU_6502 | OP_CPU_65C02, 0x85, 2},
    {"STA", AM_ZPX, OP_CPU_6502 | OP_CPU_65C02, 0x95, 2},
    {"STA", AM_ABS, OP_CPU_6502 | OP_CPU_65C02, 0x8D, 3},
    {"STA", AM_ABSX, OP_CPU_6502 | OP_CPU_65C02, 0x9D, 3},
    {"STA", AM_ABSY, OP_CPU_6502 | OP_CPU_65C02, 0x99, 3},
    {"STA", AM_INDX, OP_CPU_6502 | OP_CPU_65C02, 0x81, 2},
    {"STA", AM_INDY, OP_CPU_6502 | OP_CPU_65C02, 0x91, 2},
    {"STA", AM_ZPIND, OP_CPU_65C02, 0x92, 2},

    // STX
    {"STX", AM_ZP, OP_CPU_6502 | OP_CPU_65C02, 0x86, 2},
    {"STX", AM_ZPY, OP_CPU_6502 | OP_CPU_65C02, 0x96, 2},
    {"STX", AM_ABS, OP_CPU_6502 | OP_CPU_65C02, 0x8E, 3},

    // STY
    {"STY", AM_ZP, OP_CPU_6502 | OP_CPU_65C02, 0x84, 2},
    {"STY", AM_ZPX, OP_CPU_6502 | OP_CPU_65C02, 0x94, 2},
    {"STY", AM_ABS, OP_CPU_6502 | OP_CPU_65C02, 0x8C, 3},

    // Transfers
    {"TAX", AM_IMP, OP_CPU_6502 | OP_CPU_65C02, 0xAA, 1},
    {"TAY", AM_IMP, OP_CPU_6502 | OP_CPU_65C02, 0xA8, 1},
    {"TSX", AM_IMP, OP_CPU_6502 | OP_CPU_65C02, 0xBA, 1},
    {"TXA", AM_IMP, OP_CPU_6502 | OP_CPU_65C02, 0x8A, 1},
    {"TXS", AM_IMP, OP_CPU_6502 | OP_CPU_65C02, 0x9A, 1},
    {"TYA", AM_IMP, OP_CPU_6502 | OP_CPU_65C02, 0x98, 1},

    // STZ
    {"STZ", AM_ZP, OP_CPU_65C02, 0x64, 2},
    {"STZ", AM_ZPX, OP_CPU_65C02, 0x74, 2},
    {"STZ", AM_ABS, OP_CPU_65C02, 0x9C, 3},
    {"STZ", AM_ABSX, OP_CPU_65C02, 0x9E, 3},

    // TRB/TSB
    {"TSB", AM_ZP, OP_CPU_65C02, 0x04, 2},
    {"TSB", AM_ABS, OP_CPU_65C02, 0x0C, 3},
    {"TRB", AM_ZP, OP_CPU_65C02, 0x14, 2},
    {"TRB", AM_ABS, OP_CPU_65C02, 0x1C, 3},

    // WAI/STP
    {"WAI", AM_IMP, OP_CPU_65C02, 0xCB, 1},
    {"STP", AM_IMP, OP_CPU_65C02, 0xDB, 1},

    /* ── 65816 opcodes ───────────────────────────────────────────────────── */
    {"ADC", AM_LONG, OP_CPU_65816, 0x6F, 4},
    {"ADC", AM_LONGX, OP_CPU_65816, 0x7F, 4},
    {"ADC", AM_SR, OP_CPU_65816, 0x63, 2},
    {"ADC", AM_SRINY, OP_CPU_65816, 0x73, 2},
    {"ADC", AM_INDL, OP_CPU_65816, 0x67, 2},
    {"ADC", AM_INDLY, OP_CPU_65816, 0x77, 2},
    {"AND", AM_LONG, OP_CPU_65816, 0x2F, 4},
    {"AND", AM_LONGX, OP_CPU_65816, 0x3F, 4},
    {"AND", AM_SR, OP_CPU_65816, 0x23, 2},
    {"AND", AM_SRINY, OP_CPU_65816, 0x33, 2},
    {"AND", AM_INDL, OP_CPU_65816, 0x27, 2},
    {"AND", AM_INDLY, OP_CPU_65816, 0x37, 2},
    {"CMP", AM_LONG, OP_CPU_65816, 0xCF, 4},
    {"CMP", AM_LONGX, OP_CPU_65816, 0xDF, 4},
    {"CMP", AM_SR, OP_CPU_65816, 0xC3, 2},
    {"CMP", AM_SRINY, OP_CPU_65816, 0xD3, 2},
    {"CMP", AM_INDL, OP_CPU_65816, 0xC7, 2},
    {"CMP", AM_INDLY, OP_CPU_65816, 0xD7, 2},
    {"EOR", AM_LONG, OP_CPU_65816, 0x4F, 4},
    {"EOR", AM_LONGX, OP_CPU_65816, 0x5F, 4},
    {"EOR", AM_SR, OP_CPU_65816, 0x43, 2},
    {"EOR", AM_SRINY, OP_CPU_65816, 0x53, 2},
    {"EOR", AM_INDL, OP_CPU_65816, 0x47, 2},
    {"EOR", AM_INDLY, OP_CPU_65816, 0x57, 2},
    {"LDA", AM_LONG, OP_CPU_65816, 0xAF, 4},
    {"LDA", AM_LONGX, OP_CPU_65816, 0xBF, 4},
    {"LDA", AM_SR, OP_CPU_65816, 0xA3, 2},
    {"LDA", AM_SRINY, OP_CPU_65816, 0xB3, 2},
    {"LDA", AM_INDL, OP_CPU_65816, 0xA7, 2},
    {"LDA", AM_INDLY, OP_CPU_65816, 0xB7, 2},
    {"ORA", AM_LONG, OP_CPU_65816, 0x0F, 4},
    {"ORA", AM_LONGX, OP_CPU_65816, 0x1F, 4},
    {"ORA", AM_SR, OP_CPU_65816, 0x03, 2},
    {"ORA", AM_SRINY, OP_CPU_65816, 0x13, 2},
    {"ORA", AM_INDL, OP_CPU_65816, 0x07, 2},
    {"ORA", AM_INDLY, OP_CPU_65816, 0x17, 2},
    {"SBC", AM_LONG, OP_CPU_65816, 0xEF, 4},
    {"SBC", AM_LONGX, OP_CPU_65816, 0xFF, 4},
    {"SBC", AM_SR, OP_CPU_65816, 0xE3, 2},
    {"SBC", AM_SRINY, OP_CPU_65816, 0xF3, 2},
    {"SBC", AM_INDL, OP_CPU_65816, 0xE7, 2},
    {"SBC", AM_INDLY, OP_CPU_65816, 0xF7, 2},
    {"STA", AM_LONG, OP_CPU_65816, 0x8F, 4},
    {"STA", AM_LONGX, OP_CPU_65816, 0x9F, 4},
    {"STA", AM_SR, OP_CPU_65816, 0x83, 2},
    {"STA", AM_SRINY, OP_CPU_65816, 0x93, 2},
    {"STA", AM_INDL, OP_CPU_65816, 0x87, 2},
    {"STA", AM_INDLY, OP_CPU_65816, 0x97, 2},
    {"JML", AM_LONG, OP_CPU_65816, 0x5C, 4},
    {"JML", AM_ABSL, OP_CPU_65816, 0xDC, 3},
    {"JSL", AM_LONG, OP_CPU_65816, 0x22, 4},
    {"RTL", AM_IMP, OP_CPU_65816, 0x6B, 1},
    {"BRL", AM_RELL, OP_CPU_65816, 0x82, 3},
    {"MVN", AM_BLK, OP_CPU_65816, 0x54, 3},
    {"MVP", AM_BLK, OP_CPU_65816, 0x44, 3},
    {"PEA", AM_ABS, OP_CPU_65816, 0xF4, 3},
    {"PEI", AM_ZPIND, OP_CPU_65816, 0xD4, 2},
    {"PER", AM_RELL, OP_CPU_65816, 0x62, 3},
    {"PHB", AM_IMP, OP_CPU_65816, 0x8B, 1},
    {"PLB", AM_IMP, OP_CPU_65816, 0xAB, 1},
    {"PHD", AM_IMP, OP_CPU_65816, 0x0B, 1},
    {"PLD", AM_IMP, OP_CPU_65816, 0x2B, 1},
    {"PHK", AM_IMP, OP_CPU_65816, 0x4B, 1},
    {"REP", AM_IMM, OP_CPU_65816, 0xC2, 2},
    {"SEP", AM_IMM, OP_CPU_65816, 0xE2, 2},
    {"TCD", AM_IMP, OP_CPU_65816, 0x5B, 1},
    {"TDC", AM_IMP, OP_CPU_65816, 0x7B, 1},
    {"TCS", AM_IMP, OP_CPU_65816, 0x1B, 1},
    {"TSC", AM_IMP, OP_CPU_65816, 0x3B, 1},
    {"TXY", AM_IMP, OP_CPU_65816, 0x9B, 1},
    {"TYX", AM_IMP, OP_CPU_65816, 0xBB, 1},
    {"XBA", AM_IMP, OP_CPU_65816, 0xEB, 1},
    {"XCE", AM_IMP, OP_CPU_65816, 0xFB, 1},
    {"WDM", AM_IMM, OP_CPU_65816, 0x42, 2},
};

/* WDC W65C02S reserved encodings. Separate from g_ops so the 65816
 * never inherits these from the shared 65C02 instruction set. */
static const op_t g_cmos_nops[] = {
    {"NOP", AM_IMM, OP_CPU_65C02, 0x02, 2},
    {"NOP", AM_IMM, OP_CPU_65C02, 0x22, 2},
    {"NOP", AM_IMM, OP_CPU_65C02, 0x42, 2},
    {"NOP", AM_IMM, OP_CPU_65C02, 0x62, 2},
    {"NOP", AM_IMM, OP_CPU_65C02, 0x82, 2},
    {"NOP", AM_IMM, OP_CPU_65C02, 0xC2, 2},
    {"NOP", AM_IMM, OP_CPU_65C02, 0xE2, 2},
    {"NOP", AM_ZP, OP_CPU_65C02, 0x44, 2},
    {"NOP", AM_ZPX, OP_CPU_65C02, 0x54, 2},
    {"NOP", AM_ZPX, OP_CPU_65C02, 0xD4, 2},
    {"NOP", AM_ZPX, OP_CPU_65C02, 0xF4, 2},
    {"NOP", AM_ABS, OP_CPU_65C02, 0x5C, 3},
    {"NOP", AM_ABSX, OP_CPU_65C02, 0xDC, 3},
    {"NOP", AM_ABSX, OP_CPU_65C02, 0xFC, 3},
    {"NOP", AM_IMP, OP_CPU_65C02, 0x03, 1},
    {"NOP", AM_IMP, OP_CPU_65C02, 0x0B, 1},
    {"NOP", AM_IMP, OP_CPU_65C02, 0x13, 1},
    {"NOP", AM_IMP, OP_CPU_65C02, 0x1B, 1},
    {"NOP", AM_IMP, OP_CPU_65C02, 0x23, 1},
    {"NOP", AM_IMP, OP_CPU_65C02, 0x2B, 1},
    {"NOP", AM_IMP, OP_CPU_65C02, 0x33, 1},
    {"NOP", AM_IMP, OP_CPU_65C02, 0x3B, 1},
    {"NOP", AM_IMP, OP_CPU_65C02, 0x43, 1},
    {"NOP", AM_IMP, OP_CPU_65C02, 0x4B, 1},
    {"NOP", AM_IMP, OP_CPU_65C02, 0x53, 1},
    {"NOP", AM_IMP, OP_CPU_65C02, 0x5B, 1},
    {"NOP", AM_IMP, OP_CPU_65C02, 0x63, 1},
    {"NOP", AM_IMP, OP_CPU_65C02, 0x6B, 1},
    {"NOP", AM_IMP, OP_CPU_65C02, 0x73, 1},
    {"NOP", AM_IMP, OP_CPU_65C02, 0x7B, 1},
    {"NOP", AM_IMP, OP_CPU_65C02, 0x83, 1},
    {"NOP", AM_IMP, OP_CPU_65C02, 0x8B, 1},
    {"NOP", AM_IMP, OP_CPU_65C02, 0x93, 1},
    {"NOP", AM_IMP, OP_CPU_65C02, 0x9B, 1},
    {"NOP", AM_IMP, OP_CPU_65C02, 0xA3, 1},
    {"NOP", AM_IMP, OP_CPU_65C02, 0xAB, 1},
    {"NOP", AM_IMP, OP_CPU_65C02, 0xB3, 1},
    {"NOP", AM_IMP, OP_CPU_65C02, 0xBB, 1},
    {"NOP", AM_IMP, OP_CPU_65C02, 0xC3, 1},
    {"NOP", AM_IMP, OP_CPU_65C02, 0xD3, 1},
    {"NOP", AM_IMP, OP_CPU_65C02, 0xE3, 1},
    {"NOP", AM_IMP, OP_CPU_65C02, 0xEB, 1},
    {"NOP", AM_IMP, OP_CPU_65C02, 0xF3, 1},
    {"NOP", AM_IMP, OP_CPU_65C02, 0xFB, 1},
};

// Undocumented/illegal NMOS 6502 opcodes (representative NMOS model).
// Enabled only when settings->allow_undoc is true and CPU is 6502.
static const op_t g_ops_undoc[] = {
    {"ANC", AM_IMM, OP_CPU_6502, 0x0B, 2},
    {"ANC", AM_IMM, OP_CPU_6502, 0x2B, 2},
    {"ANC2", AM_IMM, OP_CPU_6502, 0x2B, 2},
    {"ALR", AM_IMM, OP_CPU_6502, 0x4B, 2},
    {"ARR", AM_IMM, OP_CPU_6502, 0x6B, 2},
    {"XAA", AM_IMM, OP_CPU_6502, 0x8B, 2},
    {"AXS", AM_IMM, OP_CPU_6502, 0xCB, 2},
    {"AHX", AM_INDY, OP_CPU_6502, 0x93, 2},
    {"AHX", AM_ABSY, OP_CPU_6502, 0x9F, 3},
    {"TAS", AM_ABSY, OP_CPU_6502, 0x9B, 3},
    {"SHY", AM_ABSX, OP_CPU_6502, 0x9C, 3},
    {"SHX", AM_ABSY, OP_CPU_6502, 0x9E, 3},
    {"LAS", AM_ABSY, OP_CPU_6502, 0xBB, 3},
    {"USBC", AM_IMM, OP_CPU_6502, 0xEB, 2},
    {"JAM", AM_IMP, OP_CPU_6502, 0x02, 1},
    {"KIL", AM_IMP, OP_CPU_6502, 0x02, 1},
    {"NOP", AM_IMM, OP_CPU_6502, 0x80, 2},
    {"NOP", AM_ZP, OP_CPU_6502, 0x04, 2},
    {"NOP", AM_ZPX, OP_CPU_6502, 0x14, 2},
    {"NOP", AM_ABS, OP_CPU_6502, 0x0C, 3},
    {"NOP", AM_ABSX, OP_CPU_6502, 0x1C, 3},

    // LAX (load A and X)
    {"LAX", AM_IMM, OP_CPU_6502, 0xAB, 2},
    {"LAX", AM_ZP, OP_CPU_6502, 0xA7, 2},
    {"LAX", AM_ZPY, OP_CPU_6502, 0xB7, 2},
    {"LAX", AM_ABS, OP_CPU_6502, 0xAF, 3},
    {"LAX", AM_ABSY, OP_CPU_6502, 0xBF, 3},
    {"LAX", AM_INDX, OP_CPU_6502, 0xA3, 2},
    {"LAX", AM_INDY, OP_CPU_6502, 0xB3, 2},

    // SAX (store A & X)
    {"SAX", AM_ZP, OP_CPU_6502, 0x87, 2},
    {"SAX", AM_ZPY, OP_CPU_6502, 0x97, 2},
    {"SAX", AM_ABS, OP_CPU_6502, 0x8F, 3},
    {"SAX", AM_INDX, OP_CPU_6502, 0x83, 2},

    // SLO (ASL then ORA)
    {"SLO", AM_ZP, OP_CPU_6502, 0x07, 2},
    {"SLO", AM_ZPX, OP_CPU_6502, 0x17, 2},
    {"SLO", AM_ABS, OP_CPU_6502, 0x0F, 3},
    {"SLO", AM_ABSX, OP_CPU_6502, 0x1F, 3},
    {"SLO", AM_ABSY, OP_CPU_6502, 0x1B, 3},
    {"SLO", AM_INDX, OP_CPU_6502, 0x03, 2},
    {"SLO", AM_INDY, OP_CPU_6502, 0x13, 2},

    // RLA (ROL then AND)
    {"RLA", AM_ZP, OP_CPU_6502, 0x27, 2},
    {"RLA", AM_ZPX, OP_CPU_6502, 0x37, 2},
    {"RLA", AM_ABS, OP_CPU_6502, 0x2F, 3},
    {"RLA", AM_ABSX, OP_CPU_6502, 0x3F, 3},
    {"RLA", AM_ABSY, OP_CPU_6502, 0x3B, 3},
    {"RLA", AM_INDX, OP_CPU_6502, 0x23, 2},
    {"RLA", AM_INDY, OP_CPU_6502, 0x33, 2},

    // SRE (LSR then EOR)
    {"SRE", AM_ZP, OP_CPU_6502, 0x47, 2},
    {"SRE", AM_ZPX, OP_CPU_6502, 0x57, 2},
    {"SRE", AM_ABS, OP_CPU_6502, 0x4F, 3},
    {"SRE", AM_ABSX, OP_CPU_6502, 0x5F, 3},
    {"SRE", AM_ABSY, OP_CPU_6502, 0x5B, 3},
    {"SRE", AM_INDX, OP_CPU_6502, 0x43, 2},
    {"SRE", AM_INDY, OP_CPU_6502, 0x53, 2},

    // RRA (ROR then ADC)
    {"RRA", AM_ZP, OP_CPU_6502, 0x67, 2},
    {"RRA", AM_ZPX, OP_CPU_6502, 0x77, 2},
    {"RRA", AM_ABS, OP_CPU_6502, 0x6F, 3},
    {"RRA", AM_ABSX, OP_CPU_6502, 0x7F, 3},
    {"RRA", AM_ABSY, OP_CPU_6502, 0x7B, 3},
    {"RRA", AM_INDX, OP_CPU_6502, 0x63, 2},
    {"RRA", AM_INDY, OP_CPU_6502, 0x73, 2},

    // DCP (DEC then CMP)
    {"DCP", AM_ZP, OP_CPU_6502, 0xC7, 2},
    {"DCP", AM_ZPX, OP_CPU_6502, 0xD7, 2},
    {"DCP", AM_ABS, OP_CPU_6502, 0xCF, 3},
    {"DCP", AM_ABSX, OP_CPU_6502, 0xDF, 3},
    {"DCP", AM_ABSY, OP_CPU_6502, 0xDB, 3},
    {"DCP", AM_INDX, OP_CPU_6502, 0xC3, 2},
    {"DCP", AM_INDY, OP_CPU_6502, 0xD3, 2},

    // ISC/ISB (INC then SBC) - we use ISC mnemonic internally
    {"ISC", AM_ZP, OP_CPU_6502, 0xE7, 2},
    {"ISC", AM_ZPX, OP_CPU_6502, 0xF7, 2},
    {"ISC", AM_ABS, OP_CPU_6502, 0xEF, 3},
    {"ISC", AM_ABSX, OP_CPU_6502, 0xFF, 3},
    {"ISC", AM_ABSY, OP_CPU_6502, 0xFB, 3},
    {"ISC", AM_INDX, OP_CPU_6502, 0xE3, 2},
    {"ISC", AM_INDY, OP_CPU_6502, 0xF3, 2},
};

