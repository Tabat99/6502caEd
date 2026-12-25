/*
  6502caEd cli (terminal cli)
  Part of 6502caEd cross compiler suite
  MJD 2026
*/

#include <stdio.h>
#include <errno.h>
#include <sys/stat.h>
#ifdef _WIN32
#include <windows.h>
#endif
#include <stdlib.h>
#include <string.h>
#include "license_text.h"

#include "asm.h"
#include "asm_export.h"
#include "diag.h"
#include "preproc.h"
#include "source.h"

#ifndef APP_VERSION
#define APP_VERSION "development"
#endif

/* Print usage information to stderr. */
static void usage(void) {
  fprintf(
      stderr,
      "6502ca - 6502/65C02/65816 assembler\n"
      "Usage: 6502ca <input.asm> [-o out.bin|--out out.bin] [--cpu "
      "6502|6502u|65c02|65816] [--undoc]\n"
      "              [--start <expr>] [--end <expr>]\n"
      "              [--assembled | --full | --bank <number>]\n"
      "              [-I <dir>]...\n"
      "\n"
      "Binary export (raw, zero-filled, inclusive addresses):\n"
      "  --start/--end <expr>     Select range by address or symbol\n"
      "  --assembled             First through last emitted byte\n"
      "  --full                  Entire CPU address space (64 KiB or 16 MiB)\n"
      "  --bank <number>         One complete 65816 bank (0..255; decimal, $hex, &hex or 0xhex)\n"
      "  Default: from bank 0 through the last used bank (at least 64 KiB).\n"
      "  --assembled, --full, --bank and explicit ranges are mutually exclusive.\n"
      "\n"
      "Listing (default: print to stdout):\n"
      "  --nolist                  Disable listing to stdout\n"
      "  --listfile <file.lst>     Write listing to file (also prints unless "
      "--nolist)\n"
      "  --listbytes N             Bytes per line in listing (default 3)\n"
      "  --list-includes           Show include file markers in listing\n"
      "  --noaddr                  Omit address column\n"
      "  --nobytes                 Omit byte column\n"
      "  --list-preserve-case      Do not uppercase/space-normalise listing "
      "source\n"
      "  --hexprefix none|$|&      Prefix for listing hex values (default "
      "none)\n"
      "  --binprefix none|%%       Prefix for listing bin values / #assert bin "
      "(default %%)\n"
      "\n"
      "Licence:\n"
      "  --license                 Print the MIT licence and exit\n\n"
      "Symbols:\n"
      "  --sym                     Print symbol table to stdout\n"
      "  --symfile <file.sym>      Write symbol table to file\n"
      "  --symsort name|addr       Sort symbols by name (default) or address\n"
      "  --symhexprefix none|$|&   Prefix for symbol hex values (default: "
      "none; BBC-style)\n"

      "Safety (default: warn on overwrites, max 10):\n"
      "  --no-overwrite-warn      Disable overwrite warnings\n"
      "  --overwrite-warn-limit N Set max overwrite warnings (0 = "
      "unlimited)\n");
}

/* Append dir to the include-path array, growing it if needed.
 * in/out: *paths, *count, *cap — the dynamic array and its metadata
 *         dir                  — path string to append (not copied)
 * ret: false on OOM */
static bool push_include_path(const char ***paths, size_t *count, size_t *cap,
                              const char *dir) {
  if (*count == *cap) {
    size_t ncap = *cap ? *cap * 2 : 8;
    const char **n = (const char **)realloc((void *)*paths,
                                            ncap * sizeof(**paths));
    if (!n) {
      fprintf(stderr, "out of memory\n");
      return false;
    }
    *paths = n;
    *cap = ncap;
  }
  (*paths)[(*count)++] = dir;
  return true;
}

typedef enum { RANGE_DEFAULT, RANGE_ASSEMBLED, RANGE_FULL, RANGE_BANK } range_mode_t;

static bool parse_bank(const char *arg, unsigned *bank) {
  int base = 10;
  const char *digits = arg;
  if (*digits == '$' || *digits == '&') { base = 16; digits++; }
  else if (digits[0] == '0' && (digits[1] == 'x' || digits[1] == 'X')) {
    base = 16; digits += 2;
  }
  if (!*digits) return false;
  unsigned n = 0;
  for (const unsigned char *p = (const unsigned char *)digits; *p; p++) {
    unsigned d;
    if (*p >= '0' && *p <= '9') d = *p - '0';
    else if (*p >= 'a' && *p <= 'f') d = *p - 'a' + 10;
    else if (*p >= 'A' && *p <= 'F') d = *p - 'A' + 10;
    else return false;
    if (d >= (unsigned)base || n > (255u - d) / (unsigned)base) return false;
    n = n * (unsigned)base + d;
  }
  *bank = n;
  return true;
}

#define REPORT_RANGE_LIMIT 64u
typedef struct { uint32_t start, end; } emitted_range_t;
typedef struct {
  uint32_t bytes, selected_bytes, ranges;
  emitted_range_t shown[REPORT_RANGE_LIMIT];
} export_stats_t;

static void report_run(export_stats_t *stats, uint32_t first, uint32_t last) {
  if (stats->ranges < REPORT_RANGE_LIMIT)
    stats->shown[stats->ranges] = (emitted_range_t){first,last};
  stats->ranges++;
}

/* Scan only allocated banks, merging adjacent emitted bytes even at a bank
 * boundary. Count every range, but bound the amount of text printed. */
static export_stats_t export_stats(const asm_image_t *image, uint32_t start,
                                   uint32_t end) {
  export_stats_t stats = {0};
  uint32_t first=0,last=0;
  bool active=false;
  for (unsigned b=0;b<ASM_BANK_COUNT;b++) {
    const asm_bank_t *bank=image->banks[b];
    if (!bank) continue;
    for (unsigned off=0;off<ASM_BANK_SIZE;off++) {
      if (!bank->written[off]) continue;
      uint32_t address=(b<<16)|off;
      if (!active || address!=last+1u) {
        if (active) report_run(&stats,first,last);
        first=address;
        active=true;
      }
      last=address;
      stats.bytes++;
      if (address>=start && address<=end) stats.selected_bytes++;
    }
  }
  if (active) report_run(&stats,first,last);
  return stats;
}

/* CLI entry point for the 6502ca command-line assembler.
 * Parses arguments, runs the preprocessor and assembler, writes the
 * binary output, and prints a summary listing to stderr.
 * Exit codes: 0 = success, 1 = assembly error, 2 = usage/argument error. */
int main(int argc, char **argv) {
  const char *in_path = NULL;
  const char *out_path = NULL;
  const char *cpu_name = "65c02";
  const char *start_expr = NULL;
  const char *end_expr = NULL;
  bool allow_undoc = false;
  range_mode_t range_mode = RANGE_DEFAULT;
  unsigned export_bank = 0;
  // Listing options (BBC BASIC style)
  bool list_stdout = true;
  const char *list_path = NULL;
  bool list_show_addr = true;
  bool list_show_bytes = true;
  unsigned list_bytes_per_line = 3;
  char list_hex_prefix = 0;
  bool list_hex_prefix_cli = false;
  char list_bin_prefix = '%';

  bool list_preserve_case = false;
  bool list_includes = false;

  // Symbol dump options
  bool sym_stdout = false;
  const char *sym_path = NULL;
  bool sym_sort_addr = false;
  char sym_hex_prefix = 0;

  // Overwrite warning options
  bool overwrite_warn = true;
  unsigned overwrite_warn_limit = 10;

  const char **include_paths = NULL;
  size_t include_path_count = 0;
  size_t include_path_cap = 0;

  for (int i = 1; i < argc; ++i) {
    const char *a = argv[i];
    if (!strcmp(a, "--help") || !strcmp(a, "-h")) {
      usage();
      free((void *)include_paths);
      return 0;
    }
    if (!strcmp(a, "--license") || !strcmp(a, "--licence")) {
      fputs(ED_MIT_LICENSE_TEXT, stdout);
      return 0;
    }
    if (!strcmp(a, "--version") || !strcmp(a, "-V")) {
      printf("6502ca-cli %s\n", APP_VERSION);
      printf("6502ca build %s %s\n", __DATE__, __TIME__);
      printf("features: forward_refs=1 label_no_colon=1 dot_label=1 equs=1 "
             "macros=1\n");
      return 0;
    }
    if (!strcmp(a, "-o") || !strcmp(a, "--out") || !strcmp(a, "--o")) {
      if (i + 1 >= argc) {
        fprintf(stderr, "missing filename after %s\n", a);
        usage();
        return 2;
      }
      out_path = argv[++i];
      continue;
    }
    if (!strcmp(a, "--cpu")) {
      if (i + 1 >= argc) {
        fprintf(stderr, "missing cpu name after --cpu\n");
        usage();
        return 2;
      }
      cpu_name = argv[++i];
      continue;
    }

    // Include search paths
    if (!strcmp(a, "-I") || !strcmp(a, "--include") || !strcmp(a, "--inc")) {
      if (i + 1 >= argc) {
        fprintf(stderr, "missing directory after %s\n", a);
        usage();
        return 2;
      }
      const char *dir = argv[++i];
      if (!push_include_path(&include_paths, &include_path_count,
                             &include_path_cap, dir)) {
        free((void *)include_paths);
        return 2;
      }
      continue;
    }
    if (a[0] == '-' && a[1] == 'I' && a[2] != '\0') {
      const char *dir = a + 2;
      if (!push_include_path(&include_paths, &include_path_count,
                             &include_path_cap, dir)) {
        free((void *)include_paths);
        return 2;
      }
      continue;
    }
    if (!strcmp(a,"--assembled") || !strcmp(a,"--full") || !strcmp(a,"--bank")) {
      if (range_mode != RANGE_DEFAULT) {
        fprintf(stderr,"choose only one binary export mode\n");
        free((void *)include_paths);
        return 2;
      }
      if (!strcmp(a,"--assembled")) range_mode=RANGE_ASSEMBLED;
      else if (!strcmp(a,"--full")) range_mode=RANGE_FULL;
      else {
        range_mode=RANGE_BANK;
        if (i+1>=argc || !parse_bank(argv[++i],&export_bank)) {
          fprintf(stderr,"--bank requires a number from 0 to 255\n");
          free((void *)include_paths);
          return 2;
        }
      }
      continue;
    }
    if (!strcmp(a, "--start")) {
      if (i + 1 >= argc) {
        fprintf(stderr, "missing expression after --start\n");
        usage();
        return 2;
      }
      start_expr = argv[++i];
      continue;
    }
    if (!strcmp(a, "--end")) {
      if (i + 1 >= argc) {
        fprintf(stderr, "missing expression after --end\n");
        usage();
        return 2;
      }
      end_expr = argv[++i];
      continue;
    }
    if (!strcmp(a, "--undoc") || !strcmp(a, "--undocumented") ||
        !strcmp(a, "--illegal-opcodes")) {
      allow_undoc = true;
      continue;
    }

    if (!strcmp(a, "--nolist")) {
      list_stdout = false;
      continue;
    }
    if (!strcmp(a, "--listfile") || !strcmp(a, "--list")) {
      if (i + 1 >= argc) {
        fprintf(stderr, "missing filename after %s\n", a);
        usage();
        return 2;
      }
      list_path = argv[++i];
      continue;
    }
    if (!strcmp(a, "--liststdout") || !strcmp(a, "--list-stdout")) {
      list_stdout = true;
      continue;
    }
    if (!strcmp(a, "--listbytes") || !strcmp(a, "--list-bytes")) {
      if (i + 1 >= argc) {
        fprintf(stderr, "missing number after %s\n", a);
        usage();
        return 2;
      }
      list_bytes_per_line = (unsigned)strtoul(argv[++i], NULL, 10);
      if (list_bytes_per_line == 0)
        list_bytes_per_line = 3;
      continue;
    }
    if (!strcmp(a, "--list-includes")) {
      list_includes = true;
      continue;
    }
    if (!strcmp(a, "--noaddr") || !strcmp(a, "--list-no-addr")) {
      list_show_addr = false;
      continue;
    }
    if (!strcmp(a, "--nobytes") || !strcmp(a, "--list-no-bytes")) {
      list_show_bytes = false;
      continue;
    }
    if (!strcmp(a, "--hexprefix") || !strcmp(a, "--list-hex-prefix")) {
      if (i + 1 >= argc) {
        fprintf(stderr, "missing value after %s\n", a);
        usage();
        return 2;
      }
      const char *v = argv[++i];
      if (!strcmp(v, "none"))
        list_hex_prefix = 0;
      else if (!strcmp(v, "$"))
        list_hex_prefix = '$';
      else if (!strcmp(v, "&"))
        list_hex_prefix = '&';
      else {
        fprintf(stderr, "invalid %s: %s (use none, $, or &)\n", a, v);
        return 2;
      }
      list_hex_prefix_cli = true;
      continue;
    }

    if (!strcmp(a, "--binprefix") || !strcmp(a, "--list-bin-prefix")) {
      if (i + 1 >= argc) {
        fprintf(stderr, "missing value after %s\n", a);
        usage();
        return 2;
      }
      const char *v = argv[++i];
      if (!strcmp(v, "none"))
        list_bin_prefix = 0;
      else if (!strcmp(v, "%"))
        list_bin_prefix = '%';
      else {
        fprintf(stderr, "invalid %s: %s (use none or %%)\n", a, v);
        return 2;
      }
      continue;
    }

    if (!strcmp(a, "--list-preserve-case")) {
      list_preserve_case = true;
      continue;
    }

    // Symbols
    if (!strcmp(a, "--sym") || !strcmp(a, "--symbols")) {
      sym_stdout = true;
      continue;
    }
    if (!strcmp(a, "--symfile") || !strcmp(a, "--symbols-file")) {
      if (i + 1 >= argc) {
        fprintf(stderr, "missing filename after %s\n", a);
        usage();
        return 2;
      }
      sym_path = argv[++i];
      continue;
    }
    if (!strcmp(a, "--symsort")) {
      if (i + 1 >= argc) {
        fprintf(stderr, "missing value after %s\n", a);
        usage();
        return 2;
      }
      const char *v = argv[++i];
      if (!strcmp(v, "name"))
        sym_sort_addr = false;
      else if (!strcmp(v, "addr") || !strcmp(v, "address") ||
               !strcmp(v, "value"))
        sym_sort_addr = true;
      else {
        fprintf(stderr, "invalid %s: %s (use name or addr)\n", a, v);
        return 2;
      }
      continue;
    }
    if (!strcmp(a, "--symhexprefix")) {
      if (i + 1 >= argc) {
        fprintf(stderr, "missing value after %s\n", a);
        usage();
        return 2;
      }

      const char *v = argv[++i];
      if (!strcmp(v, "none"))
        sym_hex_prefix = 0;
      else if (!strcmp(v, "$"))
        sym_hex_prefix = '$';
      else if (!strcmp(v, "&"))
        sym_hex_prefix = '&';
      else {
        fprintf(stderr, "invalid %s: %s (use none, $, or &)\n", a, v);
        return 2;
      }
      continue;
    }

    // Overwrite warnings
    if (!strcmp(a, "--no-overwrite-warn") || !strcmp(a, "--no-overwrite") ||
        !strcmp(a, "--no-overwrite-warnings")) {
      overwrite_warn = false;
      continue;
    }
    if (!strcmp(a, "--overwrite-warn-limit") ||
        !strcmp(a, "--overwrite-limit")) {
      if (i + 1 >= argc) {
        fprintf(stderr, "missing number after %s\n", a);
        usage();
        return 2;
      }
      overwrite_warn_limit = (unsigned)strtoul(argv[++i], NULL, 10);
      continue;
    }
    if (a[0] == '-') {
      fprintf(stderr, "unknown option: %s\n", a);
      usage();
      return 2;
    }
    if (!in_path)
      in_path = a;
    else {
      fprintf(stderr, "multiple input files specified\n");
      usage();
      return 2;
    }
  }

  if (!in_path) {
    usage();
    return 2;
  }

  if ((range_mode != RANGE_DEFAULT && (start_expr || end_expr)) ||
      (start_expr && !*start_expr) || (end_expr && !*end_expr)) {
    fprintf(stderr,"conflicting or empty binary range options\n");
    free((void *)include_paths);
    return 2;
  }
  const char *products[] = {out_path,
      list_path && strcmp(list_path,"-") ? list_path : NULL,
      sym_path && strcmp(sym_path,"-") ? sym_path : NULL};
  for (unsigned i=0;i<3;i++) {
    if (asm_paths_same_file(in_path,products[i])) {
      fprintf(stderr,"output path refers to the input source: %s\n",products[i]);
      free((void *)include_paths);
      return 2;
    }
    for (unsigned j=0;j<i;j++) {
      if (asm_paths_same_file(products[i],products[j])) {
        fprintf(stderr,"binary, listing and symbol outputs must use different files\n");
        free((void *)include_paths);
        return 2;
      }
    }
  }

  source_t src;
  if (!source_load(in_path, &src)) {
    fprintf(stderr, "cannot read %s\n", in_path);
    free((void *)include_paths);
    return 1;
  }

  diags_t diags;
  diags_init(&diags);
  source_cpu_profile_t profile=source_cpu_profile_read(src.text,in_path,&diags);
  source_strip_comments_preserve_layout(&src);
  defs_t defs;
  defs_init(&defs);
  /* Seed the preprocessor with the selected CPU; a .cpu directive may override it. */
  const char *cpu_seed = asm_cpu_from_name(cpu_name) == ASM_CPU_65816 ? "65816" :
                         asm_cpu_from_name(cpu_name) == ASM_CPU_65C02 ? "65c02" :
                         strcmp(cpu_name, "6502u") == 0 ? "6502u" : "6502";
  defs_set(&defs, "cpu", profile.cpu?profile.cpu:cpu_seed);

  char *pp = preproc_run(in_path, src.text, &diags, &defs, &list_hex_prefix,
                         list_hex_prefix_cli, list_bin_prefix, include_paths,
                         include_path_count);

  int exit_code = 0;

  if (diags_has_errors(&diags)) {
    diags_print(&diags, pp);
    exit_code = 1;
    goto cleanup;
  }

  const char *cpuv=defs_get(&defs,sv_from_cstr("cpu"));
  asm_settings_t as={0};
  source_cpu_profile_resolve(&profile,cpuv,in_path,allow_undoc,&as.cpu,&as.allow_undoc,&diags);
  if(diags_has_errors(&diags)){diags_print(&diags,pp);exit_code=1;goto cleanup;}
  as.list_stdout = list_stdout;
  as.list_path = list_path;
  as.list_show_addr = list_show_addr;
  as.list_show_bytes = list_show_bytes;
  as.list_bytes_per_line = list_bytes_per_line;
  as.list_hex_prefix = list_hex_prefix;
  as.list_preserve_case = list_preserve_case;
  as.list_includes = list_includes;

  as.sym_stdout = sym_stdout;
  as.sym_path = sym_path;
  as.sym_sort_addr = sym_sort_addr;
  as.sym_hex_prefix = sym_hex_prefix;
  as.overwrite_warn = overwrite_warn;
  as.overwrite_warn_limit = overwrite_warn_limit;
  as.guard_warn = true;
  as.out_path = out_path;

  if (!out_path) {
    fprintf(stderr, "missing output file: use -o <file> or --out <file>\n");
    usage();
    exit_code = 2;
    goto cleanup;
  }

  {
    bool wide = as.cpu==ASM_CPU_65816;
    unsigned digits = wide ? 6 : 4;
    uint32_t limit = wide ? 0xffffffu : 0xffffu;
    if (range_mode==RANGE_BANK && !wide) {
      fprintf(stderr,"--bank is only supported for the 65816 CPU\n");
      exit_code=2;
      goto cleanup;
    }

    asm_image_t image={0};
    if (!asm_assemble_image(in_path,pp,&as,start_expr,end_expr,&image,&diags)) {
      diags_print(&diags,pp);
      asm_image_free(&image);
      exit_code=1;
      goto cleanup;
    }
    if (diags_has_warnings(&diags)) diags_print(&diags,pp);

    uint32_t start=image.out_start, end=image.out_end;
    switch (range_mode) {
    case RANGE_ASSEMBLED:
      if (!image.has_bytes) {
        fprintf(stderr,"--assembled requires at least one emitted byte\n");
        asm_image_free(&image);
        exit_code=1;
        goto cleanup;
      }
      start=image.min_written; end=image.max_written;
      break;
    case RANGE_FULL:
      start=0; end=limit;
      break;
    case RANGE_BANK:
      start=(uint32_t)export_bank<<16; end=start|0xffffu;
      break;
    case RANGE_DEFAULT:
      /* An omitted end retains old 64 KiB output for bank-zero programs.
       * Larger programs naturally extend to the end of their last used bank.
       * An explicit start in an otherwise empty bank still has a valid range. */
      if (!end_expr) {
        uint32_t last=image.has_bytes?image.max_written:0;
        if(start>last) last=start;
        end=last|0xffffu;
      }
      break;
    }
    if (start>end || end>limit) {
      fprintf(stderr,"invalid binary output range\n");
      asm_image_free(&image);
      exit_code=1;
      goto cleanup;
    }

    export_stats_t stats=export_stats(&image,start,end);
    if (stats.selected_bytes<stats.bytes) {
      fprintf(stderr,"Warning: selected binary range excludes %u assembled byte%s.\n",
              stats.bytes-stats.selected_bytes,stats.bytes-stats.selected_bytes==1?"":"s");
    }

    if (asm_paths_same_file(out_path,products[1]) || asm_paths_same_file(out_path,products[2]) ||
        asm_paths_same_file(out_path,in_path) || asm_image_output_conflicts(&image,out_path)) {
      fprintf(stderr,"output path collision detected before writing binary\n");
      asm_image_free(&image);
      exit_code=2;
      goto cleanup;
    }
    FILE *f=fopen(out_path,"wb");
    if (!f) {
      fprintf(stderr,"cannot open %s for writing: %s\n",out_path,strerror(errno));
      asm_image_free(&image);
      exit_code=1;
      goto cleanup;
    }
    bool ok=asm_image_write_binary(f,&image,start,end);
    if (fclose(f)!=0) ok=false;
    asm_image_free(&image);
    if (!ok) {
      fprintf(stderr,"write failed for %s (output may be incomplete)\n",out_path);
      exit_code=1;
      goto cleanup;
    }

    size_t want=(size_t)(end-start)+1u;
    fprintf(stderr,
            "Assembled ok: %u bytes in %u range%s, wrote %zu bytes to %s\n",
            stats.bytes,stats.ranges,stats.ranges==1?"":"s",want,out_path);
    for (unsigned i=0;i<stats.ranges && i<REPORT_RANGE_LIMIT;i++) {
      emitted_range_t r=stats.shown[i];
      uint32_t n=r.end-r.start+1u;
      fprintf(stderr,"  &%0*X - &%0*X   (%u byte%s)\n",
              (int)digits,(unsigned)r.start,(int)digits,(unsigned)r.end,n,n==1?"":"s");
    }
    if (stats.ranges>REPORT_RANGE_LIMIT)
      fprintf(stderr,"  ... %u additional range%s not shown\n",stats.ranges-REPORT_RANGE_LIMIT,
              stats.ranges-REPORT_RANGE_LIMIT==1?"":"s");
    fprintf(stderr,"Binary range: &%0*X - &%0*X (file offset 0 = &%0*X)\n",
            (int)digits,(unsigned)start,(int)digits,(unsigned)end,(int)digits,(unsigned)start);
  }

cleanup:
  free(pp);
  defs_free(&defs);
  diags_free(&diags);
  source_free(&src);
  free((void *)include_paths);
  return exit_code;
}