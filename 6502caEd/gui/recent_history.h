#pragma once
/* MRU operations independent of GTK; callers own the path strings. */
#include <stddef.h>
#include <string.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>

static inline size_t recent_history_remove(char **items, size_t count,
                                            const char *path,
                                            void (*release)(void *)) {
    if (!items || !path || !*path) return 0;
    size_t write = 0, removed = 0;
    char *deferred = NULL;
    for (size_t read = 0; read < count; ++read) {
        char *item = items[read];
        if (!item) continue;
        if (!strcmp(item, path)) {
            /* The caller may have passed an item from this array. */
            if (item == path) deferred = item;
            else release(item);
            ++removed;
        } else items[write++] = item;
    }
    while (write < count) items[write++] = NULL;
    if (deferred) release(deferred);
    return removed;
}
static inline void recent_history_clear(char **items, size_t count,
                                         void (*release)(void *)) {
    for (size_t i = 0; i < count; ++i) {
        if (items[i]) release(items[i]);
        items[i] = NULL;
    }
}
static inline bool recent_history_is_record(const char *line) {
    if (!line) return false;
    while (*line == ' ' || *line == '\t') ++line;
    return !strncmp(line, "recent=", 7);
}

/* Return a malloc-owned replacement session document. The only records
 * replaced are recent= lines; file= and other records remain intact. */
static inline char *recent_history_rewrite(const char *session,
                                            char *const *items, size_t count) {
    const char *header = "; 6502caEd session\n";
    size_t len = session ? strlen(session) : 0;
    if (len > SIZE_MAX - 32) return NULL;
    size_t cap = len + 32; /* header, possible final newline and NUL */
    for (size_t i=0; i<count; ++i) {
        if (!items[i] || !*items[i] || strpbrk(items[i], "\r\n")) continue;
        size_t n = strlen(items[i]);
        if (n > SIZE_MAX - cap || SIZE_MAX - cap - n < 8) return NULL;
        cap += n + 8; /* recent= plus newline */
    }
    char *out = malloc(cap);
    if (!out) return NULL;
    size_t at = 0;
    for (const char *line=session; line && *line;) {
        const char *end=strchr(line, '\n');
        if (!end) end=line+strlen(line);
        if (!recent_history_is_record(line)) {
            size_t n=(size_t)(end-line);
            memcpy(out+at,line,n); at+=n;
            out[at++]='\n';
        }
        line=*end ? end+1 : end;
    }
    if (!at) {
        size_t n=strlen(header);
        memcpy(out+at,header,n); at+=n;
    }
    for (size_t i=0; i<count; ++i) {
        if (!items[i] || !*items[i] || strpbrk(items[i], "\r\n")) continue;
        memcpy(out+at,"recent=",7); at+=7;
        size_t n=strlen(items[i]);
        memcpy(out+at,items[i],n); at+=n;
        out[at++]='\n';
    }
    out[at]=0;
    return out;
}
