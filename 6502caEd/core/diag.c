#include "diag.h"
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <stdarg.h>
#include "source.h"

/* Initialise an empty diagnostic list. */
void diags_init(diags_t* d) {
    memset(d, 0, sizeof(*d));
}

/* Free all diagnostics and zero the struct. */
void diags_free(diags_t* d) {
    if (d && d->items) {
        for (size_t i = 0; i < d->count; ++i) {
            free(d->items[i].file);
            d->items[i].file = NULL;
        }
    }
    free(d->items);
    memset(d, 0, sizeof(*d));
}

/* Grow the items array if needed (doubles on each reallocation). */
static void ensure_cap(diags_t* d) {
    if (d->count < d->cap) return;
    size_t ncap = d->cap ? d->cap * 2 : 32;
    diag_t* np = (diag_t*)realloc(d->items, ncap * sizeof(diag_t));
    if (!np) return; /* best-effort; the caller checks d->count < d->cap */
    d->items = np;
    d->cap = ncap;
}

/* Append a formatted diagnostic.  The file name is always duplicated so
 * callers using temporary path buffers (e.g. include expansion) are safe. */
void diag_addf(diags_t* d, diag_severity_t sev, const char* file,
               unsigned line, unsigned col, unsigned len,
               const char* fmt, ...) {
    if (!d) return;
    ensure_cap(d);
    if (d->count >= d->cap) return;
    diag_t* x = &d->items[d->count++];
    memset(x, 0, sizeof(*x));
    x->sev = sev;
    // Duplicate file name so diagnostics remain valid even if the caller's
    // path buffer is transient (e.g. include-expansion uses temporary strings).
    const char* f = file ? file : "<input>";
    x->file = strdup(f);
    if (!x->file) x->file = strdup("<input>");
    x->line = line;
    x->col = col;
    x->len = (len == 0 ? 1 : len);
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(x->msg, sizeof(x->msg), fmt, ap);
    va_end(ap);
}

/* Locate the start of a 1-based line in text and set *out_end to one
 * past the last character (before the newline).
 * Used by diags_print to extract the source line for display. */
static const char* line_ptr(const char* text, unsigned target_line, const char** out_end) {
    if (!target_line) return NULL;
    const char* p = text;
    for (unsigned line = 1; line < target_line; ++line) {
        p = strchr(p, '\n');
        if (!p) return NULL;
        ++p;
    }
    const char* e = strchr(p, '\n');
    *out_end = e ? e : p + strlen(p);
    return p;
}

/* Show a bounded excerpt around the reported column. The header retains the
 * exact original line and column, even if an excerpt has been shortened. */
void diags_print(const diags_t* d, const char* source_text) {
    enum { PREVIEW = 240 };
    if (!d) return;
    const char* cached = NULL;
    const char* text = source_text;
    source_t fs = {0};
    for (size_t i = 0; i < d->count; ++i) {
        const diag_t* x = &d->items[i];
        const char* file = x->file ? x->file : "<input>";
        const char* sev = (x->sev == DIAG_ERROR) ? "error" : "warning";
        fprintf(stderr, "%s:%u:%u: %s: %s\n", file, x->line, x->col, sev, x->msg);
        if (!cached || strcmp(cached,file)) {
            source_free(&fs);
            text = source_text;
            cached = file;
            if (*file && strcmp(file,"<input>") && source_load(file,&fs)) {
                source_strip_comments_preserve_layout(&fs);
                text = fs.text;
            }
        }
        if (!text) continue;
        const char* le = NULL;
        const char* ls = line_ptr(text,x->line,&le);
        if (!ls) continue;
        size_t len = (size_t)(le-ls);
        size_t pos = x->col ? (size_t)x->col-1 : 0;
        if (pos > len) continue; /* No misleading caret outside the line. */
        size_t start = pos > PREVIEW/2 && len > PREVIEW ? pos-PREVIEW/2 : 0;
        size_t end = len-start > PREVIEW ? start+PREVIEW : len;
        if (start) fputs("...",stderr);
        fwrite(ls+start,1,end-start,stderr);
        if (end<len) fputs("...",stderr);
        fputc('\n',stderr);
        if (start) fputs("   ",stderr);
        for (size_t j=start;j<pos;++j) fputc(ls[j]=='\t'?'\t':' ',stderr);
        fputc('^',stderr);
        size_t available = end>pos ? end-pos : 1;
        size_t span = x->len<available ? x->len : available;
        for (size_t j=1;j<span;++j) fputc('~',stderr);
        fputc('\n',stderr);
    }
    source_free(&fs);
}
