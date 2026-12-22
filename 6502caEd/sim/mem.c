#include "mem.h"
#include <stdlib.h>
#include <string.h>
#include <stdio.h>

bool mem_init(mem_t *m, size_t ram_size) {
    memset(m, 0, sizeof(*m));
    if (ram_size == 0 || ram_size > MEM_MAX_SIZE) return false;
    m->ram = (uint8_t *)calloc(1, ram_size);
    if (!m->ram) return false;
    m->ram_size = ram_size;
    return true;
}

void mem_free(mem_t *m) {
    free(m->ram);
    memset(m, 0, sizeof(*m));
}

static mem_region_t *add_region(mem_t *m) {
    if (m->n_regions >= MEM_MAX_REGIONS) return NULL;
    mem_region_t *r = &m->regions[m->n_regions++];
    memset(r,0,sizeof(*r));
    return r;
}

bool mem_add_ram(mem_t *m, uint32_t base, uint32_t size,
                 uint32_t data_offset, const char *label) {
    if (!size || data_offset > m->ram_size || size > m->ram_size-data_offset ||
        base > 0xffffff || size > 0x1000000u-base) return false;
    mem_region_t *r = add_region(m);
    if (!r) return false;
    r->base = base; r->size = size; r->type = MEM_RAM;
    r->data = m->ram + data_offset;
    snprintf(r->label, sizeof(r->label), "%s", label ? label : "RAM");
    return true;
}

bool mem_add_rom(mem_t *m, uint32_t base, uint32_t size,
                 uint32_t data_offset, const char *label) {
    if (!size || data_offset > m->ram_size || size > m->ram_size-data_offset ||
        base > 0xffffff || size > 0x1000000u-base) return false;
    mem_region_t *r = add_region(m);
    if (!r) return false;
    r->base = base; r->size = size; r->type = MEM_ROM;
    r->data = m->ram + data_offset;
    snprintf(r->label, sizeof(r->label), "%s", label ? label : "ROM");
    return true;
}

void mem_clear_io(mem_t *m) {
    /* Remove all IO regions, keeping RAM/ROM regions in place */
    int j = 0;
    for (int i = 0; i < m->n_regions; i++) {
        if (m->regions[i].type != MEM_IO)
            m->regions[j++] = m->regions[i];
    }
    m->n_regions = j;
}

bool mem_add_io(mem_t *m, uint32_t base, uint32_t size,
                io_read_fn rd, io_write_fn wr, void *ud, const char *label) {
    return mem_add_io_peek(m,base,size,rd,wr,NULL,ud,label);
}

bool mem_add_io_peek(mem_t *m, uint32_t base, uint32_t size,
                     io_read_fn rd, io_write_fn wr, io_read_fn peek,
                     void *ud, const char *label) {
    if (!size || base > 0xffffff || size > 0x1000000u-base) return false;
    mem_region_t *r = add_region(m);
    if (!r) return false;
    r->base = base; r->size = size; r->type = MEM_IO;
    r->io_rd = rd; r->io_wr = wr; r->io_peek = peek; r->io_ud = ud;
    snprintf(r->label, sizeof(r->label), "%s", label ? label : "IO");
    return true;
}

bool mem_add_banked_io_peek(mem_t *m, uint16_t base, uint32_t size,
                            int bank, bool native24,
                            const bool *bank_enabled, const uint8_t *bank_select,
                            io_read_fn rd, io_write_fn wr, io_read_fn peek,
                            void *ud, const char *label) {
    if (bank < -1 || bank > 255 || !size || size > 65536u - base)
        return false;
    uint32_t mapped = base;
    if (native24 && bank >= 0) mapped |= (uint32_t)bank << 16;
    if (!mem_add_io_peek(m,mapped,size,rd,wr,peek,ud,label)) return false;
    mem_region_t *r = &m->regions[m->n_regions-1];
    r->mirror_16 = native24 && bank == -1;
    if (!native24 && bank >= 0) {
        r->bank_enabled = bank_enabled;
        r->bank_select = bank_select;
        r->bank_filter = bank;
        /* A NULL bank-select pointer means a flat bank-zero machine. */
        if (!bank_select && bank != 0) {
            --m->n_regions;
            return false;
        }
    }
    return true;
}

int mem_load_bin(mem_t *m, uint32_t data_offset, const char *path) {
    if (!m || !m->ram || !path || data_offset >= m->ram_size) return -1;
    FILE *f = fopen(path, "rb");
    if (!f) return -1;
    if (fseek(f,0,SEEK_END) != 0) { fclose(f); return -1; }
    long sz = ftell(f);
    if (sz <= 0 || (uint64_t)sz > m->ram_size-data_offset ||
        fseek(f,0,SEEK_SET)!=0) { fclose(f); return -1; }
    /* Stage the bounded read: failed/truncated reads must not partially load RAM. */
    uint8_t *tmp=malloc((size_t)sz);
    if (!tmp) { fclose(f); return -1; }
    size_t n=fread(tmp,1,(size_t)sz,f);
    bool ok=n==(size_t)sz && !ferror(f);
    if (fclose(f)!=0) ok=false;
    if(ok) memcpy(m->ram+data_offset,tmp,n);
    free(tmp);
    return ok ? (int)n : -1;
}

static mem_region_t *find_region(mem_t *m, uint32_t addr) {
    /* Search in reverse so later-added regions take priority over earlier ones.
     * This allows ROM regions to overlay a general RAM region added first. */
    for (int i = m->n_regions - 1; i >= 0; i--) {
        mem_region_t *r = &m->regions[i];
        if (r->bank_select &&
            r->bank_filter != ((r->bank_enabled && *r->bank_enabled) ? *r->bank_select : 0))
            continue;
        uint32_t match_addr = r->mirror_16 ? (addr & 0xffff) : addr;
        if (addr <= 0xffffff && match_addr >= r->base && match_addr - r->base < r->size)
            return r;
    }
    return NULL;
}

uint8_t mem_read(uint32_t addr, void *ud) {
    mem_t *m = (mem_t *)ud;
    mem_region_t *r = find_region(m, addr);
    if (!r) return 0xFF;
    switch (r->type) {
        case MEM_RAM:
        case MEM_ROM:  return r->data[addr - r->base];
        case MEM_IO:   return r->io_rd ? r->io_rd(addr, r->io_ud) : 0xFF;
        default:       return 0xFF;
    }
}

void mem_write(uint32_t addr, uint8_t val, void *ud) {
    mem_t *m = (mem_t *)ud;
    mem_region_t *r = find_region(m, addr);
    if (!r) return;
    switch (r->type) {
        case MEM_RAM:  r->data[addr - r->base] = val; break;
        case MEM_ROM:  break; /* ignore */
        case MEM_IO:   if (r->io_wr) r->io_wr(addr, val, r->io_ud); break;
        default:       break;
    }
}

uint8_t mem_debug_read(uint32_t addr, void *ud) {
    mem_t *m = ud;
    mem_region_t *r = find_region(m,addr);
    if (!r) return 0xff;
    if (r->type==MEM_RAM || r->type==MEM_ROM)
        return r->data[addr-r->base];
    if (r->type==MEM_IO && r->io_peek)
        return r->io_peek(addr,r->io_ud);
    return 0xff; /* unreadable/write-only device; do not execute a bus read */
}
uint8_t mem_peek(mem_t *m, uint32_t addr) {
    return mem_debug_read(addr, m);
}

void mem_poke(mem_t *m, uint32_t addr, uint8_t val) {
    mem_region_t *r = find_region(m, addr);
    if (r && (r->type == MEM_RAM)) r->data[addr - r->base] = val;
}
