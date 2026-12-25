/* simprofile.c — Simulator memory map profile I/O and management */
#include "simprofile.h"
#include "spi_cfg.h"
#include "lcd_cfg.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <unistd.h>
#include <stdint.h>
#include <stdbool.h>
#include <ctype.h>
#include <sys/stat.h>
#include <dirent.h>
#include <errno.h>
#include <stdarg.h>

#ifdef _WIN32
#  include <direct.h>
#  define MKDIR(p) _mkdir(p)
#  define PATH_SEP "\\"
#else
#  define MKDIR(p) mkdir(p, 0755)
#  define PATH_SEP "/"
#endif

/* -----------------------------------------------------------------------
 * Directory helpers
 */
/* Never keep a shortened path: later save/delete operations must identify
 * the very same file that was successfully opened. */
static bool path_sep(char c) {
#ifdef _WIN32
    return c == '/' || c == '\\';
#else
    return c == '/';
#endif
}

static bool profile_path_copy(char *dest, size_t cap, const char *path) {
    if (!path || !*path) { errno = EINVAL; return false; }
    size_t n = strlen(path);
    if (n >= cap) { errno = ENAMETOOLONG; return false; }
    memcpy(dest, path, n + 1);
    return true;
}

static bool profile_path_join(char *dest, size_t cap,
                              const char *dir, const char *name) {
    if (!dir || !*dir || !name || !*name) { errno = EINVAL; return false; }
    size_t d = strlen(dir), n = strlen(name);
    size_t sep = path_sep(dir[d-1]) ? 0 : 1;
    if (d >= cap || sep >= cap - d || n >= cap - d - sep) {
        errno = ENAMETOOLONG;
        return false;
    }
    memcpy(dest, dir, d);
    if (sep) dest[d++] = PATH_SEP[0];
    memcpy(dest + d, name, n + 1);
    return true;
}

static bool profile_absolute_path(char *dest, size_t cap, const char *path) {
    if (!path || !*path) { errno = EINVAL; return false; }
#ifdef _WIN32
    if (isalpha((unsigned char)path[0]) && path[1] == ':') {
        if (!path_sep(path[2])) { errno = EINVAL; return false; }
        return profile_path_copy(dest, cap, path);
    }
#endif
    if (path_sep(path[0])) return profile_path_copy(dest, cap, path);
    char cwd[PROFILE_PATH_CAP];
    if (!getcwd(cwd, sizeof(cwd))) return false;
    return profile_path_join(dest, cap, cwd, path);
}

const char *simprofile_global_dir(void) {
    static char buf[PROFILE_PATH_CAP];
    char joined[PROFILE_PATH_CAP];
    const char *home = getenv("HOME");
    if (!home || !*home) home = ".";
    if (!profile_path_join(joined, sizeof(joined), home,
                           ".6502caed" PATH_SEP "profiles") ||
        !profile_absolute_path(buf, sizeof(buf), joined))
        buf[0] = '\0';
    return buf;
}

const char *simprofile_project_dir(const char *project_dir) {
    return project_dir ? project_dir : simprofile_global_dir();
}

/* Only called with already validated, absolute parent paths. */
static void ensure_dir_recursive(char *path) {
    char *start = path + 1;
#ifdef _WIN32
    if (path[1] == ':') start = path + 3;
    else if (path_sep(path[0]) && path_sep(path[1])) {
        /* A UNC server/share is not itself a directory we can create. */
        char *p = path + 2;
        while (*p && !path_sep(*p)) p++;
        if (*p) p++;
        while (*p && !path_sep(*p)) p++;
        start = p;
    }
#endif
    for (char *p = start; *p; p++) {
        if (path_sep(*p)) {
            char sep = *p;
            *p = 0;
            struct stat st;
            if (stat(path, &st) != 0) MKDIR(path);
            *p = sep;
        }
    }
    struct stat st;
    if (stat(path, &st) != 0) MKDIR(path);
}

/* -----------------------------------------------------------------------
 * Defaults
 */
void simprofile_defaults(simprofile_t *p) {
    memset(p, 0, sizeof(*p));
    snprintf(p->name, sizeof(p->name), "New Profile");
    snprintf(p->description, sizeof(p->description),
             "Default memory map profile");
    p->cpu_type  = PROFILE_CPU_6502;
    p->allow_undoc = -1;
    p->is_global = false;

    /* ROM ranges: all disabled by default */
    for (int i = 0; i < PROFILE_ROM_MAX; i++) {
        p->rom[i].enabled  = false;
        p->rom[i].bank     = PROFILE_BANK_ALL;
        p->rom[i].from     = 0x0000;
        p->rom[i].to       = 0x0000;
        p->rom[i].rw_bit   = 0;
        p->rom[i].lock_bit = 0;
    }

    /* ROM control register: disabled by default */
    p->rom_ctrl.enabled = false;
    p->rom_ctrl.bank    = PROFILE_BANK_ALL;
    p->rom_ctrl.addr    = 0x7FFF;

    /* IO devices with standard addresses */
    p->via1.enabled = true;
    p->via1.bank    = PROFILE_BANK_ALL;
    p->via1.addr    = 0x9000;

    p->via2.enabled = true;
    p->via2.bank    = PROFILE_BANK_ALL;
    p->via2.addr    = 0x9010;

    p->acia_model = p->acia_tx_bug = p->acia_transport = p->acia_auto_connect = -1;
    p->acia.enabled = true;
    p->acia.bank    = PROFILE_BANK_ALL;
    p->acia.addr    = 0x9020;

    p->simio_tx.enabled = true;
    p->simio_tx.bank    = PROFILE_BANK_ALL;
    p->simio_tx.addr    = 0x9030;

    p->simio_rx.enabled = true;
    p->simio_rx.bank    = PROFILE_BANK_ALL;
    p->simio_rx.addr    = 0x9031;
    p->simio_status.enabled = false;
    p->simio_status.bank = PROFILE_BANK_ALL;
    p->simio_status.addr = 0x9032;

    /* LCD: disabled by default */
    lcd_cfg_defaults(&p->lcd);
    spi_cfg_defaults(&p->sd);

    /* Banking: disabled by default */
    p->bank_reg.enabled = false;
    p->bank_reg.bank    = PROFILE_BANK_ALL;
    p->bank_reg.addr    = 0x8000;
    p->bank_window      = 0x8000;
    p->bank_window_sz   = 0x8000;
    p->bank_num         = 0;
}

/* -----------------------------------------------------------------------
 * INI parser helpers
 */
static char *trim(char *s) {
    while (isspace((unsigned char)*s)) s++;
    char *e = s + strlen(s);
    while (e > s && isspace((unsigned char)*(e-1))) *--e = 0;
    return s;
}

bool simprofile_prepare_sd_write(simprofile_t *p, bool suppress) {
    bool requested = p && p->sd.enabled && !p->sd.read_only && p->sd.image_path[0];
    if (hardware_access(requested, suppress) != HW_ACCESS_CONFIRM) return false;
    p->sd.read_only = true;
    return true;
}
bool simprofile_defer_source_sd_write(simprofile_t *p) {
    return simprofile_prepare_sd_write(p, false);
}

static bool bool_value(const char *s);
static const char *validate_setting(const char *sec, const char *key, const char *v);

static bool parse_bool(const char *v) {
    return atoi(v) != 0 || strcasecmp(v, "true") == 0
                        || strcasecmp(v, "yes")  == 0;
}

static uint16_t parse_hex16(const char *v) {
    return (uint16_t)strtoul(v, NULL, 16);
}

static int parse_bank(const char *v) {
    if (strcmp(v, "-1") == 0 || strcasecmp(v, "all") == 0)
        return PROFILE_BANK_ALL;
    return atoi(v);
}

static int parse_bit(const char *v) {
    char *end; errno=0; long n=strtol(v,&end,10);
    return (!errno && end!=v && !*end && n>=0 && n<=7) ? (int)n : -1;
}

/* Fixed frequencies exposed by the emulator's three speed submenus.
 * Decimal Hz, or integer Hz/kHz/MHz; no unbounded MAX in source profiles. */
static bool parse_speed(const char *v,uint32_t *out) {
    if(!strcasecmp(v,"inherit")) { *out=0;return true; }
    if(!isdigit((unsigned char)*v)) return false;
    char *end; errno=0; unsigned long long n=strtoull(v,&end,10);
    if(errno || !n) return false;
    while(isspace((unsigned char)*end)) end++;
    uint64_t mul=1;
    if(!strcasecmp(end,"MHz")) mul=1000000;
    else if(!strcasecmp(end,"kHz")) mul=1000;
    else if(*end && strcasecmp(end,"Hz")) return false;
    if(n>16000000/mul) return false;
    n*=mul;
    bool valid=false;
    for(unsigned i=1;i<=512;i*=2) if(n==i || n==1000ULL*i) valid=true;
    for(unsigned i=1;i<=16;i++) if((i==1 || !(i&1)) && i!=14 && n==1000000ULL*i) valid=true;
    if(valid) *out=(uint32_t)n;
    return valid;
}

/* One setting carries the geometry and format so partial imports cannot
 * leave an incompatible size/format pair. */
static bool parse_ram(const char *v,uint64_t *bytes,sd_image_format_t *fmt) {
    if(!strcasecmp(v,"none")) { *bytes=0; *fmt=SD_IMAGE_RAW; return true; }
    if(!isdigit((unsigned char)*v)) return false;
    char *end; errno=0; unsigned long long n=strtoull(v,&end,10);
    if(errno || !n) return false;
    while(isspace((unsigned char)*end)) end++;
    uint64_t mul;
    if(!strncasecmp(end,"MiB",3)) {mul=1ULL<<20;end+=3;}
    else if(!strncasecmp(end,"KiB",3)) {mul=1ULL<<10;end+=3;}
    else return false;
    if(!isspace((unsigned char)*end) || n>SD_RAM_MAX_BYTES/mul) return false;
    while(isspace((unsigned char)*end)) end++;
    sd_image_format_t f;
    if(!strcasecmp(end,"RAW")) f=SD_IMAGE_RAW;
    else if(!strcasecmp(end,"FAT12")) f=SD_IMAGE_FAT12;
    else if(!strcasecmp(end,"FAT16")) f=SD_IMAGE_FAT16;
    else if(!strcasecmp(end,"FAT32")) f=SD_IMAGE_FAT32;
    else if(!strcasecmp(end,"exFAT")) f=SD_IMAGE_EXFAT;
    else return false;
    uint64_t b=n*mul;
    if(!sd_card_size_supported(b,SD_CARD_AUTO) || !sd_image_format_supported(b,f)) return false;
    *bytes=b;*fmt=f;return true;
}
static bool ram_config_valid(const spi_cfg_t *sd) {
    return !sd->ram_bytes || (sd->ram_bytes<=SD_RAM_MAX_BYTES && sd->enabled && !sd->image_path[0] &&
        sd_card_size_supported(sd->ram_bytes,sd->card_mode) &&
        sd_image_format_supported(sd->ram_bytes,sd->ram_format));
}
/* Shared assignment for file loading and validated clipboard lines. */
static bool apply_setting(simprofile_t *p, const char *section, const char *key,
                          const char *val, const char *path) {
    /* [profile] section */
    if (strcmp(section, "profile") == 0) {
        if      (!strcmp(key, "name"))        snprintf(p->name, sizeof(p->name), "%s", val);
        else if (!strcmp(key, "description")) snprintf(p->description, sizeof(p->description), "%s", val);
        else if (!strcmp(key, "global"))      p->is_global = parse_bool(val);
        else if (!strcmp(key,"speed")) { if(!parse_speed(val,&p->speed_hz)) return false; }
        else if (!strcmp(key, "cpu")) {
            if      (!strcasecmp(val, "6502u"))  p->cpu_type = PROFILE_CPU_6502U;
            else if (!strcasecmp(val, "65c02"))  p->cpu_type = PROFILE_CPU_65C02;
            else if (!strcasecmp(val, "65816"))  p->cpu_type = PROFILE_CPU_65816;
            else if (!strcasecmp(val, "6502"))  p->cpu_type = PROFILE_CPU_6502;
            else return false;
        }
    }

    /* [romN] sections */
    else if (strncmp(section, "rom", 3) == 0 && isdigit((unsigned char)section[3])) {
        int i = atoi(section + 3);
        if (i >= 0 && i < PROFILE_ROM_MAX) {
            if      (!strcmp(key, "enabled"))  p->rom[i].enabled  = parse_bool(val);
            else if (!strcmp(key, "bank"))     p->rom[i].bank     = parse_bank(val);
            else if (!strcmp(key, "from"))     p->rom[i].from     = parse_hex16(val);
            else if (!strcmp(key, "to"))       p->rom[i].to       = parse_hex16(val);
            else if (!strcmp(key, "rw_bit"))   p->rom[i].rw_bit   = parse_bit(val);
            else if (!strcmp(key, "lock_bit")) p->rom[i].lock_bit = parse_bit(val);
        }
    }

    /* [rom_ctrl] section */
    else if (strcmp(section, "rom_ctrl") == 0) {
        if      (!strcmp(key, "enabled")) p->rom_ctrl.enabled = parse_bool(val);
        else if (!strcmp(key, "bank"))    p->rom_ctrl.bank    = parse_bank(val);
        else if (!strcmp(key, "addr"))    p->rom_ctrl.addr    = parse_hex16(val);
    }

    /* [io] section */
    else if (strcmp(section, "io") == 0) {
#define IO_PARSE(dev) \
        if      (!strcmp(key, #dev "_enable")) p->dev.enabled = parse_bool(val); \
        else if (!strcmp(key, #dev "_bank"))   p->dev.bank    = parse_bank(val); \
        else if (!strcmp(key, #dev "_addr"))   p->dev.addr    = parse_hex16(val);
        IO_PARSE(via1)
        IO_PARSE(via2)
        IO_PARSE(acia)
        IO_PARSE(simio_tx)
        IO_PARSE(simio_rx)
        if (!strcmp(key,"simio_status_enable")) {
            if(!strcmp(val,"0")||!strcmp(val,"1")) p->simio_status.enabled=atoi(val)!=0;
            else return false;
        } else if (!strcmp(key,"simio_status_addr")) {
            char *end; unsigned long addr=strtoul(val,&end,16);
            if(!*val||*end||addr>0xffff) return false;
            p->simio_status.addr=(uint16_t)addr;
        } else if (!strcmp(key,"simio_status_bank")) {
            if(strcmp(val,"-1")&&strcmp(val,"0")) return false;
            p->simio_status.bank=atoi(val);
        }
        if (!strcmp(key, "acia_model")) {
            if (!strcasecmp(val, "inherit")) p->acia_model = -1;
            else if (!strcasecmp(val, "generic6551")) p->acia_model = ACIA_MODEL_GENERIC_6551;
            else if (!strcasecmp(val, "w65c51s")) p->acia_model = ACIA_MODEL_W65C51S;
            else if (!strcasecmp(val, "w65c51n")) p->acia_model = ACIA_MODEL_W65C51N;
        } else if (!strcmp(key, "acia_tx_bug")) {
            if (!strcasecmp(val,"inherit")) p->acia_tx_bug = -1;
            else if (!strcmp(val,"0") || !strcmp(val,"1")) p->acia_tx_bug = atoi(val);
        }
        else if (!strcmp(key, "acia_transport")) {
            if (!strcasecmp(val,"inherit")) p->acia_transport = -1;
            else if (!strcasecmp(val,"tcp")) p->acia_transport = ACIA_TRANSPORT_TCP;
            else if (!strcasecmp(val,"serial")) p->acia_transport = ACIA_TRANSPORT_SERIAL;
        } else if (!strcmp(key, "acia_tcp_port")) {
            char *end; long port = strtol(val,&end,10);
            if (!strcasecmp(val,"inherit")) p->acia_tcp_port = 0;
            else if (*val && !*end && port >= 1 && port <= 65535) p->acia_tcp_port = (int)port;
        } else if (!strcmp(key, "acia_tcp_address")) {
            if (!strcasecmp(val,"inherit")) p->acia_tcp_address[0]=0;
            else if (acia_ipv4_parse(val,NULL))
                snprintf(p->acia_tcp_address,sizeof(p->acia_tcp_address),"%s",val);
            else return false;
        } else if (!strcmp(key, "acia_auto_connect")) {
            if (!strcasecmp(val,"inherit")) p->acia_auto_connect=-1;
            else if (!strcmp(val,"0") || !strcmp(val,"1")) p->acia_auto_connect=atoi(val);
            else return false;
        } else if (!strcmp(key, "acia_serial_device"))
            snprintf(p->acia_serial_device,sizeof(p->acia_serial_device),"%s",val);
    } else if (strcmp(section, "lcd") == 0) {
        if      (!strcmp(key, "enabled"))   p->lcd.enabled    = parse_bool(val);
        else if (!strcmp(key, "bus_width")) p->lcd.bus_width  = atoi(val);
        else if (!strcmp(key, "cols"))      p->lcd.cols       = atoi(val);
        else if (!strcmp(key, "rows"))      p->lcd.rows       = atoi(val);
        else if (!strcmp(key, "strict"))    p->lcd.strict     = parse_bool(val);
        else if (!strcmp(key, "cgrom")) {
            if (!strcasecmp(val,"a00")) p->lcd.rom = LCD_ROM_A00;
            else if (!strcasecmp(val,"a02")) p->lcd.rom = LCD_ROM_A02;
        }
        else if (!strcmp(key, "rs"))        lcd_pin_parse(val, &p->lcd.rs);
        else if (!strcmp(key, "rw"))        lcd_pin_parse(val, &p->lcd.rw);
        else if (!strcmp(key, "e"))         lcd_pin_parse(val, &p->lcd.e);
        else if (key[0] == 'd' && key[1] >= '0' && key[1] <= '7') {
            int pin_num = key[1] - '0';
            /* In 4-bit mode, d4-d7 map to data[0-3] */
            int idx = (p->lcd.bus_width == 4 && pin_num >= 4)
                      ? pin_num - 4 : pin_num;
            lcd_pin_parse(val, &p->lcd.data[idx]);
        }
#undef IO_PARSE
    }

    /* [sd] section */
    else if (strcmp(section, "sd") == 0) {
        if      (!strcmp(key, "enabled"))  p->sd.enabled = parse_bool(val);
        else if (!strcmp(key, "strict"))   p->sd.strict  = parse_bool(val);
        else if (!strcmp(key, "read_only")) p->sd.read_only = parse_bool(val);
        else if (!strcmp(key, "read_us")) {
            char *end; unsigned long n = strtoul(val, &end, 10);
            if (*val && !*end && val[0] != '-' && n <= 1000000UL)
                p->sd.timing.read_us = (uint32_t)n;
        }
        else if (!strcmp(key, "write_us")) {
            char *end; unsigned long n = strtoul(val, &end, 10);
            if (*val && !*end && val[0] != '-' && n <= 1000000UL)
                p->sd.timing.write_us = (uint32_t)n;
        }
        else if (!strcmp(key, "erase_us")) {
            char *end; unsigned long n = strtoul(val, &end, 10);
            if (*val && !*end && val[0] != '-' && n <= 10000000UL)
                p->sd.timing.erase_us = (uint32_t)n;
        }
        else if (!strcmp(key, "max_spi_hz")) {
            char *end; unsigned long n = strtoul(val, &end, 10);
            if (*val && !*end && val[0] != '-' && n <= SD_SPI_HIGH_HZ)
                p->sd.timing.max_spi_hz = (uint32_t)n;
        }
        else if (!strcmp(key, "card_type")) {
            if (!strcasecmp(val, "sdsc"))      p->sd.card_mode = SD_CARD_SDSC;
            else if (!strcasecmp(val, "sdhc")) p->sd.card_mode = SD_CARD_SDHC;
            else if (!strcasecmp(val, "sdxc")) p->sd.card_mode = SD_CARD_SDXC;
            else                                p->sd.card_mode = SD_CARD_AUTO;
        }
        else if (!strcmp(key, "sck"))      spi_pin_parse(val, &p->sd.sck);
        else if (!strcmp(key, "mosi"))     spi_pin_parse(val, &p->sd.mosi);
        else if (!strcmp(key, "miso"))     spi_pin_parse(val, &p->sd.miso);
        else if (!strcmp(key, "cs"))       spi_pin_parse(val, &p->sd.cs);
        else if (!strcmp(key,"ram")) {
            if(!parse_ram(val,&p->sd.ram_bytes,&p->sd.ram_format)) return false;
            if(p->sd.ram_bytes) { p->sd.image_path[0]=0; p->sd.image_specified=true; }
        }
        else if (!strcmp(key, "image")) {
            p->sd.ram_bytes=0;
            p->sd.image_specified = true;
            /* Resolve ordinary profiles against their own directory. Embedded
             * source paths are made absolute by the editor before loading. */
            bool absolute = val[0]=='/' || val[0]=='\\' ||
                (isalpha((unsigned char)val[0]) && val[1]==':');
            const char *slash = path ? strrchr(path,'/') : NULL;
            const char *back = path ? strrchr(path,'\\') : NULL;
            if (back && (!slash || back > slash)) slash = back;
            if (*val && !absolute && slash) {
                int dirlen = (int)(slash-path+1);
                if ((size_t)dirlen + strlen(val) >= sizeof(p->sd.image_path)) {
                    return false;
                }
                snprintf(p->sd.image_path,sizeof(p->sd.image_path),"%.*s%s",dirlen,path,val);
            } else snprintf(p->sd.image_path,sizeof(p->sd.image_path),"%s",val);
        }
    }

    /* [banking] section */
    else if (strcmp(section, "banking") == 0) {
        if      (!strcmp(key, "enable"))     p->bank_reg.enabled = parse_bool(val);
        else if (!strcmp(key, "bank"))       p->bank_reg.bank    = parse_bank(val);
        else if (!strcmp(key, "addr"))       p->bank_reg.addr    = parse_hex16(val);
        else if (!strcmp(key, "window"))     p->bank_window      = parse_hex16(val);
        else if (!strcmp(key, "window_sz"))  p->bank_window_sz   = parse_hex16(val);
        else if (!strcmp(key, "num_banks"))  p->bank_num         = (uint8_t)atoi(val);
    }
    return true;
}

/* -----------------------------------------------------------------------
 * Load
 */
/* Status must not shadow an existing register or ROM (ROM ranges are
 * mapped as IO overlays in the GTK emulator). Legacy profiles are unchanged. */
bool simprofile_console_status_valid(const simprofile_t *p) {
    if(!p->simio_status.enabled) return true;
    if(p->simio_status.bank!=-1 && p->simio_status.bank!=0) return false;
    unsigned a=p->simio_status.addr;
    const profile_io_t *dev[]={&p->simio_tx,&p->simio_rx,&p->via1,&p->via2,&p->acia,&p->bank_reg};
    const unsigned count[]={1,1,16,16,4,1};
    if(p->rom_ctrl.enabled && a==p->rom_ctrl.addr) return false;
    for(unsigned i=0;i<sizeof dev/sizeof dev[0];i++)
        if(dev[i]->enabled && a>=dev[i]->addr && a-dev[i]->addr<count[i]) return false;
    for(unsigned i=0;i<PROFILE_ROM_MAX;i++)
        if(p->rom[i].enabled && a>=p->rom[i].from && a<=p->rom[i].to) return false;
    return true;
}
bool simprofile_load(simprofile_t *p, const char *path) {
    if (!p) { errno = EINVAL; return false; }
    char absolute_path[PROFILE_PATH_CAP];
    if (!profile_absolute_path(absolute_path, sizeof(absolute_path), path))
        return false;
    path = absolute_path;
    FILE *f = fopen(path, "rb");
    if (!f) return false;

    /* Only publish the new profile after a complete, successful load. */
    simprofile_t candidate;
    simprofile_t *dest = p;
    p = &candidate;
    simprofile_defaults(p);
    memcpy(p->filepath, path, strlen(path) + 1);

    const char *gdir = simprofile_global_dir();
    size_t n = strlen(gdir);
    p->is_global = n && strncmp(path, gdir, n) == 0 && path_sep(path[n]);

    char line[1024], section[64] = "";
    int explicit_undoc = -1;
    size_t total = 0;
    unsigned line_no = 0;
    bool ok = true;
    for (;;) {
        /* Read a complete physical line, never parse a truncated fragment.
         * Use binary mode so embedded NUL and CRLF are handled consistently. */
        size_t len = 0;
        int ch;
        while ((ch = fgetc(f)) != EOF) {
            if (++total > 256u * 1024u || ch == 0) { ok = false; break; }
            if (ch == '\n') break;
            if (len == sizeof(line)-1) { ok = false; break; }
            line[len++] = (char)ch;
        }
        if (!ok || ferror(f)) { ok = false; break; }
        if (ch == EOF && len == 0) break;
        line[len] = 0;
        char *s = trim(line);
        if (++line_no == 1 && !strncmp(s,"\xef\xbb\xbf",3)) s = trim(s+3);
        if (*s == '#' || *s == ';' || *s == 0) continue;
        if (*s == '[') {
            size_t count = strlen(s);
            if (count < 3 || s[count-1] != ']' || count-2 >= sizeof(section)) {
                ok = false; break;
            }
            s[count-1] = 0;
            memcpy(section,s+1,count-1);
            continue;
        }

        char *eq = strchr(s, '=');
        if (!eq) { ok = false; break; }
        *eq = 0;
        char *key = trim(s), *val = trim(eq + 1);
        if (!*key || !*section) { ok = false; break; }

        /* Retain forward compatibility with unknown fields, but reject
         * invalid known values rather than silently wrapping or truncating. */
        const char *why = validate_setting(section,key,val);
        if (why) {
            if (!strcmp(why,"Unknown setting")) continue;
            ok = false; break;
        }
        if (!strcmp(section,"profile") && !strcmp(key,"allow_undoc")) {
            explicit_undoc = parse_bool(val); continue;
        }
        if (!apply_setting(p,section,key,val,path)) { ok = false; break; }
    }
    if (fclose(f) != 0) ok = false;
    if (!ok) { errno = EINVAL; return false; }
    if (explicit_undoc >= 0) {
        if (p->cpu_type != PROFILE_CPU_6502 && p->cpu_type != PROFILE_CPU_6502U) {
            errno = EINVAL; return false;
        }
        p->allow_undoc = explicit_undoc;
        p->cpu_type = explicit_undoc ? PROFILE_CPU_6502U : PROFILE_CPU_6502;
    }
    if (!ram_config_valid(&p->sd) || !simprofile_console_status_valid(p)) {
        errno = EINVAL; return false;
    }
    for (int i=0;i<PROFILE_ROM_MAX;i++)
        if (p->rom[i].from>p->rom[i].to) p->rom[i].enabled=false;
    *dest = candidate;
    return true;
}

/* -----------------------------------------------------------------------
 * Save
 */
typedef struct {
    FILE *file;
    char *text;
    size_t len, cap;
    bool comments, failed;
} profile_writer_t;

/* Every format call ends at a line boundary. The clipboard sink prefixes each
 * line, including blank lines, without creating any files. */
static void profile_emit(profile_writer_t *w, const char *fmt, ...) {
    if (w->failed) return;
    va_list ap;
    va_start(ap, fmt);
    if (w->file) {
        if (vfprintf(w->file, fmt, ap) < 0) w->failed = true;
        va_end(ap);
        return;
    }
    char buf[1024];
    int n = vsnprintf(buf, sizeof buf, fmt, ap);
    va_end(ap);
    if (n < 0 || (size_t)n >= sizeof buf) { w->failed = true; return; }
    size_t need = w->len + 2*(size_t)n + 2;
    if (need > w->cap) {
        size_t cap = need + 2048;
        char *next = realloc(w->text, cap);
        if (!next) { w->failed = true; return; }
        w->text = next; w->cap = cap;
    }
    for (int i = 0; i < n; ++i) {
        if (i == 0 || buf[i-1] == '\n') w->text[w->len++] = ';';
        w->text[w->len++] = buf[i];
    }
    w->text[w->len] = 0;
}

static void write_io(profile_writer_t *f, const char *name, const profile_io_t *io) {
    profile_emit(f, "%s_enable = %d\n", name, io->enabled ? 1 : 0);
    if (io->bank == PROFILE_BANK_ALL)
        profile_emit(f, "%s_bank   = -1\n", name);
    else
        profile_emit(f, "%s_bank   = %d\n", name, io->bank);
    profile_emit(f, "%s_addr   = %04X\n\n", name, io->addr);
}

static void write_profile(profile_writer_t *f, const simprofile_t *p) {
    if (!f->comments) profile_emit(f, "; 6502caEd simulator memory map profile\n\n");
    profile_emit(f, "[profile]\n");
    profile_emit(f, "name        = %s\n", p->name);
    profile_emit(f, "description = %s\n", p->description);
    profile_emit(f, "global      = %d\n", p->is_global ? 1 : 0);
    const char *cpu_str[] = {"6502", "6502u", "65c02", "65816"};
    profile_emit(f, "cpu         = %s\n", cpu_str[p->cpu_type & 3]);
    if((p->cpu_type==PROFILE_CPU_6502||p->cpu_type==PROFILE_CPU_6502U) &&
       (f->comments||p->allow_undoc>=0))
        profile_emit(f,"allow_undoc = %d\n",p->allow_undoc>=0?p->allow_undoc:(p->cpu_type==PROFILE_CPU_6502U));
    if(p->speed_hz) profile_emit(f,"speed       = %lu Hz\n",(unsigned long)p->speed_hz);
    else if(f->comments) profile_emit(f,"speed       = inherit\n");
    profile_emit(f,"\n");

    profile_emit(f, "%s ROM ranges (0-%d)\n", f->comments ? "#" : ";", PROFILE_ROM_MAX - 1);
    for (int i = 0; i < PROFILE_ROM_MAX; i++) {
        const profile_rom_t *r = &p->rom[i];
        profile_emit(f, "[rom%d]\n", i);
        profile_emit(f, "enabled  = %d\n", r->enabled ? 1 : 0);
        if (r->bank == PROFILE_BANK_ALL) profile_emit(f, "bank     = -1\n");
        else                             profile_emit(f, "bank     = %d\n",  r->bank);
        profile_emit(f, "from     = %04X\n", r->from);
        profile_emit(f, "to       = %04X\n", r->to);
        profile_emit(f, "rw_bit   = %d\n",   r->rw_bit);
        profile_emit(f, "lock_bit = %d\n\n", r->lock_bit);
    }

    profile_emit(f, "[rom_ctrl]\n");
    profile_emit(f, "enabled = %d\n", p->rom_ctrl.enabled ? 1 : 0);
    if (p->rom_ctrl.bank == PROFILE_BANK_ALL) profile_emit(f, "bank    = -1\n");
    else                                       profile_emit(f, "bank    = %d\n", p->rom_ctrl.bank);
    profile_emit(f, "addr    = %04X\n\n", p->rom_ctrl.addr);

    profile_emit(f, "[io]\n");
    write_io(f, "via1",     &p->via1);
    write_io(f, "via2",     &p->via2);
    write_io(f, "acia",     &p->acia);
    if (f->comments && p->acia_model < 0) profile_emit(f,"acia_model = inherit\n");
    if (p->acia_model >= 0)
        profile_emit(f,"acia_model = %s\n",p->acia_model == ACIA_MODEL_W65C51N ? "w65c51n" :
            p->acia_model == ACIA_MODEL_W65C51S ? "w65c51s" : "generic6551");
    if (f->comments && p->acia_tx_bug < 0) profile_emit(f,"acia_tx_bug = inherit\n");
    if (p->acia_tx_bug >= 0) profile_emit(f,"acia_tx_bug = %d\n",p->acia_tx_bug);
    if (f->comments && p->acia_transport < 0) profile_emit(f,"acia_transport = inherit\n");
    if (p->acia_transport >= 0) profile_emit(f,"acia_transport = %s\n",p->acia_transport ? "serial" : "tcp");
    if (f->comments && !p->acia_tcp_port) profile_emit(f,"acia_tcp_port = inherit\n");
    if (p->acia_tcp_port) profile_emit(f,"acia_tcp_port = %d\n",p->acia_tcp_port);
    if (f->comments && !p->acia_tcp_address[0]) profile_emit(f,"acia_tcp_address = inherit\n");
    if (p->acia_tcp_address[0]) profile_emit(f,"acia_tcp_address = %s\n",p->acia_tcp_address);
    if (f->comments && p->acia_auto_connect < 0) profile_emit(f,"acia_auto_connect = inherit\n");
    if (p->acia_auto_connect >= 0) profile_emit(f,"acia_auto_connect = %d\n",p->acia_auto_connect);
    if (f->comments || p->acia_serial_device[0]) profile_emit(f,"acia_serial_device = %s\n",p->acia_serial_device);
    write_io(f, "simio_tx", &p->simio_tx);
    write_io(f, "simio_rx", &p->simio_rx);
    write_io(f, "simio_status", &p->simio_status);

    profile_emit(f, "[banking]\n");
    profile_emit(f, "enable    = %d\n",   p->bank_reg.enabled ? 1 : 0);
    if (p->bank_reg.bank == PROFILE_BANK_ALL) profile_emit(f, "bank      = -1\n");
    else                                       profile_emit(f, "bank      = %d\n", p->bank_reg.bank);
    profile_emit(f, "addr      = %04X\n", p->bank_reg.addr);
    profile_emit(f, "window    = %04X\n", p->bank_window);
    profile_emit(f, "window_sz = %04X\n", p->bank_window_sz);
    profile_emit(f, "num_banks = %d\n",   p->bank_num);

    /* LCD section */
    profile_emit(f, "\n[lcd]\n");
    profile_emit(f, "enabled    = %d\n", p->lcd.enabled ? 1 : 0);
    profile_emit(f, "bus_width  = %d\n", p->lcd.bus_width);
    profile_emit(f, "cols       = %d\n", p->lcd.cols);
    profile_emit(f, "rows       = %d\n", p->lcd.rows);
    profile_emit(f, "strict     = %d\n", p->lcd.strict ? 1 : 0);
    profile_emit(f, "cgrom      = %s\n", p->lcd.rom == LCD_ROM_A02 ? "a02" : "a00");
    {
        char pb[8];
        lcd_pin_format(&p->lcd.rs, pb, sizeof(pb));
        profile_emit(f, "rs         = %s\n", pb);
        lcd_pin_format(&p->lcd.rw, pb, sizeof(pb));
        profile_emit(f, "rw         = %s\n", pb);
        lcd_pin_format(&p->lcd.e,  pb, sizeof(pb));
        profile_emit(f, "e          = %s\n", pb);
        if (p->lcd.bus_width == 4) {
            /* 4-bit mode: data[0-3] = D4-D7 */
            for (int i = 0; i < 4; i++) {
                lcd_pin_format(&p->lcd.data[i], pb, sizeof(pb));
                profile_emit(f, "d%d         = %s\n", i + 4, pb);
            }
        } else {
            /* 8-bit mode: data[0-7] = D0-D7 */
            for (int i = 0; i < 8; i++) {
                lcd_pin_format(&p->lcd.data[i], pb, sizeof(pb));
                profile_emit(f, "d%d         = %s\n", i, pb);
            }
        }
    }

    /* SD card section */
    profile_emit(f, "\n[sd]\n");
    profile_emit(f, "enabled    = %d\n", p->sd.enabled ? 1 : 0);
    profile_emit(f, "strict     = %d\n", p->sd.strict  ? 1 : 0);
    profile_emit(f, "read_only  = %d\n", p->sd.read_only ? 1 : 0);
    profile_emit(f, "read_us = %lu\n", (unsigned long)p->sd.timing.read_us);
    profile_emit(f, "write_us = %lu\n", (unsigned long)p->sd.timing.write_us);
    profile_emit(f, "erase_us = %lu\n", (unsigned long)p->sd.timing.erase_us);
    profile_emit(f, "max_spi_hz = %lu\n", (unsigned long)p->sd.timing.max_spi_hz);
    profile_emit(f, "card_type  = %s\n",
            p->sd.card_mode == SD_CARD_SDSC ? "sdsc" :
            p->sd.card_mode == SD_CARD_SDHC ? "sdhc" :
            p->sd.card_mode == SD_CARD_SDXC ? "sdxc" : "auto");
    {
        char pb[8];
        spi_pin_format(&p->sd.sck,  pb, sizeof(pb)); profile_emit(f, "sck        = %s\n", pb);
        spi_pin_format(&p->sd.mosi, pb, sizeof(pb)); profile_emit(f, "mosi       = %s\n", pb);
        spi_pin_format(&p->sd.miso, pb, sizeof(pb)); profile_emit(f, "miso       = %s\n", pb);
        spi_pin_format(&p->sd.cs,   pb, sizeof(pb)); profile_emit(f, "cs         = %s\n", pb);
    }
    if(p->sd.ram_bytes) {
        const char *formats[]={"RAW","FAT12","FAT16","FAT32","exFAT"};
        if((unsigned)p->sd.ram_format<=SD_IMAGE_EXFAT)
            profile_emit(f,"ram = %llu KiB %s\n",(unsigned long long)(p->sd.ram_bytes/1024),formats[p->sd.ram_format]);
    } else if (f->comments || p->sd.image_specified || p->sd.image_path[0])
        profile_emit(f, "image      = %s\n", p->sd.image_path);

    if (f->comments) profile_emit(f, "[/profile]\n");
}

char *simprofile_export_comments(const simprofile_t *p) {
    if (!p || strpbrk(p->name, "\r\n") || strpbrk(p->description, "\r\n") ||
        (p->acia_tcp_address[0] && !acia_ipv4_parse(p->acia_tcp_address,NULL)) ||
        strpbrk(p->acia_serial_device, "\r\n") || strpbrk(p->sd.image_path, "\r\n"))
        return NULL;
    profile_writer_t w = {.comments = true};
    write_profile(&w, p);
    if (w.failed) { free(w.text); return NULL; }
    return w.text;
}

/* Shared validation for clipboard and disk profiles. Disk loading ignores
 * unrecognised fields for forward compatibility. */
static bool number_in(const char *s, int radix, long low, long high) {
    if (low >= 0 && s[0]=='-') return false;
    char *end;
    errno = 0;
    long n = strtol(s, &end, radix);
    return !errno && end != s && !*end && n >= low && n <= high;
}
static bool bool_value(const char *s) {
    return !strcmp(s,"0") || !strcmp(s,"1") || !strcasecmp(s,"yes") ||
           !strcasecmp(s,"no") || !strcasecmp(s,"true") || !strcasecmp(s,"false");
}
static bool hex_value(const char *s) {
    /* The .simprofile format uses unprefixed hex (0x is also accepted). */
    return number_in(s,16,0,65535);
}
static bool bank_value(const char *s) {
    return !strcasecmp(s,"all") || number_in(s,10,-1,255);
}
static bool pin_value(const char *s) {
    return strlen(s)==3 && (s[0]=='1'||s[0]=='2') &&
           (toupper((unsigned char)s[1])=='A'||toupper((unsigned char)s[1])=='B') &&
           s[2]>='0' && s[2]<='7';
}
static int rom_section(const char *s) {
    return strlen(s)==4 && !strncmp(s,"rom",3) && s[3]>='0' &&
           s[3]<'0'+PROFILE_ROM_MAX ? s[3]-'0' : -1;
}
static bool known_section(const char *s) {
    return !strcmp(s,"profile") || rom_section(s)>=0 || !strcmp(s,"rom_ctrl") ||
           !strcmp(s,"io") || !strcmp(s,"banking") || !strcmp(s,"lcd") ||
           !strcmp(s,"sd");
}
#define VALID(test, msg) return (test) ? NULL : (msg)
static const char *validate_setting(const char *sec, const char *key, const char *v) {
    if (!strcmp(sec,"profile")) {
        if (!strcmp(key,"name")) { VALID(strlen(v)<64, "Name exceeds 63 bytes"); }
        if (!strcmp(key,"description")) { VALID(strlen(v)<256, "Description exceeds 255 bytes"); }
        if (!strcmp(key,"global") || !strcmp(key,"allow_undoc")) { VALID(bool_value(v), "Expected boolean (0/1, true/false, yes/no)"); }
        if (!strcmp(key,"speed")) { uint32_t hz; VALID(parse_speed(v,&hz),"Unsupported clock: use a fixed menu speed (Hz, kHz or MHz) or inherit"); }
        if (!strcmp(key,"cpu")) {
            VALID(!strcasecmp(v,"6502") || !strcasecmp(v,"6502u") ||
                  !strcasecmp(v,"65c02") || !strcasecmp(v,"65816"), "Unknown CPU type");
        }
    } else if (rom_section(sec)>=0 || !strcmp(sec,"rom_ctrl") || !strcmp(sec,"banking")) {
        bool rom = rom_section(sec)>=0, banking = !strcmp(sec,"banking");
        if ((!banking && !strcmp(key,"enabled")) || (banking && !strcmp(key,"enable"))) {
            VALID(bool_value(v), "Expected boolean");
        }
        if (!strcmp(key,"bank")) { VALID(bank_value(v), "Expected bank -1 (all) or 0-255"); }
        if ((rom && (!strcmp(key,"from") || !strcmp(key,"to"))) ||
            (!rom && !strcmp(key,"addr")) ||
            (banking && (!strcmp(key,"window") || !strcmp(key,"window_sz")))) {
            VALID(hex_value(v), "Expected hexadecimal value 0000-FFFF");
        }
        if (rom && (!strcmp(key,"rw_bit") || !strcmp(key,"lock_bit"))) {
            VALID(number_in(v,10,-1,7), "Expected bit -1 or 0-7");
        }
        if (banking && !strcmp(key,"num_banks")) { VALID(number_in(v,10,0,255), "Expected 0-255 banks"); }
    } else if (!strcmp(sec,"io")) {
        if (!strcmp(key,"simio_status_enable")) { VALID(!strcmp(v,"0")||!strcmp(v,"1"), "Expected 0 or 1"); }
        if (!strcmp(key,"simio_status_bank")) { VALID(!strcmp(v,"-1")||!strcmp(v,"0"), "Console status is bank zero"); }
        const char *devices[]={"via1","via2","acia","simio_tx","simio_rx","simio_status"};
        for (size_t i=0;i<sizeof devices/sizeof devices[0];i++) {
            size_t n=strlen(devices[i]);
            if (strncmp(key,devices[i],n)) continue;
            if (!strcmp(key+n,"_enable")) { VALID(bool_value(v), "Expected boolean"); }
            if (!strcmp(key+n,"_bank")) { VALID(bank_value(v), "Expected bank -1 (all) or 0-255"); }
            if (!strcmp(key+n,"_addr")) { VALID(hex_value(v), "Expected hexadecimal address 0000-FFFF"); }
        }
        if (!strcmp(key,"acia_model")) {
            VALID(!strcasecmp(v,"inherit")||!strcasecmp(v,"generic6551")||
                  !strcasecmp(v,"w65c51s")||!strcasecmp(v,"w65c51n"), "Unknown ACIA model");
        }
        if (!strcmp(key,"acia_tx_bug")) { VALID(!strcasecmp(v,"inherit")||!strcmp(v,"0")||!strcmp(v,"1"), "Expected 0, 1 or inherit"); }
        if (!strcmp(key,"acia_transport")) { VALID(!strcasecmp(v,"inherit")||!strcasecmp(v,"tcp")||!strcasecmp(v,"serial"), "Expected tcp, serial or inherit"); }
        if (!strcmp(key,"acia_tcp_port")) { VALID(!strcasecmp(v,"inherit")||number_in(v,10,1,65535), "Expected TCP port 1-65535 or inherit"); }
        if (!strcmp(key,"acia_tcp_address")) { VALID(!strcasecmp(v,"inherit") || acia_ipv4_parse(v,NULL), "Expected a numeric IPv4 listen address or inherit"); }
        if (!strcmp(key,"acia_auto_connect")) { VALID(!strcasecmp(v,"inherit")||!strcmp(v,"0")||!strcmp(v,"1"), "Expected 0, 1 or inherit"); }
        if (!strcmp(key,"acia_serial_device")) { VALID(strlen(v)<256, "Serial device path exceeds 255 bytes"); }
    } else if (!strcmp(sec,"lcd")) {
        if (!strcmp(key,"enabled")||!strcmp(key,"strict")) { VALID(bool_value(v), "Expected boolean"); }
        if (!strcmp(key,"bus_width")) { VALID(!strcmp(v,"4")||!strcmp(v,"8"), "Expected 4 or 8"); }
        if (!strcmp(key,"cgrom")) { VALID(!strcasecmp(v,"a00")||!strcasecmp(v,"a02"), "Expected a00 or a02"); }
        if (!strcmp(key,"cols")) { VALID(number_in(v,10,1,40), "Expected 1-40 columns"); }
        if (!strcmp(key,"rows")) { VALID(number_in(v,10,1,4), "Expected 1-4 rows"); }
        if (!strcmp(key,"rs")||!strcmp(key,"rw")||!strcmp(key,"e")||
            (strlen(key)==2&&key[0]=='d'&&key[1]>='0'&&key[1]<='7')) {
            VALID(pin_value(v), "Expected pin 1A0 through 2B7");
        }
    } else if (!strcmp(sec,"sd")) {
        if (!strcmp(key,"enabled")||!strcmp(key,"strict")||!strcmp(key,"read_only")) { VALID(bool_value(v), "Expected boolean"); }
        if (!strcmp(key,"read_us")||!strcmp(key,"write_us")) { VALID(number_in(v,10,0,1000000), "Expected 0-1000000 microseconds"); }
        if (!strcmp(key,"erase_us")) { VALID(number_in(v,10,0,10000000), "Expected 0-10000000 microseconds"); }
        if (!strcmp(key,"max_spi_hz")) { VALID(number_in(v,10,0,SD_SPI_HIGH_HZ), "Expected 0-50000000 Hz"); }
        if (!strcmp(key,"card_type")) {
            VALID(!strcasecmp(v,"auto")||!strcasecmp(v,"sdsc")||
                  !strcasecmp(v,"sdhc")||!strcasecmp(v,"sdxc"), "Unknown SD card type");
        }
        if (!strcmp(key,"sck")||!strcmp(key,"mosi")||!strcmp(key,"miso")||!strcmp(key,"cs")) {
            VALID(pin_value(v), "Expected pin 1A0 through 2B7");
        }
        if (!strcmp(key,"ram")) { uint64_t size;sd_image_format_t fmt; VALID(parse_ram(v,&size,&fmt),"Expected e.g. 32 MiB FAT16, or none; max 128 MiB and compatible filesystem"); }
        if (!strcmp(key,"image")) { VALID(strlen(v)<512, "Image path exceeds 511 bytes"); }
    }
    return "Unknown setting";
}
#undef VALID

static void emit_import_error(simprofile_import_error_fn report, void *ud,
                              const char *text, unsigned line,
                              const char *source, const char *message) {
    if (!report) return;
    if (line && (!source || !*source)) {
        const char *p=text;
        for(unsigned i=1;i<line && *p;i++){
            const char *next=strchr(p,'\n');
            p=next?next+1:p+strlen(p);
        }
        size_t len=strcspn(p,"\r\n");
        char excerpt[1024];
        if(len>=sizeof excerpt) len=sizeof excerpt-1;
        memcpy(excerpt,p,len);excerpt[len]=0;
        report(ud,line,excerpt,message);
    } else report(ud,line,source?source:"",message);
}

simprofile_import_status_t simprofile_import_comments(
    const simprofile_t *base, simprofile_t *result, const char *text,
    const char *profile_path, simprofile_import_error_fn report, void *ud) {
    if (!base || !result || !text) return PROFILE_IMPORT_INVALID;
    simprofile_t candidate = *base;
    unsigned errors=0, accepted=0, line_no=0, open_line=0, close_line=0;
    unsigned rom_line[PROFILE_ROM_MAX]={0}, rom_from[PROFILE_ROM_MAX]={0}, rom_to[PROFILE_ROM_MAX]={0};
    unsigned rom_map_line[PROFILE_ROM_MAX]={0};
    unsigned banking_line=0, ram_line=0, image_line=0, sd_geometry_line=0;
    unsigned pin_line[8]={0};
    unsigned cpu_line=0, undoc_line=0;
    int explicit_undoc=-1;
    char pin_text[8][4]={{0}};
    char section[64]="";
#define ISSUE(line, source, message) do { errors++; emit_import_error(report,ud,text,line,source,message); } while (0)
    if (strlen(text)>256*1024) {
        ISSUE(0,"","Clipboard profile exceeds 256 KiB");
        return PROFILE_IMPORT_INVALID;
    }
    for (const char *pos=text; *pos;) {
        const char *end=strchr(pos,'\n');
        if (!end) end=pos+strlen(pos);
        size_t n=(size_t)(end-pos);
        line_no++;
        char raw[1024], buf[1024];
        if (n>=sizeof raw) {
            if (open_line && !close_line) ISSUE(line_no,"","Line exceeds 1023 bytes");
            pos=*end?end+1:end;
            continue;
        }
        memcpy(raw,pos,n); raw[n]=0;
        if(n && raw[n-1]=='\r') raw[n-1]=0;
        memcpy(buf,raw,strlen(raw)+1);
        char *s=trim(buf);
        if (line_no==1 && !strncmp(s,"\xef\xbb\xbf",3)) s=trim(s+3);
        pos=*end?end+1:end;
        bool comment=*s==';';
        if (comment) s=trim(s+1);
        if (comment && !strcmp(s,"[profile]")) {
            if(open_line) {
                ISSUE(line_no,raw,"Multiple profile blocks or nested opening marker; select just one block");
                return PROFILE_IMPORT_INVALID;
            }
            open_line=line_no; strcpy(section,"profile"); continue;
        }
        if (comment && !strcmp(s,"[/profile]")) {
            if (!open_line || close_line) {
                ISSUE(line_no,raw,"Unexpected closing marker");
                return PROFILE_IMPORT_INVALID;
            }
            close_line=line_no; continue;
        }
        if (!open_line || close_line || !*s) continue;
        if (!comment) { ISSUE(line_no,raw,"Profile lines must begin with ;"); continue; }
        if (*s=='#' || *s==';') continue;
        if (*s=='[') {
            size_t len=strlen(s);
            if (len<3 || s[len-1]!=']' || len-2>=sizeof section) {
                ISSUE(line_no,raw,"Malformed section header");
                section[0]=0; continue;
            }
            s[len-1]=0;
            if (!known_section(s+1)) {
                ISSUE(line_no,raw,"Unknown section");
                section[0]=0; continue;
            }
            strcpy(section,s+1); continue;
        }
        char *eq=strchr(s,'=');
        if (!eq || !section[0]) {
            ISSUE(line_no,raw,!section[0]?"Setting outside a recognised section":"Expected key = value");
            continue;
        }
        *eq=0;
        char *key=trim(s), *val=trim(eq+1);
        const char *why=validate_setting(section,key,val);
        if (why) { ISSUE(line_no,raw,why); continue; }
        if(!strcmp(section,"profile")){
            if(!strcmp(key,"allow_undoc")){explicit_undoc=parse_bool(val);undoc_line=line_no;continue;}
            if(!strcmp(key,"cpu"))cpu_line=line_no;
        }
        /* Apply data pin settings only after we know the final bus width. */
        if (!strcmp(section,"lcd") && key[0]=='d' && strlen(key)==2) {
            int idx=key[1]-'0';
            strcpy(pin_text[idx],val); pin_line[idx]=line_no; continue;
        }
        /* Use a temporary copy so a failed path resolution cannot partially
         * change the candidate (including image_specified). */
        simprofile_t next=candidate;
        if (!apply_setting(&next,section,key,val,profile_path)) {
            ISSUE(line_no,raw,"Resolved image path exceeds 511 bytes"); continue;
        }
        if(!strcmp(section,"sd")) {
            if(!strcmp(key,"ram")) ram_line=next.sd.ram_bytes ? line_no:0;
            if(!strcmp(key,"image")) image_line=*val ? line_no:0;
            if(!strcmp(key,"enabled")||!strcmp(key,"card_type")) sd_geometry_line=line_no;
        }
        candidate=next;
        int rom=rom_section(section);
        if(rom>=0){
            rom_line[rom]=line_no;
            if(!strcmp(key,"from")||!strcmp(key,"to")||!strcmp(key,"enabled")||!strcmp(key,"bank")) rom_map_line[rom]=line_no;
            if(!strcmp(key,"from"))rom_from[rom]=line_no;
            if(!strcmp(key,"to"))rom_to[rom]=line_no;
        }
        if (!strcmp(section,"banking")) banking_line=line_no;
        accepted++;
    }
    if (!open_line || !close_line) {
        ISSUE(open_line?open_line:0,"",!open_line?"No ;[profile] opening marker found":"Missing ;[/profile] closing marker");
        return PROFILE_IMPORT_INVALID;
    }
    /* Resolve against the final CPU, independent of field order. Ignore only
     * the invalid permission line when the user requests partial import. */
    if(cpu_line)candidate.allow_undoc=(candidate.cpu_type==PROFILE_CPU_6502)?0:
        (candidate.cpu_type==PROFILE_CPU_6502U)?1:-1;
    if(undoc_line){
        if(candidate.cpu_type!=PROFILE_CPU_6502 && candidate.cpu_type!=PROFILE_CPU_6502U)
            ISSUE(undoc_line,"","allow_undoc is only valid for NMOS 6502");
        else {
            candidate.allow_undoc=explicit_undoc;
            candidate.cpu_type=explicit_undoc?PROFILE_CPU_6502U:PROFILE_CPU_6502;
            accepted++;
        }
    }
    for(int i=0;i<8;i++) if(pin_line[i]){
        if(candidate.lcd.bus_width==4 && i<4){
            ISSUE(pin_line[i],"","4-bit LCD uses d4-d7; d0-d3 ignored");
            continue;
        }
        char key[3]={'d',(char)('0'+i),0};
        apply_setting(&candidate,"lcd",key,pin_text[i],profile_path);
        accepted++;
    }
    for(int i=0;i<PROFILE_ROM_MAX;i++){
        if(rom_line[i] && candidate.rom[i].from>candidate.rom[i].to){
            if(rom_from[i]) ISSUE(rom_from[i],"","ROM start exceeds end; address range unchanged");
            if(rom_to[i]) ISSUE(rom_to[i],"","ROM end precedes start; address range unchanged");
            if(!rom_from[i]&&!rom_to[i]) ISSUE(rom_line[i],"","Existing ROM range is invalid");
            candidate.rom[i].from=base->rom[i].from;
            candidate.rom[i].to=base->rom[i].to;
            if(candidate.rom[i].from>candidate.rom[i].to) candidate.rom[i].enabled=false;
        }
    }
    /* Restore only imported mapping fields involved in a new overlap; other
     * ROM options and unrelated ranges remain importable. Repeat because
     * restoring one range may expose another conflict with the base map. */
    bool restored;
    do {
        restored=false;
        for(int i=0;i<PROFILE_ROM_MAX;i++) for(int j=i+1;j<PROFILE_ROM_MAX;j++){
            profile_rom_t *a=&candidate.rom[i], *b=&candidate.rom[j];
            if(!a->enabled||!b->enabled||
               (a->bank!=-1&&b->bank!=-1&&a->bank!=b->bank)||
               a->from>b->to||b->from>a->to) continue;
            for(int k=i;k<=j;k+=j-i){
                profile_rom_t *r=&candidate.rom[k];
                const profile_rom_t *old=&base->rom[k];
                if(!rom_map_line[k] || (r->enabled==old->enabled && r->bank==old->bank &&
                   r->from==old->from && r->to==old->to)) continue;
                char message[128];
                snprintf(message,sizeof message,"ROM%d overlaps ROM%d; ROM%d mapping unchanged",i,j,k);
                ISSUE(rom_map_line[k],"",message);
                r->enabled=old->enabled; r->bank=old->bank;
                r->from=old->from; r->to=old->to;
                rom_map_line[k]=0;
                restored=true;
            }
        }
    } while(restored);
    if(banking_line && candidate.bank_reg.enabled && candidate.cpu_type!=PROFILE_CPU_65816 &&
       (!candidate.bank_num || !candidate.bank_window_sz ||
        (uint32_t)candidate.bank_window+candidate.bank_window_sz>65536)){
        ISSUE(banking_line,"","Banking requires a nonempty window within 64 KiB and at least one bank; banking settings unchanged");
        candidate.bank_reg=base->bank_reg; candidate.bank_window=base->bank_window;
        candidate.bank_window_sz=base->bank_window_sz; candidate.bank_num=base->bank_num;
    }
    if((ram_line && image_line) || !ram_config_valid(&candidate.sd)) {
        ISSUE(ram_line?ram_line:(sd_geometry_line?sd_geometry_line:open_line),"",
              "RAM card requires enabled SD, compatible card type/format and no disk image; SD card settings unchanged");
        candidate.sd=base->sd;
    }
    if(!simprofile_console_status_valid(&candidate)) {
        ISSUE(open_line,"","Console status address overlaps an enabled device or ROM; console status disabled");
        candidate.simio_status.enabled=false;
    }
    if (!accepted) {
        ISSUE(open_line,"","No valid profile settings to import");
        return PROFILE_IMPORT_INVALID;
    }
    *result=candidate;
    return errors?PROFILE_IMPORT_PARTIAL:PROFILE_IMPORT_OK;
#undef ISSUE
}

bool simprofile_save_as(simprofile_t *p, const char *path) {
    if(!p || !simprofile_console_status_valid(p)) return false;
    if(!ram_config_valid(&p->sd)) return false;
    char absolute_path[PROFILE_PATH_CAP];
    if (!profile_absolute_path(absolute_path, sizeof(absolute_path), path))
        return false;
    path = absolute_path;

    /* Validate before performing any filesystem changes, including mkdir. */
    char dir[PROFILE_PATH_CAP];
    memcpy(dir, path, strlen(path) + 1);
    char *sl = dir + strlen(dir);
    while (sl > dir && !path_sep(sl[-1])) sl--;
    if (sl > dir + 1) {
        sl[-1] = 0;
#ifdef _WIN32
        if (!(sl == dir + 3 && dir[1] == ':'))
#endif
            ensure_dir_recursive(dir);
    }

    FILE *f = fopen(path, "w");
    if (!f) return false;

    profile_writer_t writer = {.file = f};
    write_profile(&writer, p);
    if (fclose(f) != 0 || writer.failed) return false;
    memcpy(p->filepath, path, strlen(path) + 1);
    return true;
}

bool simprofile_save(const simprofile_t *p) {
    if (!p->filepath[0]) return false;
    simprofile_t tmp = *p;
    return simprofile_save_as(&tmp, p->filepath);
}

bool simprofile_delete(const simprofile_t *p) {
    if (!p->filepath[0]) return false;
    return remove(p->filepath) == 0;
}

void simprofile_copy(simprofile_t *dst, const simprofile_t *src) {
    *dst = *src;
    dst->filepath[0] = 0;  /* unsaved copy */
}

/* -----------------------------------------------------------------------
 * Profile discovery
 */
static bool has_suffix(const char *name, const char *suffix) {
    size_t nl = strlen(name), sl = strlen(suffix);
    return nl >= sl && strcmp(name + nl - sl, suffix) == 0;
}

static simprofile_list_t *list_new(void) {
    simprofile_list_t *l = calloc(1, sizeof(*l));
    l->capacity = 16;
    l->items    = calloc(l->capacity, sizeof(simprofile_t *));
    return l;
}

static void list_push(simprofile_list_t *l, simprofile_t *p) {
    if (l->count >= l->capacity) {
        l->capacity *= 2;
        l->items = realloc(l->items, l->capacity * sizeof(simprofile_t *));
    }
    l->items[l->count++] = p;
}

static void scan_dir(simprofile_list_t *list, const char *dir) {
    if (!dir || !*dir) return;
    DIR *d = opendir(dir);
    if (!d) return;
    struct dirent *e;
    while ((e = readdir(d))) {
        if (!has_suffix(e->d_name, ".simprofile")) continue;
        char path[PROFILE_PATH_CAP];
        if (!profile_path_join(path, sizeof(path), dir, e->d_name)) continue;
        simprofile_t *p = calloc(1, sizeof(*p));
        if (simprofile_load(p, path))
            list_push(list, p);
        else
            free(p);
    }
    closedir(d);
}

simprofile_list_t *simprofile_list_load(const char *project_dir) {
    simprofile_list_t *list = list_new();
    scan_dir(list, simprofile_global_dir());
    if (project_dir && strcmp(project_dir, simprofile_global_dir()) != 0)
        scan_dir(list, project_dir);
    return list;
}

void simprofile_list_free(simprofile_list_t *list) {
    if (!list) return;
    for (int i = 0; i < list->count; i++) free(list->items[i]);
    free(list->items);
    free(list);
}

simprofile_t *simprofile_find_default(const char *project_dir) {
    char path[PROFILE_PATH_CAP];
    simprofile_t *p = calloc(1, sizeof(*p));
    if (!p) return NULL;

    /* 1. project default */
    if (profile_path_join(path, sizeof(path), project_dir, "default.simprofile") &&
        simprofile_load(p, path)) return p;

    /* 2. global default */
    if (profile_path_join(path, sizeof(path), simprofile_global_dir(), "default.simprofile") &&
        simprofile_load(p, path)) return p;

    /* 3. first profile in project dir; 4. first global profile. */
    for (int i = 0; i < 2; i++) {
        const char *dir = i == 0 ? project_dir : simprofile_global_dir();
        if (!dir || !*dir) continue;
        /* Copy the directory because simprofile_load also uses the static
         * global-directory buffer. */
        char scan[PROFILE_PATH_CAP];
        if (!profile_path_copy(scan, sizeof(scan), dir)) continue;
        DIR *d = opendir(scan);
        if (!d) continue;
        struct dirent *e;
        while ((e = readdir(d))) {
            if (!has_suffix(e->d_name, ".simprofile")) continue;
            if (!profile_path_join(path, sizeof(path), scan, e->d_name))
                continue;
            if (simprofile_load(p, path)) { closedir(d); return p; }
        }
        closedir(d);
    }

    /* 5. Use a built-in default if no file is available. Only mark it as
     * backed by a file when save_as has actually succeeded. */
    simprofile_defaults(p);
    snprintf(p->name, sizeof(p->name), "Default");
    p->is_global = true;
    if (profile_path_join(path, sizeof(path), simprofile_global_dir(), "default.simprofile"))
        simprofile_save_as(p, path);
    return p;
}

bool simprofile_set_default(simprofile_t *p, const char *project_dir) {
    if (!p) return false;
    char dest[PROFILE_PATH_CAP];
    const char *dir = p->is_global ? simprofile_global_dir() : project_dir;
    if (!dir) dir = simprofile_global_dir();
    if (!profile_path_join(dest, sizeof(dest), dir, "default.simprofile"))
        return false;
    return simprofile_save_as(p, dest);
}

/* -----------------------------------------------------------------------
 * Runtime helpers
 */
/* Returns a description of the first overlapping ROM range pair, or NULL.
 * Caller must not free the returned string (static buffer). */
const char *simprofile_check_overlaps(const simprofile_t *p) {
    static char buf[128];
    for (int i = 0; i < PROFILE_ROM_MAX; i++) {
        if (!p->rom[i].enabled) continue;
        for (int j = i + 1; j < PROFILE_ROM_MAX; j++) {
            if (!p->rom[j].enabled) continue;
            /* Check if banks overlap (either is ALL, or same bank) */
            bool banks_overlap =
                (p->rom[i].bank == PROFILE_BANK_ALL) ||
                (p->rom[j].bank == PROFILE_BANK_ALL) ||
                (p->rom[i].bank == p->rom[j].bank);
            if (!banks_overlap) continue;
            /* Check address overlap */
            if (p->rom[i].from <= p->rom[j].to &&
                p->rom[j].from <= p->rom[i].to) {
                snprintf(buf, sizeof(buf),
                    "ROM%d ($%04X-$%04X) overlaps ROM%d ($%04X-$%04X)",
                    i, p->rom[i].from, p->rom[i].to,
                    j, p->rom[j].from, p->rom[j].to);
                return buf;
            }
        }
    }
    return NULL;
}

void simprofile_reset_locks(simprofile_t *p) {
    for (int i = 0; i < PROFILE_ROM_MAX; i++) {
        p->rom[i].rw_state   = false;
        p->rom[i].lock_state = false;
    }
}

uint8_t simprofile_ctrl_read(const simprofile_t *p) {
    uint8_t val = 0;
    for (int i = 0; i < PROFILE_ROM_MAX; i++) {
        if (!p->rom[i].enabled) continue;
        if (p->rom[i].rw_bit   >= 0 && p->rom[i].rw_bit < 8 && p->rom[i].rw_state)
            val |= (1u << p->rom[i].rw_bit);
        if (p->rom[i].lock_bit >= 0 && p->rom[i].lock_bit < 8 && p->rom[i].lock_state)
            val |= (1u << p->rom[i].lock_bit);
    }
    return val;
}

void simprofile_ctrl_write(simprofile_t *p, uint8_t val) {
    for (int i = 0; i < PROFILE_ROM_MAX; i++) {
        profile_rom_t *r = &p->rom[i];
        if (!r->enabled) continue;
        if (r->lock_state) continue;
        if (r->rw_bit >= 0 && r->rw_bit < 8)
            r->rw_state = (val >> r->rw_bit) & 1;
        if (r->lock_bit >= 0 && r->lock_bit < 8 && ((val >> r->lock_bit) & 1))
            r->lock_state = true;
    }
}

static bool bank_match(int rom_bank, int query_bank) {
    return rom_bank == PROFILE_BANK_ALL || rom_bank == query_bank;
}

bool simprofile_is_rom(const simprofile_t *p, uint16_t addr, int bank) {
    for (int i = 0; i < PROFILE_ROM_MAX; i++) {
        const profile_rom_t *r = &p->rom[i];
        if (!r->enabled) continue;
        if (!bank_match(r->bank, bank)) continue;
        if (addr < r->from || addr > r->to) continue;
        /* ROM read if rw_state == 0 */
        return !r->rw_state;
    }
    return false;
}

bool simprofile_is_ram_overlay(const simprofile_t *p, uint16_t addr, int bank) {
    for (int i = 0; i < PROFILE_ROM_MAX; i++) {
        const profile_rom_t *r = &p->rom[i];
        if (!r->enabled) continue;
        if (!bank_match(r->bank, bank)) continue;
        if (addr < r->from || addr > r->to) continue;
        /* RAM overlay if rw_state == 1 */
        return r->rw_state;
    }
    return false;
}
