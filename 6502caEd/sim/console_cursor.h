#pragma once
#include <stdbool.h>
#include <stdint.h>
/* Personal display mode and per-program override are independent. */
typedef enum { CURSOR_AUTO, CURSOR_ALWAYS, CURSOR_NEVER } cursor_mode_t;
typedef enum { CURSOR_GUEST_AUTO, CURSOR_GUEST_SHOW, CURSOR_GUEST_HIDE } cursor_guest_t;
typedef struct { unsigned prefix; cursor_guest_t guest; } console_cursor_t;
typedef void (*console_emit_fn)(void *, unsigned char);
static inline bool console_cursor_visible(cursor_mode_t mode, console_cursor_t p,
                                          bool running, bool waiting) {
    if(mode==CURSOR_ALWAYS) return true;
    if(mode==CURSOR_NEVER || !running) return false;
    return p.guest==CURSOR_GUEST_SHOW ||
        (p.guest==CURSOR_GUEST_AUTO && waiting);
}
/* Only recognize ESC[?25h/l. Preserve unknown/incomplete prefixes on mismatch;
 * bounded state survives GUI drains and no unbounded string parsing occurs. */
static inline void console_cursor_feed(console_cursor_t *p, unsigned char c,
                                        console_emit_fn emit, void *ud) {
    static const unsigned char prefix[]={27,'[','?','2','5'};
    if(p->prefix==sizeof prefix && (c=='h'||c=='l')) {
        p->guest=c=='h'?CURSOR_GUEST_SHOW:CURSOR_GUEST_HIDE;
        p->prefix=0;
        return;
    }
    if(p->prefix<sizeof prefix && c==prefix[p->prefix]) {
        ++p->prefix;
        return;
    }
    for(unsigned i=0;i<p->prefix;i++) emit(ud,prefix[i]);
    p->prefix=0;
    if(c==27) p->prefix=1;
    else emit(ud,c);
}
