#pragma once
/* Sparse image map: exact counts, bounded range display and shared geometry.
 * No GTK dependency; masks, rather than byte values, determine occupancy. */
#include "banked_memory.h"

#define MEMMAP_RANGE_LIMIT 256u

typedef struct {
  uint32_t written, explicit_count, ranges;
  uint16_t first, last;
} memmap_bank_stats_t;
typedef struct {
  uint32_t start, end;
} memmap_range_t;
typedef struct {
  memmap_bank_stats_t bank[ASM_BANK_COUNT];
  unsigned bank_count, occupied;
  uint32_t written, explicit_count, ranges;
} memmap_stats_t;

static inline memmap_bank_stats_t memmap_scan_bank(const asm_bank_t *bank,
    unsigned number, memmap_range_t *out, size_t cap) {
  memmap_bank_stats_t s={0};
  if(!bank || number>=ASM_BANK_COUNT) return s;
  bool active=false;
  for(uint32_t i=0;i<ASM_BANK_SIZE;i++) {
    if(!bank->written[i]) {active=false;continue;}
    if(!s.written) s.first=(uint16_t)i;
    s.last=(uint16_t)i;
    s.written++;
    if(bank->explicit_bytes[i]) s.explicit_count++;
    if(!active) {
      if(out && s.ranges<cap)
        out[s.ranges].start=(number<<16)|i;
      s.ranges++;
      active=true;
    }
    if(out && s.ranges<=cap)
      out[s.ranges-1].end=(number<<16)|i;
  }
  return s;
}
static inline void memmap_analyse(const viewer_image_t *v,asm_cpu_t cpu,memmap_stats_t *s) {
  memset(s,0,sizeof *s);
  s->bank_count=cpu==ASM_CPU_65816?ASM_BANK_COUNT:1u;
  bool prev_end=false;
  for(unsigned b=0;b<s->bank_count;b++) {
    const asm_bank_t *bank=v?v->image.banks[b]:NULL;
    memmap_bank_stats_t a=memmap_scan_bank(bank,b,NULL,0);
    s->bank[b]=a;
    if(a.written) {
      s->occupied++;
      s->written+=a.written;
      s->explicit_count+=a.explicit_count;
      s->ranges+=a.ranges;
      /* Adjacent occupied addresses across a bank boundary form one
         physical range overall, but two per-bank range entries. */
      if(prev_end && a.first==0) s->ranges--;
    }
    prev_end=a.written && a.last==0xffff;
  }
}
static inline unsigned memmap_byte_kind(const asm_bank_t *bank,unsigned off) {
  if(!bank || off>=ASM_BANK_SIZE || !bank->written[off]) return 0;
  return bank->explicit_bytes[off]?1:2;
}
/* Coordinates relative to grid origin. Half-open bounds; never wrap a click
 * at the right/bottom edge into another bank or address. */
static inline bool memmap_grid_hit(double x,double y,double width,double height,
    unsigned side,unsigned *index) {
  if(!index || !side || side>256 || !(width>0 && height>0) ||
     !(x>=0 && y>=0 && x<width && y<height)) return false;
  unsigned col=(unsigned)((x/width)*side),row=(unsigned)((y/height)*side);
  if(col>=side || row>=side) return false;
  *index=row*side+col;
  return true;
}
static inline uint32_t memmap_address(unsigned bank,unsigned off) {
  return (bank<<16)|off;
}
