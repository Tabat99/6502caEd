/* exFAT 1.00 empty-volume formatter; included by sd.c after its I/O helpers.
 * Based on the public Microsoft exFAT specification:
 * https://learn.microsoft.com/windows/win32/fileio/exfat-specification
 * All on-disk offsets are relative to the partition except PartitionOffset.
 * No host filesystem utilities, device access or mount privileges required. */
#pragma once
#include "exfat_upcase.h"

#define EXFAT_PARTITION_START 2048u
#define EXFAT_FAT_OFFSET 128u
#define EXFAT_ALIGN_SECTORS 2048u

typedef struct {
    uint64_t sectors;
    uint32_t fat_sectors, heap, clusters, spc, bitmap_clusters, upcase_clusters, root;
    uint64_t bitmap_bytes;
    uint8_t cluster_shift;
} exfat_layout_t;

static uint64_t exfat_div_up(uint64_t n, uint64_t d) {
    return n / d + (n % d != 0);
}

static bool exfat_layout(uint64_t bytes, exfat_layout_t *l) {
    if (bytes < (32ULL << 20) || bytes > SD_SDXC_MAX_BYTES || bytes % 512)
        return false;
    memset(l, 0, sizeof(*l));
    l->sectors = bytes / 512 - EXFAT_PARTITION_START;
    if (l->sectors > UINT32_MAX) return false; /* MBR partition length */
    l->cluster_shift = bytes <= (256ULL << 20) ? 3 :
                       bytes <= SD_SDHC_MAX_BYTES ? 6 : 8;
    l->spc = 1u << l->cluster_shift;
    /* Upper bound on FAT entries; extra FAT space is legal. Align heap to 1 MiB. */
    uint64_t max_clusters = l->sectors / l->spc;
    uint64_t fat = exfat_div_up((max_clusters + 2) * 4, 512);
    uint64_t heap = exfat_div_up(EXFAT_FAT_OFFSET + fat, EXFAT_ALIGN_SECTORS)
                    * EXFAT_ALIGN_SECTORS;
    if (heap >= l->sectors || heap > UINT32_MAX || fat > UINT32_MAX) return false;
    l->heap = (uint32_t)heap;
    l->fat_sectors = (uint32_t)fat;
    l->clusters = (uint32_t)((l->sectors - heap) / l->spc);
    if (l->clusters > 0xfffffff5u) return false;
    uint64_t cluster_bytes = (uint64_t)l->spc * 512;
    l->bitmap_bytes = exfat_div_up(l->clusters, 8);
    l->bitmap_clusters = (uint32_t)exfat_div_up(l->bitmap_bytes, cluster_bytes);
    l->upcase_clusters = (uint32_t)exfat_div_up(sizeof sd_exfat_upcase, cluster_bytes);
    l->root = 2 + l->bitmap_clusters + l->upcase_clusters;
    return l->root - 1 <= l->clusters;
}

static void exfat_le64(uint8_t *b, unsigned o, uint64_t v) {
    image_le32(b, o, (uint32_t)v);
    image_le32(b, o + 4, (uint32_t)(v >> 32));
}

static uint32_t exfat_checksum_byte(uint32_t sum, uint8_t value) {
    return ((sum >> 1) | (sum << 31)) + value;
}

static bool exfat_sector(image_target_t *f, uint64_t sector, const uint8_t *buf) {
    return image_target_write(f,sector*512,buf,512);
}

static uint64_t exfat_cluster_sector(const exfat_layout_t *l, uint32_t cluster) {
    return EXFAT_PARTITION_START + (uint64_t)l->heap +
           (uint64_t)(cluster - 2) * l->spc;
}

static bool exfat_write_boot(image_target_t *f, const exfat_layout_t *l) {
    uint8_t b[512] = {0};
    /* Single MBR partition, type 07h. Saturated CHS; LBA is authoritative. */
    b[446+1]=0xfe; b[446+2]=b[446+3]=0xff;
    b[446+4]=0x07; b[446+5]=0xfe; b[446+6]=b[446+7]=0xff;
    image_le32(b,454,EXFAT_PARTITION_START);
    image_le32(b,458,(uint32_t)l->sectors);
    b[510]=0x55; b[511]=0xaa;
    if (!exfat_sector(f,0,b)) return false;
    uint32_t checksum=0;
    for (unsigned sector=0; sector<12; ++sector) {
        memset(b,0,sizeof b);
        if (sector==0) {
            b[0]=0xeb; b[1]=0x76; b[2]=0x90;
            memcpy(b+3,"EXFAT   ",8);
            exfat_le64(b,64,EXFAT_PARTITION_START);
            exfat_le64(b,72,l->sectors);
            image_le32(b,80,EXFAT_FAT_OFFSET);
            image_le32(b,84,l->fat_sectors);
            image_le32(b,88,l->heap);
            image_le32(b,92,l->clusters);
            image_le32(b,96,l->root);
            image_le32(b,100,0x6502caed);
            image_le16(b,104,0x0100);
            b[108]=9; b[109]=l->cluster_shift; b[110]=1; b[111]=0x80;
            b[112]=(uint8_t)(((uint64_t)(l->root-1)*100)/l->clusters);
            b[120]=0xfa; b[121]=0xf4; b[122]=0xeb; b[123]=0xfd;
            b[510]=0x55; b[511]=0xaa;
        } else if(sector<=8) {
            b[510]=0x55; b[511]=0xaa;
        } else if(sector==11) {
            for(unsigned off=0;off<512;off+=4) image_le32(b,off,checksum);
        }
        if (sector<11) {
            for(unsigned off=0;off<512;++off)
                if(sector || (off!=106 && off!=107 && off!=112))
                    checksum=exfat_checksum_byte(checksum,b[off]);
        }
        if(!exfat_sector(f,EXFAT_PARTITION_START+sector,b) ||
           !exfat_sector(f,EXFAT_PARTITION_START+12+sector,b)) return false;
    }
    return true;
}

/* Each metadata allocation is contiguous, but still has an explicit FAT
 * chain; clusters not occupied by metadata remain zero (sparse hole). */
static bool exfat_write_metadata(image_target_t *f, const exfat_layout_t *l,
                                 const char label[11], size_t len) {
    uint8_t b[512]={0};
    uint32_t bitmap_end=1+l->bitmap_clusters, upcase_end=l->root-1;
    for(uint32_t first=0;first<=l->root;first+=128) {
        memset(b,0,sizeof b);
        for(unsigned j=0;j<128 && first+j<=l->root;++j) {
            uint32_t c=first+j;
            uint32_t next = c==0 ? 0xfffffff8u :
                c==1 || c==bitmap_end || c==upcase_end || c==l->root ?
                0xffffffffu : c+1;
            image_le32(b,4*j,next);
        }
        if(!exfat_sector(f,EXFAT_PARTITION_START+EXFAT_FAT_OFFSET+first/128,b))
            return false;
    }
    /* The first root-1 clusters are allocated, all other bits zero. */
    uint32_t allocated=l->root-1;
    for(uint32_t first=0;first<allocated;first+=4096) {
        memset(b,0,sizeof b);
        unsigned count=allocated-first;
        if(count>4096) count=4096;
        memset(b,0xff,count/8);
        if(count%8) b[count/8]=(uint8_t)((1u<<(count%8))-1);
        if(!exfat_sector(f,exfat_cluster_sector(l,2)+first/4096,b)) return false;
    }
    uint32_t upcase_first=bitmap_end+1, checksum=0;
    unsigned words=sizeof sd_exfat_upcase/sizeof sd_exfat_upcase[0];
    for(unsigned first=0;first<words;first+=256) {
        memset(b,0,sizeof b);
        for(unsigned j=0;j<256 && first+j<words;++j) {
            uint16_t v=sd_exfat_upcase[first+j];
            image_le16(b,2*j,v);
            checksum=exfat_checksum_byte(checksum,(uint8_t)v);
            checksum=exfat_checksum_byte(checksum,(uint8_t)(v>>8));
        }
        if(!exfat_sector(f,exfat_cluster_sector(l,upcase_first)+first/256,b))
            return false;
    }
    memset(b,0,sizeof b);
    b[0]=0x83; b[1]=(uint8_t)len;
    for(size_t i=0;i<len;++i) image_le16(b,2+2*(unsigned)i,(uint8_t)label[i]);
    b[32]=0x81; image_le32(b,32+20,2); exfat_le64(b,32+24,l->bitmap_bytes);
    b[64]=0x82; image_le32(b,64+4,checksum);
    image_le32(b,64+20,upcase_first); exfat_le64(b,64+24,sizeof sd_exfat_upcase);
    return exfat_sector(f,exfat_cluster_sector(l,l->root),b);
}

static bool exfat_format(image_target_t *f, uint64_t bytes, const exfat_layout_t *l,
                         const char label[11], size_t len) {
    return image_target_extend(f,bytes) &&
           exfat_write_boot(f,l) && exfat_write_metadata(f,l,label,len);
}
