#pragma once
#include <stdbool.h>
#include <stdint.h>

/* This policy is passed from personal application preferences only;
 * profile contents describe requested resources, never their authorization. */
typedef enum {
    HW_ACCESS_NONE, HW_ACCESS_CONFIRM, HW_ACCESS_ALLOW
} hw_access_t;
static inline hw_access_t hardware_access(bool requested, bool suppress) {
    return !requested ? HW_ACCESS_NONE :
        suppress ? HW_ACCESS_ALLOW : HW_ACCESS_CONFIRM;
}

/* Strict, canonical numeric IPv4. No hostname resolution, octal notation,
 * shorthand, multicast, broadcast or class-E addresses. Wildcard is explicit. */
#define ACIA_TCP_ADDRESS_SIZE 16
#define ACIA_TCP_DEFAULT_ADDRESS "127.0.0.1"
static inline bool acia_ipv4_parse(const char *s, uint32_t *host_order) {
    if (!s || !*s) return false;
    uint32_t value = 0;
    for (unsigned part = 0; part < 4; part++) {
        if (*s < '0' || *s > '9') return false;
        if (*s == '0' && s[1] >= '0' && s[1] <= '9') return false;
        unsigned octet = 0, digits = 0;
        while (*s >= '0' && *s <= '9') {
            if (++digits > 3) return false;
            octet = octet*10 + (unsigned)(*s++ - '0');
            if (octet > 255) return false;
        }
        value = (value << 8) | octet;
        if (part < 3) { if (*s++ != '.') return false; }
        else if (*s) return false;
    }
    if ((value >> 24) >= 224 || ((value >> 24) == 0 && value != 0))
        return false;
    if (host_order) *host_order = value;
    return true;
}
static inline bool acia_ipv4_loopback(const char *s) {
    uint32_t v;
    return acia_ipv4_parse(s, &v) && (v >> 24) == 127;
}
