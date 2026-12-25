/* SPDX-License-Identifier: MIT
 * Copyright (c) 2026 MJD
 */
#ifndef _WIN32
#  ifndef _FILE_OFFSET_BITS
#    define _FILE_OFFSET_BITS 64
#  endif
#endif
/* sd.c — SD card SPI mode 0 emulation
 *
 * Implements the SD SPI command set sufficient for FAT filesystem access:
 *   CMD0, CMD1, CMD6, CMD8, CMD9, CMD10, CMD12, CMD13, CMD16, CMD17, CMD18,
 *   CMD24, CMD25, CMD32/33/38, CMD55, CMD58, CMD59,
 *   ACMD13, ACMD22, ACMD23, ACMD41, ACMD42, ACMD51
 *
 * Timing (strict mode):
 *   Command responses retain their byte-based delay.
 *   Memory reads, write/erase busy and SPI ceilings use configurable
 *   simulated-cycle deadlines; see SD-TIMING.md.
 */
#include "sd.h"
static uint64_t timing_cycles(const sd_t *sd, uint32_t us);
#include <string.h>
#include <stdlib.h>
#include <stdio.h>
#include <sys/stat.h>
#include <stdatomic.h>
#ifdef _WIN32
#include <windows.h>
#include <winioctl.h>
#include <io.h>
#else
#include <fcntl.h>
#include <unistd.h>
#endif
static bool regular_file(FILE *f) {
    struct stat st;
    return f && fstat(fileno(f), &st)==0 && S_ISREG(st.st_mode);
}

/* Reject devices/FIFOs before reading; POSIX nonblocking open avoids FIFO hangs
 * if a path is exchanged between validation and open. */
static FILE *open_image_file(const char *path, bool read_only) {
    struct stat st;
    if (!path || stat(path,&st)!=0 || !S_ISREG(st.st_mode)) return NULL;
#ifdef _WIN32
    FILE *f=fopen(path,read_only?"rb":"r+b");
#else
    int fd=open(path,(read_only?O_RDONLY:O_RDWR)|O_NONBLOCK);
    if(fd<0) return NULL;
    if(fstat(fd,&st)!=0 || !S_ISREG(st.st_mode)) { close(fd); return NULL; }
    FILE *f=fdopen(fd,read_only?"rb":"r+b");
    if(!f) close(fd);
#endif
    if(f && !regular_file(f)) { fclose(f); return NULL; }
    return f;
}

/* Use 64-bit offsets on Windows as well as POSIX. */
static bool image_seek(FILE *fp, uint64_t offset) {
    if (!fp || offset > INT64_MAX) return false;
#ifdef _WIN32
    return _fseeki64(fp, (int64_t)offset, SEEK_SET) == 0;
#else
    return fseeko(fp, (off_t)offset, SEEK_SET) == 0;
#endif
}

/* Preserve full image offsets on 32-bit Windows hosts too. */
static int64_t image_tell(FILE *fp) {
#ifdef _WIN32
    return _ftelli64(fp);
#else
    return (int64_t)ftello(fp);
#endif
}
static int64_t image_size(FILE *fp) {
#ifdef _WIN32
    if (_fseeki64(fp,0,SEEK_END)!=0) return -1;
#else
    if (fseeko(fp,0,SEEK_END)!=0) return -1;
#endif
    return image_tell(fp);
}

/* Copy the already-open stream, not its pathname. Do not publish a successful
 * copy of a shortened or extended image. Restore the caller's stream position. */
static bool copy_image_stream(FILE *in, uint64_t bytes, const char *dest) {
    if (!in || !dest || !*dest || bytes>INT64_MAX) return false;
    if (fflush(in)!=0) return false;
    int64_t pos=image_tell(in);
    if (pos<0) return false;
    int64_t size=image_size(in);
    if (size<0 || (uint64_t)size!=bytes || !image_seek(in,0)) {
        (void)image_seek(in,(uint64_t)pos);
        return false;
    }
    FILE *out=fopen(dest,"wbx");
    bool created=out!=NULL;
    bool ok=created;
    if (created) {
        unsigned char buf[65536];
        for (uint64_t remain=bytes; remain && ok;) {
            size_t n=remain>sizeof(buf)?sizeof(buf):(size_t)remain;
            ok=fread(buf,1,n,in)==n && fwrite(buf,1,n,out)==n;
            remain-=n;
        }
        if (ok) ok=fgetc(in)==EOF && !ferror(in);
        if (fclose(out)!=0) ok=false;
    }
    clearerr(in);
    if (!image_seek(in,(uint64_t)pos)) ok=false;
    if (created && !ok) remove(dest);
    return ok;
}


/* On Windows a seek beyond EOF is not sufficient to guarantee a sparse
 * file. Require NTFS/ReFS sparse support for very large formatted images,
 * rather than filling the host disk synchronously. */
static bool image_extend_zero(FILE *fp, uint64_t size) {
#ifdef _WIN32
    DWORD returned;
    HANDLE handle=(HANDLE)_get_osfhandle(_fileno(fp));
    bool sparse=handle!=INVALID_HANDLE_VALUE &&
        DeviceIoControl(handle,FSCTL_SET_SPARSE,NULL,0,NULL,0,&returned,NULL);
    if (!sparse && size>SD_SDHC_MAX_BYTES) return false;
#endif
    return size && image_seek(fp,size-1) && fputc(0,fp)!=EOF;
}

/* No file or pathname is used for a RAM image. All transfers remain
 * range checked, including erase and partial SDSC blocks. */
static bool card_read(sd_t *sd,uint64_t offset,void *buf,size_t n) {
    if (!sd_inserted(sd) || offset>sd->capacity || n>sd->capacity-offset) return false;
    if (sd->ram) { memcpy(buf,sd->ram+(size_t)offset,n); return true; }
    return image_seek(sd->fp,offset) && fread(buf,1,n,sd->fp)==n;
}
static bool card_write(sd_t *sd,uint64_t offset,const void *buf,size_t n) {
    if (!sd_inserted(sd) || sd->read_only || offset>sd->capacity || n>sd->capacity-offset) return false;
    if (sd->ram) { memcpy(sd->ram+(size_t)offset,buf,n); return true; }
    return image_seek(sd->fp,offset) && fwrite(buf,1,n,sd->fp)==n;
}
static bool card_flush(sd_t *sd) { return sd->ram || (sd->fp && fflush(sd->fp)==0); }

static _Atomic uint64_t ram_reserved;
#ifdef __linux__
/* Read cgroup limits at the process's group and its ancestors. Standard
 * cgroup mount paths only; never accept a source-controlled pathname. */
static void ram_cgroup_limit(uint64_t *available,const char *root,const char *group,
                             const char *max_name,const char *cur_name) {
    if(!group || group[0]!='/' || strstr(group,"..")) return;
    char path[1024], limit_path[1100], current_path[1100];
    int n=snprintf(path,sizeof path,"%s%s",root,group);
    if(n<0 || (size_t)n>=sizeof path) return;
    size_t root_len=strlen(root);
    for(;;) {
        snprintf(limit_path,sizeof limit_path,"%s/%s",path,max_name);
        snprintf(current_path,sizeof current_path,"%s/%s",path,cur_name);
        FILE *max=fopen(limit_path,"r"), *cur=fopen(current_path,"r");
        unsigned long long limit=0, used=0;
        if(max && cur && fscanf(max,"%llu",&limit)==1 && fscanf(cur,"%llu",&used)==1) {
            uint64_t remaining=used<limit?limit-used:0;
            if(remaining<*available) *available=remaining;
        }
        if(max) fclose(max);
        if(cur) fclose(cur);
        if(strlen(path)<=root_len) break;
        char *slash=strrchr(path,'/');
        if(!slash || (size_t)(slash-path)<root_len) break;
        *slash=0;
    }
}
#endif
static uint64_t ram_available(void) {
#ifdef _WIN32
    MEMORYSTATUSEX info={0}; info.dwLength=sizeof info;
    return GlobalMemoryStatusEx(&info) ? (info.ullAvailPhys<info.ullAvailPageFile?info.ullAvailPhys:info.ullAvailPageFile) : 0;
#elif defined(__linux__)
    FILE *f=fopen("/proc/meminfo","r");
    char line[256]; unsigned long long kb=0; uint64_t available=0;
    if(f) { while(fgets(line,sizeof line,f)) {
        if(sscanf(line,"MemAvailable: %llu kB",&kb)==1 && kb<=UINT64_MAX/1024) {
            available=(uint64_t)kb*1024; break;
        }
    } fclose(f); }
    ram_cgroup_limit(&available,"/sys/fs/cgroup","/","memory.max","memory.current");
    ram_cgroup_limit(&available,"/sys/fs/cgroup/memory","/","memory.limit_in_bytes","memory.usage_in_bytes");
    f=fopen("/proc/self/cgroup","r");
    if(f) {
        char group[1024];
        while(fgets(group,sizeof group,f)) {
            char *first=strchr(group,':'), *second=first?strchr(first+1,':'):NULL;
            if(!second) continue;
            *second=0; char *name=first+1,*dir=second+1;
            dir[strcspn(dir,"\r\n")]=0;
            if(!*name) ram_cgroup_limit(&available,"/sys/fs/cgroup",dir,"memory.max","memory.current");
            else if(!strcmp(name,"memory")) ram_cgroup_limit(&available,"/sys/fs/cgroup/memory",dir,"memory.limit_in_bytes","memory.usage_in_bytes");
        }
        fclose(f);
    }
    return available;
#elif defined(_SC_AVPHYS_PAGES)
    long pages=sysconf(_SC_AVPHYS_PAGES),size=sysconf(_SC_PAGESIZE);
    return pages>0 && size>0 && (uint64_t)pages<=UINT64_MAX/(uint64_t)size ?
        (uint64_t)pages*(uint64_t)size : 0;
#else
    return 0; /* fail closed if memory availability cannot be determined */
#endif
}
bool sd_ram_memory_available(uint64_t bytes) {
    uint64_t available=ram_available(), reserved=atomic_load(&ram_reserved);
    return bytes && bytes<=SD_RAM_MAX_BYTES && bytes<=SIZE_MAX &&
        reserved<=SD_RAM_TOTAL_BYTES && bytes<=SD_RAM_TOTAL_BYTES-reserved &&
        available>=128ULL*1024*1024 && bytes<=available/4 &&
        bytes<=available-128ULL*1024*1024;
}
static uint8_t *ram_allocate(uint64_t bytes) {
    if (!sd_ram_memory_available(bytes)) return NULL;
    uint64_t reserved=atomic_load(&ram_reserved);
    do {
        if (reserved>SD_RAM_TOTAL_BYTES || bytes>SD_RAM_TOTAL_BYTES-reserved) return NULL;
    } while(!atomic_compare_exchange_weak(&ram_reserved,&reserved,reserved+bytes));
    uint8_t *ram=calloc(1,(size_t)bytes);
    if(!ram) atomic_fetch_sub(&ram_reserved,bytes);
    return ram;
}
static void ram_release(uint8_t *ram,uint64_t bytes) {
    if(ram) { free(ram); atomic_fetch_sub(&ram_reserved,bytes); }
}

static uint32_t transfer_len(const sd_t *sd) {
    return sd->is_sdhc ? SD_BLOCK_SIZE : sd->block_len;
}

static bool transfer_fits(const sd_t *sd, uint64_t addr) {
    uint32_t len = transfer_len(sd);
    return sd_inserted(sd) && len > 0 && len <= SD_BLOCK_SIZE &&
           addr <= sd->capacity && len <= sd->capacity - addr;
}

/* -------------------------------------------------------------------------
 * CRC helpers
 * ---------------------------------------------------------------------- */

/* CRC7 for SD command/response (polynomial x^7 + x^3 + 1).
 * Returns the transmitted CRC byte, including the required end bit.
 * Known checks:
 *   CMD0 40 00 00 00 00 -> 95
 *   CMD8 48 00 00 01 AA -> 87
 */
static uint8_t crc7(const uint8_t *data, int len) {
    uint8_t crc = 0;

    for (int i = 0; i < len; i++) {
        uint8_t d = data[i];

        for (int b = 0; b < 8; b++) {
            crc <<= 1;

            if ((d ^ crc) & 0x80)
                crc ^= 0x09;

            d <<= 1;
            crc &= 0x7F;
        }
    }

    return (uint8_t)((crc << 1) | 1);
}

/* CRC16-CCITT for SD data blocks (polynomial x^16 + x^12 + x^5 + 1) */
static uint16_t crc16(const uint8_t *data, int len) {
    uint16_t crc = 0;
    for (int i = 0; i < len; i++) {
        crc ^= (uint16_t)data[i] << 8;
        for (int b = 0; b < 8; b++) {
            if (crc & 0x8000) crc = (crc << 1) ^ 0x1021;
            else              crc <<= 1;
        }
    }
    return crc;
}

/* -------------------------------------------------------------------------
 * CSD / CID generation
 * ---------------------------------------------------------------------- */

static void build_csd(sd_t *sd) {
    uint8_t *c = sd->csd;
    memset(c, 0, 16);

    if (sd->is_sdhc) {
        /* CSD version 2.0 (SDHC/SDXC) */
        uint32_t c_size = (uint32_t)((sd->capacity / (512ULL * 1024)) - 1);
        c[0]  = 0x40;           /* CSD_STRUCTURE=1 */
        c[1]  = 0x0E;           /* TAAC */
        c[2]  = 0x00;           /* NSAC */
        c[3]  = sd->high_speed ? 0x5a : 0x32;           /* TRAN_SPEED: default / high speed */
        c[4]  = 0x53;           /* CCC high */
        c[5]  = 0x59;           /* CCC low, READ_BL_LEN=9 (512) */
        c[6]  = 0x00;
        c[7]  = (uint8_t)((c_size >> 16) & 0x3F);
        c[8]  = (uint8_t)((c_size >>  8) & 0xFF);
        c[9]  = (uint8_t)( c_size        & 0xFF);
        c[10] = 0x7F;
        c[11] = 0x80;
        c[12] = 0x0A;
        c[13] = 0x40;
        c[14] = sd->read_only ? 0x10 : 0x00;
        c[15] = crc7(c, 15);
    } else {
        /* CSD version 1.0 (standard SD ≤2GB) */
        /* Calculate C_SIZE, C_SIZE_MULT, READ_BL_LEN for capacity */
        uint8_t read_bl_len = sd->capacity > (1ULL << 30) ? 10 : 9;
        uint8_t c_size_mult = 0;
        uint64_t unit = 1ULL << (read_bl_len + 2);
        while (sd->capacity / unit > 4096 && c_size_mult < 7) {
            ++c_size_mult;
            unit <<= 1;
        }
        uint16_t c_size = (uint16_t)(sd->capacity / unit - 1);

        c[0]  = 0x00;           /* CSD_STRUCTURE=0 */
        c[1]  = 0x26;           /* TAAC */
        c[2]  = 0x00;           /* NSAC */
        c[3]  = sd->high_speed ? 0x5a : 0x32;           /* TRAN_SPEED */
        c[4]  = 0x53;
        c[5]  = 0x50 | read_bl_len;
        c[6]  = 0xE0 | (uint8_t)((c_size >> 10) & 0x03);
        c[7]  = (uint8_t)((c_size >> 2) & 0xFF);
        c[8]  = (uint8_t)((c_size & 0x03) << 6) | 0x3F;
        c[9]  = (uint8_t)((c_size_mult >> 1) & 0x03);
        c[10] = 0x40 | (uint8_t)((c_size_mult & 1) << 7);
        c[11] = 0x00;
        c[12] = 0x02;          /* WRITE_BL_LEN=9 */
        c[13] = 0x60;          /* WRITE_BL_LEN low bits + WRITE_BL_PARTIAL */
        c[14] = sd->read_only ? 0x10 : 0x00;
        c[15] = crc7(c, 15);
    }
}

static void build_cid(sd_t *sd) {
    uint8_t *c = sd->cid;
    memset(c, 0, 16);
    c[0] = 0xAA; /* synthetic simulator manufacturer */
    c[1] = '6'; c[2] = '5';
    memcpy(c + 3, "65SIM", 5);
    c[8] = 0x10; /* product revision 1.0 */
    c[9] = 0; c[10] = 0; c[11] = 0; c[12] = 1; /* serial */
    c[13] = 0x01; c[14] = 0xAA; /* date: October 2026 */
    c[15] = crc7(c, 15);
    (void)sd;
}

/* -------------------------------------------------------------------------
 * Response helpers
 * ---------------------------------------------------------------------- */

static void resp_clear(sd_t *sd) {
    sd->resp_len = 0;
    sd->resp_pos = 0;
}

static void resp_push(sd_t *sd, uint8_t b) {
    if (sd->resp_len < (int)sizeof(sd->resp))
        sd->resp[sd->resp_len++] = b;
}

static void resp_r1(sd_t *sd, uint8_t r1) {
    resp_clear(sd);
    /* NCR: 1 byte of 0xFF before response */
    resp_push(sd, 0xFF);
    resp_push(sd, r1);
}

static void resp_r3(sd_t *sd, uint8_t r1, uint32_t ocr) {
    resp_clear(sd);
    resp_push(sd, 0xFF);
    resp_push(sd, r1);
    resp_push(sd, (ocr >> 24) & 0xFF);
    resp_push(sd, (ocr >> 16) & 0xFF);
    resp_push(sd, (ocr >>  8) & 0xFF);
    resp_push(sd,  ocr        & 0xFF);
}

static void resp_r7(sd_t *sd, uint8_t r1, uint32_t val) {
    resp_r3(sd, r1, val);   /* same structure as R3 */
}

/* Queue a register/data response as R1 + token + data + CRC16. */
static void resp_data(sd_t *sd, uint8_t r1, const uint8_t *data, int len) {
    resp_clear(sd);
    resp_push(sd, 0xFF);            /* NCR */
    resp_push(sd, r1);              /* R1 */
    resp_push(sd, SD_TOKEN_START);  /* data token */
    for (int i = 0; i < len; i++)
        resp_push(sd, data[i]);
    /* CRC16 over exactly the returned data bytes. */
    uint16_t crc = crc16(data, len);
    resp_push(sd, (crc >> 8) & 0xFF);
    resp_push(sd,  crc       & 0xFF);
}

/* SCR and SD Status are deliberately conservative: no security/UHS/CMD23
 * capabilities or guaranteed speed class are advertised by this SPI model. */
static void build_scr(const sd_t *sd, uint8_t scr[8]) {
    memset(scr, 0, 8);
    scr[0] = 0x02; /* SCR structure 0, SD spec 2.0 */
    scr[1] = 0x81; /* erased data reads as 1; one-bit interface */
    if (sd->is_sdxc) scr[2] = 0x80; /* SD_SPEC3 */
}

static void build_sd_status(const sd_t *sd, uint8_t status[64]) {
    memset(status, 0, 64);
    /* DAT_BUS_WIDTH=0; normal rewritable card even if temporarily protected.
     * Report a representative allocation unit, not a certified speed grade. */
    unsigned au = sd->is_sdxc ? 12 : sd->capacity > (512ULL << 20) ? 9 :
                  sd->capacity > (256ULL << 20) ? 8 :
                  sd->capacity > (64ULL << 20) ? 7 :
                  sd->capacity >= (16ULL << 20) ? 4 : 1;
    status[10] = (uint8_t)(au << 4);
    /* ERASE_SIZE/TIMEOUT=0: timing is simulator-configurable, undefined in
     * the register. Do not claim TRIM/DISCARD or other unsupported features. */
}

/* CMD6: check (mode 0) or switch (mode 1). Only group 1 high-speed
 * and default functions in groups 2..6 are supported. */
static void switch_function(sd_t *sd, uint32_t arg) {
    uint8_t status[64] = {0};
    bool change = (arg >> 31) != 0, invalid = false;
    unsigned requested[6], result[6];
    if (arg & 0x7f000000u) {
        resp_r1(sd, SD_R1_PARAM_ERR);
        sd->state = SD_STATE_RESPONSE;
        return;
    }
    for (unsigned i = 0; i < 6; ++i) {
        requested[i] = (arg >> (4*i)) & 15;
        if (requested[i] != 15 && requested[i] > (i == 0 ? 1u : 0u))
            invalid = true;
        unsigned offset = 12 - i*2;
        status[offset] = 0x80; /* function 15 = no influence */
        status[offset+1] = i == 0 ? 3 : 1; /* default and HS / default only */
    }
    for (unsigned i = 0; i < 6; ++i) {
        unsigned current = i == 0 && sd->high_speed ? 1 : 0;
        if (requested[i] != 15 && requested[i] > (i == 0 ? 1u : 0u))
            result[i] = 15;
        else if (requested[i] == 15 || (change && invalid))
            result[i] = current;
        else
            result[i] = requested[i];
        status[16-i/2] |= (uint8_t)(result[i] << ((i & 1)*4));
    }
    /* Synthetic maximum current of 100 mA; zero denotes invalid request. */
    status[1] = invalid ? 0 : 100;
    status[17] = 0; /* version 0: no asynchronous busy functions */
    if (change && !invalid && requested[0] != 15) {
        sd->speed_pending = true;
        sd->pending_high_speed = requested[0] == 1;
    }
    resp_data(sd, SD_R1_READY, status, sizeof status);
    sd->state = SD_STATE_RESPONSE;
}

static bool read_block(sd_t *sd) {
    uint32_t len = transfer_len(sd);
    if (!transfer_fits(sd, sd->byte_addr) || !card_read(sd,sd->byte_addr,sd->block_buf,len)) return false;
    uint16_t crc = crc16(sd->block_buf, (int)len);
    sd->block_buf[len] = (uint8_t)(crc >> 8);
    sd->block_buf[len + 1] = (uint8_t)crc;
    sd->block_pos = 0;
    return true;
}

/* -------------------------------------------------------------------------
 * Command execution
 * ---------------------------------------------------------------------- */

static uint32_t cmd_arg(const uint8_t *buf) {
    return ((uint32_t)buf[1] << 24) | ((uint32_t)buf[2] << 16) |
           ((uint32_t)buf[3] <<  8) |  (uint32_t)buf[4];
}

static void execute_cmd(sd_t *sd) {
    uint8_t cmd  = sd->cmd_buf[0] & 0x3F;

    uint32_t arg = cmd_arg(sd->cmd_buf);
    bool is_acmd = sd->app_cmd && cmd != 0;
    sd->app_cmd = false;

    if ((sd->crc_enabled || cmd == 0 || cmd == 8) &&
        sd->cmd_buf[5] != crc7(sd->cmd_buf, 5)) {
        resp_r1(sd, (sd->initialised ? SD_R1_READY : SD_R1_IDLE) | SD_R1_CRC_ERR);
        sd->state = SD_STATE_RESPONSE;
        return;
    }

    /* ACMD handling */
    if (is_acmd) {
        if (cmd == 41) {
            /* High-capacity cards require the host's HCS capability bit. */
            sd->initialised = sd->initialised || !sd->is_sdhc || (arg & 0x40000000UL) != 0;
            resp_r1(sd, sd->initialised ? SD_R1_READY : SD_R1_IDLE);
            sd->state = SD_STATE_RESPONSE;
            return;
        }
        if (!sd->initialised) {
            resp_r1(sd, SD_R1_IDLE);
            sd->state = SD_STATE_RESPONSE;
            return;
        }
        if (cmd == 23) { /* SET_WR_BLK_ERASE_COUNT: pre-erase hint */
            resp_r1(sd, arg & 0xff800000u ? SD_R1_PARAM_ERR : SD_R1_READY);
        } else if (cmd == 42) { /* SET_CLR_CARD_DETECT; signal is not on SPI bus */
            if (arg > 1) resp_r1(sd, SD_R1_PARAM_ERR);
            else {
                sd->card_detect_pullup = arg != 0;
                resp_r1(sd, SD_R1_READY);
            }
        } else if (cmd == 22) { /* SEND_NUM_WR_BLOCKS */
            uint32_t count = sd->written_blocks;
            uint8_t data[4] = {(uint8_t)(count >> 24), (uint8_t)(count >> 16),
                               (uint8_t)(count >> 8), (uint8_t)count};
            resp_data(sd, SD_R1_READY, data, 4);
        } else if (cmd == 51) { /* SEND_SCR: SD 2.00, one-bit SPI interface */
            uint8_t scr[8]; build_scr(sd, scr);
            resp_data(sd, SD_R1_READY, scr, 8);
        } else if (cmd == 13) { /* SD_STATUS: R2 then 64-byte status data */
            uint8_t data[64]; build_sd_status(sd, data);
            resp_clear(sd);resp_push(sd, 0xFF);resp_push(sd, 0);resp_push(sd, 0);
            resp_push(sd, SD_TOKEN_START);
            for (int i = 0; i < 64; ++i) resp_push(sd, data[i]);
            uint16_t crc = crc16(data, 64);
            resp_push(sd, (uint8_t)(crc >> 8));resp_push(sd, (uint8_t)crc);
        } else {
            resp_r1(sd, SD_R1_ILLEGAL_CMD);
        }
        sd->state = SD_STATE_RESPONSE;
        return;
    }

    if (!sd->initialised && cmd != 0 && cmd != 1 && cmd != 8 && cmd != 55 && cmd != 58 && cmd != 59) {
        resp_r1(sd, SD_R1_IDLE);
        sd->state = SD_STATE_RESPONSE;
        return;
    }

    switch (cmd) {
    case 0:  /* CMD0 GO_IDLE_STATE */
        sd->initialised = false;
        sd->card_detect_pullup = true;
        sd->high_speed = sd->speed_pending = false;
        build_csd(sd);
        sd->block_len = SD_BLOCK_SIZE;
        sd->crc_enabled = false;
        sd->status = 0;
        sd->written_blocks = 0;
        sd->erase_start_valid = sd->erase_end_valid = false;
        sd->multi_read = sd->multi_write = false;
        sd->pending_data_state = SD_STATE_IDLE;
        /* Strict: require 74+ power-up clocks before CMD0 */
        if (sd->strict && sd->powerup_clocks < 74) {
            resp_r1(sd, SD_R1_IDLE | SD_R1_PARAM_ERR);
        } else {
            resp_r1(sd, SD_R1_IDLE);
        }
        sd->state = SD_STATE_RESPONSE;
        break;

    case 1: /* Legacy SEND_OP_COND: supported for the SDSC model only. */
        if (!sd->is_sdhc) sd->initialised = true;
        resp_r1(sd, (sd->initialised ? SD_R1_READY : SD_R1_IDLE) |
                     (sd->is_sdhc ? SD_R1_ILLEGAL_CMD : 0));
        sd->state = SD_STATE_RESPONSE;
        break;

    case 13: /* SEND_STATUS (R2), read and clear sticky error flags. */
        resp_r1(sd, SD_R1_READY);
        resp_push(sd, sd->status);
        sd->status = 0;
        sd->state = SD_STATE_RESPONSE;
        break;

    case 59: /* CRC_ON_OFF, as defined by the SPI protocol. */
        if (arg > 1) resp_r1(sd, (sd->initialised ? 0 : SD_R1_IDLE) | SD_R1_PARAM_ERR);
        else {
            sd->crc_enabled = arg != 0;
            resp_r1(sd, sd->initialised ? 0 : SD_R1_IDLE);
        }
        sd->state = SD_STATE_RESPONSE;
        break;

    case 6: /* SWITCH_FUNC (64-byte status block) */
        switch_function(sd, arg);
        break;

    case 8:  /* CMD8 SEND_IF_COND */
        /* VHS=1 (2.7..3.6V); echo any 8-bit check pattern. */
        if ((arg & 0xffffff00u) == 0x00000100u) {
            resp_r7(sd, sd->initialised ? SD_R1_READY : SD_R1_IDLE, arg & 0xFFF);
        } else {
            resp_r1(sd, SD_R1_ILLEGAL_CMD);
        }
        sd->state = SD_STATE_RESPONSE;
        break;

    case 9:  /* CMD9 SEND_CSD */
        resp_data(sd, SD_R1_READY, sd->csd, 16);
        sd->state = SD_STATE_RESPONSE;
        break;

    case 10: /* CMD10 SEND_CID */
        resp_data(sd, SD_R1_READY, sd->cid, 16);
        sd->state = SD_STATE_RESPONSE;
        break;

    case 12: /* CMD12 STOP_TRANSMISSION */
        sd->multi_read = sd->multi_write = false;
        sd->block_pos = 0;
        sd->pending_data_state = SD_STATE_IDLE;
        resp_r1(sd, sd->initialised ? SD_R1_READY : SD_R1_IDLE);
        sd->state = SD_STATE_RESPONSE;
        break;

    case 16: /* CMD16 SET_BLOCKLEN */
        if (arg >= 1 && arg <= SD_BLOCK_SIZE) {
            /* On SDHC this setting does not change memory transfer size. */
            sd->block_len = arg;
            resp_r1(sd, SD_R1_READY);
        } else {
            resp_r1(sd, SD_R1_PARAM_ERR);
        }
        sd->state = SD_STATE_RESPONSE;
        break;

    case 17: /* CMD17 READ_SINGLE_BLOCK */
    case 18: /* CMD18 READ_MULTIPLE_BLOCK */ {
        uint64_t byte_addr = sd->is_sdhc ? (uint64_t)arg * SD_BLOCK_SIZE
                                          : (uint64_t)arg;
        if (!transfer_fits(sd, byte_addr)) {
            resp_r1(sd, SD_R1_ADDR_ERR);
            sd->state = SD_STATE_RESPONSE;
            break;
        }
        sd->byte_addr = byte_addr;
        sd->multi_read = cmd == 18;
        sd->multi_write = false;
        if (!read_block(sd)) {
            resp_r1(sd, SD_R1_ADDR_ERR);
            sd->state = SD_STATE_RESPONSE;
            sd->multi_read = false;
            break;
        }
        resp_clear(sd);
        resp_push(sd, 0xFF);
        resp_push(sd, SD_R1_READY);
        resp_push(sd, SD_TOKEN_START);
        sd->read_ready = sd->cpu_cycles + timing_cycles(sd, sd->timing.read_us);
        /* Use RESPONSE state to send NCR+R1+token first,
         * then transition to DATA_READ when resp[] is exhausted */
        sd->state = SD_STATE_RESPONSE;
        sd->pending_data_state = SD_STATE_DATA_READ;
        break;
    }

    case 24: /* CMD24 WRITE_BLOCK */
    case 25: /* CMD25 WRITE_MULTIPLE_BLOCK */ {
        uint64_t byte_addr = sd->is_sdhc ? (uint64_t)arg * SD_BLOCK_SIZE
                                          : (uint64_t)arg;
        if (!transfer_fits(sd, byte_addr)) {
            resp_r1(sd, SD_R1_ADDR_ERR);
            sd->state = SD_STATE_RESPONSE;
            break;
        }
        sd->byte_addr = byte_addr;
        sd->multi_write = cmd == 25;
        sd->written_blocks = 0;
        sd->multi_read = false;
        resp_r1(sd, SD_R1_READY);
        sd->block_pos = 0;
        /* Send R1 via RESPONSE state, then move to write-wait */
        sd->pending_data_state = (cmd == 25) ? SD_STATE_MULTI_WRITE
                                             : SD_STATE_DATA_WRITE_WAIT;
        sd->state = SD_STATE_RESPONSE;
        break;
    }

    case 32: /* ERASE_WR_BLK_START */
    case 33: { /* ERASE_WR_BLK_END, inclusive 512-byte sector address */
        uint64_t addr = sd->is_sdhc ? (uint64_t)arg * SD_BLOCK_SIZE : arg;
        if (addr % SD_BLOCK_SIZE || addr >= sd->capacity) {
            resp_r1(sd, SD_R1_ADDR_ERR);
            sd->erase_start_valid = sd->erase_end_valid = false;
            sd->status |= 0x80;
        } else {
            if (cmd == 32) {
                sd->erase_start = addr;sd->erase_start_valid = true;
                sd->erase_end_valid = false;
            } else { sd->erase_end = addr;sd->erase_end_valid = true; }
            resp_r1(sd, SD_R1_READY);
        }
        sd->state = SD_STATE_RESPONSE;
        break;
    }

    case 38: { /* ERASE */
        if (arg != 0) { /* No discard/secure erase command variants. */
            resp_r1(sd, SD_R1_PARAM_ERR);
        } else if (sd->read_only) {
            sd->status |= 0x20;
            resp_r1(sd, SD_R1_PARAM_ERR);
        } else if (!sd->erase_start_valid || !sd->erase_end_valid || sd->erase_end < sd->erase_start) {
            resp_r1(sd, SD_R1_ERASE_SEQ);
        } else {
            sd->erase_offset = sd->erase_start;
            sd->erase_remaining = sd->erase_end - sd->erase_start + SD_BLOCK_SIZE;
            sd->erase_next_cycle = sd->cpu_cycles;
            resp_r1(sd, SD_R1_READY);
            sd->pending_data_state = SD_STATE_BUSY;
            sd->busy_next_state = SD_STATE_IDLE;
            sd->busy_until = sd->cpu_cycles + timing_cycles(sd, sd->timing.erase_us);
        }
        sd->erase_start_valid = sd->erase_end_valid = false;
        sd->state = SD_STATE_RESPONSE;
        break;
    }

    case 55: /* CMD55 APP_CMD */
        sd->app_cmd = true;
        resp_r1(sd, sd->initialised ? SD_R1_READY : SD_R1_IDLE);
        sd->state = SD_STATE_RESPONSE;
        break;

    case 58: /* CMD58 READ_OCR */
        {
            /* Bit 31 = power up complete (only after ACMD41 succeeds)
             * Bit 30 = CCS (card capacity status — SDHC/SDXC)
             * Bits 20-23 = supported voltage range 2.7-3.6V */
            uint32_t ocr = (sd->initialised ? 0x80000000UL : 0) |
                           ((sd->initialised && sd->is_sdhc) ? 0x40000000UL : 0) |
                           0x00FF8000UL;
            uint8_t r1 = sd->initialised ? SD_R1_READY : SD_R1_IDLE;
            resp_r3(sd, r1, ocr);
        }
        sd->state = SD_STATE_RESPONSE;
        break;

    default:
        resp_r1(sd, SD_R1_ILLEGAL_CMD);
        sd->state = SD_STATE_RESPONSE;
        break;
    }
}

/* -------------------------------------------------------------------------
 * Public API
 * ---------------------------------------------------------------------- */

static uint64_t timing_cycles(const sd_t *sd, uint32_t us) {
    return (sd->cpu_hz / 1000000) * us +
           ((sd->cpu_hz % 1000000) * us + 999999) / 1000000;
}

void sd_set_timing(sd_t *sd, const sd_timing_t *timing) {
    sd->timing = *timing;
    if (sd->timing.read_us > 1000000) sd->timing.read_us = 1000000;
    if (sd->timing.write_us > 1000000) sd->timing.write_us = 1000000;
    if (sd->timing.erase_us > 10000000) sd->timing.erase_us = 10000000;
    if (sd->timing.max_spi_hz > SD_SPI_HIGH_HZ) sd->timing.max_spi_hz = SD_SPI_HIGH_HZ;
}

void sd_init(sd_t *sd, uint64_t cpu_hz, bool strict) {
    memset(sd, 0, sizeof(*sd));
    sd->cpu_hz = cpu_hz > 0 ? cpu_hz : 1000000;
    sd->timing = (sd_timing_t)SD_TIMING_DEFAULTS;
    sd->strict = strict;
    sd->miso_byte = 0xFF;
    sd->miso_bit  = 7;
    sd->state = SD_STATE_IDLE;
    sd->block_len = SD_BLOCK_SIZE;
    sd->card_detect_pullup = true;
    sd->cs_last  = true;    /* CS starts high (deselected) */
    sd->sck_last = false;
    sd->resp_pos = sd->resp_len = 0;
}

void sd_reset(sd_t *sd) {
    sd_timing_t timing = sd->timing;
    uint64_t violations = sd->clock_violations;
    bool enabled = sd->enabled;
    bool strict = sd->strict;
    uint64_t hz = sd->cpu_hz;
    bool read_only = sd->read_only;
    uint8_t *ram = sd->ram;
    FILE *fp = sd->fp;
    uint64_t cap = sd->capacity;
    bool sdhc = sd->is_sdhc;
    bool sdxc = sd->is_sdxc;
    int card_mode = sd->card_mode;
    uint32_t block_len = SD_BLOCK_SIZE;
    char path[512];
    memcpy(path, sd->image_path, 512);
    uint8_t csd[16], cid[16];
    memcpy(csd, sd->csd, 16);
    memcpy(cid, sd->cid, 16);

    memset(sd, 0, sizeof(*sd));
    sd->timing = timing;
    sd->clock_violations = violations;
    sd->enabled = enabled;
    sd->strict = strict;
    sd->cpu_hz = hz;
    sd->read_only = read_only;
    sd->fp = fp;
    sd->ram = ram;
    sd->capacity = cap;
    sd->is_sdhc = sdhc;
    sd->is_sdxc = sdxc;
    sd->card_mode = card_mode;
    sd->block_len = block_len;
    memcpy(sd->image_path, path, 512);
    memcpy(sd->csd, csd, 16);
    memcpy(sd->cid, cid, 16);
    if (sd_inserted(sd)) build_csd(sd); /* reset returns to default speed */
    sd->miso_byte     = 0xFF;
    sd->miso_bit      = 7;
    sd->state         = SD_STATE_IDLE;
    sd->block_len     = block_len;
    sd->cs_last       = true;
    sd->powerup_clocks = 0;   /* must see 74+ clocks before CMD0 */
    sd->card_detect_pullup = true;
}

bool sd_card_size_supported(uint64_t bytes, int mode) {
    if (mode < SD_CARD_AUTO || mode > SD_CARD_SDXC ||
        bytes < 2048 || bytes % SD_BLOCK_SIZE) return false;
    if (mode == SD_CARD_SDXC && bytes <= SD_SDHC_MAX_BYTES) return false;
    /* Keep existing forced SDHC images compatible: large ones are labelled
     * SDXC but retain exactly the same block-addressed protocol. */
    bool block = mode == SD_CARD_SDHC || mode == SD_CARD_SDXC ||
                 (mode == SD_CARD_AUTO && bytes > SD_SDSC_MAX_BYTES);
    if (block) return bytes % (512ULL * 1024) == 0 && bytes <= SD_SDXC_MAX_BYTES;
    if (bytes > SD_SDSC_MAX_BYTES) return false;
    uint64_t unit = 1ULL << ((bytes > (1ULL << 30) ? 10 : 9) + 2);
    unsigned mult = 0;
    while (bytes / unit > 4096 && mult < 7) { ++mult; unit <<= 1; }
    return bytes % unit == 0 && bytes / unit <= 4096;
}

const char *sd_card_type_name(const sd_t *sd) {
    return sd->is_sdxc ? "SDXC" : sd->is_sdhc ? "SDHC" : "SDSC";
}

uint32_t sd_spi_limit_hz(const sd_t *sd) {
    uint32_t limit = sd->timing.max_spi_hz;
    if (!limit) return 0; /* preserve explicit disabled clock checking */
    uint32_t card_limit = !sd->initialised ? 400000u :
                         sd->high_speed ? SD_SPI_HIGH_HZ : SD_SPI_DEFAULT_HZ;
    return limit < card_limit ? limit : card_limit;
}

bool sd_open(sd_t *sd, const char *path) {
    if (!path || strlen(path) >= sizeof sd->image_path) return false;
    char saved_path[sizeof sd->image_path];
    strcpy(saved_path,path);
    FILE *f = open_image_file(saved_path,sd->read_only);
    if (!f) return false;
    if (!regular_file(f)) { fclose(f); return false; }
#ifdef _WIN32
    if (_fseeki64(f, 0, SEEK_END) != 0) { fclose(f); return false; }
    int64_t sz = _ftelli64(f);
#else
    if (fseeko(f, 0, SEEK_END) != 0) { fclose(f); return false; }
    int64_t sz = (int64_t)ftello(f);
#endif
    if (sz < 0 || !sd_card_size_supported((uint64_t)sz, sd->card_mode)) {
        fclose(f); return false;
    }
    rewind(f);
    sd_close(sd);
    sd->fp = f;
    sd->capacity = (uint64_t)sz;
    sd->is_sdhc = sd->card_mode == SD_CARD_SDHC || sd->card_mode == SD_CARD_SDXC ||
                  (sd->card_mode == SD_CARD_AUTO && sd->capacity > SD_SDSC_MAX_BYTES);
    sd->is_sdxc = sd->is_sdhc && sd->capacity > SD_SDHC_MAX_BYTES;
    memcpy(sd->image_path, saved_path, strlen(saved_path) + 1);

    sd->image_path[sizeof(sd->image_path) - 1] = 0;
    build_csd(sd);
    build_cid(sd);
    sd_reset(sd);
    return true;
}

/* A mode change reopens the file but must not change the mounted image. */
static bool same_image_file(FILE *a, FILE *b) {
#ifdef _WIN32
    BY_HANDLE_FILE_INFORMATION x,y;
    HANDLE ha=(HANDLE)_get_osfhandle(_fileno(a));
    HANDLE hb=(HANDLE)_get_osfhandle(_fileno(b));
    return ha!=INVALID_HANDLE_VALUE && hb!=INVALID_HANDLE_VALUE &&
        GetFileInformationByHandle(ha,&x) && GetFileInformationByHandle(hb,&y) &&
        x.dwVolumeSerialNumber==y.dwVolumeSerialNumber &&
        x.nFileIndexHigh==y.nFileIndexHigh && x.nFileIndexLow==y.nFileIndexLow;
#else
    struct stat x,y;
    return fstat(fileno(a),&x)==0 && fstat(fileno(b),&y)==0 &&
        x.st_dev==y.st_dev && x.st_ino==y.st_ino;
#endif
}

bool sd_set_read_only(sd_t *sd, bool read_only) {
    if (sd->read_only == read_only) return true;
    if (sd->ram) {
        if (sd->erase_remaining) return false;
        sd->read_only=read_only; sd_reset(sd); return true;
    }
    if (!sd->fp) {
        sd->read_only = read_only;
        return true;
    }

    /* Do not discard data still being erased or a buffered host write. */
    if (sd->erase_remaining || (!sd->read_only && fflush(sd->fp) != 0))
        return false;
    FILE *next=open_image_file(sd->image_path,read_only);
    if (!next) return false;
    int64_t size=image_size(next);
    if (!same_image_file(sd->fp,next) || size<0 ||
        (uint64_t)size!=sd->capacity || !image_seek(next,0)) {
        fclose(next);
        return false;
    }
    fclose(sd->fp);
    sd->fp=next;
    sd->read_only=read_only;
    sd_reset(sd);
    return true;
}

void sd_close(sd_t *sd) {
    if (sd->fp) { fclose(sd->fp); sd->fp = NULL; }
    ram_release(sd->ram,sd->capacity); sd->ram=NULL;
    sd->image_path[0] = '\0';
    sd->capacity = 0;
    sd->is_sdhc = sd->is_sdxc = false;
    sd_reset(sd);
}

bool sd_create(const char *path, uint64_t size_bytes) {
    if (size_bytes < SD_BLOCK_SIZE) return false;
    /* Round to block boundary */
    size_bytes = (size_bytes / SD_BLOCK_SIZE) * SD_BLOCK_SIZE;

    FILE *f = fopen(path, "wbx");
    if (!f) return false;

    /* Write in chunks to avoid huge malloc */
    uint8_t chunk[4096];
    memset(chunk, 0xFF, sizeof(chunk));  /* SD unwritten blocks = 0xFF */
    uint64_t remaining = size_bytes;
    while (remaining > 0) {
        size_t n = (remaining > sizeof(chunk)) ? sizeof(chunk) : (size_t)remaining;
        if (fwrite(chunk, 1, n, f) != n) { fclose(f); remove(path); return false; }
        remaining -= n;
    }
    if (fclose(f)!=0) { remove(path); return false; }
    return true;
}

bool sd_duplicate_image(const char *src, const char *dest) {
    if (!src || !dest) return false;
    FILE *in=open_image_file(src,true);
    if (!in) return false;
    int64_t size=image_size(in);
    bool ok=size>=0 && copy_image_stream(in,(uint64_t)size,dest);
    if (fclose(in)!=0 && ok) { remove(dest); ok=false; }
    return ok;
}

void sd_tick(sd_t *sd) {
    if (!sd->enabled) return;
    sd->cpu_cycles++;
    if (sd->erase_remaining && sd->cpu_cycles >= sd->erase_next_cycle) {
        uint8_t erased[4096]; memset(erased,0xff,sizeof erased);
        size_t n=sd->erase_remaining > sizeof erased ? sizeof erased : (size_t)sd->erase_remaining;
        if (!card_write(sd,sd->erase_offset,erased,n)) {
            sd->status |= 0x04; sd->erase_remaining=0;
        } else {
            sd->erase_offset+=n; sd->erase_remaining-=n;
            if (!sd->erase_remaining && !card_flush(sd)) sd->status |= 0x04;
        }
        sd->erase_next_cycle=sd->cpu_cycles+1024;
    }
}

/* Preserve elapsed simulated time across a host CPU frequency change.
 * Timers are cycle deadlines, not wall-clock timestamps. */
static uint64_t rescale_deadline(uint64_t deadline, uint64_t now,
                                 uint64_t old_hz, uint64_t new_hz) {
    if (deadline <= now) return deadline;
    uint64_t remain=deadline-now, scaled;
    if (remain <= UINT64_MAX/new_hz) {
        uint64_t product=remain*new_hz;
        scaled=product/old_hz+(product%old_hz!=0);
    } else {
        long double exact=(long double)remain*new_hz/old_hz;
        if (exact >= (long double)(UINT64_MAX-now)) return UINT64_MAX;
        scaled=(uint64_t)exact;
        if ((long double)scaled<exact) ++scaled;
    }
    return scaled>UINT64_MAX-now ? UINT64_MAX : now+scaled;
}

void sd_set_cpu_hz(sd_t *sd, uint64_t cpu_hz) {
    uint64_t next=cpu_hz ? cpu_hz : 1000000;
    uint64_t old=sd->cpu_hz ? sd->cpu_hz : 1000000;
    if (old!=next) {
        sd->read_ready=rescale_deadline(sd->read_ready,sd->cpu_cycles,old,next);
        sd->busy_until=rescale_deadline(sd->busy_until,sd->cpu_cycles,old,next);
        sd->erase_next_cycle=rescale_deadline(sd->erase_next_cycle,sd->cpu_cycles,old,next);
        sd->have_sck=false; /* no cross-frequency SCK period measurement */
    }
    sd->cpu_hz=next;
}

int sd_miso(const sd_t *sd) {
    if (!sd->enabled || !sd_inserted(sd) || sd->cs_last || sd->clock_fault)
        return 1;  /* MISO high = no card / idle */

    /* Do not globally force MISO low from busy_until here.
     *
     * SD cards return queued response bytes first, including the
     * CMD24 data-response token, and only then enter busy-low.
     * Busy-low is handled by SD_STATE_BUSY in load_next_miso().
     */
    int bit = (sd->miso_bit < 8) ? sd->miso_bit : 7;
    return (sd->miso_byte >> bit) & 1;
}

/* Load next byte to send on MISO */
static void load_next_miso(sd_t *sd) {
    if (sd->read_waiting) {
        if (sd->strict && sd->cpu_cycles < sd->read_ready) {
            sd->miso_byte = 0xFF;
        } else {
            sd->read_waiting = false;
            sd->miso_byte = SD_TOKEN_START;
        }
        sd->miso_bit = 7;
        return;
    }
    switch (sd->state) {
    case SD_STATE_RESPONSE:
        if (sd->resp_pos < sd->resp_len) {
            bool data_token = sd->pending_data_state == SD_STATE_DATA_READ &&
                sd->resp_pos == sd->resp_len - 1 &&
                sd->resp[sd->resp_pos] == SD_TOKEN_START;
            if (data_token && sd->strict && sd->cpu_cycles < sd->read_ready)
                sd->miso_byte = 0xFF;
            else
                sd->miso_byte = sd->resp[sd->resp_pos++];
        } else if (sd->pending_data_state != SD_STATE_IDLE) {
            /* Transition to next phase */
            sd->state = sd->pending_data_state;
            sd->pending_data_state = SD_STATE_IDLE;
            if (sd->state == SD_STATE_DATA_READ ||
                sd->state == SD_STATE_MULTI_READ) {
                /* Load first byte of block data */
                sd->miso_byte = sd->block_buf[sd->block_pos++];
            } else if (sd->state == SD_STATE_BUSY) {
                /* Write busy — MISO low until done */
                sd->miso_byte = 0x00;
            } else {
                /* Write wait — MISO high, host sends data token */
                sd->miso_byte = 0xFF;
            }
        } else {
            if (sd->speed_pending) {
                sd->high_speed = sd->pending_high_speed;
                sd->speed_pending = false;
                build_csd(sd);
            }
            sd->miso_byte = 0xFF;
            sd->state = SD_STATE_IDLE;
        }
        break;

    case SD_STATE_DATA_READ:
    case SD_STATE_MULTI_READ:
        if (sd->block_pos < (int)transfer_len(sd) + 2) {
            sd->miso_byte = sd->block_buf[sd->block_pos++];
        } else if (sd->multi_read) {
            sd->byte_addr += transfer_len(sd);
            if (read_block(sd)) {
                sd->read_ready = sd->cpu_cycles + timing_cycles(sd, sd->timing.read_us);
                sd->read_waiting = sd->strict && sd->timing.read_us != 0;
                sd->miso_byte = sd->read_waiting ? 0xFF : SD_TOKEN_START;
            } else {
                sd->miso_byte = 0x08; /* data error: out of range/read failure */
                sd->multi_read = false;
                sd->state = SD_STATE_IDLE;
            }
        } else {
            sd->miso_byte = 0xFF;
            sd->state = SD_STATE_IDLE;
        }
        break;

    case SD_STATE_BUSY:
        if (!sd->erase_remaining && (!sd->strict || sd->cpu_cycles >= sd->busy_until)) {
            sd->miso_byte = 0xFF;
            sd->state = sd->busy_next_state;
            sd->busy_next_state = SD_STATE_IDLE;
        } else {
            sd->miso_byte = 0x00;  /* busy = MISO low */
        }
        break;

    default:
        sd->miso_byte = 0xFF;
        break;
    }
    sd->miso_bit = 7;
}

int sd_update(sd_t *sd, bool cs, bool sck, bool mosi) {
    if (!sd->enabled || !sd_inserted(sd)) return 1;

    bool cs_fall  = sd->cs_last  && !cs;   /* CS falling = card selected */
    bool cs_rise  = !sd->cs_last && cs;    /* CS rising  = deselected */
    bool sck_rise = !sd->sck_last && sck;  /* SCK rising = sample MOSI */
    bool sck_fall = sd->sck_last  && !sck; /* SCK falling = shift MISO */

    sd->cs_last  = cs;
    sd->sck_last = sck;

    /* CS rising — deselect, reset bit counter */
    if (cs_rise) {
        sd->have_sck = sd->clock_fault = sd->read_waiting = false;
        sd->speed_pending = false; /* incomplete CMD6 response: no switch */

        sd->bit_count = 0;
        sd->shift_in  = 0;
        bool programming = sd->state == SD_STATE_BUSY ||
                           sd->pending_data_state == SD_STATE_BUSY;
        sd->multi_read = sd->multi_write = false;
        sd->state = programming ? SD_STATE_BUSY : SD_STATE_IDLE;
        sd->busy_next_state = SD_STATE_IDLE;
        sd->pending_data_state = SD_STATE_IDLE;
        sd->cmd_pos = 0;
        resp_clear(sd);
        sd->miso_byte = 0xFF;
        sd->miso_bit  = 7;
        return 1;
    }

    /* Count power-up clocks while the card is deselected.
       SD SPI startup requires at least 74 clock pulses with CS high
       before CMD0 is accepted in strict mode.  This must be done
       before the early CS-high return below. */
    if (sck_rise && cs && sd->powerup_clocks < 74)
        sd->powerup_clocks++;

    /* Card deselected — MISO high */
    if (cs) return 1;

    /* Over-speed transfers fail until CS is released. No wall-clock sleeps. */
    if (sck_rise) {
        uint32_t limit = sd_spi_limit_hz(sd);
        if (sd->strict && limit && sd->have_sck &&
            sd->cpu_cycles - sd->last_sck_cycle <
                (sd->cpu_hz + limit - 1) / limit) {
            if (!sd->clock_fault) sd->clock_violations++;
            sd->clock_fault = true;
        }
        sd->last_sck_cycle = sd->cpu_cycles;
        sd->have_sck = true;
    }
    if (sd->clock_fault) return 1;

    /* CS just selected — reset for new transaction */
    if (cs_fall) {

        sd->bit_count = 0;
        sd->shift_in  = 0;
        /* Load first MISO byte for this transaction */
        if (sd->state == SD_STATE_RESPONSE ||
            sd->state == SD_STATE_DATA_READ ||
            sd->state == SD_STATE_MULTI_READ) {
            /* already have data queued */
        } else if (sd->state == SD_STATE_BUSY) {
            load_next_miso(sd); /* do not report false ready after a CS toggle */
        } else {
            sd->miso_byte = 0xFF;
            sd->miso_bit  = 7;
        }
    }

    /* SPI Mode 0: sample MOSI on rising SCK, shift MISO on falling SCK */
    if (sck_rise) {
        /* Sample MOSI into shift register */
        sd->shift_in = (sd->shift_in << 1) | (mosi ? 1 : 0);
        sd->bit_count++;

        if (sd->bit_count == 8) {
            uint8_t byte = sd->shift_in;
            sd->shift_in = 0;
            sd->bit_count = 0;

            if (sd->multi_read && sd->state == SD_STATE_DATA_READ && byte == 0x4C) {
                sd->cmd_buf[0] = byte;
                sd->cmd_pos = 1;
                sd->state = SD_STATE_CMD;
            } else {
            /* Process received byte based on state */
            switch (sd->state) {
            case SD_STATE_IDLE:
            case SD_STATE_ACMD:
                /* Waiting for command start bit (0x40-0x7F) */
                if ((byte & 0xC0) == 0x40) {
                    sd->cmd_buf[0] = byte;
                    sd->cmd_pos = 1;
                    sd->state = SD_STATE_CMD;
                }
                /* else: discard (could be 0xFF clock-in bytes) */
                break;

            case SD_STATE_CMD:
                sd->cmd_buf[sd->cmd_pos++] = byte;
                if (sd->cmd_pos == SD_CMD_LEN) {
                    execute_cmd(sd);
                    /* Load first response byte.
                     * Set miso_bit=8 so first SCK fall decrements to 7,
                     * giving the host bit7 on the following rise. */
                    if (sd->state == SD_STATE_RESPONSE) {
                        load_next_miso(sd);
                        sd->miso_bit = 8;
                    }
                }
                break;

            case SD_STATE_DATA_WRITE_WAIT:
            case SD_STATE_MULTI_WRITE:
                if ((!sd->multi_write && byte == SD_TOKEN_START) ||
                    (sd->multi_write && byte == SD_TOKEN_START_MBW)) {
                    sd->block_pos = 0;
                    sd->state = SD_STATE_DATA_WRITE;
                } else if (byte == SD_TOKEN_STOP_TRAN && sd->multi_write) {
                    sd->multi_write = false;
                    sd->state = SD_STATE_IDLE;
                    sd->miso_byte = 0xFF;
                } else if (byte == 0x4C && sd->multi_write) {
                    sd->cmd_buf[0] = byte;
                    sd->cmd_pos = 1;
                    sd->state = SD_STATE_CMD;
                }
                break;

            case SD_STATE_DATA_WRITE: {
                uint32_t len = transfer_len(sd);
                if (sd->block_pos < (int)len + 2)
                    sd->block_buf[sd->block_pos++] = byte;
                if (sd->block_pos == (int)len + 2) {
                    uint16_t recv_crc = ((uint16_t)sd->block_buf[len] << 8) |
                                         sd->block_buf[len + 1];
                    bool crc_ok = !sd->crc_enabled || recv_crc == crc16(sd->block_buf, (int)len);
                    bool written = false;
                    resp_clear(sd);
                    if (!crc_ok) {
                        resp_push(sd, SD_DATA_CRC_ERR);
                    } else if (sd->read_only || !transfer_fits(sd, sd->byte_addr) ||
                               !card_write(sd,sd->byte_addr,sd->block_buf,len) ||
                               !card_flush(sd)) {
                        sd->status |= sd->read_only ? 0x20 : 0x04;
                        resp_push(sd, SD_DATA_WRITE_ERR);
                    } else {
                        resp_push(sd, SD_DATA_ACCEPTED);
                        sd->byte_addr += len;
                        ++sd->written_blocks;
                        written = true;
                    }
                    sd_state_t next = sd->multi_write ? SD_STATE_MULTI_WRITE : SD_STATE_IDLE;
                    sd->pending_data_state = next;
                    if (written && sd->strict) {
                        sd->pending_data_state = SD_STATE_BUSY;
                        sd->busy_next_state = next;
                        sd->busy_until = sd->cpu_cycles + timing_cycles(sd, sd->timing.write_us);
                    }
                    sd->state = SD_STATE_RESPONSE;
                    load_next_miso(sd);
                    sd->miso_bit = 8;
                }
                break;
            }

            default:
                break;
            }
            }
        }
    }

    if (sck_fall) {
        /* Advance MISO to next bit position */
        if (sd->miso_bit > 0) {
            sd->miso_bit--;
        } else {
            load_next_miso(sd);
        }
    }

    return sd_miso(sd);
}

/* New-image formatter: two FATs, 512-byte sectors, superfloppy layout. */
typedef struct {
    uint32_t total, fat, clusters, data;
    uint16_t reserved, roots;
    uint8_t spc;
} image_layout_t;

static bool image_layout(uint64_t bytes, sd_image_format_t fmt, image_layout_t *l) {
    if (bytes < 512 || bytes % 512 || bytes / 512 > UINT32_MAX) return false;
    memset(l, 0, sizeof(*l));
    l->total = (uint32_t)(bytes / 512);
    if (fmt == SD_IMAGE_RAW) return true;
    if (fmt < SD_IMAGE_FAT12 || fmt > SD_IMAGE_FAT32) return false;
    unsigned bits = fmt == SD_IMAGE_FAT12 ? 12 : fmt == SD_IMAGE_FAT16 ? 16 : 32;
    unsigned first_spc = 1;
    if (bits == 32) {
        if (bytes >= 32ULL * 1024 * 1024 * 1024) first_spc = 64;
        else if (bytes >= 8ULL * 1024 * 1024 * 1024) first_spc = 16;
        else if (bytes >= 1024ULL * 1024 * 1024) first_spc = 8;
    }
    for (unsigned spc = first_spc; spc <= 64; spc *= 2) {
        uint32_t reserved = bits == 32 ? 32 : 1;
        uint32_t roots = bits == 32 ? 0 : (bits == 12 ? 224 : 512);
        uint32_t rootsecs = (roots * 32 + 511) / 512;
        uint32_t fat = 1, clusters = 0;
        /* FAT size only grows, so this converges without oscillation. */
        for (int iter = 0; iter < 32; iter++) {
            uint64_t overhead = reserved + 2ULL * fat + rootsecs;
            if (overhead >= l->total) break;
            clusters = (uint32_t)((l->total - overhead) / spc);
            uint32_t needed = (uint32_t)(((uint64_t)(clusters + 2) * bits + 4095) / 4096);
            if (needed <= fat) break;
            fat = needed;
        }
        if (bits == 16 && spc == 64 && clusters > 65518 && clusters < 66000) {
            reserved += (clusters - 65518) * spc;
            clusters = (l->total - reserved - 2 * fat - rootsecs) / spc;
        }
        bool valid = bits == 12 ? clusters >= 16 && clusters < 4085 :
                     bits == 16 ? clusters >= 4085 && clusters <= 65518 :
                                  clusters >= 65525 && clusters <= 0x0ffffff5;
        if (!valid || reserved > 65535 || (bits != 32 && fat > 65535)) continue;
        l->reserved = (uint16_t)reserved; l->roots = (uint16_t)roots;
        l->fat = fat; l->clusters = clusters; l->spc = (uint8_t)spc;
        l->data = reserved + 2 * fat + rootsecs;
        return true;
    }
    return false;
}

static void image_le16(uint8_t *b, unsigned o, uint16_t v) {
    b[o] = (uint8_t)v; b[o+1] = (uint8_t)(v >> 8);
}
static void image_le32(uint8_t *b, unsigned o, uint32_t v) {
    image_le16(b, o, (uint16_t)v); image_le16(b, o+2, (uint16_t)(v >> 16));
}
typedef struct { FILE *fp; uint8_t *ram; uint64_t bytes; } image_target_t;
static bool image_target_write(image_target_t *f,uint64_t offset,const void *buf,size_t n) {
    if(offset>f->bytes || n>f->bytes-offset) return false;
    if(f->ram) { memcpy(f->ram+(size_t)offset,buf,n); return true; }
    return image_seek(f->fp,offset) && fwrite(buf,1,n,f->fp)==n;
}
static bool image_target_extend(image_target_t *f,uint64_t bytes) {
    return bytes==f->bytes && (f->ram || image_extend_zero(f->fp,bytes));
}
static bool image_sector(image_target_t *f, uint32_t sector, const uint8_t *b) {
    return image_target_write(f,(uint64_t)sector*512,b,512);
}

#include "sd_exfat.h"

bool sd_image_format_supported(uint64_t bytes, sd_image_format_t fmt) {
    if (fmt == SD_IMAGE_EXFAT) {
        exfat_layout_t l;
        return exfat_layout(bytes, &l);
    }
    image_layout_t l;
    return image_layout(bytes, fmt, &l);
}

typedef struct {
    image_layout_t l;
    exfat_layout_t exfat;
    char vol[11];
    size_t len;
} image_format_plan_t;

/* Validate everything before opening or altering an image. */
static bool image_format_plan(uint64_t bytes, sd_image_format_t fmt,
                              const char *label, image_format_plan_t *plan) {
    memset(plan, 0, sizeof(*plan));
    if (fmt == SD_IMAGE_EXFAT ? !exfat_layout(bytes, &plan->exfat) :
                               !image_layout(bytes, fmt, &plan->l)) return false;
    memset(plan->vol, ' ', sizeof(plan->vol));
    if (!label || !*label) label = "NO NAME";
    plan->len = strlen(label);
    if (plan->len > sizeof(plan->vol)) return false;
    for (size_t i = 0; i < plan->len; ++i) {
        unsigned char c = (unsigned char)label[i];
        if (c < 32 || c > 126 || strchr("\"*+,./:;<=>?[\\]|", c)) return false;
        plan->vol[i] = (char)(c >= 'a' && c <= 'z' ? c - 'a' + 'A' : c);
    }
    return true;
}

static bool image_write_format(image_target_t *f, uint64_t bytes, sd_image_format_t fmt,
                               const image_format_plan_t *plan) {
    image_layout_t l = plan->l;
    const char *vol = plan->vol;
    bool ok = true;
    uint8_t b[512] = {0};
    if (fmt == SD_IMAGE_EXFAT) {
        ok = exfat_format(f, bytes, &plan->exfat, vol, plan->len);
    } else if (fmt == SD_IMAGE_RAW) {
        memset(b, 255, sizeof(b));
        if(f->ram) memset(f->ram,255,(size_t)bytes);
        else for (uint64_t left=bytes;ok && left;left-=512)
            ok = fwrite(b,1,512,f->fp)==512;
    } else {
        /* Extending a new file yields zero-filled unused sectors. */
        ok = image_target_extend(f, bytes);
        b[0] = 0xeb; b[1] = fmt == SD_IMAGE_FAT32 ? 0x58 : 0x3c; b[2] = 0x90;
        memcpy(b+3, "6502caEd", 8); image_le16(b,11,512); b[13]=l.spc;
        image_le16(b,14,l.reserved); b[16]=2; image_le16(b,17,l.roots);
        image_le16(b,19,l.total < 65536 ? (uint16_t)l.total : 0); b[21]=0xf8;
        image_le16(b,22,fmt == SD_IMAGE_FAT32 ? 0 : (uint16_t)l.fat);
        image_le16(b,24,32); image_le16(b,26,64);
        image_le32(b,32,l.total >= 65536 ? l.total : 0);
        unsigned ext = fmt == SD_IMAGE_FAT32 ? 64 : 36;
        b[ext]=0x80; b[ext+2]=0x29; image_le32(b,ext+3,0x6502caed);
        memcpy(b+ext+7,vol,11);
        memcpy(b+ext+18,fmt == SD_IMAGE_FAT12 ? "FAT12   " :
                             fmt == SD_IMAGE_FAT16 ? "FAT16   " : "FAT32   ",8);
        if (fmt == SD_IMAGE_FAT32) {
            image_le32(b,36,l.fat); image_le32(b,44,2);
            image_le16(b,48,1); image_le16(b,50,6);
        }
        /* Valid non-bootable stub: interrupts off, halt, loop. */
        b[ext+26]=0xfa; b[ext+27]=0xf4; b[ext+28]=0xeb; b[ext+29]=0xfd;
        b[510]=0x55; b[511]=0xaa;
        ok = ok && image_sector(f,0,b);
        if (fmt == SD_IMAGE_FAT32) {
            ok = ok && image_sector(f,6,b);
            memset(b,0,512); image_le32(b,0,0x41615252);
            image_le32(b,484,0x61417272); image_le32(b,488,l.clusters-1);
            image_le32(b,492,3); image_le32(b,508,0xaa550000);
            ok = ok && image_sector(f,1,b) && image_sector(f,7,b);
        }
        memset(b,0,512);
        if (fmt == SD_IMAGE_FAT12) { b[0]=0xf8; b[1]=b[2]=0xff; }
        else if (fmt == SD_IMAGE_FAT16) {
            image_le16(b,0,0xfff8); image_le16(b,2,0xffff);
        } else {
            image_le32(b,0,0x0ffffff8); image_le32(b,4,0xffffffff);
            image_le32(b,8,0x0fffffff); /* allocated root cluster */
        }
        ok = ok && image_sector(f,l.reserved,b) && image_sector(f,l.reserved+l.fat,b);
        memset(b,0,512); memcpy(b,vol,11); b[11]=8;
        uint32_t root = fmt == SD_IMAGE_FAT32 ? l.data : l.reserved+2*l.fat;
        ok = ok && image_sector(f,root,b);
    }
    return ok && (f->ram || fflush(f->fp)==0);
}

bool sd_create_formatted(const char *path, uint64_t bytes,
                         sd_image_format_t fmt, const char *label) {
    image_format_plan_t plan;
    if (!path || !*path || !image_format_plan(bytes, fmt, label, &plan))
        return false;
    /* Exclusive create: never truncate an existing image or attached card. */
    FILE *f = fopen(path, "wbx");
    if (!f) return false;
    image_target_t target={f,NULL,bytes};
    bool ok = image_write_format(&target, bytes, fmt, &plan);
    if (fclose(f) != 0) ok = false;
    if (!ok) remove(path);
    return ok;
}

/* Logical wipe of the currently open regular file. Truncating and extending
 * avoids writing gigabytes of zeroes and does not follow a changed pathname.
 * This is not secure erasure. The original size is preserved on success. */
static bool image_clear_zero(FILE *f, uint64_t bytes) {
#ifdef _WIN32
    DWORD returned;
    HANDLE handle = (HANDLE)_get_osfhandle(_fileno(f));
    bool sparse = handle != INVALID_HANDLE_VALUE &&
        DeviceIoControl(handle, FSCTL_SET_SPARSE, NULL, 0, NULL, 0, &returned, NULL);
    if (!sparse && bytes > SD_SDHC_MAX_BYTES) return false;
    if (_chsize_s(_fileno(f), 0) != 0) return false;
    return image_seek(f, bytes - 1) && fputc(0, f) != EOF && fflush(f) == 0;
#else
    int fd = fileno(f);
    return ftruncate(fd, 0) == 0 && ftruncate(fd, (off_t)bytes) == 0;
#endif
}

static bool mounted_clear_ready(sd_t *sd) {
    return sd_inserted(sd) && !sd->read_only && !sd->erase_remaining && sd->capacity &&
        (sd->ram || (regular_file(sd->fp) && fflush(sd->fp)==0 && image_seek(sd->fp,0)));
}

static bool mounted_rebuild(sd_t *sd, sd_image_format_t fmt,
                             const image_format_plan_t *plan) {
    if (!mounted_clear_ready(sd)) return false;
    image_target_t target={sd->fp,sd->ram,sd->capacity};
    bool ok=true;
    if(sd->ram) memset(sd->ram,0,(size_t)sd->capacity);
    else ok=image_clear_zero(sd->fp,sd->capacity);
    if(ok && plan) ok=image_write_format(&target,sd->capacity,fmt,plan);
    if(ok && sd->fp) ok=image_seek(sd->fp,0);
    if (!ok) {
        /* A failed destructive operation can leave a partial image. Do not
         * continue emulating it as a healthy card. */
        sd_close(sd);
        return false;
    }
    sd_reset(sd);
    return true;
}

bool sd_wipe(sd_t *sd) {
    return mounted_rebuild(sd, SD_IMAGE_RAW, NULL);
}

bool sd_format_mounted(sd_t *sd, sd_image_format_t fmt, const char *label) {
    image_format_plan_t plan;
    if (!sd || fmt == SD_IMAGE_RAW ||
        !image_format_plan(sd->capacity, fmt, label, &plan)) return false;
    return mounted_rebuild(sd, fmt, &plan);
}

/* Make the complete new image before replacing the current card. */
bool sd_open_ram(sd_t *sd,uint64_t bytes,sd_image_format_t fmt,const char *label) {
    image_format_plan_t plan;
    if(!sd || !sd_card_size_supported(bytes,sd->card_mode) ||
       !image_format_plan(bytes,fmt,label,&plan)) return false;
    uint8_t *ram=ram_allocate(bytes);
    if(!ram) return false;
    image_target_t target={NULL,ram,bytes};
    if(!image_write_format(&target,bytes,fmt,&plan)) { ram_release(ram,bytes); return false; }
    sd_close(sd);
    sd->ram=ram; sd->capacity=bytes;
    sd->is_sdhc=sd->card_mode==SD_CARD_SDHC || sd->card_mode==SD_CARD_SDXC ||
        (sd->card_mode==SD_CARD_AUTO && bytes>SD_SDSC_MAX_BYTES);
    sd->is_sdxc=sd->is_sdhc && bytes>SD_SDHC_MAX_BYTES;
    build_csd(sd); build_cid(sd); sd_reset(sd);
    return true;
}
/* Exclusive export; never replaces an existing host image. */
bool sd_save_mounted(const sd_t *sd,const char *dest) {
    if(!sd_inserted(sd) || !dest || !*dest || sd->erase_remaining) return false;
    if(!sd->ram) return copy_image_stream(sd->fp,sd->capacity,dest);
#ifdef _WIN32
    FILE *out=fopen(dest,"wbx");
#else
    int fd=open(dest,O_WRONLY|O_CREAT|O_EXCL,0600);
    if(fd<0) return false;
    FILE *out=fdopen(fd,"wb");
    if(!out) {close(fd);remove(dest);return false;}
#endif
    if(!out) return false;
    bool ok=fwrite(sd->ram,1,(size_t)sd->capacity,out)==sd->capacity;
    if(fclose(out)!=0) ok=false;
    if(!ok) remove(dest);
    return ok;
}
