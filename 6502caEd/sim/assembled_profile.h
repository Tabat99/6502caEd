#pragma once
/* Preflight against the effective profile before applying hardware settings.
 * Actual physical mappings are checked again by sim_reload_assembled.
 * VIA, ACIA, console and ROM control registers are presently bank-zero;
 * only ROM range overlays use profile bank selectors for native 65816. */
#include "sim.h"
#include "simprofile.h"
#include <stdio.h>

static inline bool sim_assembly_profile_check(const asm_image_t *image,
        const simprofile_t *p,cpu_type_t cpu,size_t capacity,char *error,size_t cap) {
    if(!image || !p || !capacity) {
        if(error && cap) snprintf(error,cap,"Missing assembled image or hardware profile.");
        return false;
    }
    for(unsigned i=0;i<PROFILE_ROM_MAX;i++) {
        const profile_rom_t *r=&p->rom[i];
        if(!r->enabled) continue;
        if(r->from>r->to || r->bank<PROFILE_BANK_ALL || r->bank>255) {
            if(error && cap) snprintf(error,cap,"Invalid ROM%u range or bank.",i);
            return false;
        }
        for(unsigned j=i+1;j<PROFILE_ROM_MAX;j++) {
            const profile_rom_t *q=&p->rom[j];
            if(q->enabled && (r->bank==PROFILE_BANK_ALL || q->bank==PROFILE_BANK_ALL ||
               r->bank==q->bank) && r->from<=q->to && q->from<=r->to) {
                if(error && cap) snprintf(error,cap,"Profile ROM%u and ROM%u ranges overlap.",i,j);
                return false;
            }
        }
    }
    bool any=false;
    for(unsigned b=0;b<ASM_BANK_COUNT;b++) {
        const asm_bank_t *bank=image->banks[b];
        if(!bank) continue;
        for(unsigned off=0;off<ASM_BANK_SIZE;off++) if(bank->written[off]) {
            any=true;
            uint32_t a=(b<<16)|off;
            if((cpu!=CPU_65816 && b) || a>=capacity) {
                if(error && cap) snprintf(error,cap,"Assembled address $%06X exceeds configured CPU/memory.",a);
                return false;
            }
        }
    }
    if(!any) {
        if(error && cap) snprintf(error,cap,"Assembly contains no written bytes.");
        return false;
    }
    struct { bool enabled;uint32_t base,size;const char *name; } io[]={
        {p->via1.enabled,p->via1.addr,16,"VIA1"},
        {p->via2.enabled,p->via2.addr,16,"VIA2"},
        {p->acia.enabled,p->acia.addr,4,"ACIA"},
        {p->simio_tx.enabled,p->simio_tx.addr,1,"console TX"},
        {p->simio_rx.enabled,p->simio_rx.addr,1,"console RX"},
        {p->simio_status.enabled,p->simio_status.addr,1,"console status"},
        {p->rom_ctrl.enabled,p->rom_ctrl.addr,1,"ROM control"},
        {cpu!=CPU_65816 && p->bank_reg.enabled,p->bank_reg.addr,1,"bank register"}
    };
    for(unsigned i=0;i<sizeof io/sizeof io[0];i++) {
        if(!io[i].enabled) continue;
        if(io[i].base+io[i].size>65536u || io[i].base+io[i].size>capacity) {
            if(error && cap) snprintf(error,cap,"%s extends outside configured bank-zero memory.",io[i].name);
            return false;
        }
        if(io[i].base<=0xfffd && io[i].base+io[i].size>0xfffc) {
            if(error && cap) snprintf(error,cap,"%s overlaps the CPU reset vector.",io[i].name);
            return false;
        }
        for(unsigned j=i+1;j<sizeof io/sizeof io[0];j++) {
            if(!io[j].enabled || (i==3 && j==4)) continue; /* shared console TX/RX allowed */
            if(io[i].base<io[j].base+io[j].size && io[j].base<io[i].base+io[i].size) {
                if(error && cap) snprintf(error,cap,"%s and %s register ranges overlap.",io[i].name,io[j].name);
                return false;
            }
        }
        for(uint32_t a=io[i].base;a<io[i].base+io[i].size;a++)
            if(image->banks[0] && image->banks[0]->written[a]) {
                if(error && cap) snprintf(error,cap,"Assembled byte conflicts with %s at $%06X.",io[i].name,a);
                return false;
            }
    }
    return true;
}
