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

static inline uint32_t mini_memory_limit(const sim_t *s) {
    uint32_t limit=s->mem.ram_size?(uint32_t)s->mem.ram_size-1:0;
    return s->cpu.type!=CPU_65816 && limit>0xffff ? 0xffff : limit;
}

static uint8_t *mini_memory_pointer(sim_t *s, const simprofile_t *p, uint32_t addr) {
    (void)p;
    if (addr >= s->mem.ram_size || addr>mini_memory_limit(s)) return NULL;
    return mem_debug_storage(&s->mem,addr);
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
    if (s->instruction_active || (s->running && !s->paused)) return false;
    uint8_t *targets[8]={0};
    for (unsigned i=0;i<8;i++) if (mask&(1u<<i)) {
        if (base>UINT32_MAX-i || !(targets[i]=mini_memory_pointer(s,p,base+i))) return false;
    }
    for (unsigned i=0;i<8;i++) if (targets[i]) *targets[i]=bytes[i];
    return true;
}
