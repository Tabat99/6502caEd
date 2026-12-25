#pragma once

#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>

/*
 * Lightweight disassembly helper used by the GUI memory viewer.
 *
 * Formats a single 6502 instruction starting at pc into out (mnemonic + operand,
 * no leading address/bytes). Returns the instruction length in bytes (>=1).
 *
 * If the opcode is unknown, returns 1 and formats as ".byte &XX".
 */
int asm_disasm_6502(const uint8_t *mem, uint16_t pc,
                    char *out, size_t out_sz);

int asm_disasm_6502_ex(const uint8_t *mem, uint16_t pc, char *out,
                       size_t out_sz, bool allow_undoc);

// 65C02 disassembly helper (same format/contract as asm_disasm_6502).
int asm_disasm_65c02(const uint8_t *mem, uint16_t pc,
                     char *out, size_t out_sz);

// 65816 disassembly helper.
int asm_disasm_65816(const uint8_t *mem, uint16_t pc,
                     char *out, size_t out_sz);

#include "diag.h"

typedef enum { ASM_CPU_6502 = 0, ASM_CPU_65C02 = 1, ASM_CPU_65816 = 2 } asm_cpu_t;

typedef struct {
  asm_cpu_t cpu;
  bool allow_undoc; // allow undocumented/illegal opcodes (NMOS 6502 table)
  // Listing output (BBC BASIC style)
  bool list_stdout;             // default true unless --nolist
  const char *list_path;        // optional; NULL if no file
  bool list_show_addr;          // default true
  bool list_show_bytes;         // default true
  unsigned list_bytes_per_line; // default 3
  char list_hex_prefix; // 0, '$', or '&' (applies to listing address/bytes)
  const char *out_path; // optional; may be NULL
  bool list_preserve_case;

  // Listing: include handling
  // If false (default), suppress INCLUDE/.INCLUDE directive lines and do not
  // emit file-boundary markers. If true, listing will show file markers.
  bool list_includes;

  // Symbol dump
  bool sym_stdout;      // print symbols to stdout
  const char *sym_path; // optional; NULL if no file
  bool sym_sort_addr;   // sort by address/value instead of name
  char sym_hex_prefix;  // 0, '$', or '&' (defaults to list_hex_prefix if 0)
  // Memory overwrite warnings (byte-level)
  bool overwrite_warn;           // default true; warn on second write to same address
  unsigned overwrite_warn_limit; // default 10; 0 = unlimited
  bool guard_warn;               // default true; enable .halt/.alert guard checks
} asm_settings_t;

// Parse CPU name (case-insensitive). Defaults to 6502 on unknown.
asm_cpu_t asm_cpu_from_name(const char *s);

// Stage-1: parse-only front end (labels/directives/operands) + basic PC
// tracking. Emits diagnostics with correct line/column offsets.
bool asm_parse_only(const char *file, const char *preprocessed_text,
                    const asm_settings_t *settings, diags_t *diags);

// Assemble into a 64KB memory image.
// - mem_out must point to 65536 bytes.
// - written_out may be NULL; if non-NULL, must point to 65536 bytes and will be
// set to 1 for each emitted byte.
// - min_written/max_written may be NULL; if provided they receive the min/max
// address written.
// - start_expr/end_expr are optional expressions (may reference labels) used by
// the caller for output range.
bool asm_assemble(const char *file, const char *preprocessed_text,
                  const asm_settings_t *settings, const char *start_expr,
                  const char *end_expr, uint8_t *mem_out, uint8_t *written_out,
                  uint8_t *written_explicit,
                  uint16_t *min_written, uint16_t *max_written,
                  uint16_t *out_start, uint16_t *out_end, diags_t *diags);

/* P10h.1: sparse assembly image. Allocate banks only when bytes are emitted.
 * Initialize once (zero initializer or asm_image_init), release with
 * asm_image_free. The assembler replaces the image on every call and clears
 * it on failure; callers must not retain bank pointers across calls.
 * Unallocated banks are all zero/unwritten. Assembler calls must be serialized
 * as with the legacy API. Addresses are inclusive, physical 24-bit values. */
#define ASM_BANK_SIZE 65536u
#define ASM_BANK_COUNT 256u
typedef struct {
  uint8_t data[ASM_BANK_SIZE];
  uint8_t written[ASM_BANK_SIZE];
  uint8_t explicit_bytes[ASM_BANK_SIZE];
} asm_bank_t;
typedef struct {
  asm_bank_t *banks[ASM_BANK_COUNT];
  uint32_t min_written, max_written;
  uint32_t out_start, out_end;
  bool has_bytes;
  char **input_paths; /* Owned main/include/incbin paths, for output protection. */
  size_t input_count;
} asm_image_t;
bool asm_paths_same_file(const char *a,const char *b);
bool asm_image_output_conflicts(const asm_image_t *image,const char *path);
void asm_image_init(asm_image_t *image);
void asm_image_free(asm_image_t *image);
/* Read one byte (zero for absent/unwritten banks); optionally report its masks.
 * Returns false for out-of-range addresses or a NULL image/output pointer. */
bool asm_image_read(const asm_image_t *image, uint32_t address,
                    uint8_t *value, bool *written, bool *explicit_byte);
/* Full 24-bit origins only when settings->cpu is ASM_CPU_65816.
 * 6502/65C02 remain 16-bit. Explicit .org is required at each bank boundary.
 * Legacy asm_assemble continues to use a 64 KiB output buffer. */
bool asm_assemble_image(const char *file, const char *preprocessed_text,
                        const asm_settings_t *settings, const char *start_expr,
                        const char *end_expr, asm_image_t *image, diags_t *diags);
