#pragma once

/* In-place session parser independent of GTK. A visitor receives records
 * in file order; copy the path if it needs to outlive the input buffer. */
#include <stdbool.h>
#include <string.h>

typedef void (*startup_session_visitor)(void *context, bool recent,
                                       const char *path);

static inline void startup_session_parse(char *contents, bool reopen,
                                         startup_session_visitor visit,
                                         void *context) {
    if (!contents || !visit) return;
    for (char *line = contents; *line;) {
        char *end = strchr(line, '\n');
        char *next = end ? end + 1 : line + strlen(line);
        if (end) *end = 0;
        while (*line == ' ' || *line == '\t') ++line;
        if (!strncmp(line, "recent=", 7)) {
            char *path = line + 7;
            size_t len = strlen(path);
            if (len && path[len - 1] == '\r')
                path[--len] = 0;
            if (len) visit(context, true, path);
        } else if (reopen && !strncmp(line, "file=", 5)) {
            /* Preserve the existing session format. Unlike recent= records,
             * file= records historically use stripped line endings/spaces. */
            char *path = line + 5;
            size_t len = strlen(path);
            while (len && strchr(" \t\r\v\f", path[len - 1]))
                path[--len] = 0;
            if (len) visit(context, false, path);
        }
        line = next;
    }
}
