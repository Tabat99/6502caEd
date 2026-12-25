#pragma once
/* GTK-independent ownership, editing and navigation for the memory viewer.
 * All references and edits are confined to the GUI thread. */
#include "../core/asm.h"
#include "../core/opcode_disasm.h"
#include <stdlib.h>
#include <string.h>

typedef struct {
  unsigned refs;
  asm_image_t image;
} viewer_image_t;

static inline viewer_image_t *viewer_image_new(void) {
  viewer_image_t *v=calloc(1,sizeof *v);
  if(v) v->refs=1;
  return v;
}
static inline viewer_image_t *viewer_image_ref(viewer_image_t *v) {
  if(v) v->refs++;
  return v;
}
static inline void viewer_image_unref(viewer_image_t *v) {
  if(v && --v->refs==0) {asm_image_free(&v->image);free(v);}
}
static inline const uint8_t *viewer_bank_data(const viewer_image_t *v,unsigned bank) {
  static const uint8_t zero[ASM_BANK_SIZE]={0};
  return v && bank<ASM_BANK_COUNT && v->image.banks[bank] ?
         v->image.banks[bank]->data : zero;
}
/* An allocated high bank is sufficient to block the old flat ROM path. */
static inline bool viewer_image_banked(const viewer_image_t *v) {
  if(v) for(unsigned i=1;i<ASM_BANK_COUNT;i++) if(v->image.banks[i]) return true;
  return false;
}

typedef struct {
  viewer_image_t *base;
  asm_bank_t *edited[ASM_BANK_COUNT];
} viewer_edit_t;

static inline void viewer_edit_init(viewer_edit_t *e,viewer_image_t *base) {
  memset(e,0,sizeof *e);
  e->base=viewer_image_ref(base);
}
static inline void viewer_edit_free(viewer_edit_t *e) {
  for(unsigned i=0;i<ASM_BANK_COUNT;i++) free(e->edited[i]);
  viewer_image_unref(e->base);
  memset(e,0,sizeof *e);
}
static inline const uint8_t *viewer_edit_bank(const viewer_edit_t *e,unsigned bank) {
  return bank<ASM_BANK_COUNT && e->edited[bank] ? e->edited[bank]->data :
         viewer_bank_data(e->base,bank);
}
static inline bool viewer_edit_write(viewer_edit_t *e,uint32_t address,uint8_t value) {
  if(address>0xffffffu) return false;
  unsigned b=address>>16,off=address&0xffffu;
  uint8_t old=viewer_edit_bank(e,b)[off];
  if(old==value) return true;
  if(!e->edited[b]) {
    e->edited[b]=calloc(1,sizeof *e->edited[b]);
    if(!e->edited[b]) return false;
    if(e->base && e->base->image.banks[b])
      memcpy(e->edited[b],e->base->image.banks[b],sizeof *e->edited[b]);
  }
  e->edited[b]->data[off]=value;
  e->edited[b]->written[off]=1;
  e->edited[b]->explicit_bytes[off]=1;
  return true;
}
/* Build a new immutable snapshot; no original image or pending edits are
 * modified on allocation failure. Only occupied/edited banks are copied. */
static inline viewer_image_t *viewer_edit_commit(const viewer_edit_t *e) {
  viewer_image_t *v=viewer_image_new();
  if(!v) return NULL;
  v->image.out_start=0;
  v->image.out_end=0xffffffu;
  /* Derived snapshots retain input protection as well as bank contents. */
  if(e->base && e->base->image.input_count) {
    size_t count=e->base->image.input_count;
    v->image.input_paths=calloc(count,sizeof *v->image.input_paths);
    if(!v->image.input_paths) {viewer_image_unref(v);return NULL;}
    for(size_t i=0;i<count;i++) {
      const char *path=e->base->image.input_paths[i];
      size_t n=strlen(path)+1;
      char *copy=malloc(n);
      if(!copy) {viewer_image_unref(v);return NULL;}
      memcpy(copy,path,n);
      v->image.input_paths[v->image.input_count++]=copy;
    }
  }
  for(unsigned b=0;b<ASM_BANK_COUNT;b++) {
    const asm_bank_t *src=e->edited[b] ? e->edited[b] :
        e->base ? e->base->image.banks[b] : NULL;
    if(!src) continue;
    v->image.banks[b]=malloc(sizeof *src);
    if(!v->image.banks[b]) {viewer_image_unref(v);return NULL;}
    memcpy(v->image.banks[b],src,sizeof *src);
    for(unsigned off=0;off<ASM_BANK_SIZE;off++) {
      if(!src->written[off]) continue;
      uint32_t a=(b<<16)|off;
      if(!v->image.has_bytes) {v->image.min_written=a;v->image.has_bytes=true;}
      v->image.max_written=a;
    }
  }
  return v;
}

static inline unsigned viewer_address_digits(asm_cpu_t cpu) {
  return cpu==ASM_CPU_65816 ? 6u : 4u;
}
static inline uint32_t viewer_limit(asm_cpu_t cpu) {
  return cpu==ASM_CPU_65816 ? 0xffffffu : 0xffffu;
}
/* Preserve legacy 16-bit wrapping; banked navigation clamps at the physical
 * ends so moving past FF:FFFF cannot silently edit bank zero. */
static inline uint32_t viewer_move(asm_cpu_t cpu,uint32_t address,int delta) {
  int64_t n=(int64_t)address+delta;
  if(cpu!=ASM_CPU_65816) return (uint16_t)n;
  if(n<0) return 0;
  if(n>0xffffff) return 0xffffff;
  return (uint32_t)n;
}
/* Accept 1–4 / 1–6 plain hexadecimal digits, with optional $ or & prefix,
 * and BB:AAAA notation for 65816. No truncation or trailing characters. */
static inline bool viewer_parse_address(const char *text,asm_cpu_t cpu,uint32_t *out) {
  if(!text || !out) return false;
  if(*text=='$' || *text=='&') text++;
  unsigned count=0,tail=0;
  bool colon=false;
  uint32_t n=0;
  for(;*text;text++) {
    if(*text==':') {
      if(cpu!=ASM_CPU_65816 || colon || count<1 || count>2) return false;
      colon=true;tail=0;continue;
    }
    unsigned d;
    if(*text>='0'&&*text<='9') d=(unsigned)(*text-'0');
    else if(*text>='a'&&*text<='f') d=(unsigned)(*text-'a'+10);
    else if(*text>='A'&&*text<='F') d=(unsigned)(*text-'A'+10);
    else return false;
    if(++count>viewer_address_digits(cpu)) return false;
    n=(n<<4)|d;
    if(colon && ++tail>4) return false;
  }
  if(!count || (colon && tail!=4) || n>viewer_limit(cpu)) return false;
  *out=n;return true;
}

static inline uint8_t viewer_disasm_read(uint32_t address,void *ud) {
  return ((const uint8_t *)ud)[address&0xffffu];
}
/* Disassemble a single bank without borrowing bytes from the following bank.
 * The runtime instruction decoder may wrap within the program bank; for a
 * linear viewer show a truncated instruction as a raw byte instead. */
static inline int viewer_disasm(const uint8_t *bytes,asm_cpu_t cpu,unsigned bank,
                                uint16_t pc,bool m8,bool x8,bool undoc,
                                char *out,size_t cap) {
  unsigned mask=cpu==ASM_CPU_65816?OP_CPU_65816:
                cpu==ASM_CPU_65C02?OP_CPU_65C02:OP_CPU_6502;
  int len=opcode_disasm(mask,pc,(uint8_t)bank,viewer_disasm_read,(void *)bytes,
                        out,cap,m8,x8,undoc,false,'&');
  if(len<1 || (uint32_t)pc+(unsigned)len>ASM_BANK_SIZE) {
    snprintf(out,cap,".byte &%02X",bytes[pc]);
    return 1;
  }
  if(cpu==ASM_CPU_65816) {
    op_t op=opcode_decode(mask,bytes[pc],undoc,false);
    if(op.am==AM_REL || op.am==AM_RELL) {
      int rel=op.am==AM_REL?(int8_t)bytes[pc+1]:
          (int16_t)((unsigned)bytes[pc+1]|((unsigned)bytes[pc+2]<<8));
      snprintf(out,cap,"%s $%02X%04X",op.mn,bank,
               (unsigned)(uint16_t)(pc+len+rel));
    } else if(op.am==AM_ABS && op.mn &&
             (!strcmp(op.mn,"JSR") || !strcmp(op.mn,"JMP"))) {
      snprintf(out,cap,"%s $%02X%04X",op.mn,bank,
               (unsigned)bytes[pc+1]|((unsigned)bytes[pc+2]<<8));
    }
  }
  return len;
}

/* Sparse 65816 disassembly: unassembled bytes and instructions that would
 * consume a hole are rendered as raw bytes. This lets decoding begin at the
 * actual first emitted byte of each region rather than assuming bank offset 0
 * is an instruction boundary. */
static inline int viewer_edit_disasm(const viewer_edit_t *e,asm_cpu_t cpu,
                                      unsigned bank,uint16_t pc,bool m8,bool x8,
                                      bool undoc,char *out,size_t cap) {
  const uint8_t *bytes=viewer_edit_bank(e,bank);
  const asm_bank_t *b=bank<ASM_BANK_COUNT ? (e->edited[bank]?e->edited[bank]:
      e->base?e->base->image.banks[bank]:NULL) : NULL;
  if(cpu==ASM_CPU_65816 && (!b || !b->written[pc])) {
    snprintf(out,cap,".byte &%02X",bytes[pc]);return 1;
  }
  int len=viewer_disasm(bytes,cpu,bank,pc,m8,x8,undoc,out,cap);
  if(cpu==ASM_CPU_65816 && b) {
    for(int i=1;i<len;i++) if(!b->written[(unsigned)pc+(unsigned)i]) {
      snprintf(out,cap,".byte &%02X",bytes[pc]);return 1;
    }
  }
  return len;
}
