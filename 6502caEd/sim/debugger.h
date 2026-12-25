#pragma once
/* Debugger preview is a linear listing, not a prediction of executed paths. */
#include "sim.h"
#include "mini_memory.h"
#include <stdio.h>
#include <string.h>

static inline const char *debugger_flag_names(const cpu_state_t *cpu) {
    return cpu->type==CPU_65816 && !cpu->emulation ? "NVMXDIZC" : "NV-BDIZC";
}
typedef struct {
    uint16_t pc;
    uint8_t bank;
    bool m8, x8, emulation, carry, carry_known, widths_known;
} debug_preview_t;
static inline debug_preview_t debugger_preview_begin(const cpu_state_t *c) {
    bool e=c->type!=CPU_65816 || c->emulation;
    return (debug_preview_t){(uint16_t)c->PC,c->PBR,e||!!(c->P&FLAG_M),
        e||!!(c->P&FLAG_X),e,!!(c->P&FLAG_C),true,true};
}
static inline bool debugger_preview_next(debug_preview_t *p,const cpu_state_t *c,
           mem_t *m,bool undoc,char *line,size_t len,bool first) {
    if(!p->widths_known) { snprintf(line,len,"  (register widths unknown)");return false; }
    uint32_t addr=c->type==CPU_65816?((uint32_t)p->bank<<16)|p->pc:p->pc;
    uint8_t op=0xff,arg=0xff;
    if(!mem_debug_try_read(m,addr,&op)) {
        snprintf(line,len,"  (unreadable instruction address)");p->widths_known=false;return false;
    }
    char dis[48];
    int bytes=cpu_disasm_ex(c->type,p->pc,p->bank,mem_debug_read,m,dis,sizeof dis,p->m8,p->x8,undoc,c->stp_on_db);
    for(int i=1;i<bytes;i++) {
        uint8_t operand;
        if(!mem_debug_try_read(m,(addr&0xff0000)|(uint16_t)(p->pc+i),&operand)) {
            snprintf(line,len,"  (unreadable instruction operand)");
            p->widths_known=false;return false;
        }
    }
    if(c->type==CPU_65816)
        snprintf(line,len,"%c %02X:%04X  %s",first?'>':' ',p->bank,p->pc,dis);
    else snprintf(line,len,"%c %04X  %s",first?'>':' ',p->pc,dis);
    if(c->type==CPU_65816) {
        if(op==0x18 || op==0x38) {p->carry_known=true;p->carry=op==0x38;}
        else if(op==0xc2 || op==0xe2) {
            if(!mem_debug_try_read(m,((uint32_t)p->bank<<16)|(uint16_t)(p->pc+1),&arg))
                p->widths_known=false;
            else {
                bool set=op==0xe2;
                if(arg&FLAG_C){p->carry_known=true;p->carry=set;}
                if(!p->emulation){
                    if(arg&FLAG_M)p->m8=set;
                    if(arg&FLAG_X)p->x8=set;
                }
            }
        } else if(op==0xfb) {
            if(!p->carry_known) p->widths_known=false;
            else {
                bool old=p->emulation;p->emulation=p->carry;p->carry=old;
                if(p->emulation)p->m8=p->x8=true;
            }
        } else if(op==0x28 || op==0x40) {
            p->carry_known=false;
            if(!p->emulation)p->widths_known=false;
        } else if(op!=0xea) p->carry_known=false;
    }
    p->pc=(uint16_t)(p->pc+bytes);
    return true;
}

static inline bool debugger_parse_breakpoint(const char *text,cpu_type_t type,uint32_t *addr) {
    if(!text || !addr) return false;
    const char *colon=strchr(text,':');
    if(!colon) return mini_memory_parse_hex(text,type==CPU_65816?0xffffff:0xffff,addr);
    if(type!=CPU_65816 || colon-text>=16) return false;
    char bank[16];size_t n=(size_t)(colon-text);memcpy(bank,text,n);bank[n]=0;
    uint32_t b,o;
    if(!mini_memory_parse_hex(bank,255,&b)||!mini_memory_parse_hex(colon+1,65535,&o))return false;
    *addr=(b<<16)|o;return true;
}
