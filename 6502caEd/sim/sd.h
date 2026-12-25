#pragma once
#include <stdint.h>
/* Card-mode override; values 0..2 retain their existing profile meanings. */
typedef enum {
    SD_CARD_AUTO = 0, SD_CARD_SDSC = 1, SD_CARD_SDHC = 2, SD_CARD_SDXC = 3
} sd_card_mode_t;
#define SD_SDSC_MAX_BYTES (2ULL << 30)
#define SD_SDHC_MAX_BYTES (32ULL << 30)
#define SD_SDXC_MAX_BYTES (2ULL << 40)
#define SD_SPI_DEFAULT_HZ 25000000u
#define SD_SPI_HIGH_HZ 50000000u
/* Representative simulation presets, independent of card capacity. */
typedef struct {
    uint32_t read_us, write_us, erase_us, max_spi_hz;
} sd_timing_t;
#define SD_TIMING_DEFAULTS {100, 2000, 10000, 25000000}

/* sd.h — SD card SPI mode emulation
 *
 * Emulates an SD/SDHC/SDXC card in SPI mode 0 (CPOL=0, CPHA=0).
 * The host bit-bangs SCK/MOSI/CS; this module tracks the SPI
 * state machine and responds on MISO.
 *
 * Timing model:
 *   cpu_hz     — host CPU frequency (for strict timing)
 *   cpu_cycles — incremented by sd_tick() each CPU cycle
 *   strict     — when true, power-up clock and write-busy timing is enforced
 *   CRC checks — mandatory for CMD0/CMD8; CMD59 controls other command/data CRCs
 *
 * Card image:
 *   Backed by a file on disk. SDSC transfers are 1..512 bytes;
 *   SDHC/SDXC memory transfers are always 512 bytes.
 *   Supports SDSC and block-addressed SDHC/SDXC (up to 2 TiB).
 */
#include <stdbool.h>
#include <stdio.h>

/* SD command frame is 6 bytes: start(1) cmd(1) arg(4) crc(1) */
#define SD_CMD_LEN      6
#define SD_BLOCK_SIZE   512

/* R1 response bits */
#define SD_R1_IDLE          0x01
#define SD_R1_ERASE_RESET   0x02
#define SD_R1_ILLEGAL_CMD   0x04
#define SD_R1_CRC_ERR       0x08
#define SD_R1_ERASE_SEQ     0x10
#define SD_R1_ADDR_ERR      0x20
#define SD_R1_PARAM_ERR     0x40
#define SD_R1_READY         0x00

/* Data token for single/multiple block read */
#define SD_TOKEN_START      0xFE
#define SD_TOKEN_START_MBW  0xFC  /* multiple block write */
#define SD_TOKEN_STOP_TRAN  0xFD  /* stop multiple write */

/* Data response token bits */
#define SD_DATA_ACCEPTED    0x05
#define SD_DATA_CRC_ERR     0x0B
#define SD_DATA_WRITE_ERR   0x0D

/* Internal state machine states */
typedef enum {
    SD_STATE_IDLE,              /* waiting for CS low */
    SD_STATE_CMD,               /* receiving command bytes */
    SD_STATE_NCR,               /* command processing delay (1-8 bytes) */
    SD_STATE_RESPONSE,          /* sending response bytes */
    SD_STATE_DATA_TOKEN,        /* sending data token before block */
    SD_STATE_DATA_READ,         /* sending block data + CRC */
    SD_STATE_DATA_WRITE_WAIT,   /* waiting for host write token */
    SD_STATE_DATA_WRITE,        /* receiving block data from host */
    SD_STATE_BUSY,              /* busy after write (DO low) */
    SD_STATE_ACMD,              /* next command is ACMD (after CMD55) */
    SD_STATE_MULTI_READ,        /* CMD18 multiple block read in progress */
    SD_STATE_MULTI_WRITE,       /* CMD25 multiple block write in progress */
} sd_state_t;

typedef struct {
    /* Configuration */
    bool        enabled;
    sd_timing_t timing;
    uint64_t read_ready, last_sck_cycle;
    bool read_waiting, have_sck, clock_fault;
    uint64_t clock_violations;
    bool        strict;         /* enforce timing; CRC checking is controlled by CMD59 */
    bool        is_sdhc;        /* true for block-addressed SDHC or SDXC */
    bool        is_sdxc;        /* capacity exceeds 32 GiB */
    int         card_mode;      /* sd_card_mode_t; kept numeric for compatibility */
    bool        high_speed;     /* CMD6 function group 1, function 1 */
    bool        speed_pending;  /* apply only after full switch-status block */
    bool        pending_high_speed;
    uint64_t    capacity;       /* card size in bytes */
    uint64_t    cpu_hz;         /* host CPU frequency */
    uint64_t    cpu_cycles;     /* cycles elapsed (from sd_tick) */

    /* Card image file */
    bool        read_only;      /* Preserved by reset and enforced by SPI writes. */
    uint8_t    *ram;            /* owned in-memory image, NULL for disk */
    FILE       *fp;             /* open file handle, NULL if no card */
    char        image_path[512];

    /* SPI bit-bang state */
    bool        cs_last;        /* previous CS state */
    bool        sck_last;       /* previous SCK state */
    uint8_t     shift_in;       /* byte being assembled from MOSI */
    int         bit_count;      /* bits received in current byte (0-7) */
    uint8_t     miso_byte;      /* current byte being sent on MISO */
    int         miso_bit;       /* which bit of miso_byte is next (7 downto 0) */

    /* Command reception */
    uint8_t     cmd_buf[SD_CMD_LEN];
    int         cmd_pos;        /* bytes received into cmd_buf */

    /* Response queue — 64-byte registers plus framing and CRC */
    uint8_t     resp[96];   /* R1 + token + up to 64 bytes + CRC16 */
    int         resp_len;
    int         resp_pos;

    /* State machine */
    sd_state_t  state;
    bool        card_detect_pullup; /* ACMD42 logical state, no voltage model */
    bool        app_cmd;        /* next cmd is ACMD (after CMD55) */
    bool        initialised;    /* card has completed init sequence */
    bool        crc_enabled;    /* CMD59: command and write-data CRC checking */
    uint8_t     status;         /* sticky second byte of CMD13 R2 */
    uint64_t    erase_start, erase_end;
    uint64_t    erase_offset, erase_remaining, erase_next_cycle;
    bool        erase_start_valid, erase_end_valid;
    uint32_t    written_blocks; /* successful writes since CMD25/CMD24 */

    /* Block I/O */
    uint64_t    byte_addr;      /* exact current byte offset in the image */
    uint32_t    block_len;      /* logical block length from CMD16; defaults to 512 */
    uint8_t     block_buf[SD_BLOCK_SIZE + 2]; /* data + 2 CRC bytes */
    int         block_pos;      /* position within block_buf */
    bool        multi_read;
    bool        multi_write;
    sd_state_t  busy_next_state; /* resume multi-write after the busy period */

    /* Timing */
    uint64_t    busy_until;     /* cpu_cycles when busy ends */

    /* Pending state after response queue is drained (e.g. DATA_READ after CMD17) */
    sd_state_t  pending_data_state;

    int         powerup_clocks;  /* clocks seen with CS=high before first CMD0 */

    /* NCR counter (response delay) */
    int         ncr_count;      /* bytes of 0xFF to send before response */

    /* CSD/CID */
    uint8_t     csd[16];
    uint8_t     cid[16];

} sd_t;

/* --------------------------------------------------------------------- */

/* Initialise SD emulation (does not open file) */
void sd_init(sd_t *sd, uint64_t cpu_hz, bool strict);

/* Reset SD state machine (card stays inserted) */
void sd_reset(sd_t *sd);

/* Open a card image file — returns true on success */
bool sd_open(sd_t *sd, const char *path);

/* Change write protection; a mounted disk card is reopened and reset
 * only if the file identity and size still match. Caller must stop SPI
 * activity. On failure the old mount/mode is retained. */
bool sd_set_read_only(sd_t *sd, bool read_only);

/* Close card image file (eject) */
void sd_close(sd_t *sd);

/* Create a new card image file of given size — returns true on success */
bool sd_create(const char *path, uint64_t size_bytes);
bool sd_duplicate_image(const char *src, const char *dest);

/* Advance internal timers by one CPU cycle */
void sd_tick(sd_t *sd);
void sd_set_timing(sd_t *sd, const sd_timing_t *timing);

/* Update cpu_hz (e.g. when simulator speed changes) */
void sd_set_cpu_hz(sd_t *sd, uint64_t cpu_hz);

/* Called when SCK, MOSI or CS changes.
 * cs   — current CS pin state (active low, so false = selected)
 * sck  — current SCK pin state
 * mosi — current MOSI pin state
 * Returns current MISO pin state (0 or 1) */
int sd_update(sd_t *sd, bool cs, bool sck, bool mosi);

/* Read current MISO state without clocking */
int sd_miso(const sd_t *sd);

/* FAT12/16/32 use a superfloppy layout; exFAT uses an MBR partition.
 * Creation is exclusive and refuses existing files. */
typedef enum {
    SD_IMAGE_RAW, SD_IMAGE_FAT12, SD_IMAGE_FAT16, SD_IMAGE_FAT32, SD_IMAGE_EXFAT
} sd_image_format_t;
/* Same geometry validation used by sd_open and the GUI. */
bool sd_card_size_supported(uint64_t bytes, int mode);
uint32_t sd_spi_limit_hz(const sd_t *sd);
const char *sd_card_type_name(const sd_t *sd);
bool sd_image_format_supported(uint64_t bytes, sd_image_format_t format);
bool sd_create_formatted(const char *path, uint64_t bytes,
                         sd_image_format_t format, const char *label);

/* Destructive operations on the currently mounted writable image.
 * Caller must pause the simulator. Wipe clears sectors to zero (not secure
 * erasure); format installs a fresh filesystem. Both retain image capacity
 * and reset the SD protocol. A failed destructive write ejects the card. */
bool sd_wipe(sd_t *sd);
bool sd_format_mounted(sd_t *sd, sd_image_format_t format, const char *label);

#define SD_RAM_MAX_BYTES (128ULL << 20)
#define SD_RAM_TOTAL_BYTES (256ULL << 20)
/* Caller serialises card changes with emulator activity. */
static inline bool sd_inserted(const sd_t *sd) { return sd && (sd->fp || sd->ram); }
bool sd_ram_memory_available(uint64_t bytes);
bool sd_open_ram(sd_t *sd, uint64_t bytes, sd_image_format_t fmt, const char *label);
/* Export the mounted backing store to a new file. No reopening by path.
 * Caller must stop SPI activity. A changed disk image size fails the copy. */
bool sd_save_mounted(const sd_t *sd, const char *dest);
