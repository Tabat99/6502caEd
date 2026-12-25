; P05 read-only exFAT boot-sector check
; Create a fresh 64 GiB exFAT (partitioned) image, attach it in the
; simulator's SD card pane, reset and run at 2 MHz. Expected console:
;   SD INIT PASS
;   MBR PASS
;   EXFAT BOOT PASS
;   BACKUP BOOT PASS
;   ALL PASS
; Uses existing raw SPI library; does not mount exFAT or write anything.
;[profile]
;cpu = 65c02
;[rom0]
;enabled = 1
;bank = -1
;from = C000
;to = FFFF
;[io]
;via1_enable = 1
;via1_addr = 9000
;simio_tx_enable = 1
;simio_tx_addr = 9030
;[sd]
;enabled = 1
;strict = 1
;card_type = auto
;sck = 1B0
;mosi = 1B1
;miso = 1B2
;cs = 1B3
;[/profile]

    .cpu 65c02
    .include "../../Libraries/SDCARD/fat16/config.inc"
    .include "../../Libraries/SDCARD/fat16/workspace.inc"
CONSOLE = $9030
TEXT = $10
PART = $14
BUF = FAT_META_BUFFER

    .org $C000
start:
    sei
    cld
    ldx #$FF
    txs
    jsr sd_init
    bcc init_ok
    jmp failed
init_ok:
    lda #<msg_init
    ldx #>msg_init
    jsr puts
    lda #<BUF
    sta SD_BUFFER
    lda #>BUF
    sta SD_BUFFER+1
    ldx #3
zero_lba:
    stz SD_LBA,x
    dex
    bpl zero_lba
    jsr sd_read_sector
    bcc mbr_read
    jmp failed
mbr_read:
    lda BUF+510
    cmp #$55
    bne fail_mbr
    lda BUF+511
    cmp #$AA
    bne fail_mbr
    lda BUF+450
    cmp #$07
    bne fail_mbr
    ldx #3
save_part:
    lda BUF+454,x
    sta PART,x
    sta SD_LBA,x
    dex
    bpl save_part
    lda #<msg_mbr
    ldx #>msg_mbr
    jsr puts
    jsr read_boot
    bcc primary_ok
fail_mbr:
    jmp failed
primary_ok:
    lda #<msg_boot
    ldx #>msg_boot
    jsr puts
    clc
    lda PART
    adc #12
    sta SD_LBA
    ldx #1
backup_lba:
    lda PART,x
    adc #0
    sta SD_LBA,x
    inx
    cpx #4
    bne backup_lba
    jsr read_boot
    bcc backup_ok
    jmp failed
backup_ok:
    lda #<msg_backup
    ldx #>msg_backup
    jsr puts
    lda #<msg_pass
    ldx #>msg_pass
    jsr puts
    stp
failed:
    lda #<msg_fail
    ldx #>msg_fail
    jsr puts
    stp

read_boot:
    jsr sd_read_sector
    bcs boot_bad
    ldx #7
check_name:
    lda BUF+3,x
    cmp signature,x
    bne boot_bad
    dex
    bpl check_name
    lda BUF+108
    cmp #9
    bne boot_bad
    lda BUF+510
    cmp #$55
    bne boot_bad
    lda BUF+511
    cmp #$AA
    bne boot_bad
    clc
    rts
boot_bad:
    sec
    rts

puts:
    sta TEXT
    stx TEXT+1
    ldy #0
put_loop:
    lda (TEXT),y
    beq put_end
    sta CONSOLE
    iny
    bra put_loop
put_end:
    rts
signature: EQUS "EXFAT   "
msg_init: EQUS "SD INIT PASS"
    EQUB 13,10,0
msg_mbr: EQUS "MBR PASS"
    EQUB 13,10,0
msg_boot: EQUS "EXFAT BOOT PASS"
    EQUB 13,10,0
msg_backup: EQUS "BACKUP BOOT PASS"
    EQUB 13,10,0
msg_pass: EQUS "ALL PASS"
    EQUB 13,10,0
msg_fail: EQUS "FAIL - check card image and profile"
    EQUB 13,10,0

    .include "../../Libraries/SDCARD/fat16/sd_spi.asm"
nmi:
    rti
    .org $FFFA
    EQUW nmi,start,nmi
