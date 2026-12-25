#pragma once

#include <stdbool.h>
#include <stddef.h>

/* The editor supplies valid, NUL-terminated UTF-8 from GtkTextBuffer.
 * Report half-open character (not byte) offsets in one forward scan.
 * Keep the existing comment/string recognition rules. */
typedef void (*comment_span_visitor)(void *, size_t, size_t);

static inline const char *comment_next_utf8(const char *p) {
    ++p;
    while (((unsigned char)*p & 0xc0u) == 0x80u)
        ++p;
    return p;
}

static inline void comment_spans(const char *text, comment_span_visitor visit,
                                 void *context) {
    if (!text || !visit) return;
    bool in_string = false, in_block = false;
    size_t offset = 0, block_start = 0;
    const char *p = text;
    while (*p) {
        if (!in_block && *p == '"' && (p == text || p[-1] != '\\'))
            in_string = !in_string;
        if (in_string) {
            p = comment_next_utf8(p);
            ++offset;
            continue;
        }
        if (in_block) {
            if (p[0] == '*' && p[1] == '/') {
                p += 2;
                offset += 2;
                visit(context, block_start, offset);
                in_block = false;
            } else {
                p = comment_next_utf8(p);
                ++offset;
            }
            continue;
        }
        if (*p == ';' || (p[0] == '/' && p[1] == '/')) {
            size_t start = offset;
            while (*p && *p != '\n') {
                p = comment_next_utf8(p);
                ++offset;
            }
            visit(context, start, offset);
            continue;
        }
        if (p[0] == '/' && p[1] == '*') {
            in_block = true;
            block_start = offset;
            p += 2;
            offset += 2;
            continue;
        }
        p = comment_next_utf8(p);
        ++offset;
    }
    if (in_block)
        visit(context, block_start, offset);
}
