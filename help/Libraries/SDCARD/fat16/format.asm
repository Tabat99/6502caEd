; MIT License; Copyright (c) 2026 MJD
; OPTIONAL FAT16 superfloppy quick formatter. Requires sd_spi.asm + fat16.asm.
; FORMAT_WORK: 9 bytes, supplied by caller, outside library/buffer/code ranges.
; Supports 16 MiB..2 GiB, 512-byte sectors, any valid SDSC/SDHC backing image.
; Destructive: caller must obtain confirmation and close files before calling.
; 1024 reserved sectors, two 256-sector FATs, 512 root entries.
; No data-sector wipe. Refuses unsupported sizes before the first write.
.assert FORMAT_WORK>=$0200, error, "Formatter workspace overlaps stack/zero page"
.assert FORMAT_WORK+9<=$10000, error, "Formatter workspace wraps memory"
.assert (FORMAT_WORK+9<=LIB_WORK) | (LIB_WORK+LIB_WORK_SIZE<=FORMAT_WORK), error, "Formatter workspace overlaps LIB_WORK"
.assert (FORMAT_WORK+9<=FAT_META_BUFFER) | (FAT_META_BUFFER+512<=FORMAT_WORK), error, "Formatter workspace overlaps FAT_META_BUFFER"
.assert (FORMAT_WORK+9<=FAT_FILE_BUFFER) | (FAT_FILE_BUFFER+512<=FORMAT_WORK), error, "Formatter workspace overlaps FAT_FILE_BUFFER"
FMT_TOTAL = FORMAT_WORK
FMT_SHIFT = FORMAT_WORK+4
FMT_SPC = FORMAT_WORK+8
fat_format16:
    lda FS_MODE
    beq fmt_branch_1
    jmp fmt_busy
fmt_branch_1:
    jsr sd_init
    bcc fmt_branch_2
    jmp fmt_return
fmt_branch_2:
    ldx #3
fmt_copy_total:
    lda SD_SECTOR_COUNT,x
    sta FMT_TOTAL,x
    sta FMT_SHIFT,x
    dex
    bmi fmt_branch_3
    jmp fmt_copy_total
fmt_branch_3:
    lda FMT_TOTAL+3
    beq fmt_branch_4
    jmp fmt_bad
fmt_branch_4:
    lda FMT_TOTAL+2
    cmp #$40
    bcs fmt_branch_5
    jmp fmt_minimum
fmt_branch_5:
    beq fmt_branch_6
    jmp fmt_bad
fmt_branch_6:
    lda FMT_TOTAL
    ora FMT_TOTAL+1
    beq fmt_branch_7
    jmp fmt_bad
fmt_branch_7:
fmt_minimum:
    lda FMT_TOTAL+2
    beq fmt_branch_8
    jmp fmt_choose
fmt_branch_8:
    lda FMT_TOTAL+1
    cmp #$80
    bcs fmt_branch_9
    jmp fmt_bad
fmt_branch_9:
fmt_choose:
    lda #1
    sta FMT_SPC
fmt_choose_loop:
    lda FMT_SHIFT+2
    bne fmt_branch_10
    jmp fmt_geometry_ready
fmt_branch_10:
    cmp #1
    beq fmt_branch_11
    jmp fmt_shift_count
fmt_branch_11:
    lda FMT_SHIFT
    ora FMT_SHIFT+1
    bne fmt_branch_12
    jmp fmt_geometry_ready
fmt_branch_12:
fmt_shift_count:
    lsr FMT_SHIFT+3
    ror FMT_SHIFT+2
    ror FMT_SHIFT+1
    ror FMT_SHIFT
    asl FMT_SPC
    bcc fmt_branch_13
    jmp fmt_bad
fmt_branch_13:
    jmp fmt_choose_loop
fmt_geometry_ready:
    lda #0
    sta FS_MOUNTED
    sta FS_FAT_CACHE_VALID
    sta FS_ENUM_ACTIVE
    sta SD_LBA
    sta SD_LBA+1
    sta SD_LBA+2
    sta SD_LBA+3
    lda #<FAT_META_BUFFER
    sta SD_BUFFER
    lda #>FAT_META_BUFFER
    sta SD_BUFFER+1
    jsr fmt_zero_buffer
    ; Invalidate the old boot sector before changing any FAT metadata.
    jsr sd_write_sector
    bcc fmt_branch_14
    jmp fmt_return
fmt_branch_14:
    lda #4
    sta SD_LBA+1
fmt_clear_metadata:
    jsr sd_write_sector
    bcc fmt_branch_15
    jmp fmt_return
fmt_branch_15:
    inc SD_LBA
    beq fmt_branch_16
    jmp fmt_check_end
fmt_branch_16:
    inc SD_LBA+1
fmt_check_end:
    lda SD_LBA+1
    cmp #6
    beq fmt_branch_17
    jmp fmt_clear_metadata
fmt_branch_17:
    lda SD_LBA
    cmp #$20
    beq fmt_branch_18
    jmp fmt_clear_metadata
fmt_branch_18:
    lda #$F8
    sta FAT_META_BUFFER
    lda #$FF
    sta FAT_META_BUFFER+1
    sta FAT_META_BUFFER+2
    sta FAT_META_BUFFER+3
    lda #0
    sta SD_LBA
    lda #4
    sta SD_LBA+1
    jsr sd_write_sector
    bcc fmt_branch_19
    jmp fmt_return
fmt_branch_19:
    inc SD_LBA+1
    jsr sd_write_sector
    bcc fmt_branch_20
    jmp fmt_return
fmt_branch_20:
    jsr fmt_zero_buffer
    ldx #0
fmt_copy_boot:
    lda fmt_boot,x
    sta FAT_META_BUFFER,x
    inx
    cpx #66
    bne fmt_copy_boot
    lda #$55
    sta FAT_META_BUFFER+510
    lda #$AA
    sta FAT_META_BUFFER+511
    lda FMT_SPC
    sta FAT_META_BUFFER+13
    lda FMT_TOTAL+2
    ora FMT_TOTAL+3
    beq fmt_branch_22
    jmp fmt_total32
fmt_branch_22:
    lda FMT_TOTAL
    sta FAT_META_BUFFER+19
    lda FMT_TOTAL+1
    sta FAT_META_BUFFER+20
    jmp fmt_boot_ready
fmt_total32:
    ldx #3
fmt_copy_total32:
    lda FMT_TOTAL,x
    sta FAT_META_BUFFER+32,x
    dex
    bmi fmt_branch_23
    jmp fmt_copy_total32
fmt_branch_23:
fmt_boot_ready:
    lda #0
    sta SD_LBA
    sta SD_LBA+1
    jsr sd_write_sector
    bcc fmt_branch_24
    jmp fmt_return
fmt_branch_24:
    jmp fat_mount
fmt_zero_buffer:
    lda #0
    ldx #0
fmt_zero_loop:
    sta FAT_META_BUFFER,x
    sta FAT_META_BUFFER+256,x
    inx
    beq fmt_branch_25
    jmp fmt_zero_loop
fmt_branch_25:
    rts
fmt_busy:
    jmp fat_busy
fmt_bad:
    jmp fat_bad_volume
fmt_return:
    rts
fmt_boot:
    .byte $EB,$3C,$90,$36,$35,$30,$32,$63,$61,$45,$64,$00,$02,$00,$00,$04
    .byte $02,$00,$02,$00,$00,$F8,$00,$01,$20,$00,$40,$00,$00,$00,$00,$00
    .byte $00,$00,$00,$00,$80,$00,$29,$ED,$CA,$02,$65,$4E,$4F,$20,$4E,$41
    .byte $4D,$45,$20,$20,$20,$20,$46,$41,$54,$31,$36,$20,$20,$20,$FA,$F4
    .byte $EB,$FD
