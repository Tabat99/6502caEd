#pragma once
/* Debugger access: never call memory-mapped I/O read/write handlers.
 * Caller must hold state_lock. ROM edits patch the debugger snapshot directly. */
#include "sim.h"
#include "simprofile.h"
#include <ctype.h>
#include <string.h>

static bool mini_memory_parse_hex(const char *text, uint32_t limit, uint32_t *value) {
    if (!text) return false;
    while (isspace((unsigned char)*text)) text++;
    if (*text == '$') text++;
    else if (text[0] == '0' && (text[1] == 'x' || text[1] == 'X')) text += 2;
    uint32_t n = 0; unsigned digits = 0;
    while (isxdigit((unsigned char)*text)) {
        unsigned d = isdigit((unsigned char)*text) ? (unsigned)(*text-'0') :
            (unsigned)(tolower((unsigned char)*text)-'a'+10);
        if (n > limit/16 || (n == limit/16 && d > limit%16)) return false;
        n = n*16+d; text++; digits++;
    }
    while (isspace((unsigned char)*text)) text++;
    if (!digits || *text) return false;
    *value = n; return true;
}

static uint8_t *mini_memory_pointer(sim_t *s, const simprofile_t *p, uint32_t addr) {
    if (addr >= s->mem.ram_size) return NULL;
    for (int i=s->mem.n_regions-1;i>=0;i--) {
        mem_region_t *r=&s->mem.regions[i];
        if (addr < r->base || (uint64_t)addr >= (uint64_t)r->base+r->size) continue;
        if (r->type == MEM_RAM || r->type == MEM_ROM)
            return r->data ? r->data+(addr-r->base) : NULL;
        if (r->type != MEM_IO || strcmp(r->label,"ROM")) return NULL;
        /* The GTK profile maps ROM overlays as IO regions. Match its read mode
         * without invoking that callback or any peripheral callbacks. */
        for (int j=PROFILE_ROM_MAX-1;j>=0;j--) {
            const profile_rom_t *rom=&p->rom[j];
            if (!rom->enabled || addr<rom->from || addr>rom->to) continue;
            if (!rom->rw_state)
                return s->rom_image && addr<s->rom_image_size ? s->rom_image+addr : NULL;
            return s->mem.ram+addr;
        }
        return NULL;
    }
    return NULL;
}

static unsigned mini_memory_read(sim_t *s, const simprofile_t *p, uint32_t base, uint8_t bytes[8]) {
    unsigned mask=0;
    for (unsigned i=0;i<8;i++) {
        uint8_t *ptr=base <= UINT32_MAX-i ? mini_memory_pointer(s,p,base+i) : NULL;
        bytes[i]=ptr?*ptr:0;
        if (ptr) mask|=1u<<i;
    }
    return mask;
}

static bool mini_memory_write(sim_t *s, const simprofile_t *p, uint32_t base,
                               unsigned mask, const uint8_t bytes[8]) {
    if (s->running && !s->paused) return false;
    uint8_t *targets[8]={0};
    for (unsigned i=0;i<8;i++) if (mask&(1u<<i)) {
        if (base>UINT32_MAX-i || !(targets[i]=mini_memory_pointer(s,p,base+i))) return false;
    }
    for (unsigned i=0;i<8;i++) if (targets[i]) *targets[i]=bytes[i];
    return true;
}
