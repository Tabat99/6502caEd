#include "preproc.h"
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <ctype.h>
#include "source.h"
#include "expr.h"
#include "sym.h"

#define PP_FILE_MARK 0x1d
#define PP_LINE_MARK 0x1f  /* line-number reset: \x1f<decimal line>\n */

/* ---------- pragma-once registry ---------------------------------------- */
/* Files that have been seen with .pragma once are recorded here.  The set is
 * held in each preprocessing context, scoped to one top-level assembly run. */
#define PP_ONCE_MAX 128
typedef struct { char *paths[PP_ONCE_MAX]; size_t count; } once_registry_t;

static void once_reset(once_registry_t *registry) {
    for (size_t i=0;i<registry->count;i++) free(registry->paths[i]);
    registry->count=0;
}
static bool once_has(const once_registry_t *registry,const char *path) {
    if (!path) return false;
    for (size_t i=0;i<registry->count;i++)
        if (asm_paths_same_file(registry->paths[i],path)) return true;
    return false;
}
static bool once_add(once_registry_t *registry,const char *path) {
    if (!path || once_has(registry,path)) return true;
    if (registry->count>=PP_ONCE_MAX) return false;
    char *copy=strdup(path); if (!copy) return false;
    registry->paths[registry->count++]=copy; return true;
}
/* ---------- end pragma-once registry ------------------------------------ */

// Forward decls (sbuf is defined later in this file)
typedef struct sbuf_t sbuf_t;
struct sbuf_t {
    char* p;
    size_t len;
    size_t cap;
    size_t expansions;
    bool failed;
};

#define PP_MAX_BYTES CAED_MAX_SOURCE_BYTES
#define PP_MAX_EXPANSIONS 262144u


/* Append a single character to the string buffer. */
static bool sbuf_putc(sbuf_t* b, char c);
/* Append n bytes from s to the string buffer. */
static bool sbuf_puts_n(sbuf_t* b, const char* s, size_t n);
/* Append a NUL-terminated string to the string buffer. */
static bool sbuf_puts(sbuf_t* b, const char* s);

// Full whitespace predicate including newlines (used for token scanning in preproc).
// The shared is_ws() in util.h matches only space/tab/CR.
static bool pp_is_ws(char c) {
    return c == ' ' || c == '\t' || c == '\r' || c == '\n' || c == '\f' || c == '\v';
}

/* FNV-1a hash of s, folded to lowercase for case-insensitive lookup.
 * Used by the defs hash table. */
static uint32_t hash_sv(sv_t s) {
    // FNV-1a
    uint32_t h = 2166136261u;
    for (size_t i = 0; i < s.len; ++i) {
        // Case-insensitive hashing (preprocessor symbols/directives are case-insensitive).
        unsigned char c = (unsigned char)s.p[i];
        c = (unsigned char)tolower(c);
        h ^= c;
        h *= 16777619u;
    }
    return h;
}

/* Initialise an empty preprocessor-define hash table (128 slots). */
void defs_init(defs_t* d) {
    memset(d, 0, sizeof(*d));
    d->cap = 128;
    d->tab = (def_entry_t*)calloc(d->cap, sizeof(def_entry_t));
    if (!d->tab) d->cap=0;
}

/* Free all keys, values, and the slot array. */
void defs_free(defs_t* d) {
    if (!d) return;
    for (size_t i = 0; i < d->cap; ++i) {
        if (d->tab[i].used) {
            free(d->tab[i].key);
            free(d->tab[i].val);
        }
    }
    free(d->tab);
    memset(d, 0, sizeof(*d));
}

/* Double the hash table capacity and rehash all existing entries.
 * Uses stored key_len to avoid strlen during rehash. */
static bool defs_grow(defs_t* d) {
    size_t oldcap = d->cap;
    def_entry_t* old = d->tab;

    size_t newcap = oldcap ? oldcap * 2 : 128;
    def_entry_t* nt = (def_entry_t*)calloc(newcap, sizeof(def_entry_t));
    if (!nt) return false;

    d->tab = nt;
    d->cap = newcap;
    d->count = 0;

    for (size_t i = 0; i < oldcap; ++i) {
        if (!old[i].used) continue;
        sv_t k = { old[i].key, old[i].key_len };
        // reinsert
        uint32_t h = hash_sv(k);
        size_t mask = d->cap - 1;
        size_t idx = h & mask;
        while (d->tab[idx].used) idx = (idx + 1) & mask;
        d->tab[idx].used = true;
        d->tab[idx].key = old[i].key;
        d->tab[idx].key_len = old[i].key_len;
        d->tab[idx].val = old[i].val;
        d->count++;
        old[i].key = NULL;
        old[i].key_len = 0;
        old[i].val = NULL;
        old[i].used = false;
    }
    free(old);
    return true;
}

/* Insert or update a preprocessor define.
 * If the key already exists its value is replaced.
 * in:  key — define name (NUL-terminated)
 *      val — replacement text (NUL-terminated)
 * ret: false on OOM */
bool defs_set(defs_t* d, const char* key, const char* val) {
    if (!d || !key || !*key) return false;
    if (!d->tab || d->count * 10 >= d->cap * 7) {
        if (!defs_grow(d)) return false;
    }

    sv_t k = sv_from_cstr(key);
    uint32_t h = hash_sv(k);
    size_t mask = d->cap - 1;
    size_t idx = h & mask;

    while (d->tab[idx].used) {
        if (d->tab[idx].key_len == k.len &&
            sv_ieq(k, d->tab[idx].key)) {
            // overwrite
            char *copy=xstrdup_n(val,strlen(val));
            if (!copy) return false;
            free(d->tab[idx].val); d->tab[idx].val=copy;
            return true;
        }
        idx = (idx + 1) & mask;
    }

    char *key_copy=xstrdup_n(key,k.len), *val_copy=xstrdup_n(val,strlen(val));
    if (!key_copy || !val_copy) { free(key_copy); free(val_copy); return false; }
    d->tab[idx].used=true; d->tab[idx].key=key_copy;
    d->tab[idx].key_len=k.len; d->tab[idx].val=val_copy;
    d->count++;
    return true;
}

// Remove a definition (used by #undef/.undef). Returns true if it existed.
// Uses open addressing, so we must "close" the probe chain by re-inserting
// subsequent clustered entries.
/* Remove a define (used by #undef / .undef).
 * Handles open-addressing by rehashing the subsequent cluster.
 * ret: true if the key was present and removed */
bool defs_del(defs_t* d, sv_t key) {
    if (!d || !d->tab || !key.p || key.len == 0) return false;
    size_t mask = d->cap - 1;
    size_t idx = hash_sv(key) & mask;

    while (d->tab[idx].used) {
        if (d->tab[idx].key_len == key.len &&
            sv_ieq(key, d->tab[idx].key)) {
            // delete this slot
            free(d->tab[idx].key);
            free(d->tab[idx].val);
            d->tab[idx].key = NULL;
            d->tab[idx].val = NULL;
            d->tab[idx].key_len = 0;
            d->tab[idx].used = false;
            if (d->count) d->count--;

            // rehash the following cluster
            size_t next = (idx + 1) & mask;
            while (d->tab[next].used) {
                char* k = d->tab[next].key;
                size_t kl = d->tab[next].key_len;
                char* v = d->tab[next].val;
                d->tab[next].key = NULL;
                d->tab[next].key_len = 0;
                d->tab[next].val = NULL;
                d->tab[next].used = false;
                if (d->count) d->count--;

                sv_t ksv = { k, kl };
                size_t j = hash_sv(ksv) & mask;
                while (d->tab[j].used) j = (j + 1) & mask;
                d->tab[j].used = true;
                d->tab[j].key = k;
                d->tab[j].key_len = kl;
                d->tab[j].val = v;
                d->count++;

                next = (next + 1) & mask;
            }
            return true;
        }
        idx = (idx + 1) & mask;
    }
    return false;
}

/* Look up a define by name (case-insensitive via the hash).
 * in:  key — string view of the name
 * ret: pointer to the value string, or NULL if not found */
const char* defs_get(const defs_t* d, sv_t key) {
    if (!d || !d->tab || key.len == 0) return NULL;
    uint32_t h = hash_sv(key);
    size_t mask = d->cap - 1;
    size_t idx = h & mask;

    while (d->tab[idx].used) {
        if (d->tab[idx].key_len == key.len &&
            sv_ieq(key, d->tab[idx].key)) {
            return d->tab[idx].val;
        }
        idx = (idx + 1) & mask;
    }
    return NULL;
}

// ----------------------------
// .include / include expansion
// ----------------------------

/* Return a pointer to the last path separator in path, or NULL if none.
 * Used to extract the directory portion for relative include resolution. */
static const char* path_dirname_end(const char* path) {
    if (!path) return NULL;
    const char* last = NULL;
    for (const char* p = path; *p; ++p) {
        if (*p == '/' || *p == '\\') last = p;
    }
    return last; // points to slash, or NULL
}

/* Return true if the path is absolute (starts with '/' or '\\', or 'X:'). */
static bool path_is_abs(const char* p) {
    if (!p || !*p) return false;
    if (p[0] == '/' || p[0] == '\\') return true;
    // Windows drive form "C:..."; harmless on Linux but keeps behavior sane.
    if (((p[0] >= 'A' && p[0] <= 'Z') || (p[0] >= 'a' && p[0] <= 'z')) && p[1] == ':') return true;
    return false;
}

static char* path_join_dir_file(const char* base_file, const char* rel) {
    if (!base_file || !rel) return NULL;
    if (path_is_abs(rel)) return xstrdup_n(rel, strlen(rel));
    const char* slash = path_dirname_end(base_file);
    if (!slash) {
        // base has no directory component
        return xstrdup_n(rel, strlen(rel));
    }
    size_t dir_len = (size_t)(slash - base_file) + 1; // include slash
    size_t rel_len = strlen(rel);
    char* out = (char*)malloc(dir_len + rel_len + 1);
    if (!out) return NULL;
    memcpy(out, base_file, dir_len);
    memcpy(out + dir_len, rel, rel_len);
    out[dir_len + rel_len] = '\0';
    return out;
}

/* Return true if c may appear inside an identifier token (for macro-argument scanning). */
static bool is_ident_ch(unsigned char c) {
    return (c == '.' || (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_');
}

/* Case-insensitive equality between a string view and a literal C string.
 * Thin wrapper around sv_ieq used for directive keyword checks. */
static bool tok_ieq_cstr(sv_t tok, const char* lit) {
    return sv_ieq(tok, lit);
}

/* Parse a quoted or angle-bracket include path from a directive line.
 * in:  line, line_len — the source line
 * out: *out_path_start, *out_path_len — byte range of the path (excluding quotes)
 * ret: false if no valid path is found */
static bool parse_include_path(const char* line, size_t line_len, size_t* out_path_off, size_t* out_path_len, unsigned* out_col) {
    // expects ... "path" (no escapes)
    size_t i = 0;
    while (i < line_len && (line[i] == ' ' || line[i] == '\t')) i++;
    
    if (i < line_len && line[i] == '#') i++; // allow #include/#includeroot
// first token (already parsed by caller)
    while (i < line_len && is_ident_ch((unsigned char)line[i])) i++;
    // skip ws
    while (i < line_len && (line[i] == ' ' || line[i] == '\t')) i++;
    if (i >= line_len || line[i] != '"') {
        if (out_col) *out_col = (unsigned)(i + 1);
        return false;
    }
    size_t q0 = i;
    i++; // after opening quote
    size_t p0 = i;
    while (i < line_len && line[i] != '"') i++;
    if (i >= line_len) {
        if (out_col) *out_col = (unsigned)(q0 + 1);
        return false;
    }
    size_t p1 = i;
    ++i;
    while (i<line_len && pp_is_ws(line[i])) ++i;
    if (p1==p0 || (i<line_len && line[i]!=';')) return false;
    if (out_path_off) *out_path_off = p0;
    if (out_path_len) *out_path_len = p1 - p0;
    if (out_col) *out_col = (unsigned)(p0 + 1);
    return true;
}

/* Relaxed include-path parser that also accepts unquoted paths.
 * Used as a fallback when parse_include_path finds no quoted form. */
static bool parse_path_arg_relaxed(const char* line, size_t line_len, size_t* out_path_off, size_t* out_path_len, unsigned* out_col) {
  // Accept either "quoted path" or a bare token path (until whitespace/comment).
  // For quoted, we delegate to parse_include_path().
  if (out_path_off) *out_path_off = 0;
  if (out_path_len) *out_path_len = 0;
  if (out_col) *out_col = 1;

  // skip directive token
  size_t i = 0;
  while (i < line_len && !pp_is_ws(line[i])) i++;
  while (i < line_len && pp_is_ws(line[i])) { i++; if (out_col) (*out_col)++; }
  if (i >= line_len) return false;

  if (line[i] == '"') {
    // Quoted path: find terminating quote.
    unsigned col = out_col ? *out_col : 1;
    size_t startq = i;
    i++; col++;
    size_t start = i;
    while (i < line_len && line[i] != '"') { i++; col++; }
    if (i >= line_len) return false;
    size_t len = i - start;
    ++i; while (i<line_len && pp_is_ws(line[i])) ++i;
    if (i<line_len && line[i]!=';') return false;
    if (out_path_off) *out_path_off = start;
    if (out_path_len) *out_path_len = len;
    if (out_col) *out_col = (unsigned)(startq + 1); // 1-based column of first char inside quotes
    return len > 0;
  }

  size_t start = i;
  unsigned col = out_col ? *out_col : 1;
  // token ends at whitespace or comment ';'
  while (i < line_len && !pp_is_ws(line[i]) && line[i] != ';') i++;
  size_t len = (i > start) ? (i - start) : 0;
  while (i<line_len && pp_is_ws(line[i])) ++i;
  if (len == 0 || (i<line_len && line[i]!=';')) return false;
  if (out_path_off) *out_path_off = start;
  if (out_path_len) *out_path_len = len;
  if (out_col) *out_col = col;
  return true;
}

/* Append a file-boundary marker line to out.
 * The marker uses the internal PP_FILE_MARK byte so it can be
 * detected and stripped by later passes without affecting line numbers. */
static bool pp_emit_file_mark(sbuf_t* out, const char* file) {
    if (!out || !file) return false;
    sbuf_putc(out, (char)PP_FILE_MARK);
    sbuf_puts(out, file);
    sbuf_putc(out, '\n');
    return true;
}

/* Append a line-number reset marker to out.
 * Used after macro expansion to restore the original line number. */
static void pp_emit_line_mark(sbuf_t* out, unsigned line_no) {
    if (!out) return;
    char buf[32];
    snprintf(buf, sizeof(buf), "%u", line_no);
    sbuf_putc(out, (char)PP_LINE_MARK);
    sbuf_puts(out, buf);
    sbuf_putc(out, '\n');
}


// Simplify a path string for comparison: collapses "/./" and repeated slashes.
// This is NOT a full canonicalization (it does not resolve ".." or symlinks),
// but it is sufficient to treat "a.asm" and "./a.asm" (and "/x/./y") as equal.
/* Allocate a normalised copy of path, collapsing './' and '../' components.
 * Used to detect include cycles. */
static char* path_simplify_dup(const char* p) {
    if (!p) return NULL;
    size_t n = strlen(p);
    char* out = (char*)malloc(n + 1);
    if (!out) return NULL;

    size_t oi = 0;
    for (size_t i = 0; i < n; ) {
        char c = p[i];

        // Collapse repeated slashes.
        if (c == '/' || c == '\\') {
            char slash = '/';
            out[oi++] = slash;
            // Skip all subsequent slashes/backslashes.
            i++;
            while (i < n && (p[i] == '/' || p[i] == '\\')) i++;

            // If the next part is "./" (or ".\"), skip it.
            if (i + 1 < n && p[i] == '.' && (p[i+1] == '/' || p[i+1] == '\\')) {
                i += 2;
                continue;
            }
            continue;
        }

        out[oi++] = c;
        i++;
    }

    // Remove trailing "/." if present.
    if (oi >= 2 && out[oi-1] == '.' && out[oi-2] == '/') {
        oi -= 2;
        if (oi == 0) out[oi++] = '/';
    }
    // Remove trailing slash (except root "/").
    if (oi >= 2 && out[oi-1] == '/') {
        oi--;
    }

    out[oi] = '\0';
    // If the input was relative and began with "./", preserve it as relative by stripping leading "/"
    // introduced by the loop only when the input started with a slash; for relative we never add a leading slash.
    // (Nothing to do.)

    return out;
}

static bool path_dir_ends_with_slash(const char* p) {
    if (!p) return false;
    size_t n = strlen(p);
    if (n == 0) return false;
    return p[n - 1] == '/' || p[n - 1] == '\\';
}

/* Allocate a heap string joining dir and rel with a path separator.
 * If rel is absolute, returns a copy of rel.
 * in:  dir — directory component (may be NULL or empty)
 *      rel — relative path to append
 * ret: heap-allocated joined path */
static char* path_join_dir_rel(const char* dir, const char* rel) {
    if (!dir || !rel) return NULL;
    if (path_is_abs(rel)) return xstrdup_n(rel, strlen(rel));
    size_t dl = strlen(dir);
    size_t rl = strlen(rel);
    bool has = path_dir_ends_with_slash(dir);
    size_t extra = has ? 0 : 1;
    char* out = (char*)malloc(dl + extra + rl + 1);
    if (!out) return NULL;
    memcpy(out, dir, dl);
    if (!has) out[dl] = '/';
    memcpy(out + dl + extra, rel, rl);
    out[dl + extra + rl] = '\0';
    return out;
}

/* Return true if p contains a directory separator ('/' or '\\').
 * Used to decide whether an include path needs to be resolved relative
 * to the includeroot directory. */
static bool has_dir_sep(const char* p) {
    return (p && (strchr(p, '/') != NULL || strchr(p, '\\') != NULL));
}

// Compare two paths with a minimal normalization suitable for include-loop
// detection. We intentionally avoid filesystem canonicalization here.
static char* path_dirname_dup(const char* file) {
    if (!file || !file[0]) return strdup(".");
    const char* s1 = strrchr(file, '/');
    const char* s2 = strrchr(file, '\\');
    const char* s = (s1 && s2) ? (s1 > s2 ? s1 : s2) : (s1 ? s1 : s2);
    if (!s) return strdup(".");
    size_t n = (size_t)(s - file);
    if (n == 0) return strdup("/");
    char* out = (char*)malloc(n + 1);
    if (!out) return NULL;
    memcpy(out, file, n);
    out[n] = '\0';
    return out;
}

#define PP_MAX_INCLUDE_DEPTH 32  /* must match stack2[] array size */

// --- macros (simple text macros) ---
typedef struct {
    char* name;        // canonical stored as-is (case-sensitive compare via sv_ieq)
    char** arg_names;  // optional named args
    size_t arg_count;
    char* body;        // newline-separated lines, each line as written (no trailing NUL issues)
    unsigned def_line;
    unsigned def_col;
    bool used;
} macro_entry_t;

typedef struct {
    macro_entry_t* tab;
    size_t cap;
    size_t count;
} macros_t;

/* Initialise an empty macro table. */
static void macros_init(macros_t* m) {
    memset(m, 0, sizeof(*m));
}

/* Free all heap memory owned by a single macro_entry_t (name, arg names, body). */
static void macro_entry_free(macro_entry_t* e) {
    if (!e || !e->used) return;
    free(e->name);
    if (e->arg_names) {
        for (size_t i = 0; i < e->arg_count; ++i) free(e->arg_names[i]);
        free(e->arg_names);
    }
    free(e->body);
    memset(e, 0, sizeof(*e));
}

/* Free all macro entries and the entries array. */
static void macros_free(macros_t* m) {
    if (!m || !m->tab) return;
    for (size_t i = 0; i < m->cap; ++i) macro_entry_free(&m->tab[i]);
    free(m->tab);
    memset(m, 0, sizeof(*m));
}

/* Grow the macro table to new_cap entries. */
static bool macros_grow(macros_t* m, size_t new_cap) {
    macro_entry_t* nt = (macro_entry_t*)calloc(new_cap, sizeof(macro_entry_t));
    if (!nt) return false;
    // rehash
    for (size_t i = 0; i < m->cap; ++i) {
        macro_entry_t* e = &m->tab[i];
        if (!e->used) continue;
        sv_t key = { e->name, strlen(e->name) };
        uint32_t h = hash_sv(key);
        size_t mask = new_cap - 1;
        size_t idx = (size_t)h & mask;
        while (nt[idx].used) idx = (idx + 1) & mask;
        nt[idx] = *e; // shallow move; ownership transferred
        memset(e, 0, sizeof(*e));
    }
    free(m->tab);
    m->tab = nt;
    m->cap = new_cap;
    return true;
}

/* Add or replace a macro definition.
 * in:  name      — macro name (copied)
 *      arg_names — array of argument name strings (ownership transferred)
 *      arg_count — length of arg_names
 *      body      — array of body line strings (ownership transferred)
 *      body_count — length of body */
static bool macros_put(macros_t* m, const char* name, char** arg_names, size_t arg_count, const char* body,
                       unsigned def_line, unsigned def_col) {
    if (m->cap == 0) {
        if (!macros_grow(m, 64)) return false;
    }
    if ((m->count + 1) * 10 >= m->cap * 7) { // load > 0.7
        if (!macros_grow(m, m->cap * 2)) return false;
    }
    sv_t key = sv_from_cstr(name);
    uint32_t h = hash_sv(key);
    size_t mask = m->cap - 1;
    size_t idx = (size_t)h & mask;
    while (m->tab[idx].used) {
        if (sv_ieq(key, m->tab[idx].name)) {
            // replace existing
            macro_entry_free(&m->tab[idx]);
            break;
        }
        idx = (idx + 1) & mask;
    }
    macro_entry_t* e = &m->tab[idx];
    char *name_copy=strdup(name), *body_copy=strdup(body);
    if (!name_copy||!body_copy) { free(name_copy); free(body_copy); return false; }
    e->used = true;
    e->name = name_copy;
    e->arg_names = arg_names;
    e->arg_count = arg_count;
    e->body = body_copy;
    e->def_line = def_line;
    e->def_col = def_col;
    if (!e->name || !e->body) return false;
    m->count++;
    return true;
}

/* Look up a macro by name (case-insensitive).
 * ret: pointer to the entry, or NULL if not found */
static const macro_entry_t* macros_get(const macros_t* m, sv_t name) {
    if (!m || !m->tab || m->cap == 0) return NULL;
    uint32_t h = hash_sv(name);
    size_t mask = m->cap - 1;
    size_t idx = (size_t)h & mask;
    for (;;) {
        const macro_entry_t* e = &m->tab[idx];
        if (!e->used) return NULL;
        if (sv_ieq(name, e->name)) return e;
        idx = (idx + 1) & mask;
    }
}
// --- tiny growable buffer ---
/* Ensure the string buffer has room for add more bytes.
 * Doubles capacity until sufficient, starting at 4096. */
static bool sbuf_reserve(sbuf_t* b, size_t add) {
    if (b->failed || b->len > PP_MAX_BYTES || add > PP_MAX_BYTES - b->len) {
        b->failed = true;
        return false;
    }
    size_t need = b->len + add + 1;
    if (need <= b->cap) return true;
    size_t ncap = b->cap ? b->cap * 2 : 4096;
    while (ncap < need) ncap *= 2;
    char* np = (char*)realloc(b->p, ncap);
    if (!np) { b->failed = true; return false; }
    b->p = np;
    b->cap = ncap;
    return true;
}
/* Append a single character c to the string buffer. */
static bool sbuf_putc(sbuf_t* b, char c) {
    if (!sbuf_reserve(b, 1)) return false;
    b->p[b->len++] = c;
    b->p[b->len] = 0;
    return true;
}
/* Append n bytes from s to the string buffer. */
static bool sbuf_puts_n(sbuf_t* b, const char* s, size_t n) {
    if (!sbuf_reserve(b, n)) return false;
    if (n) memcpy(b->p + b->len, s, n);
    b->len += n;
    b->p[b->len] = 0;
    return true;
}

/* Append a NUL-terminated string to the string buffer. */
static bool sbuf_puts(sbuf_t* b, const char* s) {
    return sbuf_puts_n(b, s, s ? strlen(s) : 0);
}

/* Advance p past spaces, tabs, CR, and the internal macro-expansion marker (0x1E). */
static const char* skip_ws(const char* p) {
    // Also skip the internal "from-macro" marker (0x1E) which may appear
    // at the start of expanded lines.
    while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\x1e') ++p;
    return p;
}



/* Parse an identifier starting at p (skipping leading whitespace).
 * Dot-prefixed identifiers are rejected (directives, not names).
 * out: *out_ident — string view of the identifier
 *      *out_col   — 1-based column of the identifier start
 * ret: false if no identifier is found */
static bool parse_ident_sv(const char* p, const char* line_start, sv_t* out_ident, unsigned* out_col) {
    const char* q = skip_ws(p);
    if (!is_ident_start(*q) || *q == '.') return false;
    const char* b = q;
    q++;
    while (is_ident_char(*q)) q++;
    out_ident->p = b;
    out_ident->len = (size_t)(q - b);
    if (out_col) *out_col = (unsigned)(b - line_start) + 1;
    return true;
}

static char** split_commas_trim(const char* p, size_t len, size_t* out_count) {
    size_t cap=8,n=0,start=0;
    char **arr=calloc(cap,sizeof(*arr)); char quote=0;
    int depth=0;
    *out_count=0;
    if (!arr) return NULL;
    for (size_t i=0;i<=len;i++) {
        char c=i==len?',':p[i];
        if (i<len) {
            if (quote) {
                if (c=='\\' && i+1<len) ++i;
                else if (c==quote) quote=0;
                continue;
            }
            if (c=='"' || c=='\'') { quote=c; continue; }
            if (c=='(' || c=='[') ++depth;
            else if (c==')' || c==']') { if (!depth) goto bad; --depth; }
        }
        if (i==len && (quote || depth)) goto bad;
        if (c==',' && !depth) {
            sv_t arg=sv_trim((sv_t){p+start,i-start});
            if (!arg.len) goto bad;
            if (n==cap) {
                cap*=2;
                char **next=realloc(arr,cap*sizeof(*next));
                if (!next) goto bad;
                arr=next;
            }
            arr[n]=xstrdup_n(arg.p,arg.len);
            if (!arr[n]) goto bad;
            ++n; start=i+1;
        }
    }
    *out_count=n;
    return arr;
bad:
    for (size_t i=0;i<n;i++) free(arr[i]);
    free(arr);
    return NULL;
}

/* Conditional/repeat expressions are evaluated after textual replacement.
 * Track only edited ranges (not every byte), so diagnostics can be mapped
 * back through each transformation to the original source token. On a
 * mapping allocation/size limit, fall back to the original expression span
 * rather than emitting misleading transformed coordinates. */
typedef struct { size_t in_at, in_len, out_at, out_len; } pp_edit_t;
typedef struct { pp_edit_t *edits; size_t count, cap; bool unavailable; } pp_map_t;
#define PP_MAX_MAP_EDITS 65536u

static void pp_map_add(pp_map_t *m, size_t in_at, size_t in_len,
                       size_t out_at, size_t out_len) {
    if (!m || m->unavailable) return;
    if (m->count==m->cap) {
        size_t cap=m->cap?m->cap*2:16;
        if (cap>PP_MAX_MAP_EDITS) { m->unavailable=true; return; }
        pp_edit_t *edits=realloc(m->edits,cap*sizeof(*edits));
        if (!edits) { m->unavailable=true; return; }
        m->edits=edits; m->cap=cap;
    }
    m->edits[m->count++]=(pp_edit_t){in_at,in_len,out_at,out_len};
}

/* An endpoint inside an expansion maps to the whole original token:
 * start to its beginning; exclusive end to its end. Between edits the
 * displacement is constant. Empty replacements map to the adjacent text. */
static size_t pp_map_endpoint(const pp_map_t *m, size_t pos, bool is_end) {
    size_t in_after=0,out_after=0;
    for (size_t i=0;i<m->count;i++) {
        const pp_edit_t *e=&m->edits[i];
        if (pos<e->out_at || (is_end && pos==e->out_at))
            return in_after+(pos-out_after);
        if (pos<e->out_at+e->out_len ||
            (is_end && e->out_len && pos==e->out_at+e->out_len))
            return e->in_at+(is_end?e->in_len:0);
        in_after=e->in_at+e->in_len;
        out_after=e->out_at+e->out_len;
    }
    return in_after+(pos-out_after);
}

static void pp_remap_diags(diags_t *diags, size_t first, unsigned base_col,
                           size_t original_len, size_t expanded_len,
                           const pp_map_t *maps, size_t map_count) {
    if (!diags) return;
    bool exact=true;
    for(size_t j=0;j<map_count;j++) if(maps[j].unavailable) exact=false;
    for(size_t i=first;i<diags->count;i++) {
        diag_t *d=&diags->items[i];
        size_t a=d->col?d->col-1:0;
        if(a>expanded_len) a=expanded_len;
        size_t len=d->len;
        if(len>expanded_len-a) len=expanded_len-a;
        size_t b=a+len;
        if(exact) {
            for(size_t j=map_count;j>0;j--) {
                /* For an EOF/missing-token position, keep the zero-width
                 * location, avoiding inversion at adjacent edit boundaries. */
                bool empty=a==b;
                a=pp_map_endpoint(&maps[j-1],a,false);
                b=empty?a:pp_map_endpoint(&maps[j-1],b,true);
            }
        } else { a=0; b=original_len; }
        if(a>original_len) a=original_len;
        if(b>original_len) b=original_len;
        d->col=base_col+(unsigned)a;
        d->len=b>a?(unsigned)(b-a):1;
    }
}

/* Replace $NAME occurrences in line[0..line_len) with their .def values.
 * $NAME is only substituted outside double-quoted strings.
 * Unrecognised $names are passed through unchanged.
 * out: *out — output buffer receiving the substituted text */
static bool substitute_defs_mapped(sbuf_t* out, const char* line, size_t line_len, const defs_t* defs, pp_map_t *map) {
    char quote=0;
    for (size_t i = 0; i < line_len; ++i) {
        char c = line[i];
        if (quote) {
            if (!sbuf_putc(out,c)) return false;
            if (c=='\\' && i+1<line_len) {
                if (!sbuf_putc(out,line[++i])) return false;
            } else if (c==quote) quote=0;
            continue;
        }
        if (c=='"' || c=='\'') {
            quote=c;
            if (!sbuf_putc(out,c)) return false;
            continue;
        }
        if (c == '$') {
            size_t j = i + 1;
            if (j < line_len && is_ident_start(line[j]) && line[j] != '.') {
                size_t k = j + 1;
                while (k < line_len && is_ident_char(line[k])) k++;
                sv_t key = { line + j, k - j };
                const char* v = defs_get(defs, key);
                if (v) {
                    pp_map_add(map,i,k-i,out->len,strlen(v));
                    if (!sbuf_puts(out, v)) return false;
                    i = k - 1;
                    continue;
                }
            }
        }
        if (!sbuf_putc(out, c)) return false;
    }
    return true;
}

static bool substitute_defs_into(sbuf_t* out, const char* line, size_t line_len, const defs_t* defs) {
    return substitute_defs_mapped(out,line,line_len,defs,NULL);
}

/* Substitute macro argument placeholders in a single macro body line.
 * Positional placeholders: \1..\9  Named placeholders: \argname
 * out: *out — output buffer */
static bool substitute_macro_line(sbuf_t* out, const char* line, size_t line_len,
                                 char** arg_names, size_t arg_count,
                                 char** arg_vals, size_t val_count) {
    /* Replace \1..\9, \name, and bare token arg names with corresponding arg values.
     * Bare names (e.g. "address" when "address" is a declared arg) are substituted
     * when they appear as complete identifier tokens outside string literals/comments. */
    bool in_str = false;
    char str_ch = 0;
    for (size_t i = 0; i < line_len; ++i) {
        char c = line[i];

        /* Track string literals so we don't substitute inside them */
        if (!in_str && (c == '"' || c == '\'')){
            in_str = true; str_ch = c;
            if (!sbuf_putc(out, c)) return false;
            continue;
        }
        if (in_str) {
            if (!sbuf_putc(out, c)) return false;
            if (c=='\\' && i+1<line_len) {
                if (!sbuf_putc(out,line[++i])) return false;
            } else if (c == str_ch) in_str = false;
            continue;
        }
        /* Stop at comment */
        if (c == ';') {
            if (!sbuf_puts_n(out, line + i, line_len - i)) return false;
            return true;
        }

        if (c == '\\') {
            if (i + 1 < line_len) {
                char n = line[i+1];
                /* positional \1..\9 */
                if (n >= '1' && n <= '9') {
                    size_t idx = (size_t)(n - '1');
                    if (idx >= val_count || !arg_vals[idx]) return false;
                    if (!sbuf_puts(out, arg_vals[idx])) return false;
                    i += 1;
                    continue;
                }
                /* named \argname */
                if (is_ident_start(n)) {
                    size_t j = i + 1;
                    size_t k = j + 1;
                    while (k < line_len && is_ident_char(line[k])) k++;
                    sv_t nm = { line + j, k - j };
                    bool found = false;
                    for (size_t a = 0; a < arg_count; ++a) {
                        if (arg_names[a] && sv_ieq(nm, arg_names[a])) {
                            if (a < val_count && arg_vals[a]) {
                                if (!sbuf_puts(out, arg_vals[a])) return false;
                            }
                            found = true;
                            break;
                        }
                    }
                    if (!found) {
                        /* Unknown \name — emit literally */
                        if (!sbuf_puts_n(out, line + i, k - i)) return false;
                    }
                    i = k - 1;
                    continue;
                }
            }
            if (!sbuf_putc(out, c)) return false;
            continue;
        }

        /* Bare identifier token: check if it matches an arg name */
        if (is_ident_start((unsigned char)c)) {
            size_t j = i + 1;
            while (j < line_len && is_ident_char(line[j])) j++;
            sv_t nm = { line + i, j - i };
            bool found = false;
            for (size_t a = 0; a < arg_count; ++a) {
                if (arg_names[a] && sv_ieq(nm, arg_names[a])) {
                    if (a < val_count && arg_vals[a]) {
                        if (!sbuf_puts(out, arg_vals[a])) return false;
                    }
                    found = true;
                    break;
                }
            }
            if (!found) {
                if (!sbuf_puts_n(out, line + i, j - i)) return false;
            }
            i = j - 1;
            continue;
        }

        if (!sbuf_putc(out, c)) return false;
    }
    return true;
}

// Scan a line for an optional leading label definition followed by a macro invocation.
// Returns true if a macro token is found; outputs macro name token and the prefix (label+ws) length.
static bool scan_macro_invocation(const char* line, size_t line_len,
                                  sv_t* out_macro, size_t* out_prefix_len) {
    const char* p = line;
    const char* end = line + line_len;
    p = skip_ws(p);
    if (p >= end) return false;

    // token0
    const char* t0 = p;
    const char* t1 = t0;
    while (t1 < end && is_ident_char(*t1)) ++t1;
    if (t1 == t0) return false;

    // Is token0 a label definition?
    bool tok0_is_label_def = false;
    const char* after_tok0 = t1;
    if (after_tok0 < end && *after_tok0 == ':') {
        tok0_is_label_def = true;
        after_tok0++; // consume ':'
    } else if (*t0 == '.') {
        // Dot labels are label definitions at start of line, but many directives also start with '.'.
        // Treat token0 as a dot-label definition only when it's followed by another identifier token
        // (e.g. ".loop MACRO ..."). If the next token isn't an identifier (e.g. ".org $1000"),
        // don't treat it as a label definition here.
        const char* nxt = skip_ws(after_tok0);
        if (nxt < end && is_ident_start(*nxt)) tok0_is_label_def = true;
    }

    const char* macro_start = t0;
    if (tok0_is_label_def) {
        macro_start = skip_ws(after_tok0);
        if (macro_start >= end) return false;
        const char* m1 = macro_start;
        while (m1 < end && is_ident_char(*m1)) ++m1;
        if (m1 == macro_start) return false;
        out_macro->p = macro_start;
        out_macro->len = (size_t)(m1 - macro_start);
        *out_prefix_len = (size_t)(macro_start - line);
        return true;
    }

    // no label definition; macro is token0
    out_macro->p = t0;
    out_macro->len = (size_t)(t1 - t0);
    *out_prefix_len = 0;
    return true;
}

/* Free an array of n heap strings and the array itself. */
static void free_split(char** arr, size_t n) {
    if (!arr) return;
    for (size_t i = 0; i < n; ++i) free(arr[i]);
    free(arr);
}


/* Convenience wrapper: calls preproc_run_ex with expand_includes=true. */
char* preproc_run(const char* file, const char* in_text, diags_t* diags, defs_t* out_defs,
                 char* io_hex_prefix, bool hex_prefix_cli, char bin_prefix,
                 const char** include_paths, size_t include_path_count) {
    return preproc_run_ex(file, in_text, diags, out_defs, io_hex_prefix, hex_prefix_cli, bin_prefix,
                          true, include_paths, include_path_count);
}

/* Expand macros on a single preprocessed line.
 * If the line invokes a known macro, the body is expanded with argument
 * substitution and the result is written to out (with line markers).
 * Non-macro lines are passed through unchanged.
 * ret: false on OOM */

/* ---------------------------------------------------------------------------
 * colon_split_next: find the next statement separator ':' in a line.
 *
 * Rules:
 *   - ':' at position 0 or immediately after an identifier (label def) is NOT
 *     a separator — e.g. "label:" or ".label:" are labels.
 *   - ':' inside a string literal (single or double quoted) is NOT a separator.
 *   - ':' after a comment character (';') is NOT a separator.
 *   - All other ':' are statement separators.
 *
 * Returns pointer to the ':' separator, or NULL if none found.
 * out_label_end: if the line starts with a label "foo:", points past the ':'
 * so the caller can handle "label: LDA #1 : STA $10" correctly.
 * --------------------------------------------------------------------------- */


// Conditional assembly
typedef struct {
    bool parent_active;
    bool active;
    bool saw_else;
    bool taken; // any prior branch in this if-chain has been taken
} pp_if_t;

/* Bounded whitespace skip used in expression scanning (no macro-marker). */
static const char* skip_ws_n(const char* p, const char* end) {
    while (p < end && (*p == ' ' || *p == '\t')) p++;
    return p;
}

// Replace occurrences of defined(NAME) in a #if expression with 1/0.
// Runs after $name substitution.
/* Replace defined(NAME) expressions in a .if expression with 1 or 0
 * depending on whether NAME has been .def'd.
 * Runs after $name substitution so that defined($name) also works.
 * in:  s    — expression text
 *      defs — current define table
 * out: *out — rewritten expression */
static bool pp_replace_defined_calls(sbuf_t* out, sv_t s, const defs_t* defs, pp_map_t *map) {
    const char* p = s.p;
    const char* end = s.p + s.len;
    while (p < end) {
        // Look for identifier "defined" with token boundaries.
        if ((end - p) >= 7 && sv_ieq((sv_t){p, 7}, "defined")) {
            unsigned char prev = (p == s.p) ? 0 : (unsigned char)p[-1];
            unsigned char next = (p + 7 < end) ? (unsigned char)p[7] : 0;
            if (!is_ident_ch(prev) && !is_ident_ch(next)) {
                const char* q = p + 7;
                q = skip_ws_n(q, end);
                if (q < end && *q == '(') {
                    q++;
                    q = skip_ws_n(q, end);
                    const char* n0 = q;
                    if (q < end && is_ident_start((unsigned char)*q) && *q != '.') {
                        q++;
                        while (q < end && is_ident_char((unsigned char)*q)) q++;
                        sv_t name = { n0, (size_t)(q - n0) };
                        q = skip_ws_n(q, end);
                        if (q < end && *q == ')') {
                            bool def = defs_get(defs, name) != NULL;
                            pp_map_add(map,(size_t)(p-s.p),(size_t)(q+1-p),out->len,1);
                            if (!sbuf_putc(out, def ? '1' : '0')) return false;
                            p = q + 1;
                            continue;
                        }
                    }
                }
            }
        }

        if (!sbuf_putc(out, *p++)) return false;
    }
    return true;
}

// In #if/#elif expressions we allow bare identifiers to refer to #def names.
// This is *only* for conditional expressions; normal $name substitution rules
// remain unchanged.
/* Replace bare identifier references in a .if expression with their .def
 * values so that  .if VERSION == 3  works without a $ prefix.
 * Identifiers that are not in the define table are left unchanged.
 * out: *out — rewritten expression */
static bool pp_replace_bare_defs_in_expr(sbuf_t* out, sv_t s, const defs_t* defs, pp_map_t *map) {
    if (!out) return false;
    const char* p = s.p;
    const char* end = s.p + s.len;
    while (p < end) {
        // Preserve string literals verbatim.
        if (*p == '"' || *p == '\'') {
            char quote=*p;
            const char* q = p + 1;
            while (q < end) {
                if (*q == quote) { q++; break; }
                if (*q == '\\' && (q + 1) < end) { q += 2; continue; }
                q++;
            }
            if (!sbuf_puts_n(out, p, (size_t)(q - p))) return false;
            p = q;
            continue;
        }

        // Don't touch $name (handled in substitute_defs_into).
        if (*p == '$') {
            const char* q = p + 1;
            if (q < end && is_ident_start((unsigned char)*q) && *q != '.') {
                q++;
                while (q < end && is_ident_char((unsigned char)*q)) q++;
                if (!sbuf_puts_n(out, p, (size_t)(q - p))) return false;
                p = q;
                continue;
            }
        }

        /* Do not substitute part of a numeric literal (including CPU names
         * such as 65c02). '$' hex literals use the branch above. */
        const char *prev=p;
        while (prev>s.p && pp_is_ws(prev[-1])) --prev;
        bool prefix_hex=*p=='&' && p+1<end && isxdigit((unsigned char)p[1]) &&
                         (prev==s.p || strchr("([,+-*/%&|^~!<>=:",prev[-1]));
        if (isdigit((unsigned char)*p) || prefix_hex) {
            const char *q=p+1;
            while (q<end && (isalnum((unsigned char)*q)||*q=='_')) ++q;
            if (!sbuf_puts_n(out,p,(size_t)(q-p))) return false;
            p=q; continue;
        }
        // Replace bare identifiers with #def values if present.
        if (is_ident_start((unsigned char)*p) && *p != '.') {
            const char* q = p + 1;
            while (q < end && is_ident_char((unsigned char)*q)) q++;
            sv_t name = { p, (size_t)(q - p) };
            const char* v = defs_get(defs, name);
            if (v) {
                pp_map_add(map,(size_t)(p-s.p),(size_t)(q-p),out->len,strlen(v)+2);
                if (!sbuf_putc(out,'(') || !sbuf_puts(out,v) || !sbuf_putc(out,')')) return false;
            } else {
                if (!sbuf_puts_n(out, p, (size_t)(q - p))) return false;
            }
            p = q;
            continue;
        }

        if (!sbuf_putc(out, *p)) return false;
        p++;
    }
    return true;
}

/* Parse a '#'-prefixed directive keyword from the start of a line.
 * Skips leading whitespace.  Returns the keyword without the '#'.
 * out: *out_kw   — keyword token (e.g. "ifdef")
 *      *out_rest — pointer to remainder of line after keyword
 *      *out_col  — 1-based column of the '#'
 * ret: false if the line does not start with a '#' directive */
static bool pp_parse_hash_kw(const char* line, size_t len, sv_t* out_kw, const char** out_rest, unsigned* out_col) {
    size_t i = 0;
    // Allow an internal macro-expansion marker (0x1E) before directives.
    while (i < len && (line[i] == ' ' || line[i] == '\t' || line[i] == '\x1e')) i++;
    if (i >= len || line[i] != '#') return false;
    size_t hash_col = i + 1;
    i++;
    size_t k0 = i;
    while (i < len && is_ident_ch((unsigned char)line[i])) i++;
    if (i == k0) return false;
    if (out_kw) *out_kw = (sv_t){ line + k0, i - k0 };
    // rest begins after whitespace
    while (i < len && (line[i] == ' ' || line[i] == '\t')) i++;
    if (out_rest) *out_rest = line + i;
    if (out_col) *out_col = (unsigned)hash_col;
    return true;
}

// Parse directives in the form ".if ...", ".ifdef ..." etc.
// Returns keyword without the leading '.' (so ".if" => "if").
static bool pp_parse_dot_kw(const char* line, size_t len, sv_t* out_kw, const char** out_rest, unsigned* out_col) {
    size_t i = 0;
    // Allow an internal macro-expansion marker (0x1E) before directives.
    while (i < len && (line[i] == ' ' || line[i] == '	' || line[i] == '\x1e')) i++;
    if (i >= len || line[i] != '.') return false;
    size_t dot_col = i + 1;
    i++;
    size_t k0 = i;
    while (i < len && is_ident_ch((unsigned char)line[i])) i++;
    if (i == k0) return false;
    if (out_kw) *out_kw = (sv_t){ line + k0, i - k0 };
    while (i < len && (line[i] == ' ' || line[i] == '\t')) i++;
    if (out_rest) *out_rest = line + i;
    if (out_col) *out_col = (unsigned)dot_col;
    return true;
}

/* Append line_len spaces (and optionally a newline) to out.
 * Used to blank directive lines while preserving line numbers. */
static void pp_blank_line(sbuf_t* out, size_t line_len, bool has_nl) {
    for (size_t i = 0; i < line_len; ++i) sbuf_putc(out, ' ');
    if (has_nl) sbuf_putc(out, '\n');
}

/* Warn if a .if/.elif expression uses bare '=' instead of '==' */
static void pp_warn_bare_assign(const char* file, unsigned line_no, unsigned base_col,
                                const char* expr_s, size_t expr_len,
                                diags_t* diags) {
    char quote = 0;
    for (size_t i = 0; i < expr_len; i++) {
        char c = expr_s[i];
        if (quote) {
            if (c == '\\' && i+1<expr_len) i++;
            else if (c == quote) quote=0;
            continue;
        }
        if (c == '"' || c == '\'') { quote=c; continue; }
        if (c == '=') {
            /* Check it is not part of ==, !=, <=, >= */
            char prev = (i > 0) ? expr_s[i - 1] : 0;
            char next = (i + 1 < expr_len) ? expr_s[i + 1] : 0;
            if (next == '=') { i++; continue; } /* == — skip both */
            if (prev == '!' || prev == '<' || prev == '>' || prev == '=')
                continue; /* !=, <=, >=, == trailing */
            /* bare single = found */
            diag_addf(diags, DIAG_WARNING, file, line_no,
                      base_col + (unsigned)i, 1,
                      "use '==' for comparison in .if expression; '=' treated as '=='");
            return; /* one warning is enough */
        }
    }
}

/* Evaluate an expression after preprocessor substitutions, remapping
 * diagnostics through the replacements before releasing their buffers. */
static bool pp_eval_mapped_expr(const char *file, unsigned line_no,
                                unsigned base_col, const char *expr_s,
                                size_t expr_len, const defs_t *defs,
                                bool expand_defined, bool *unresolved,
                                expr_val_t *v, diags_t *diags) {
    sbuf_t tmp={0}, tmp2={0}, tmp3={0};
    pp_map_t maps[3]={{0}};
    bool ok=substitute_defs_mapped(&tmp,expr_s,expr_len,defs,&maps[0]);
    sv_t sub={tmp.p?tmp.p:"",tmp.len};
    if (ok && expand_defined) {
        ok=pp_replace_defined_calls(&tmp2,sub,defs,&maps[1]);
        sub=(sv_t){tmp2.p?tmp2.p:"",tmp2.len};
    }
    if (ok) ok=pp_replace_bare_defs_in_expr(&tmp3,sub,defs,&maps[2]);
    if (ok) {
        symtab_t st; symtab_init(&st);
        size_t first=diags?diags->count:0;
        ok=expr_eval(file,line_no,1,(sv_t){tmp3.p?tmp3.p:"",tmp3.len},
                     &st,NULL,0,0,false,unresolved,v,diags,NULL,NULL);
        pp_remap_diags(diags,first,base_col,expr_len,tmp3.len,maps,3);
        symtab_free(&st);
    } else {
        diag_addf(diags,DIAG_ERROR,file,line_no,base_col,1,
                  "preprocessor expression expansion limit or allocation failure");
    }
    free(tmp.p); free(tmp2.p); free(tmp3.p);
    for(size_t i=0;i<3;i++) free(maps[i].edits);
    return ok;
}

/* Evaluate a .if/.elif expression to a boolean. */
static bool pp_eval_if_expr(const char* file, unsigned line_no,
                            unsigned base_col, const char* expr_s, size_t expr_len,
                            const defs_t* defs, bool* out_true, diags_t* diags) {
    if (!out_true) return false;
    bool unresolved=false;
    expr_val_t v={0};
    bool ok=pp_eval_mapped_expr(file,line_no,base_col,expr_s,expr_len,defs,
                                true,&unresolved,&v,diags);
    if (!ok) { expr_val_free(&v); return false; }
    if (unresolved || v.kind!=EXPR_VAL_NUM) {
        diag_addf(diags,DIAG_ERROR,file,line_no,base_col,
                  (unsigned)expr_len,
                  unresolved?"#if expression contains undefined identifiers (use #def or defined(NAME))":
                             "#if expression must be numeric");
        expr_val_free(&v);
        return false;
    }
    *out_true=v.num!=0;
    expr_val_free(&v);
    return true;
}

/* Source-order preprocessing. Includes, macro calls and repeat bodies share
 * definitions but each must have balanced conditional/block structure. */
typedef struct {
    sbuf_t out;
    once_registry_t once;
    macros_t macros;
    defs_t *defs;
    diags_t *diags;
    const char **paths;
    size_t path_count, work_bytes;
    const char *stack[PP_MAX_INCLUDE_DEPTH];
    size_t stack_len;
    char *root_dir, *includeroot;
    bool expand_includes, cpu_seen, saw_nontrivial_before_cpu, cpu_effective_set;
    unsigned cpu_effective_line;
} pp_ctx_t;

static bool pp_process(pp_ctx_t *ctx, const char *file, const char *text,
                       unsigned first_line, unsigned depth, bool macro_lines);

static bool pp_include(pp_ctx_t *ctx, const char *file, unsigned line_no,
                       const char *ls, size_t len, unsigned depth) {
    diags_t *diags=ctx->diags;
    char **includeroot_dir=&ctx->includeroot;
    const char **include_paths=ctx->paths, **include_stack=ctx->stack;
    size_t include_path_count=ctx->path_count, include_stack_len=ctx->stack_len;
        // parse include path
        size_t po = 0, pl = 0;
        unsigned col = 1;
        if (!parse_include_path(ls, len, &po, &pl, &col)) {
            diag_addf(diags, DIAG_ERROR, file, line_no, col, 1, "include requires a quoted path");
            return false;
        }

        char* rel = xstrdup_n(ls + po, pl);
        if (!rel) {
            diag_addf(diags, DIAG_ERROR, file, line_no, col, 1, "out of memory");
            return false;
        }

        // 1) resolve relative to includeroot if specified and the include has no explicit path
        //    (eg. "foo.asm"), otherwise resolve relative to the including file.
        char* inc_path = NULL;
        bool tried_root = false;
        if (includeroot_dir && *includeroot_dir && !has_dir_sep(rel) && !path_is_abs(rel)) {
            inc_path = path_join_dir_rel(*includeroot_dir, rel);
            tried_root = (inc_path != NULL);
        }
        if (!inc_path) {
            inc_path = path_join_dir_file(file, rel);
        }
        if (!inc_path) {
            diag_addf(diags, DIAG_ERROR, file, line_no, col, 1, "out of memory");
            free(rel);
            return false;
        }
        // Normalize the resolved include path for stable comparisons (e.g. collapse "/./").
        {
            char* simp = path_simplify_dup(inc_path);
            if (simp) {
                free(inc_path);
                inc_path = simp;
            }
        }

        /* pragma-once: if the file has already been included and is marked
         * .pragma once, silently skip it (emit a blank line to preserve the
         * line count of the including file). */
        if (once_has(&ctx->once,inc_path)) {
            
            free(rel);
            free(inc_path);
            return true;
        }

        source_t inc;
        bool loaded = source_load(inc_path, &inc);

        // If we tried includeroot first and it didn't exist, fall back to including-file relative.
        if (!loaded && tried_root) {
            char* alt2 = path_join_dir_file(file, rel);
            if (alt2) {
                if (source_load(alt2, &inc)) {
                    loaded = true;
                    free(inc_path);
                    // Normalize fallback include path too.
                    {
                        char* simp2 = path_simplify_dup(alt2);
                        if (simp2) {
                            free(alt2);
                            alt2 = simp2;
                        }
                    }
                    inc_path = alt2;
                } else {
                    free(alt2);
                }
            }
        }

        // 2) if not found, try -I include paths
        if (!loaded && include_paths && include_path_count) {
            for (size_t pi = 0; pi < include_path_count && !loaded; ++pi) {
                char* alt = path_join_dir_rel(include_paths[pi], rel);
                if (!alt) continue;
                // Normalize search-path candidate too (keeps stack comparisons consistent).
                {
                    char* simp3 = path_simplify_dup(alt);
                    if (simp3) {
                        free(alt);
                        alt = simp3;
                    }
                }
                if (source_load(alt, &inc)) {
                    loaded = true;
                    free(inc_path);
                    inc_path = alt;
                    break;
                }
                free(alt);
            }
        }

        if (!loaded) {
            // Highlight the full include directive (not just the quoted filename).
            // Mark the whole directive line as the error span.
            diag_addf(diags, DIAG_ERROR, file, line_no, 1, (unsigned)len,
                      "cannot read include file '%s'", rel);
            free(rel);
            free(inc_path);
            return false;
        }

        /* Validate the actual resolved file, including -I and root fallbacks. */
        if (once_has(&ctx->once,inc_path)) {
            source_free(&inc); free(rel); free(inc_path);
            
            return true;
        }
        for (size_t si=0; si<include_stack_len; ++si) {
            if (asm_paths_same_file(include_stack[si],inc_path)) {
                diag_addf(diags,DIAG_ERROR,file,line_no,1,(unsigned)len,
                          "recursive include detected: '%s'",rel);
                source_free(&inc); free(rel); free(inc_path);
                return false;
            }
        }


    if (ctx->stack_len >= PP_MAX_INCLUDE_DEPTH ||
        strpbrk(inc_path, "\r\n\x1d\x1e\x1f")) {
        diag_addf(diags,DIAG_ERROR,file,line_no,1,1,"include nesting too deep or invalid path");
        source_free(&inc); free(rel); free(inc_path); return false;
    }
    source_strip_comments_preserve_layout(&inc);
    pp_emit_file_mark(&ctx->out,inc_path);
    ctx->stack[ctx->stack_len++]=inc_path;
    bool ok=pp_process(ctx,inc_path,inc.text,1,depth+1,false);
    --ctx->stack_len;
    pp_emit_file_mark(&ctx->out,file);
    pp_emit_line_mark(&ctx->out,line_no+1);
    source_free(&inc); free(rel); free(inc_path);
    return ok;
}

/* Identify block delimiters without interpreting body contents. */
static int pp_block(const char *p, size_t len, const char **rest) {
    const char *q=skip_ws(p), *e=q;
    while (e<p+len && is_ident_char(*e)) ++e;
    sv_t tok={q,(size_t)(e-q)};
    if (e<p+len && *e==':') ++e;
    if (rest) *rest=skip_ws(e);
    if (sv_ieq(tok,".macro")||sv_ieq(tok,"macro")) return 1;
    if (sv_ieq(tok,".repeat")||sv_ieq(tok,"repeat")) return 2;
    if (sv_ieq(tok,".endm")||sv_ieq(tok,"endm")||sv_ieq(tok,".endmacro")||sv_ieq(tok,"endmacro")) return -1;
    if (sv_ieq(tok,".endrepeat")||sv_ieq(tok,"endrepeat")) return -2;
    return 0;
}

static bool pp_macro_call(pp_ctx_t *ctx, const char *file, unsigned line,
                          const char *source, size_t line_len, sv_t macro_tok,
                          size_t prefix_n, const macro_entry_t *me, unsigned depth) {
    const char *line_text=source;
    diags_t *diags=ctx->diags;
    // Parse actual args after macro name.
    const char* rest = macro_tok.p + macro_tok.len;
    // allow whitespace between name and args
    rest = skip_ws(rest);
    size_t val_count = 0;
    char** vals = NULL;
    if (rest < line_text + line_len) {
        vals = split_commas_trim(rest, (size_t)((line_text + line_len) - rest), &val_count);
        if (!vals) {
            diag_addf(diags,DIAG_ERROR,file,line,1,1,"invalid macro argument list");
            return false;
        }
    }

    size_t expected=me->arg_count;
    if (!expected) {
        char quote=0;
        for (const char *p=me->body; *p; p++) {
            if (quote) {
                if (*p=='\\' && p[1]) ++p;
                else if (*p==quote) quote=0;
            } else if (*p=='"' || *p=='\'') quote=*p;
            else if (*p==';') { while (p[1] && p[1]!='\n') ++p; }
            else if (*p=='\\' && p[1]>='1' && p[1]<='9') {
                size_t index=(size_t)(p[1]-'0');
                if (index>expected) expected=index;
                ++p;
            }
        }
    }
    if (val_count != expected) {
        unsigned col = (unsigned)(macro_tok.p - line_text) + 1;
        diag_addf(diags, DIAG_ERROR, file, line, col, (unsigned)macro_tok.len,
                  "macro '%.*s' expects %zu argument(s) but got %zu",
                  (int)macro_tok.len, macro_tok.p, expected, val_count);
        free_split(vals,val_count);
        return false;
    }


    sbuf_t body={0};
    if (prefix_n) {
        sv_t label=sv_trim((sv_t){source,prefix_n});
        if (label.len) {
            sbuf_puts_n(&body,label.p,label.len);
            if (label.p[label.len-1]!=':') sbuf_putc(&body,':');
            sbuf_putc(&body,'\n');
        }
    }
    for (const char *bp=me->body; *bp;) {
        const char *be=strchr(bp,'\n');
        size_t n=be?(size_t)(be-bp):strlen(bp);
        if (!substitute_macro_line(&body,bp,n,me->arg_names,me->arg_count,vals,val_count))
            body.failed=true;
        sbuf_putc(&body,'\n');
        bp+=n+(be!=NULL);
    }
    free_split(vals,val_count);
    bool ok=!body.failed && pp_process(ctx,file,body.p?body.p:"",line,depth+1,true);
    if (body.failed) {
        diag_addf(diags,DIAG_ERROR,file,line,1,1,"invalid macro placeholder or expansion limit");
        ctx->out.failed=true;
    }
    free(body.p);
    return ok;
}

#define out (ctx->out)
#define macros (ctx->macros)
static bool pp_process(pp_ctx_t *ctx, const char *file, const char *text,
                       unsigned first_line, unsigned depth, bool macro_lines) {
    diags_t *diags=ctx->diags;
    defs_t *out_defs=ctx->defs;
    pp_if_t ifstk[64];
    size_t ifsp=0;
    bool active=true;
    unsigned line=first_line;
    const char *p=text;
    if (depth>32) {
        diag_addf(diags,DIAG_ERROR,file,line,1,1,"preprocessor nesting too deep (possible recursion)");
        return false;
    }
    while (*p) {
        if (out.failed || ++out.expansions>PP_MAX_EXPANSIONS) goto expansion_failed;
        const char *line_start=p, *line_end=strchr(p,'\n');
        size_t line_len=line_end?(size_t)(line_end-p):strlen(p);
        if (line_len+1 > (size_t)PP_MAX_BYTES*4-ctx->work_bytes) goto expansion_failed;
        ctx->work_bytes+=line_len+1;
        const char *q=skip_ws(p);
        unsigned source_line=macro_lines?first_line:line;
        pp_emit_line_mark(&out,source_line);
        if (macro_lines) line=first_line;
        sv_t hkw={0};
        const char *hrest=NULL;
        unsigned hcol=1;
        bool is_dot=false;
        if (!pp_parse_hash_kw(p,line_len,&hkw,&hrest,&hcol))
            is_dot=pp_parse_dot_kw(p,line_len,&hkw,&hrest,&hcol);
        if (!ctx->cpu_seen && active && q<p+line_len && *q!=';' && *q!='.' && *q!='#')
            ctx->saw_nontrivial_before_cpu=true;

        /* Capture compound blocks before looking at their internal conditions. */
        const char *block_rest=NULL;
        int kind=pp_block(p,line_len,&block_rest);
        if (kind>0) {
            const char *body_start=line_end?line_end+1:p+line_len;
            const char *b=body_start, *body_end=NULL, *after=NULL;
            int nesting[32]; size_t n=1, skipped=1;
            nesting[0]=kind;
            while (*b) {
                const char *e=strchr(b,'\n');
                size_t bl=e?(size_t)(e-b):strlen(b);
                if (++out.expansions>PP_MAX_EXPANSIONS || bl+1>(size_t)PP_MAX_BYTES*4-ctx->work_bytes) goto expansion_failed;
                ctx->work_bytes+=bl+1;
                int k=pp_block(b,bl,NULL);
                if (k>0) {
                    if (n>=32) {
                        diag_addf(diags,DIAG_ERROR,file,line,1,1,"macro/repeat nesting too deep");
                        return false;
                    }
                    nesting[n++]=k;
                } else if (k<0) {
                    if (nesting[n-1]!=-k) {
                        diag_addf(diags,DIAG_ERROR,file,macro_lines?line:line+(unsigned)skipped,1,1,"mismatched macro/repeat end");
                        return false;
                    }
                    if (!--n) {
                        body_end=b; after=b+bl+(e!=NULL); ++skipped; break;
                    }
                }
                b+=bl+(e!=NULL); ++skipped;
            }
            if (!body_end) {
                diag_addf(diags,DIAG_ERROR,file,line,1,1,kind==1?"unterminated macro (missing endm/.endmacro)":"unterminated .repeat (missing .endrepeat)");
                return false;
            }
            if (active && kind==1) {
                sv_t name={0}; unsigned col=1;
                if (!parse_ident_sv(block_rest,p,&name,&col)) {
                    diag_addf(diags,DIAG_ERROR,file,line,1,1,"missing macro name"); return false;
                }
                const char *rest=skip_ws(name.p+name.len);
                size_t argc=0; char **args=NULL;
                if (rest<p+line_len) {
                    args=split_commas_trim(rest,(size_t)(p+line_len-rest),&argc);
                    if (!args) { diag_addf(diags,DIAG_ERROR,file,line,col,1,"invalid macro parameter list"); return false; }
                }
                bool valid=!macros_get(&macros,name);
                for (size_t i=0;i<argc;i++) {
                    if (!is_ident_start(args[i][0])||args[i][0]=='.') valid=false;
                    for (const char *a=args[i]+1;*a;a++) if (!is_ident_char(*a)) valid=false;
                    for (size_t j=0;j<i;j++) if (sv_ieq(sv_from_cstr(args[i]),args[j])) valid=false;
                }
                if (!valid) {
                    diag_addf(diags,DIAG_ERROR,file,line,col,1,"macro redefined or invalid or duplicate macro parameter");
                    free_split(args,argc); return false;
                }
                char *name_c=xstrdup_n(name.p,name.len), *body=xstrdup_n(body_start,(size_t)(body_end-body_start));
                if (!name_c||!body) { free(name_c); free(body); free_split(args,argc); goto expansion_failed; }
                bool stored=macros_put(&macros,name_c,args,argc,body,line,col);
                free(name_c); free(body);
                if (!stored) { free_split(args,argc); goto expansion_failed; }
            } else if (active && kind==2) {
                expr_val_t v={0}; bool unr=false;
                unsigned expr_col=(unsigned)(block_rest-p)+1;
                size_t expr_len=(size_t)(p+line_len-block_rest);
                bool ok=pp_eval_mapped_expr(file,line,expr_col,block_rest,expr_len,
                                            out_defs,false,&unr,&v,diags);
                long long count=v.num;
                ok=ok && v.kind==EXPR_VAL_NUM && count>=0 && count<=65536;
                expr_val_free(&v);
                if (!ok) { diag_addf(diags,DIAG_ERROR,file,line,expr_col,(unsigned)expr_len,".repeat count must be a non-negative integer (0..65536)"); return false; }
                char *body=xstrdup_n(body_start,(size_t)(body_end-body_start));
                if (!body) goto expansion_failed;
                for (long long i=0;i<count && *body;i++) {
                    if (!pp_process(ctx,file,body,macro_lines?line:line+1,depth+1,macro_lines)) {
                        free(body); return false;
                    }
                }
                free(body);
            }
            p=after; line+=(unsigned)skipped;
            continue;
        }
        if (kind<0 && active) {
            diag_addf(diags,DIAG_ERROR,file,line,1,1,"unexpected macro/repeat end"); return false;
        }
        if (hkw.len) {
            // Normalize keyword comparisons case-insensitively via sv_ieq.
            if (sv_ieq(hkw, "cpu")) {
                // .cpu <name>
                // Sets a predefined symbol "cpu" for conditional assembly:
                //   .if cpu == 6502
                //   .if cpu == 6503   ; (65C02)
                if (active) ctx->cpu_seen = true;
                if (active && ctx->saw_nontrivial_before_cpu) {
	                    /* hkw is "cpu" (len=3) but we want to underline ".cpu" (len=4). */
	                    diag_addf(diags, DIAG_ERROR, file, line, hcol, (unsigned)hkw.len + 1,
                              ".cpu must appear before first instruction");
                }

                if (active) {

                    const char* r = hrest;
                    while (*r == ' ' || *r == '\t') r++;
                    const char* n0 = r;
                    while (*r && *r != ';' && *r != '\r' && *r != '\n' && *r != ' ' && *r != '\t') r++;
                    sv_t name = { n0, (size_t)(r - n0) };
                    while (r<line_start+line_len && is_ws(*r)) ++r;
                    if (r<line_start+line_len && *r!=';')
                        diag_addf(diags,DIAG_ERROR,file,line,hcol,1,"unexpected text after .cpu");
                    if (!name.len) {
	                        diag_addf(diags, DIAG_ERROR, file, line, hcol, (unsigned)hkw.len + 1,
                                  ".cpu requires an argument (e.g. 6502 or 65c02)");
                    } else if (sv_ieq(name, "6502")) {
                        if (ctx->cpu_effective_set) {
                            diag_addf(diags, DIAG_ERROR, file, line, hcol, (unsigned)hkw.len + 1,
                                      "Multiple .cpu directives (already set at line %u)", ctx->cpu_effective_line);
                        } else {
                            if (!defs_set(out_defs, "cpu", "6502")) goto expansion_failed;
                            ctx->cpu_effective_set = true;
                            ctx->cpu_effective_line = line;
                        }
                    } else if (sv_ieq(name, "65c02")) {
                        // Keep the define as "65c02" so tooltips and other UI show the expected value.
                        // Expression evaluation still works because parse_int_literal() recognizes 65c02.
                        if (ctx->cpu_effective_set) {
                            diag_addf(diags, DIAG_ERROR, file, line, hcol, (unsigned)hkw.len + 1,
                                      "Multiple .cpu directives (already set at line %u)", ctx->cpu_effective_line);
                        } else {
                            if (!defs_set(out_defs, "cpu", "65c02")) goto expansion_failed;
                            ctx->cpu_effective_set = true;
                            ctx->cpu_effective_line = line;
                        }
                    } else if (sv_ieq(name, "6502u") || sv_ieq(name, "6502U")) {
                        // 6502 with undocumented/illegal opcodes enabled
                        if (ctx->cpu_effective_set) {
                            diag_addf(diags, DIAG_ERROR, file, line, hcol, (unsigned)hkw.len + 1,
                                      "Multiple .cpu directives (already set at line %u)", ctx->cpu_effective_line);
                        } else {
                            if (!defs_set(out_defs, "cpu", "6502u")) goto expansion_failed;
                            ctx->cpu_effective_set = true;
                            ctx->cpu_effective_line = line;
                        }
                    } else if (sv_ieq(name, "65816") || sv_ieq(name, "65c816") ||
                               sv_ieq(name, "65816s") || sv_ieq(name, "w65c816")) {
                        // 65816 / 65C816
                        if (ctx->cpu_effective_set) {
                            diag_addf(diags, DIAG_ERROR, file, line, hcol, (unsigned)hkw.len + 1,
                                      "Multiple .cpu directives (already set at line %u)", ctx->cpu_effective_line);
                        } else {
                            if (!defs_set(out_defs, "cpu", "65816")) goto expansion_failed;
                            ctx->cpu_effective_set = true;
                            ctx->cpu_effective_line = line;
                        }
                    } else {
                        diag_addf(diags, DIAG_ERROR, file, line, hcol, (unsigned)hkw.len + 1,
                                  "Invalid CPU type: %.*s\nAllowed values: 6502, 6502u, 65c02, 65816",
                                  (int)name.len, name.p);
                    }
                }

                pp_blank_line(&out, line_len, true);
                p = line_end ? line_end + 1 : p + line_len;
                line++;
                continue;
            }

            if (sv_ieq(hkw, "ifdef") || sv_ieq(hkw, "ifndef") || sv_ieq(hkw, "if")) {
                bool parent_active = active;
                bool take = false;
                if (parent_active) {
                    if (sv_ieq(hkw, "ifdef") || sv_ieq(hkw, "ifndef")) {
                        const char* r = hrest;
                        const char* n0 = r;
                        if (!is_ident_start((unsigned char)*r) || *r == '.') {
                            diag_addf(diags, DIAG_ERROR, file, line, (unsigned)(r - line_start) + 1, 1,
                                      "%s%.*s requires an identifier", is_dot ? "." : "#", (int)hkw.len, hkw.p);
                            take = false;
                        } else {
                            r++;
                            while (is_ident_char((unsigned char)*r)) r++;
                            sv_t name = { n0, (size_t)(r - n0) };
                            bool defined = defs_get(out_defs, name) != NULL;
                            take = sv_ieq(hkw, "ifdef") ? defined : !defined;
                        }
                    } else {
                        // #if <expr>
                        bool vtrue = false;
                        pp_warn_bare_assign(file, line, (unsigned)(hrest-line_start)+1, hrest, (size_t)((line_start + line_len) - hrest), diags);
                        if (!pp_eval_if_expr(file, line, (unsigned)(hrest-line_start)+1, hrest, (size_t)((line_start + line_len) - hrest), out_defs, &vtrue, diags)) {
                            vtrue = false;
                        }
                        take = vtrue;
                    }
                }
                if (ifsp >= (sizeof(ifstk)/sizeof(ifstk[0]))) {
                    diag_addf(diags, DIAG_ERROR, file, line, 1, 1, "%sif nesting too deep", is_dot ? "." : "#");
                    return false;
                } else {
                    bool a = parent_active && take;
                    ifstk[ifsp++] = (pp_if_t){ parent_active, a, false, a };
                    active = parent_active && take;
                }

                pp_blank_line(&out, line_len, true);
                p = line_end ? line_end + 1 : p + line_len;
                line++;
                continue;
            }

            if (sv_ieq(hkw, "elif") || sv_ieq(hkw, "elseif")) {
                if (ifsp == 0) {
                    diag_addf(diags, DIAG_ERROR, file, line, 1, 1,
                              "%selif without matching %sif", is_dot ? "." : "#", is_dot ? "." : "#");
                } else {
                    pp_if_t* t = &ifstk[ifsp - 1];
                    if (t->saw_else) {
                        diag_addf(diags, DIAG_ERROR, file, line, 1, 1,
                                  "%selif after %selse", is_dot ? "." : "#", is_dot ? "." : "#");
                    } else {
                        bool take = false;
                        if (t->parent_active && !t->taken) {
                            // elif shares the same condition rules as if
                            pp_warn_bare_assign(file, line, (unsigned)(hrest-line_start)+1, hrest, (size_t)((line_start + line_len) - hrest), diags);
                            if (!pp_eval_if_expr(file, line, (unsigned)(hrest-line_start)+1, hrest, (size_t)((line_start + line_len) - hrest), out_defs, &take, diags)) {
                                take = false;
                            }
                        }
                        t->active = t->parent_active && !t->taken && take;
                        if (t->active) t->taken = true;
                        active = t->active;
                    }
                }
                pp_blank_line(&out, line_len, true);
                p = line_end ? line_end + 1 : p + line_len;
                line++;
                continue;
            }

            if (sv_ieq(hkw, "else")) {
                if (ifsp == 0) {
                    diag_addf(diags, DIAG_ERROR, file, line, 1, 1,
                              "%selse without matching %sif", is_dot ? "." : "#", is_dot ? "." : "#");
                } else {
                    pp_if_t* t = &ifstk[ifsp - 1];
                    if (t->saw_else) {
                        diag_addf(diags, DIAG_ERROR, file, line, 1, 1,
                                  "multiple %selse for one %sif", is_dot ? "." : "#", is_dot ? "." : "#");
                    } else {
                        t->saw_else = true;
                        t->active = t->parent_active && !t->taken;
                        t->taken = t->parent_active;
                        active = t->active;
                    }
                }
                pp_blank_line(&out, line_len, true);
                p = line_end ? line_end + 1 : p + line_len;
                line++;
                continue;
            }

            if (sv_ieq(hkw, "endif") || sv_ieq(hkw, "endifdef")) {
                if (ifsp == 0) {
                    diag_addf(diags, DIAG_ERROR, file, line, 1, 1,
                              "%sendif without matching %sif", is_dot ? "." : "#", is_dot ? "." : "#");
                } else {
                    pp_if_t t = ifstk[--ifsp];
                    (void)t;
                    active = (ifsp == 0) ? true : ifstk[ifsp - 1].active;
                }
                pp_blank_line(&out, line_len, true);
                p = line_end ? line_end + 1 : p + line_len;
                line++;
                continue;
            }


        }
        if (!active) goto blank;
        if (!hkw.len && (sv_ieq((sv_t){q,strcspn(q," \t\r\n")},"include") || sv_ieq((sv_t){q,strcspn(q," \t\r\n")},"includeroot"))) {
            diag_addf(diags,DIAG_ERROR,file,line,1,1,"unknown directive (did you mean .include or .includeroot?)"); return false;
        }
        if (sv_ieq(hkw,"include") || sv_ieq(hkw,"includeroot") || sv_ieq(hkw,"pragma")) {
            if (sv_ieq(hkw,"pragma")) {
                sv_t arg=sv_trim((sv_t){hrest,(size_t)(p+line_len-hrest)});
                if (sv_ieq(arg,"once")) {
                    if (!once_has(&ctx->once,file) && ctx->once.count>=PP_ONCE_MAX) {
                        diag_addf(diags,DIAG_ERROR,file,line,1,1,"pragma once file limit exceeded"); return false;
                    }
                    if (!once_add(&ctx->once,file)) goto expansion_failed;
                }
            } else if (sv_ieq(hkw,"includeroot")) {
                if (ctx->stack_len!=1 || depth!=0) {
                    diag_addf(diags,DIAG_ERROR,file,line,1,1,".includeroot is only allowed in the root file"); return false;
                }
                size_t off=0,n=0; unsigned col=1;
                if (!parse_path_arg_relaxed(q,(size_t)(p+line_len-q),&off,&n,&col)) {
                    diag_addf(diags,DIAG_ERROR,file,line,1,1,"includeroot requires a path"); return false;
                }
                char *raw=xstrdup_n(q+off,n);
                if (!raw) goto expansion_failed;
                char *path=path_is_abs(raw)?strdup(raw):path_join_dir_rel(ctx->root_dir,raw);
                free(raw);
                if (!path) goto expansion_failed;
                free(ctx->includeroot); ctx->includeroot=path;
            } else if (ctx->expand_includes) {
                sbuf_puts_n(&out,p,line_len); sbuf_putc(&out,'\n');
                if (!pp_include(ctx,file,line,p,line_len,depth)) return false;
                p=line_end?line_end+1:p+line_len; ++line; continue;
            }
            goto blank;
        }
        if (sv_ieq(hkw,"undef") || sv_ieq(hkw,"def") || sv_ieq(hkw,"define")) {
            sv_t name={0}; unsigned col=1;
            if (!parse_ident_sv(hrest,p,&name,&col)) {
                diag_addf(diags,DIAG_ERROR,file,line,1,1,"invalid define name"); return false;
            }
            if (sv_ieq(name,"cpu")) {
                diag_addf(diags,DIAG_ERROR,file,line,col,1,"Cannot redefine reserved symbol cpu; use .cpu directive instead"); return false;
            }
            const char *r=skip_ws(name.p+name.len);
            sv_t value=sv_trim((sv_t){r,(size_t)(p+line_len-r)});
            if (sv_ieq(hkw,"undef")) {
                if (value.len) { diag_addf(diags,DIAG_ERROR,file,line,col,1,"unexpected text after .undef"); return false; }
                defs_del(out_defs,name); goto blank;
            }
            if (defs_get(out_defs,name)) {
                diag_addf(diags,DIAG_ERROR,file,line,col,1,"duplicate .def '%.*s'",(int)name.len,name.p); return false;
            }
            char *k=xstrdup_n(name.p,name.len);
            sbuf_t v={0};
            if (value.len) substitute_defs_into(&v,value.p,value.len,out_defs);
            else sbuf_putc(&v,'1');
            if (!k||v.failed||!defs_set(out_defs,k,v.p?v.p:"")) {
                free(k); free(v.p); goto expansion_failed;
            }
            sbuf_puts_n(&out,name.p,name.len); sbuf_puts(&out," = "); sbuf_puts(&out,v.p); sbuf_putc(&out,'\n');
            free(k); free(v.p);
        } else {
            if (hkw.len && !is_dot && !sv_ieq(hkw,"error") && !sv_ieq(hkw,"warning") && !sv_ieq(hkw,"assert")) {
                diag_addf(diags,DIAG_ERROR,file,line,1,1,"unknown preprocessor directive #%.*s",(int)hkw.len,hkw.p); return false;
            }
            sv_t tok={0}; size_t prefix=0;
            const macro_entry_t *me=NULL;
            if (scan_macro_invocation(p,line_len,&tok,&prefix) && tok.len && tok.p[0]!='.')
                me=macros_get(&macros,tok);
            if (me) {
                if (!pp_macro_call(ctx,file,line,p,line_len,tok,prefix,me,depth)) return false;
            } else {
                if (macro_lines) sbuf_putc(&out,'\x1e');
                if (!substitute_defs_into(&out,p,line_len,out_defs)) goto expansion_failed;
                sbuf_putc(&out,'\n');
            }
        }
        p=line_end?line_end+1:p+line_len; ++line; continue;
    blank:
        pp_blank_line(&out,line_len,true);
        p=line_end?line_end+1:p+line_len; ++line;
    }
    if (ifsp) { diag_addf(diags,DIAG_ERROR,file,line,1,1,"unterminated conditional (missing .endif)"); return false; }
    if (!out.failed) return true;
expansion_failed:
    diag_addf(diags,DIAG_ERROR,file,line,1,1,"preprocessor expansion limit or allocation failure");
    return false;
}
#undef macros
#undef out

char* preproc_run_ex(const char* file, const char* in_text, diags_t* diags,
                     defs_t* out_defs, char* io_hex_prefix, bool hex_prefix_cli,
                     char bin_prefix, bool expand_includes,
                     const char** include_paths, size_t include_path_count) {
    (void)io_hex_prefix; (void)hex_prefix_cli; (void)bin_prefix;
    if (!file) file="<input>";
    if (!in_text || strpbrk(in_text,"\x1d\x1e\x1f") || strpbrk(file,"\r\n\x1d\x1e\x1f")) {
        diag_addf(diags,DIAG_ERROR,file,1,1,1,"reserved preprocessor marker in source or path");
        return xstrdup_n("",0);
    }
    pp_ctx_t ctx={0};
    ctx.defs=out_defs; ctx.diags=diags; ctx.paths=include_paths; ctx.path_count=include_path_count;
    ctx.expand_includes=expand_includes;
    ctx.root_dir=path_dirname_dup(file); ctx.stack[ctx.stack_len++]=file;
    macros_init(&ctx.macros);
    bool ok=ctx.root_dir && (defs_get(out_defs,sv_from_cstr("cpu"))||defs_set(out_defs,"cpu","65c02"));
    if (ok) ok=pp_process(&ctx,file,in_text,1,0,false);
    if (!ok && !diags_has_errors(diags)) diag_addf(diags,DIAG_ERROR,file,1,1,1,"preprocessor failed");
    macros_free(&ctx.macros); free(ctx.root_dir); free(ctx.includeroot); once_reset(&ctx.once);
    if (!ok) { free(ctx.out.p); return xstrdup_n("",0); }
    return ctx.out.p?ctx.out.p:xstrdup_n("",0);
}
