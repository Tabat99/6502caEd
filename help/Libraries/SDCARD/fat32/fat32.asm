; MIT License; Copyright (c) 2026 MJD
; FAT32, one sequential open file, root-directory 8.3 names, no heap.
; FAT_NAME: 11 uppercase/padded bytes, e.g. "ROUNDTRPTXT".
; fat_create refuses an existing name. fat_open_read is read-only.
; FAT_DATA_PTR/FAT_COUNT supply bulk buffer/count; FAT_TRANSFERRED returns count.
; Public calls: C=0 success, C=1 and A=error on failure. A/X/Y clobbered.
fat_bad_volume:
    lda #6
    jmp lib_fail
fat_not_found:
    lda #7
    jmp lib_fail
fat_exists:
    lda #8
    jmp lib_fail
fat_root_full:
    lda #9
    jmp lib_fail
fat_no_space:
    lda #10
    jmp lib_fail
fat_wrong_mode:
    lda #11
    jmp lib_fail
fat_bad_chain:
    lda #12
    jmp lib_fail
fat_bad_name:
    lda #13
    jmp lib_fail
fat_not_mounted:
    lda #14
    jmp lib_fail
fat_busy:
    lda #15
    jmp lib_fail
fat_eof:
    lda #1
    jmp lib_fail
fat_return:
    rts
fat_require_mounted:
    lda FS_MOUNTED
    bne fat_branch_001
    jmp fat_not_mounted
fat_branch_001:
    jmp lib_ok
fat_require_closed:
    jsr fat_require_mounted
    bcc fat_branch_002
    jmp fat_return
fat_branch_002:
    lda FS_MODE
    beq fat_branch_003
    jmp fat_busy
fat_branch_003:
    jmp lib_ok
fat_read_meta:
    lda #0
    sta FS_FAT_CACHE_VALID
    lda FS_IO_LBA+0
    sta SD_LBA+0
    lda FS_IO_LBA+1
    sta SD_LBA+1
    lda FS_IO_LBA+2
    sta SD_LBA+2
    lda FS_IO_LBA+3
    sta SD_LBA+3
    lda #<FAT_META_BUFFER
    sta SD_BUFFER
    lda #>FAT_META_BUFFER
    sta SD_BUFFER+1
    jmp sd_read_sector
fat_write_meta:
    lda FS_IO_LBA+0
    sta SD_LBA+0
    lda FS_IO_LBA+1
    sta SD_LBA+1
    lda FS_IO_LBA+2
    sta SD_LBA+2
    lda FS_IO_LBA+3
    sta SD_LBA+3
    lda #<FAT_META_BUFFER
    sta SD_BUFFER
    lda #>FAT_META_BUFFER
    sta SD_BUFFER+1
    jmp sd_write_sector
fat_read_file_sector:
    lda FS_IO_LBA+0
    sta SD_LBA+0
    lda FS_IO_LBA+1
    sta SD_LBA+1
    lda FS_IO_LBA+2
    sta SD_LBA+2
    lda FS_IO_LBA+3
    sta SD_LBA+3
    lda #<FAT_FILE_BUFFER
    sta SD_BUFFER
    lda #>FAT_FILE_BUFFER
    sta SD_BUFFER+1
    jmp sd_read_sector
fat_write_file_sector:
    lda FS_IO_LBA+0
    sta SD_LBA+0
    lda FS_IO_LBA+1
    sta SD_LBA+1
    lda FS_IO_LBA+2
    sta SD_LBA+2
    lda FS_IO_LBA+3
    sta SD_LBA+3
    lda #<FAT_FILE_BUFFER
    sta SD_BUFFER
    lda #>FAT_FILE_BUFFER
    sta SD_BUFFER+1
    jmp sd_write_sector

fat_mount:
    lda #0
    sta FS_MOUNTED
    sta FS_FAT_CACHE_VALID
    sta FS_ENUM_ACTIVE
    sta FS_MODE
    sta FS_LOADED
    sta FS_DIRTY
    jsr sd_init
    bcc fat_branch_004
    jmp fat_return
fat_branch_004:
    lda #0
    sta FS_VOLUME+0
    sta FS_VOLUME+1
    sta FS_VOLUME+2
    sta FS_VOLUME+3
    lda #0
    sta FS_PART_SIZE+0
    sta FS_PART_SIZE+1
    sta FS_PART_SIZE+2
    sta FS_PART_SIZE+3
    lda #0
    sta FS_IO_LBA+0
    sta FS_IO_LBA+1
    sta FS_IO_LBA+2
    sta FS_IO_LBA+3
    jsr fat_read_meta
    bcc fat_branch_005
    jmp fat_return
fat_branch_005:
    jsr fat_check_signature
    bcc fat_branch_006
    jmp fat_return
fat_branch_006:
    lda FAT_META_BUFFER+11
    beq fat_branch_007
    jmp fat_mount_mbr
fat_branch_007:
    lda FAT_META_BUFFER+12
    cmp #2
    beq fat_branch_008
    jmp fat_mount_mbr
fat_branch_008:
    lda FAT_META_BUFFER
    cmp #$EB
    beq fat_bpb_candidate
    cmp #$E9
    bne fat_mount_mbr
fat_bpb_candidate:
    lda FAT_META_BUFFER+17
    ora FAT_META_BUFFER+18
    ora FAT_META_BUFFER+22
    ora FAT_META_BUFFER+23
    bne fat_mount_mbr
    jmp fat_mount_bpb
fat_mount_mbr:
    ldx #0
fat_mount_partition:
    lda FAT_META_BUFFER+450,x
    cmp #$0B
    beq fat_mount_partition_found
    cmp #$0C
    beq fat_mount_partition_found
    txa
    clc
    adc #16
    tax
    cpx #64
    bne fat_mount_partition
    jmp fat_bad_volume
fat_mount_partition_found:
    lda FAT_META_BUFFER+454,x
    sta FS_VOLUME+0
    sta FS_IO_LBA+0
    lda FAT_META_BUFFER+458,x
    sta FS_PART_SIZE+0
    lda FAT_META_BUFFER+455,x
    sta FS_VOLUME+1
    sta FS_IO_LBA+1
    lda FAT_META_BUFFER+459,x
    sta FS_PART_SIZE+1
    lda FAT_META_BUFFER+456,x
    sta FS_VOLUME+2
    sta FS_IO_LBA+2
    lda FAT_META_BUFFER+460,x
    sta FS_PART_SIZE+2
    lda FAT_META_BUFFER+457,x
    sta FS_VOLUME+3
    sta FS_IO_LBA+3
    lda FAT_META_BUFFER+461,x
    sta FS_PART_SIZE+3
    lda FS_PART_SIZE
    ora FS_PART_SIZE+1
    ora FS_PART_SIZE+2
    ora FS_PART_SIZE+3
    bne fat_branch_014
    jmp fat_bad_volume
fat_branch_014:
    jsr fat_read_meta
    bcc fat_branch_015
    jmp fat_return
fat_branch_015:
fat_mount_bpb:
    jsr fat_check_signature
    bcc fat_branch_016
    jmp fat_return
fat_branch_016:
    lda FAT_META_BUFFER+11
    beq fat_branch_017
    jmp fat_bad_volume
fat_branch_017:
    lda FAT_META_BUFFER+12
    cmp #2
    beq fat_branch_018
    jmp fat_bad_volume
fat_branch_018:
    lda FAT_META_BUFFER+13
    bne fat_branch_019
    jmp fat_bad_volume
fat_branch_019:
    cmp #129
    bcc fat_branch_020
    jmp fat_bad_volume
fat_branch_020:
    sta FS_SPC
    sec
    sbc #1
    and FS_SPC
    beq fat_branch_021
    jmp fat_bad_volume
fat_branch_021:
    lda FAT_META_BUFFER+16
    bne fat_branch_022
    jmp fat_bad_volume
fat_branch_022:
    cmp #3
    bcc fat_branch_023
    jmp fat_bad_volume
fat_branch_023:
    sta FS_FATS
    lda FAT_META_BUFFER+17
    ora FAT_META_BUFFER+18
    ora FAT_META_BUFFER+19
    ora FAT_META_BUFFER+20
    ora FAT_META_BUFFER+22
    ora FAT_META_BUFFER+23
    ora FAT_META_BUFFER+42
    ora FAT_META_BUFFER+43
    beq p06_relax_0_266
    jmp fat32_bad_bpb
p06_relax_0_266:
    lda FAT_META_BUFFER+40
    and #$80
    beq p06_relax_0_269
    jmp fat32_bad_bpb
p06_relax_0_269:
    lda FAT_META_BUFFER+36+0
    sta FS_FAT_SIZE+0
    lda FAT_META_BUFFER+36+1
    sta FS_FAT_SIZE+1
    lda FAT_META_BUFFER+36+2
    sta FS_FAT_SIZE+2
    lda FAT_META_BUFFER+36+3
    sta FS_FAT_SIZE+3
    lda FS_FAT_SIZE
    ora FS_FAT_SIZE+1
    ora FS_FAT_SIZE+2
    ora FS_FAT_SIZE+3
    bne p06_relax_0_282
    jmp fat32_bad_bpb
p06_relax_0_282:
    lda FAT_META_BUFFER+44+0
    sta FS_ROOT_CLUSTER+0
    lda FAT_META_BUFFER+44+1
    sta FS_ROOT_CLUSTER+1
    lda FAT_META_BUFFER+44+2
    sta FS_ROOT_CLUSTER+2
    lda FAT_META_BUFFER+44+3
    sta FS_ROOT_CLUSTER+3
    lda FS_ROOT_CLUSTER+3
    and #$F0
    beq p06_relax_0_293
    jmp fat32_bad_bpb
p06_relax_0_293:
    lda FAT_META_BUFFER+48+0
    sta FS_INFO_SECTOR+0
    lda FAT_META_BUFFER+48+1
    sta FS_INFO_SECTOR+1
    lda FAT_META_BUFFER+14
    sta FS_RESERVED
    lda FAT_META_BUFFER+15
    sta FS_RESERVED+1
    ; Only an in-range primary FSInfo sector and its in-range backup.
    lda #0
    sta FS_INFO_DIRTY
    sta FS_BACKUP_INFO
    sta FS_BACKUP_INFO+1
    lda FS_INFO_SECTOR
    ora FS_INFO_SECTOR+1
    bne p06_relax_0_309
    jmp fat32_no_info
p06_relax_0_309:
    lda FS_INFO_SECTOR+1
    cmp FS_RESERVED+1
    bcc fat32_info_valid
    beq p06_relax_0_313
    jmp fat32_no_info
p06_relax_0_313:
    lda FS_INFO_SECTOR
    cmp FS_RESERVED
    bcc p06_relax_0_328
    jmp fat32_no_info
p06_relax_0_328:
fat32_info_valid:
    lda FAT_META_BUFFER+50
    ora FAT_META_BUFFER+51
    bne p06_relax_0_320
    jmp fat_branch_024
p06_relax_0_320:
    clc
    lda FAT_META_BUFFER+50
    adc FS_INFO_SECTOR
    sta FS_BACKUP_INFO
    lda FAT_META_BUFFER+51
    adc FS_INFO_SECTOR+1
    sta FS_BACKUP_INFO+1
    bcs fat32_no_backup
    lda FS_BACKUP_INFO+1
    cmp FS_RESERVED+1
    bcc fat_branch_024
    bne fat32_no_backup
    lda FS_BACKUP_INFO
    cmp FS_RESERVED
    bcc fat_branch_024
fat32_no_backup:
    lda #0
    sta FS_BACKUP_INFO
    sta FS_BACKUP_INFO+1
    jmp fat_branch_024
fat32_no_info:
    lda #0
    sta FS_INFO_SECTOR
    sta FS_INFO_SECTOR+1
    jmp fat_branch_024
fat32_bad_bpb:
    jmp fat_bad_volume
fat_branch_024:
    lda #0
    sta FS_TEMP32+0
    sta FS_TEMP32+1
    sta FS_TEMP32+2
    sta FS_TEMP32+3
    lda FAT_META_BUFFER+14
    sta FS_TEMP32
    lda FAT_META_BUFFER+15
    sta FS_TEMP32+1
    ora FS_TEMP32
    bne fat_branch_025
    jmp fat_bad_volume
fat_branch_025:
    lda FS_VOLUME+0
    sta FS_FAT+0
    lda FS_VOLUME+1
    sta FS_FAT+1
    lda FS_VOLUME+2
    sta FS_FAT+2
    lda FS_VOLUME+3
    sta FS_FAT+3
    clc
    lda FS_FAT+0
    adc FS_TEMP32+0
    sta FS_FAT+0
    lda FS_FAT+1
    adc FS_TEMP32+1
    sta FS_FAT+1
    lda FS_FAT+2
    adc FS_TEMP32+2
    sta FS_FAT+2
    lda FS_FAT+3
    adc FS_TEMP32+3
    sta FS_FAT+3
    bcc fat_branch_026
    jmp fat_bad_volume
fat_branch_026:
    lda FS_FAT+0
    sta FS_ROOT+0
    lda FS_FAT+1
    sta FS_ROOT+1
    lda FS_FAT+2
    sta FS_ROOT+2
    lda FS_FAT+3
    sta FS_ROOT+3
    lda #0
    sta FS_TEMP32+0
    sta FS_TEMP32+1
    sta FS_TEMP32+2
    sta FS_TEMP32+3
    lda FS_FAT_SIZE+0
    sta FS_TEMP32+0
    lda FS_FAT_SIZE+1
    sta FS_TEMP32+1
    lda FS_FAT_SIZE+2
    sta FS_TEMP32+2
    lda FS_FAT_SIZE+3
    sta FS_TEMP32+3
    ldx FS_FATS
fat_mount_add_fats:
    clc
    lda FS_ROOT+0
    adc FS_TEMP32+0
    sta FS_ROOT+0
    lda FS_ROOT+1
    adc FS_TEMP32+1
    sta FS_ROOT+1
    lda FS_ROOT+2
    adc FS_TEMP32+2
    sta FS_ROOT+2
    lda FS_ROOT+3
    adc FS_TEMP32+3
    sta FS_ROOT+3
    bcc fat_branch_027
    jmp fat_bad_volume
fat_branch_027:
    dex
    beq fat_branch_028
    jmp fat_mount_add_fats
fat_branch_028:
    lda FS_ROOT+0
    sta FS_DATA+0
    lda FS_ROOT+1
    sta FS_DATA+1
    lda FS_ROOT+2
    sta FS_DATA+2
    lda FS_ROOT+3
    sta FS_DATA+3
fat_branch_032:
    lda #0
    sta FS_TOTAL+0
    sta FS_TOTAL+1
    sta FS_TOTAL+2
    sta FS_TOTAL+3
    lda FAT_META_BUFFER+19
    sta FS_TOTAL
    lda FAT_META_BUFFER+20
    sta FS_TOTAL+1
    ora FS_TOTAL
    beq fat_branch_033
    jmp fat_mount_total_ready
fat_branch_033:
    lda FAT_META_BUFFER+32
    sta FS_TOTAL+0
    lda FAT_META_BUFFER+33
    sta FS_TOTAL+1
    lda FAT_META_BUFFER+34
    sta FS_TOTAL+2
    lda FAT_META_BUFFER+35
    sta FS_TOTAL+3
fat_mount_total_ready:
    lda FS_TOTAL
    ora FS_TOTAL+1
    ora FS_TOTAL+2
    ora FS_TOTAL+3
    bne fat_branch_034
    jmp fat_bad_volume
fat_branch_034:
    lda FS_PART_SIZE
    ora FS_PART_SIZE+1
    ora FS_PART_SIZE+2
    ora FS_PART_SIZE+3
    bne fat_branch_035
    jmp fat_mount_part_fits
fat_branch_035:
    lda FS_TOTAL+3
    cmp FS_PART_SIZE+3
    bcs fat_branch_036
    jmp fat_mount_part_fits
fat_branch_036:
    beq fat_branch_037
    jmp fat_bad_volume
fat_branch_037:
    lda FS_TOTAL+2
    cmp FS_PART_SIZE+2
    bcs fat_branch_038
    jmp fat_mount_part_fits
fat_branch_038:
    beq fat_branch_039
    jmp fat_bad_volume
fat_branch_039:
    lda FS_TOTAL+1
    cmp FS_PART_SIZE+1
    bcs fat_branch_040
    jmp fat_mount_part_fits
fat_branch_040:
    beq fat_branch_041
    jmp fat_bad_volume
fat_branch_041:
    lda FS_TOTAL+0
    cmp FS_PART_SIZE+0
    bcs fat_branch_042
    jmp fat_mount_part_fits
fat_branch_042:
    beq fat_branch_043
    jmp fat_bad_volume
fat_branch_043:
    jmp fat_mount_part_fits
fat_mount_part_fits:
    lda FS_VOLUME+0
    sta FS_TEMP32+0
    lda FS_VOLUME+1
    sta FS_TEMP32+1
    lda FS_VOLUME+2
    sta FS_TEMP32+2
    lda FS_VOLUME+3
    sta FS_TEMP32+3
    clc
    lda FS_TEMP32+0
    adc FS_TOTAL+0
    sta FS_TEMP32+0
    lda FS_TEMP32+1
    adc FS_TOTAL+1
    sta FS_TEMP32+1
    lda FS_TEMP32+2
    adc FS_TOTAL+2
    sta FS_TEMP32+2
    lda FS_TEMP32+3
    adc FS_TOTAL+3
    sta FS_TEMP32+3
    bcc fat_branch_044
    jmp fat_bad_volume
fat_branch_044:
    lda FS_TEMP32+3
    cmp SD_SECTOR_COUNT+3
    bcs fat_branch_045
    jmp fat_mount_device_fits
fat_branch_045:
    beq fat_branch_046
    jmp fat_bad_volume
fat_branch_046:
    lda FS_TEMP32+2
    cmp SD_SECTOR_COUNT+2
    bcs fat_branch_047
    jmp fat_mount_device_fits
fat_branch_047:
    beq fat_branch_048
    jmp fat_bad_volume
fat_branch_048:
    lda FS_TEMP32+1
    cmp SD_SECTOR_COUNT+1
    bcs fat_branch_049
    jmp fat_mount_device_fits
fat_branch_049:
    beq fat_branch_050
    jmp fat_bad_volume
fat_branch_050:
    lda FS_TEMP32+0
    cmp SD_SECTOR_COUNT+0
    bcs fat_branch_051
    jmp fat_mount_device_fits
fat_branch_051:
    beq fat_branch_052
    jmp fat_bad_volume
fat_branch_052:
    jmp fat_mount_device_fits
fat_mount_device_fits:
    lda FS_DATA+0
    sta FS_TEMP32+0
    lda FS_DATA+1
    sta FS_TEMP32+1
    lda FS_DATA+2
    sta FS_TEMP32+2
    lda FS_DATA+3
    sta FS_TEMP32+3
    sec
    lda FS_TEMP32+0
    sbc FS_VOLUME+0
    sta FS_TEMP32+0
    lda FS_TEMP32+1
    sbc FS_VOLUME+1
    sta FS_TEMP32+1
    lda FS_TEMP32+2
    sbc FS_VOLUME+2
    sta FS_TEMP32+2
    lda FS_TEMP32+3
    sbc FS_VOLUME+3
    sta FS_TEMP32+3
    bcs fat_branch_053
    jmp fat_bad_volume
fat_branch_053:
    lda FS_TOTAL+0
    sta FS_IO_LBA+0
    lda FS_TOTAL+1
    sta FS_IO_LBA+1
    lda FS_TOTAL+2
    sta FS_IO_LBA+2
    lda FS_TOTAL+3
    sta FS_IO_LBA+3
    sec
    lda FS_IO_LBA+0
    sbc FS_TEMP32+0
    sta FS_IO_LBA+0
    lda FS_IO_LBA+1
    sbc FS_TEMP32+1
    sta FS_IO_LBA+1
    lda FS_IO_LBA+2
    sbc FS_TEMP32+2
    sta FS_IO_LBA+2
    lda FS_IO_LBA+3
    sbc FS_TEMP32+3
    sta FS_IO_LBA+3
    bcs fat_branch_054
    jmp fat_bad_volume
fat_branch_054:
    lda FS_SPC
    sta FS_SHIFT
fat_mount_cluster_div:
    lda FS_SHIFT
    cmp #1
    bne fat_branch_055
    jmp fat_mount_cluster_count
fat_branch_055:
    lsr FS_IO_LBA+3
    ror FS_IO_LBA+2
    ror FS_IO_LBA+1
    ror FS_IO_LBA
    lsr FS_SHIFT
    jmp fat_mount_cluster_div
fat_mount_cluster_count:
    lda FS_IO_LBA+3
    cmp #$0F
    bcc fat32_count_min
    beq p06_relax_0_632
    jmp fat32_bad_count
p06_relax_0_632:
    lda FS_IO_LBA+2
    cmp #$FF
    bcc fat32_count_min
    lda FS_IO_LBA+1
    cmp #$FF
    bcc fat32_count_min
    lda FS_IO_LBA
    cmp #$EF
    bcc p06_relax_0_641
    jmp fat32_bad_count
p06_relax_0_641:
fat32_count_min:
    lda FS_IO_LBA+3
    ora FS_IO_LBA+2
    bne fat32_count_valid
    lda FS_IO_LBA+1
    cmp #$FF
    beq p06_relax_0_648
    jmp fat32_bad_count
p06_relax_0_648:
    lda FS_IO_LBA
    cmp #$F5
    bcs p06_relax_0_651
    jmp fat32_bad_count
p06_relax_0_651:
fat32_count_valid:
    lda FS_IO_LBA+0
    sta FS_CLUSTERS+0
    lda FS_IO_LBA+1
    sta FS_CLUSTERS+1
    lda FS_IO_LBA+2
    sta FS_CLUSTERS+2
    lda FS_IO_LBA+3
    sta FS_CLUSTERS+3
    lda FS_IO_LBA+0
    sta FS_MAX_CLUSTER+0
    lda FS_IO_LBA+1
    sta FS_MAX_CLUSTER+1
    lda FS_IO_LBA+2
    sta FS_MAX_CLUSTER+2
    lda FS_IO_LBA+3
    sta FS_MAX_CLUSTER+3
    clc
    lda FS_MAX_CLUSTER+0
    adc #1
    sta FS_MAX_CLUSTER+0
    lda FS_MAX_CLUSTER+1
    adc #0
    sta FS_MAX_CLUSTER+1
    lda FS_MAX_CLUSTER+2
    adc #0
    sta FS_MAX_CLUSTER+2
    lda FS_MAX_CLUSTER+3
    adc #0
    sta FS_MAX_CLUSTER+3
    clc
    lda FS_MAX_CLUSTER+0
    adc #1
    sta FS_MAX_CLUSTER+0
    lda FS_MAX_CLUSTER+1
    adc #0
    sta FS_MAX_CLUSTER+1
    lda FS_MAX_CLUSTER+2
    adc #0
    sta FS_MAX_CLUSTER+2
    lda FS_MAX_CLUSTER+3
    adc #0
    sta FS_MAX_CLUSTER+3
    lda FS_MAX_CLUSTER+0
    sta FS_TEMP32+0
    lda FS_MAX_CLUSTER+1
    sta FS_TEMP32+1
    lda FS_MAX_CLUSTER+2
    sta FS_TEMP32+2
    lda FS_MAX_CLUSTER+3
    sta FS_TEMP32+3
    clc
    lda FS_TEMP32
    adc #127
    sta FS_TEMP32
    lda FS_TEMP32+1
    adc #0
    sta FS_TEMP32+1
    lda FS_TEMP32+2
    adc #0
    sta FS_TEMP32+2
    lda FS_TEMP32+3
    adc #0
    sta FS_TEMP32+3
    ldx #7
fat32_capacity_shift:
    lsr FS_TEMP32+3
    ror FS_TEMP32+2
    ror FS_TEMP32+1
    ror FS_TEMP32
    dex
    bne fat32_capacity_shift
    lda FS_FAT_SIZE+3
    cmp FS_TEMP32+3
    bcs p06_relax_0_726
    jmp fat32_bad_count
p06_relax_0_726:
    bne fat32_count_cmp_more
    lda FS_FAT_SIZE+2
    cmp FS_TEMP32+2
    bcs p06_relax_0_730
    jmp fat32_bad_count
p06_relax_0_730:
    bne fat32_count_cmp_more
    lda FS_FAT_SIZE+1
    cmp FS_TEMP32+1
    bcc fat32_bad_count
    bne fat32_count_cmp_more
    lda FS_FAT_SIZE+0
    cmp FS_TEMP32+0
    bcc fat32_bad_count
    bne fat32_count_cmp_more
    jmp fat32_count_cmp_more
fat32_count_cmp_more:
    ; Compare lexicographically (equal is also sufficient).
    lda FS_ROOT_CLUSTER+0
    sta FS_CLUSTER+0
    lda FS_ROOT_CLUSTER+1
    sta FS_CLUSTER+1
    lda FS_ROOT_CLUSTER+2
    sta FS_CLUSTER+2
    lda FS_ROOT_CLUSTER+3
    sta FS_CLUSTER+3
    jsr fat_validate_cluster
    bcc fat_mount_complete
fat32_bad_count:
    jmp fat_bad_volume
fat_mount_complete:
    lda #2
    sta FS_ALLOC_NEXT
    lda #0
    sta FS_ALLOC_NEXT+1
    sta FS_ALLOC_NEXT+2
    sta FS_ALLOC_NEXT+3
    lda #1
    sta FS_MOUNTED
    jmp lib_ok
fat_check_signature:
    lda FAT_META_BUFFER+510
    cmp #$55
    beq fat_branch_067
    jmp fat_bad_volume
fat_branch_067:
    lda FAT_META_BUFFER+511
    cmp #$AA
    beq fat_branch_068
    jmp fat_bad_volume
fat_branch_068:
    clc
    rts

; Validate a padded uppercase 8.3 name. Supported characters A-Z, 0-9, _-~.
fat_validate_name:
    lda FAT_NAME
    cmp #$20
    bne fat_name_branch_1
    jmp fat_bad_name
fat_name_branch_1:
    lda #0
    sta FS_SHIFT
    ldx #0
fat_validate_char:
    cpx #8
    beq fat_name_branch_2
    jmp fat_validate_in_segment
fat_name_branch_2:
    lda #0
    sta FS_SHIFT
fat_validate_in_segment:
    lda FAT_NAME,x
    cmp #$20
    bne fat_name_branch_3
    jmp fat_validate_space
fat_name_branch_3:
    pha
    lda FS_SHIFT
    bne fat_name_branch_4
    jmp fat_validate_not_padded
fat_name_branch_4:
    pla
    jmp fat_bad_name
fat_validate_not_padded:
    pla
    cmp #'-'
    bne fat_name_branch_5
    jmp fat_validate_next
fat_name_branch_5:
    cmp #'0'
    bcs fat_name_branch_6
    jmp fat_bad_name
fat_name_branch_6:
    cmp #('9'+1)
    bcs fat_name_branch_7
    jmp fat_validate_next
fat_name_branch_7:
    cmp #'A'
    bcs fat_name_branch_8
    jmp fat_validate_special
fat_name_branch_8:
    cmp #('Z'+1)
    bcs fat_name_branch_9
    jmp fat_validate_next
fat_name_branch_9:
fat_validate_special:
    cmp #'_'
    bne fat_name_branch_10
    jmp fat_validate_next
fat_name_branch_10:
    cmp #'~'
    beq fat_name_branch_11
    jmp fat_bad_name
fat_name_branch_11:
    jmp fat_validate_next
fat_validate_space:
    lda #1
    sta FS_SHIFT
fat_validate_next:
    inx
    cpx #11
    beq fat_name_branch_12
    jmp fat_validate_char
fat_name_branch_12:
    clc
    rts
fat_scan_ptr:
    lda FS_SCAN_OFFSET+0
    sta FS_PTR+0
    lda FS_SCAN_OFFSET+1
    sta FS_PTR+1
    jmp fat_meta_ptr_add
fat_dir_ptr:
    lda FS_DIR_OFFSET+0
    sta FS_PTR+0
    lda FS_DIR_OFFSET+1
    sta FS_PTR+1
fat_meta_ptr_add:
    clc
    lda FS_PTR
    adc #<FAT_META_BUFFER
    sta FS_PTR
    lda FS_PTR+1
    adc #>FAT_META_BUFFER
    sta FS_PTR+1
    rts
fat_remember_slot:
    lda #0
    sta FS_SLOT_END
    lda FS_SCAN_LBA+0
    sta FS_DIR_LBA+0
    lda FS_SCAN_LBA+1
    sta FS_DIR_LBA+1
    lda FS_SCAN_LBA+2
    sta FS_DIR_LBA+2
    lda FS_SCAN_LBA+3
    sta FS_DIR_LBA+3
    lda FS_SCAN_OFFSET+0
    sta FS_DIR_OFFSET+0
    lda FS_SCAN_OFFSET+1
    sta FS_DIR_OFFSET+1
    lda #1
    sta FS_SLOT_VALID
    rts
fat_find:
    jsr fat_validate_name
    bcc fat_branch_079
    jmp fat_return
fat_branch_079:
    lda #0
    sta FS_SLOT_VALID
    sta FAT_DIR_ATTR
    sta FS_ENUM_ACTIVE
    sta FS_ENUM_ACTIVE
    jsr fat_scan_start
    bcc fat_find_sector
    rts
fat_find_sector:
    lda FS_SCAN_LBA+0
    sta FS_IO_LBA+0
    lda FS_SCAN_LBA+1
    sta FS_IO_LBA+1
    lda FS_SCAN_LBA+2
    sta FS_IO_LBA+2
    lda FS_SCAN_LBA+3
    sta FS_IO_LBA+3
    jsr fat_read_meta
    bcc fat_branch_080
    jmp fat_return
fat_branch_080:
    lda #0
    sta FS_SCAN_OFFSET+0
    sta FS_SCAN_OFFSET+1
fat_find_entry:
    jsr fat_scan_ptr
    ldy #0
    lda (FS_PTR),y
    bne fat_branch_081
    jmp fat_find_end
fat_branch_081:
    cmp #$E5
    bne fat_branch_082
    jmp fat_find_free
fat_branch_082:
    ldy #11
    lda (FS_PTR),y
    and #$08
    beq fat_branch_083
    jmp fat_find_next
fat_branch_083:
    ldy #0
fat_find_name_loop:
    lda (FS_PTR),y
    cmp FAT_NAME,y
    beq fat_branch_084
    jmp fat_find_next
fat_branch_084:
    iny
    cpy #11
    beq fat_branch_085
    jmp fat_find_name_loop
fat_branch_085:
    ldy #11
    lda (FS_PTR),y
    and #$10
    beq fat_branch_086
    jmp fat_wrong_mode
fat_branch_086:
    jsr fat_remember_slot
    jmp lib_ok
fat_find_free:
    lda FS_SLOT_VALID
    beq fat_branch_087
    jmp fat_find_next
fat_branch_087:
    jsr fat_remember_slot
    jmp fat_find_next
fat_find_end:
    lda FS_SLOT_VALID
    beq fat_branch_088
    jmp fat_not_found
fat_branch_088:
    jsr fat_remember_slot
    lda #1
    sta FS_SLOT_END
    jmp fat_not_found
fat_find_next:
    ; Remember whether the immediately preceding on-disk entry was an LFN.
    ; Deletion refuses such files instead of leaving orphaned LFN entries.
    jsr fat_scan_ptr
    ldy #0
    lda (FS_PTR),y
    cmp #$E5
    beq p06_find_no_lfn
    ldy #11
    lda (FS_PTR),y
    cmp #$0F
    bne p06_find_no_lfn
    lda #1
    bne p06_find_lfn_store
p06_find_no_lfn:
    lda #0
p06_find_lfn_store:
    sta FAT_DIR_ATTR
    clc
    lda FS_SCAN_OFFSET
    adc #32
    sta FS_SCAN_OFFSET
    lda FS_SCAN_OFFSET+1
    adc #0
    sta FS_SCAN_OFFSET+1
    cmp #2
    beq fat_branch_089
    jmp fat_find_entry
fat_branch_089:
    jsr fat_scan_next_sector
    bcs p06_relax_1_1009
    jmp fat_find_sector
p06_relax_1_1009:
    cmp #ERR_EOF
    bne fat32_find_return
    jmp fat_not_found
fat32_find_return:
    rts
fat_reset_cursor:
    lda FS_CLUSTERS+0
    sta FS_CHAIN_LEFT+0
    lda FS_CLUSTERS+1
    sta FS_CHAIN_LEFT+1
    lda FS_CLUSTERS+2
    sta FS_CHAIN_LEFT+2
    lda FS_CLUSTERS+3
    sta FS_CHAIN_LEFT+3
    lda FS_CLUSTERS+2
    sta FS_CHAIN_LEFT+2
    lda FS_CLUSTERS+3
    sta FS_CHAIN_LEFT+3
    lda #0
    sta FS_POSITION+0
    sta FS_POSITION+1
    sta FS_POSITION+2
    sta FS_POSITION+3
    lda #0
    sta FS_SECTOR_IN
    sta FS_INDEX
    sta FS_INDEX+1
    sta FS_LOADED
    sta FS_DIRTY
    lda FS_FIRST+0
    sta FS_CURRENT+0
    lda FS_FIRST+1
    sta FS_CURRENT+1
    lda FS_FIRST+2
    sta FS_CURRENT+2
    lda FS_FIRST+3
    sta FS_CURRENT+3
    ldx #10
fat_save_open_name:
    lda FAT_NAME,x
    sta FS_OPEN_NAME,x
    dex
    bmi fat_branch_092
    jmp fat_save_open_name
fat_branch_092:
    rts
fat_open_read:
    jsr fat_require_closed
    bcc fat_branch_093
    jmp fat_return
fat_branch_093:
    jsr fat_find
    bcc fat_branch_094
    jmp fat_return
fat_branch_094:
    jsr fat_dir_ptr
    ldy #20
    lda (FS_PTR),y
    sta FS_FIRST+2
    iny
    lda (FS_PTR),y
    and #$0F
    sta FS_FIRST+3
    ldy #26
    lda (FS_PTR),y
    sta FS_FIRST
    iny
    lda (FS_PTR),y
    sta FS_FIRST+1
    ldy #28
    ldx #0
fat_open_size:
    lda (FS_PTR),y
    sta FS_SIZE,x
    iny
    inx
    cpx #4
    beq fat_branch_096
    jmp fat_open_size
fat_branch_096:
    lda #1
    sta FS_MODE
    jsr fat_reset_cursor
    jmp lib_ok
fat_create:
    jsr fat_require_closed
    bcc fat_branch_097
    jmp fat_return
fat_branch_097:
    jsr fat_find
    bcs fat_branch_098
    jmp fat_exists
fat_branch_098:
    cmp #7
    beq fat_branch_099
    jmp fat_return
fat_branch_099:
    lda FS_SLOT_VALID
    bne fat_branch_100
    jsr fat32_extend_root
    bcc fat_branch_100
    rts
fat_branch_100:
    jsr fat_keep_end_marker
    bcc fat_create_end_ok
    jmp fat_return
fat_create_end_ok:
    lda FS_DIR_LBA+0
    sta FS_IO_LBA+0
    lda FS_DIR_LBA+1
    sta FS_IO_LBA+1
    lda FS_DIR_LBA+2
    sta FS_IO_LBA+2
    lda FS_DIR_LBA+3
    sta FS_IO_LBA+3
    jsr fat_read_meta
    bcc fat_branch_101
    jmp fat_return
fat_branch_101:
    jsr fat_dir_ptr
    lda #0
    ldy #31
fat_create_clear_entry:
    sta (FS_PTR),y
    dey
    bmi fat_branch_102
    jmp fat_create_clear_entry
fat_branch_102:
    ldy #0
fat_create_copy_name:
    lda FAT_NAME,y
    sta (FS_PTR),y
    iny
    cpy #11
    beq fat_branch_103
    jmp fat_create_copy_name
fat_branch_103:
    lda #$20
    sta (FS_PTR),y
    jsr fat_set_timestamps
    jsr fat_write_meta
    bcc fat_branch_104
    jmp fat_return
fat_branch_104:
    lda #0
    sta FS_FIRST+0
    sta FS_FIRST+1
    sta FS_FIRST+2
    sta FS_FIRST+3
    lda #0
    sta FS_SIZE+0
    sta FS_SIZE+1
    sta FS_SIZE+2
    sta FS_SIZE+3
    lda #2
    sta FS_MODE
    jsr fat_reset_cursor
    jmp lib_ok
fat_set_timestamps:
    ldy #14
    lda #<FAT_TIME
    sta (FS_PTR),y
    ldy #22
    sta (FS_PTR),y
    lda #>FAT_TIME
    ldy #15
    sta (FS_PTR),y
    ldy #23
    sta (FS_PTR),y
    lda #<FAT_DATE
    ldy #16
    sta (FS_PTR),y
    ldy #18
    sta (FS_PTR),y
    ldy #24
    sta (FS_PTR),y
    lda #>FAT_DATE
    ldy #17
    sta (FS_PTR),y
    ldy #19
    sta (FS_PTR),y
    ldy #25
    sta (FS_PTR),y
    rts

fat_validate_cluster:
    lda FS_CLUSTER+3
    ora FS_CLUSTER+2
    ora FS_CLUSTER+1
    bne fat32_cluster_upper
    lda FS_CLUSTER
    cmp #2
    bcs p06_relax_0_1174
    jmp fat32_cluster_bad
p06_relax_0_1174:
fat32_cluster_upper:
    lda FS_CLUSTER+3
    cmp FS_MAX_CLUSTER+3
    bcc fat32_cluster_valid
    bne fat32_cluster_bad
    lda FS_CLUSTER+2
    cmp FS_MAX_CLUSTER+2
    bcc fat32_cluster_valid
    bne fat32_cluster_bad
    lda FS_CLUSTER+1
    cmp FS_MAX_CLUSTER+1
    bcc fat32_cluster_valid
    bne fat32_cluster_bad
    lda FS_CLUSTER+0
    cmp FS_MAX_CLUSTER+0
    bcc fat32_cluster_valid
    bne fat32_cluster_bad
    jmp fat32_cluster_bad
fat32_cluster_valid:
    clc
    rts
fat32_cluster_bad:
    jmp fat_bad_chain
fat_entry_sector:
    jsr fat_validate_cluster
    bcc fat32_entry_valid
    rts
fat32_entry_valid:
    lda FS_CLUSTER+0
    sta FS_TEMP32+0
    lda FS_CLUSTER+1
    sta FS_TEMP32+1
    lda FS_CLUSTER+2
    sta FS_TEMP32+2
    lda FS_CLUSTER+3
    sta FS_TEMP32+3
    ldx #7
fat32_entry_shift:
    lsr FS_TEMP32+3
    ror FS_TEMP32+2
    ror FS_TEMP32+1
    ror FS_TEMP32
    dex
    bne fat32_entry_shift
    lda FS_FAT+0
    sta FS_IO_LBA+0
    lda FS_FAT+1
    sta FS_IO_LBA+1
    lda FS_FAT+2
    sta FS_IO_LBA+2
    lda FS_FAT+3
    sta FS_IO_LBA+3
    clc
    lda FS_IO_LBA+0
    adc FS_TEMP32+0
    sta FS_IO_LBA+0
    lda FS_IO_LBA+1
    adc FS_TEMP32+1
    sta FS_IO_LBA+1
    lda FS_IO_LBA+2
    adc FS_TEMP32+2
    sta FS_IO_LBA+2
    lda FS_IO_LBA+3
    adc FS_TEMP32+3
    sta FS_IO_LBA+3
    clc
    rts
fat_entry_ptr:
    lda FS_CLUSTER
    and #$7F
    asl a
    sta FS_PTR
    lda #0
    rol a
    sta FS_PTR+1
    asl FS_PTR
    rol FS_PTR+1
    jmp fat_meta_ptr_add
fat_get_entry:
    jsr fat_entry_sector
    bcc fat_cache_branch_1
    jmp fat_return
fat_cache_branch_1:
    lda FS_FAT_CACHE_VALID
    bne fat_cache_branch_2
    jmp fat_get_cache_miss
fat_cache_branch_2:
    lda FS_IO_LBA+0
    cmp FS_FAT_CACHE_LBA+0
    beq fat_cache_branch_3
    jmp fat_get_cache_miss
fat_cache_branch_3:
    lda FS_IO_LBA+1
    cmp FS_FAT_CACHE_LBA+1
    beq fat_cache_branch_4
    jmp fat_get_cache_miss
fat_cache_branch_4:
    lda FS_IO_LBA+2
    cmp FS_FAT_CACHE_LBA+2
    beq fat_cache_branch_5
    jmp fat_get_cache_miss
fat_cache_branch_5:
    lda FS_IO_LBA+3
    cmp FS_FAT_CACHE_LBA+3
    beq fat_cache_branch_6
    jmp fat_get_cache_miss
fat_cache_branch_6:
    jmp fat_get_cache_hit
fat_get_cache_miss:
    jsr fat_read_meta
    bcc fat_cache_branch_7
    jmp fat_return
fat_cache_branch_7:
    lda FS_IO_LBA+0
    sta FS_FAT_CACHE_LBA+0
    lda FS_IO_LBA+1
    sta FS_FAT_CACHE_LBA+1
    lda FS_IO_LBA+2
    sta FS_FAT_CACHE_LBA+2
    lda FS_IO_LBA+3
    sta FS_FAT_CACHE_LBA+3
    lda #1
    sta FS_FAT_CACHE_VALID
fat_get_cache_hit:
    jsr fat_entry_ptr
    ldy #0
    lda (FS_PTR),y
    sta FS_VALUE
    iny
    lda (FS_PTR),y
    sta FS_VALUE+1
    iny
    lda (FS_PTR),y
    sta FS_VALUE+2
    iny
    lda (FS_PTR),y
    and #$0F
    sta FS_VALUE+3
    clc
    rts
fat_set_entry:
    jsr fat32_invalidate_info
    bcc fat32_set_info_ok
    rts
fat32_set_info_ok:
    jsr fat_entry_sector
    bcc fat_branch_114
    jmp fat_return
fat_branch_114:
    lda #0
    sta FS_FAT_COPY
fat_set_copy:
    jsr fat_read_meta
    bcc fat_branch_115
    jmp fat_return
fat_branch_115:
    jsr fat_entry_ptr
    ldy #0
    lda FS_VALUE
    sta (FS_PTR),y
    iny
    lda FS_VALUE+1
    sta (FS_PTR),y
    iny
    lda FS_VALUE+2
    sta (FS_PTR),y
    iny
    lda (FS_PTR),y
    and #$F0
    ora FS_VALUE+3
    sta (FS_PTR),y
    jsr fat_write_meta
    bcc fat_branch_116
    jmp fat_return
fat_branch_116:
    inc FS_FAT_COPY
    lda FS_FAT_COPY
    cmp FS_FATS
    bne fat_branch_117
    jmp fat_set_finished
fat_branch_117:
    lda #0
    sta FS_TEMP32+0
    sta FS_TEMP32+1
    sta FS_TEMP32+2
    sta FS_TEMP32+3
    lda FS_FAT_SIZE+0
    sta FS_TEMP32+0
    lda FS_FAT_SIZE+1
    sta FS_TEMP32+1
    lda FS_FAT_SIZE+2
    sta FS_TEMP32+2
    lda FS_FAT_SIZE+3
    sta FS_TEMP32+3
    clc
    lda FS_IO_LBA+0
    adc FS_TEMP32+0
    sta FS_IO_LBA+0
    lda FS_IO_LBA+1
    adc FS_TEMP32+1
    sta FS_IO_LBA+1
    lda FS_IO_LBA+2
    adc FS_TEMP32+2
    sta FS_IO_LBA+2
    lda FS_IO_LBA+3
    adc FS_TEMP32+3
    sta FS_IO_LBA+3
    jmp fat_set_copy
fat_set_finished:
    clc
    rts
fat_allocate_cluster:
    lda FS_CLUSTERS+0
    sta FS_ALLOC_LEFT+0
    lda FS_CLUSTERS+1
    sta FS_ALLOC_LEFT+1
    lda FS_CLUSTERS+2
    sta FS_ALLOC_LEFT+2
    lda FS_CLUSTERS+3
    sta FS_ALLOC_LEFT+3
fat_allocate_scan:
    lda FS_ALLOC_NEXT+0
    sta FS_CLUSTER+0
    lda FS_ALLOC_NEXT+1
    sta FS_CLUSTER+1
    lda FS_ALLOC_NEXT+2
    sta FS_CLUSTER+2
    lda FS_ALLOC_NEXT+3
    sta FS_CLUSTER+3
    jsr fat_get_entry
    bcc fat_branch_118
    jmp fat_return
fat_branch_118:
    lda FS_VALUE
    ora FS_VALUE+1
    ora FS_VALUE+2
    ora FS_VALUE+3
    bne fat_branch_119
    jmp fat_allocate_found
fat_branch_119:
    jsr fat_advance_hint
    sec
    lda FS_ALLOC_LEFT+0
    sbc #1
    sta FS_ALLOC_LEFT+0
    lda FS_ALLOC_LEFT+1
    sbc #0
    sta FS_ALLOC_LEFT+1
    lda FS_ALLOC_LEFT+2
    sbc #0
    sta FS_ALLOC_LEFT+2
    lda FS_ALLOC_LEFT+3
    sbc #0
    sta FS_ALLOC_LEFT+3
    lda FS_ALLOC_LEFT
    ora FS_ALLOC_LEFT+1
    ora FS_ALLOC_LEFT+2
    ora FS_ALLOC_LEFT+3
    beq fat32_alloc_empty
    jmp fat_allocate_scan
fat32_alloc_empty:
    jmp fat_no_space
fat_allocate_found:
    lda #$FF
    sta FS_VALUE
    sta FS_VALUE+1
    sta FS_VALUE+2
    lda #$0F
    sta FS_VALUE+3
    jsr fat_set_entry
    bcc fat_branch_122
    jmp fat_return
fat_branch_122:
    jsr fat_advance_hint
    clc
    rts
fat_advance_hint:
    clc
    lda FS_ALLOC_NEXT+0
    adc #1
    sta FS_ALLOC_NEXT+0
    lda FS_ALLOC_NEXT+1
    adc #0
    sta FS_ALLOC_NEXT+1
    lda FS_ALLOC_NEXT+2
    adc #0
    sta FS_ALLOC_NEXT+2
    lda FS_ALLOC_NEXT+3
    adc #0
    sta FS_ALLOC_NEXT+3
    lda FS_ALLOC_NEXT+3
    cmp FS_MAX_CLUSTER+3
    bcs p06_relax_0_1467
    jmp fat_hint_done
p06_relax_0_1467:
    beq p06_relax_0_1468
    jmp fat32_hint_wrap
p06_relax_0_1468:
    lda FS_ALLOC_NEXT+2
    cmp FS_MAX_CLUSTER+2
    bcs p06_relax_0_1471
    jmp fat_hint_done
p06_relax_0_1471:
    bne fat32_hint_wrap
    lda FS_ALLOC_NEXT+1
    cmp FS_MAX_CLUSTER+1
    bcs p06_relax_0_1475
    jmp fat_hint_done
p06_relax_0_1475:
    bne fat32_hint_wrap
    lda FS_ALLOC_NEXT+0
    cmp FS_MAX_CLUSTER+0
    bcc fat_hint_done
    bne fat32_hint_wrap
    jmp fat32_hint_wrap
fat32_hint_wrap:
    lda #2
    sta FS_ALLOC_NEXT
    lda #0
    sta FS_ALLOC_NEXT+1
    sta FS_ALLOC_NEXT+2
    sta FS_ALLOC_NEXT+3
fat_hint_done:
    rts
fat_attach_new_cluster:
    lda FS_CURRENT+0
    sta FS_PREVIOUS+0
    lda FS_CURRENT+1
    sta FS_PREVIOUS+1
    lda FS_CURRENT+2
    sta FS_PREVIOUS+2
    lda FS_CURRENT+3
    sta FS_PREVIOUS+3
    jsr fat_allocate_cluster
    bcc fat_branch_127
    jmp fat_return
fat_branch_127:
    lda FS_CLUSTER+0
    sta FS_NEW+0
    lda FS_CLUSTER+1
    sta FS_NEW+1
    lda FS_CLUSTER+2
    sta FS_NEW+2
    lda FS_CLUSTER+3
    sta FS_NEW+3
    lda FS_PREVIOUS
    ora FS_PREVIOUS+1
    ora FS_PREVIOUS+2
    ora FS_PREVIOUS+3
    bne fat_branch_128
    jmp fat_attach_first
fat_branch_128:
    lda FS_NEW+0
    sta FS_VALUE+0
    lda FS_NEW+1
    sta FS_VALUE+1
    lda FS_NEW+2
    sta FS_VALUE+2
    lda FS_NEW+3
    sta FS_VALUE+3
    lda FS_PREVIOUS+0
    sta FS_CLUSTER+0
    lda FS_PREVIOUS+1
    sta FS_CLUSTER+1
    lda FS_PREVIOUS+2
    sta FS_CLUSTER+2
    lda FS_PREVIOUS+3
    sta FS_CLUSTER+3
    jsr fat_set_entry
    bcc fat_branch_129
    jmp fat_return
fat_branch_129:
    jmp fat_attach_finish
fat_attach_first:
    lda FS_NEW+0
    sta FS_FIRST+0
    lda FS_NEW+1
    sta FS_FIRST+1
    lda FS_NEW+2
    sta FS_FIRST+2
    lda FS_NEW+3
    sta FS_FIRST+3
fat_attach_finish:
    lda FS_NEW+0
    sta FS_CURRENT+0
    lda FS_NEW+1
    sta FS_CURRENT+1
    lda FS_NEW+2
    sta FS_CURRENT+2
    lda FS_NEW+3
    sta FS_CURRENT+3
    lda #0
    sta FS_SECTOR_IN
    clc
    rts

fat_calc_file_lba:
    lda FS_CURRENT+0
    sta FS_CLUSTER+0
    lda FS_CURRENT+1
    sta FS_CLUSTER+1
    lda FS_CURRENT+2
    sta FS_CLUSTER+2
    lda FS_CURRENT+3
    sta FS_CLUSTER+3
    jsr fat_validate_cluster
    bcc fat_branch_130
    jmp fat_return
fat_branch_130:
    lda #0
    sta FS_TEMP32+0
    sta FS_TEMP32+1
    sta FS_TEMP32+2
    sta FS_TEMP32+3
    sec
    lda FS_CURRENT
    sbc #2
    sta FS_TEMP32
    lda FS_CURRENT+1
    sbc #0
    sta FS_TEMP32+1
    lda FS_CURRENT+2
    sbc #0
    sta FS_TEMP32+2
    lda FS_CURRENT+3
    sbc #0
    sta FS_TEMP32+3
    lda FS_SPC
    sta FS_SHIFT
fat_calc_multiply:
    lda FS_SHIFT
    cmp #1
    bne fat_branch_131
    jmp fat_calc_add_base
fat_branch_131:
    asl FS_TEMP32
    rol FS_TEMP32+1
    rol FS_TEMP32+2
    rol FS_TEMP32+3
    lsr FS_SHIFT
    jmp fat_calc_multiply
fat_calc_add_base:
    lda FS_DATA+0
    sta FS_IO_LBA+0
    lda FS_DATA+1
    sta FS_IO_LBA+1
    lda FS_DATA+2
    sta FS_IO_LBA+2
    lda FS_DATA+3
    sta FS_IO_LBA+3
    clc
    lda FS_IO_LBA+0
    adc FS_TEMP32+0
    sta FS_IO_LBA+0
    lda FS_IO_LBA+1
    adc FS_TEMP32+1
    sta FS_IO_LBA+1
    lda FS_IO_LBA+2
    adc FS_TEMP32+2
    sta FS_IO_LBA+2
    lda FS_IO_LBA+3
    adc FS_TEMP32+3
    sta FS_IO_LBA+3
    lda #0
    sta FS_TEMP32+0
    sta FS_TEMP32+1
    sta FS_TEMP32+2
    sta FS_TEMP32+3
    lda FS_SECTOR_IN
    sta FS_TEMP32
    clc
    lda FS_IO_LBA+0
    adc FS_TEMP32+0
    sta FS_IO_LBA+0
    lda FS_IO_LBA+1
    adc FS_TEMP32+1
    sta FS_IO_LBA+1
    lda FS_IO_LBA+2
    adc FS_TEMP32+2
    sta FS_IO_LBA+2
    lda FS_IO_LBA+3
    adc FS_TEMP32+3
    sta FS_IO_LBA+3
    clc
    rts
fat_flush:
    lda FS_DIRTY
    bne fat_branch_132
    jmp fat_flush_done
fat_branch_132:
    jsr fat_calc_file_lba
    bcc fat_branch_133
    jmp fat_return
fat_branch_133:
    jsr fat_write_file_sector
    bcc fat_branch_134
    jmp fat_return
fat_branch_134:
    lda #0
    sta FS_DIRTY
fat_flush_done:
    clc
    rts
fat_prepare_file_buffer:
    ; A failed full-sector flush leaves a full buffer queued for fat_close.
    ; Refuse further byte writes instead of indexing past its 512-byte end.
    lda FS_INDEX+1
    cmp #2
    bcc fat_prepare_index_safe
    lda FS_LOADED
    beq fat_prepare_index_safe
    jmp fat_wrong_mode
fat_prepare_index_safe:
    lda FS_LOADED
    beq fat_branch_135
    jmp fat_prepare_done
fat_branch_135:
    lda FS_CURRENT
    ora FS_CURRENT+1
    ora FS_CURRENT+2
    ora FS_CURRENT+3
    beq fat_branch_136
    jmp fat_prepare_check_sector
fat_branch_136:
    lda FS_MODE
    cmp #2
    beq fat_branch_137
    jmp fat_bad_chain
fat_branch_137:
    jsr fat_attach_new_cluster
    bcc fat_branch_138
    jmp fat_return
fat_branch_138:
fat_prepare_check_sector:
    lda FS_SECTOR_IN
    cmp FS_SPC
    bcs fat_branch_139
    jmp fat_prepare_load
fat_branch_139:
    lda FS_CHAIN_LEFT
    ora FS_CHAIN_LEFT+1
    ora FS_CHAIN_LEFT+2
    ora FS_CHAIN_LEFT+3
    bne fat32_budget_ok
    jmp fat_bad_chain
fat32_budget_ok:
    sec
    lda FS_CHAIN_LEFT+0
    sbc #1
    sta FS_CHAIN_LEFT+0
    lda FS_CHAIN_LEFT+1
    sbc #0
    sta FS_CHAIN_LEFT+1
    lda FS_CHAIN_LEFT+2
    sbc #0
    sta FS_CHAIN_LEFT+2
    lda FS_CHAIN_LEFT+3
    sbc #0
    sta FS_CHAIN_LEFT+3
    lda FS_CURRENT+0
    sta FS_CLUSTER+0
    lda FS_CURRENT+1
    sta FS_CLUSTER+1
    lda FS_CURRENT+2
    sta FS_CLUSTER+2
    lda FS_CURRENT+3
    sta FS_CLUSTER+3
    jsr fat_get_entry
    bcc fat_branch_140
    rts
fat_branch_140:
    jsr fat32_eoc
    bcc fat_prepare_follow
    jmp fat_branch_142
fat_branch_142:
    lda FS_MODE
    cmp #2
    beq fat_branch_143
    jmp fat_bad_chain
fat_branch_143:
    jsr fat_attach_new_cluster
    bcc fat_branch_144
    jmp fat_return
fat_branch_144:
    jmp fat_prepare_load
fat_prepare_follow:
    lda FS_VALUE+0
    sta FS_CURRENT+0
    lda FS_VALUE+1
    sta FS_CURRENT+1
    lda FS_VALUE+2
    sta FS_CURRENT+2
    lda FS_VALUE+3
    sta FS_CURRENT+3
    lda #0
    sta FS_SECTOR_IN
fat_prepare_load:
    jsr fat_calc_file_lba
    bcc fat_branch_145
    jmp fat_return
fat_branch_145:
    lda FS_MODE
    cmp #1
    bne fat_branch_146
    jmp fat_prepare_read
fat_branch_146:
    lda #<FAT_FILE_BUFFER
    sta FS_PTR
    lda #>FAT_FILE_BUFFER
    sta FS_PTR+1
    lda #0
    ldy #0
fat_prepare_clear0:
    sta (FS_PTR),y
    iny
    beq fat_branch_147
    jmp fat_prepare_clear0
fat_branch_147:
    inc FS_PTR+1
fat_prepare_clear1:
    sta (FS_PTR),y
    iny
    beq fat_branch_148
    jmp fat_prepare_clear1
fat_branch_148:
    jmp fat_prepare_mark
fat_prepare_read:
    jsr fat_read_file_sector
    bcc fat_branch_149
    jmp fat_return
fat_branch_149:
fat_prepare_mark:
    lda #0
    sta FS_INDEX
    sta FS_INDEX+1
    sta FS_DIRTY
    lda #1
    sta FS_LOADED
fat_prepare_done:
    clc
    rts
fat_file_byte_ptr:
    lda FS_INDEX+0
    sta FS_PTR+0
    lda FS_INDEX+1
    sta FS_PTR+1
    clc
    lda FS_PTR
    adc #<FAT_FILE_BUFFER
    sta FS_PTR
    lda FS_PTR+1
    adc #>FAT_FILE_BUFFER
    sta FS_PTR+1
    rts
fat_advance_position:
    clc
    lda FS_POSITION+0
    adc #1
    sta FS_POSITION+0
    lda FS_POSITION+1
    adc #0
    sta FS_POSITION+1
    lda FS_POSITION+2
    adc #0
    sta FS_POSITION+2
    lda FS_POSITION+3
    adc #0
    sta FS_POSITION+3
    clc
    lda FS_INDEX+0
    adc #1
    sta FS_INDEX+0
    lda FS_INDEX+1
    adc #0
    sta FS_INDEX+1
    rts
fat_getc:
    lda FS_MODE
    cmp #1
    beq fat_branch_150
    jmp fat_wrong_mode
fat_branch_150:
    lda FS_POSITION+3
    cmp FS_SIZE+3
    bcs fat_branch_151
    jmp fat_getc_available
fat_branch_151:
    beq fat_branch_152
    jmp fat_bad_chain
fat_branch_152:
    lda FS_POSITION+2
    cmp FS_SIZE+2
    bcs fat_branch_153
    jmp fat_getc_available
fat_branch_153:
    beq fat_branch_154
    jmp fat_bad_chain
fat_branch_154:
    lda FS_POSITION+1
    cmp FS_SIZE+1
    bcs fat_branch_155
    jmp fat_getc_available
fat_branch_155:
    beq fat_branch_156
    jmp fat_bad_chain
fat_branch_156:
    lda FS_POSITION+0
    cmp FS_SIZE+0
    bcs fat_branch_157
    jmp fat_getc_available
fat_branch_157:
    beq fat_branch_158
    jmp fat_bad_chain
fat_branch_158:
    jmp fat_eof
fat_getc_available:
    jsr fat_prepare_file_buffer
    bcc fat_branch_159
    jmp fat_return
fat_branch_159:
    jsr fat_file_byte_ptr
    ldy #0
    lda (FS_PTR),y
    sta FS_BYTE
    jsr fat_advance_position
    lda FS_INDEX+1
    cmp #2
    beq fat_branch_160
    jmp fat_getc_done
fat_branch_160:
    lda #0
    sta FS_LOADED
    inc FS_SECTOR_IN
fat_getc_done:
    lda #0
    sta LIB_ERROR
    lda FS_BYTE
    clc
    rts
fat_putc:
    sta FS_BYTE
    lda FS_MODE
    cmp #2
    beq fat_branch_161
    jmp fat_wrong_mode
fat_branch_161:
    lda FS_POSITION
    and FS_POSITION+1
    and FS_POSITION+2
    and FS_POSITION+3
    cmp #$FF
    bne p06_putc_in_range
    jmp fat_no_space
p06_putc_in_range:
    jsr fat_prepare_file_buffer
    bcc fat_branch_162
    jmp fat_return
fat_branch_162:
    jsr fat_file_byte_ptr
    lda FS_BYTE
    ldy #0
    sta (FS_PTR),y
    lda #1
    sta FS_DIRTY
    jsr fat_advance_position
    lda FS_POSITION+0
    sta FS_SIZE+0
    lda FS_POSITION+1
    sta FS_SIZE+1
    lda FS_POSITION+2
    sta FS_SIZE+2
    lda FS_POSITION+3
    sta FS_SIZE+3
    lda FS_INDEX+1
    cmp #2
    beq fat_branch_163
    jmp fat_putc_done
fat_branch_163:
    jsr fat_flush
    bcc fat_branch_164
    jmp fat_return
fat_branch_164:
    lda #0
    sta FS_LOADED
    inc FS_SECTOR_IN
fat_putc_done:
    jmp lib_ok

fat_begin_bulk:
    lda #0
    sta FAT_TRANSFERRED+0
    sta FAT_TRANSFERRED+1
    lda FAT_DATA_PTR+0
    sta FS_USER_PTR+0
    lda FAT_DATA_PTR+1
    sta FS_USER_PTR+1
    lda FAT_COUNT+0
    sta FS_REMAIN+0
    lda FAT_COUNT+1
    sta FS_REMAIN+1
    clc
    lda FAT_DATA_PTR
    adc FAT_COUNT
    lda FAT_DATA_PTR+1
    adc FAT_COUNT+1
    bcc fat_branch_165
    jmp sd_error_buffer
fat_branch_165:
    clc
    rts
fat_bulk_advance:
    clc
    lda FS_USER_PTR+0
    adc #1
    sta FS_USER_PTR+0
    lda FS_USER_PTR+1
    adc #0
    sta FS_USER_PTR+1
    clc
    lda FAT_TRANSFERRED+0
    adc #1
    sta FAT_TRANSFERRED+0
    lda FAT_TRANSFERRED+1
    adc #0
    sta FAT_TRANSFERRED+1
    lda FS_REMAIN
    beq fat_branch_166
    jmp fat_bulk_dec
fat_branch_166:
    dec FS_REMAIN+1
fat_bulk_dec:
    dec FS_REMAIN
    lda FS_REMAIN
    ora FS_REMAIN+1
    rts
fat_read:
    lda FS_MODE
    cmp #1
    beq fat_branch_167
    jmp fat_wrong_mode
fat_branch_167:
    jsr fat_begin_bulk
    bcc fat_branch_168
    jmp fat_return
fat_branch_168:
    lda FS_REMAIN
    ora FS_REMAIN+1
    bne fat_branch_169
    jmp fat_bulk_done
fat_branch_169:
fat_read_loop:
    jsr fat_getc
    bcs fat_branch_170
    jmp fat_read_store
fat_branch_170:
    cmp #1
    bne fat_branch_171
    jmp fat_bulk_done
fat_branch_171:
    sec
    rts
fat_read_store:
    ldy #0
    sta (FS_USER_PTR),y
    jsr fat_bulk_advance
    beq fat_branch_172
    jmp fat_read_loop
fat_branch_172:
fat_bulk_done:
    jmp lib_ok
fat_write:
    lda FS_MODE
    cmp #2
    beq fat_branch_173
    jmp fat_wrong_mode
fat_branch_173:
    jsr fat_begin_bulk
    bcc fat_branch_174
    jmp fat_return
fat_branch_174:
    lda FS_REMAIN
    ora FS_REMAIN+1
    bne fat_branch_175
    jmp fat_bulk_done
fat_branch_175:
fat_write_loop:
    ldy #0
    lda (FS_USER_PTR),y
    jsr fat_putc
    bcc fat_branch_176
    jmp fat_return
fat_branch_176:
    jsr fat_bulk_advance
    beq fat_branch_177
    jmp fat_write_loop
fat_branch_177:
    jmp lib_ok
fat_close:
    lda FS_MODE
    bne fat_branch_178
    jmp fat_wrong_mode
fat_branch_178:
    cmp #1
    bne fat_branch_179
    jmp fat_close_done
fat_branch_179:
    jsr fat_flush
    bcc fat_branch_180
    jmp fat_return
fat_branch_180:
    lda FS_DIR_LBA+0
    sta FS_IO_LBA+0
    lda FS_DIR_LBA+1
    sta FS_IO_LBA+1
    lda FS_DIR_LBA+2
    sta FS_IO_LBA+2
    lda FS_DIR_LBA+3
    sta FS_IO_LBA+3
    jsr fat_read_meta
    bcc fat_branch_181
    jmp fat_return
fat_branch_181:
    jsr fat_dir_ptr
    ldy #0
fat_close_check_name:
    lda (FS_PTR),y
    cmp FS_OPEN_NAME,y
    beq fat_branch_182
    jmp fat_wrong_mode
fat_branch_182:
    iny
    cpy #11
    beq fat_branch_183
    jmp fat_close_check_name
fat_branch_183:
    ldy #20
    lda FS_FIRST+2
    sta (FS_PTR),y
    iny
    lda FS_FIRST+3
    sta (FS_PTR),y
    ldy #26
    lda FS_FIRST
    sta (FS_PTR),y
    iny
    lda FS_FIRST+1
    sta (FS_PTR),y
    ldy #28
    ldx #0
fat_close_size:
    lda FS_SIZE,x
    sta (FS_PTR),y
    iny
    inx
    cpx #4
    beq fat_branch_184
    jmp fat_close_size
fat_branch_184:
    ldy #22
    lda #<FAT_TIME
    sta (FS_PTR),y
    iny
    lda #>FAT_TIME
    sta (FS_PTR),y
    iny
    lda #<FAT_DATE
    sta (FS_PTR),y
    iny
    lda #>FAT_DATE
    sta (FS_PTR),y
    jsr fat_write_meta
    bcc fat_branch_185
    jmp fat_return
fat_branch_185:
fat_close_done:
    lda #0
    sta FS_MODE
    sta FS_LOADED
    sta FS_DIRTY
    jmp lib_ok

; Root listing: fat_dir_first returns the first entry; fat_dir_next advances.
; A=1,C=1 means end of directory. Outputs FAT_NAME, FAT_DIR_SIZE, FAT_DIR_ATTR.
fat_dir_first:
    jsr fat_require_closed
    bcc fat_dir_branch_1
    jmp fat_return
fat_dir_branch_1:
    jsr fat_scan_start
    bcc fat32_enum_start
    rts
fat32_enum_start:
    lda #1
    sta FS_ENUM_ACTIVE
fat_dir_next:
    jsr fat_require_closed
    bcc fat_dir_branch_2
    jmp fat_return
fat_dir_branch_2:
    lda FS_ENUM_ACTIVE
    bne fat_dir_branch_3
    jmp fat_eof
fat_dir_branch_3:
    lda FS_SCAN_LEFT
    bne fat_dir_branch_4
    jmp fat_dir_end
fat_dir_branch_4:
    lda FS_SCAN_LBA+0
    sta FS_IO_LBA+0
    lda FS_SCAN_LBA+1
    sta FS_IO_LBA+1
    lda FS_SCAN_LBA+2
    sta FS_IO_LBA+2
    lda FS_SCAN_LBA+3
    sta FS_IO_LBA+3
    jsr fat_read_meta
    bcc fat_dir_branch_5
    jmp fat_return
fat_dir_branch_5:
fat_dir_test:
    jsr fat_scan_ptr
    ldy #0
    lda (FS_PTR),y
    bne fat_dir_branch_6
    jmp fat_dir_end
fat_dir_branch_6:
    cmp #$E5
    bne fat_dir_branch_7
    jmp fat_dir_skip
fat_dir_branch_7:
    ldy #11
    lda (FS_PTR),y
    and #8
    beq fat_dir_branch_8
    jmp fat_dir_skip
fat_dir_branch_8:
    lda (FS_PTR),y
    sta FAT_DIR_ATTR
    ldy #0
fat_dir_name:
    lda (FS_PTR),y
    sta FAT_NAME,y
    iny
    cpy #11
    beq fat_dir_branch_9
    jmp fat_dir_name
fat_dir_branch_9:
    ldy #28
    ldx #0
fat_dir_size_copy:
    lda (FS_PTR),y
    sta FAT_DIR_SIZE,x
    iny
    inx
    cpx #4
    beq fat_dir_branch_10
    jmp fat_dir_size_copy
fat_dir_branch_10:
    jsr fat_dir_advance
    bcc fat32_enum_ok
    cmp #ERR_EOF
    beq fat32_enum_ok
    rts
fat32_enum_ok:
    jmp lib_ok
fat_dir_skip:
    jsr fat_dir_advance
    bcc fat32_skip_ok
    cmp #ERR_EOF
    bne p06_relax_0_2217
    jmp fat_dir_end
p06_relax_0_2217:
    rts
fat32_skip_ok:
    lda FS_SCAN_OFFSET
    ora FS_SCAN_OFFSET+1
    bne fat_dir_branch_11
    jmp fat_dir_next
fat_dir_branch_11:
    jmp fat_dir_test
fat_dir_advance:
    clc
    lda FS_SCAN_OFFSET
    adc #32
    sta FS_SCAN_OFFSET
    lda FS_SCAN_OFFSET+1
    adc #0
    sta FS_SCAN_OFFSET+1
    cmp #2
    beq fat32_enum_next_sector
    clc
    rts
fat32_enum_next_sector:
    lda #0
    sta FS_SCAN_OFFSET
    sta FS_SCAN_OFFSET+1
    jmp fat_scan_next_sector
fat_dir_end:
    lda #0
    sta FS_ENUM_ACTIVE
    jmp fat_eof
fat_unmount:
    jsr fat_require_closed
    bcc fat_dir_branch_14
    jmp fat_return
fat_dir_branch_14:
    lda #0
    sta FS_MOUNTED
    sta FS_FAT_CACHE_VALID
    sta FS_ENUM_ACTIVE
    jmp lib_ok

; Inserting at a 00 end marker must keep the following entry terminated,
; including when that entry lies in the next root-directory sector.
fat_keep_end_marker:
    lda FS_SLOT_END
    bne fat32_keep_needed
    clc
    rts
fat32_keep_needed:
    lda FS_DIR_OFFSET
    clc
    adc #32
    sta FS_SCAN_OFFSET
    lda FS_DIR_OFFSET+1
    adc #0
    sta FS_SCAN_OFFSET+1
    cmp #2
    bcs p06_relax_0_2274
    jmp fat32_keep_same
p06_relax_0_2274:
    jsr fat_scan_next_sector
    bcc fat32_keep_cross
    cmp #ERR_EOF
    bne p06_relax_0_2278
    jmp fat32_keep_done
p06_relax_0_2278:
    rts
fat32_keep_cross:
    lda #0
    sta FS_SCAN_OFFSET
    sta FS_SCAN_OFFSET+1
fat32_keep_same:
    lda FS_SCAN_LBA+0
    sta FS_IO_LBA+0
    lda FS_SCAN_LBA+1
    sta FS_IO_LBA+1
    lda FS_SCAN_LBA+2
    sta FS_IO_LBA+2
    lda FS_SCAN_LBA+3
    sta FS_IO_LBA+3
    jsr fat_read_meta
    bcc fat32_keep_read
    rts
fat32_keep_read:
    jsr fat_scan_ptr
    lda #0
    ldy #0
    sta (FS_PTR),y
    jmp fat_write_meta
fat32_keep_done:
    clc
    rts

; Cluster-chain root scanner. FS_CURRENT is scratch only while closed.
fat_scan_start:
    lda FS_ROOT_CLUSTER+0
    sta FS_SCAN_CLUSTER+0
    lda FS_ROOT_CLUSTER+1
    sta FS_SCAN_CLUSTER+1
    lda FS_ROOT_CLUSTER+2
    sta FS_SCAN_CLUSTER+2
    lda FS_ROOT_CLUSTER+3
    sta FS_SCAN_CLUSTER+3
    lda FS_CLUSTERS+0
    sta FS_SCAN_BOUND+0
    lda FS_CLUSTERS+1
    sta FS_SCAN_BOUND+1
    lda FS_CLUSTERS+2
    sta FS_SCAN_BOUND+2
    lda FS_CLUSTERS+3
    sta FS_SCAN_BOUND+3
    lda #0
    sta FS_SCAN_OFFSET
    sta FS_SCAN_OFFSET+1
    sta FS_SCAN_SECTOR
    lda #1
    sta FS_SCAN_LEFT
    jmp fat_scan_calc
fat_scan_next_sector:
    inc FS_SCAN_SECTOR
    lda FS_SCAN_SECTOR
    cmp FS_SPC
    bcc p06_relax_0_2335
    jmp fat32_scan_follow
p06_relax_0_2335:
    clc
    lda FS_SCAN_LBA+0
    adc #1
    sta FS_SCAN_LBA+0
    lda FS_SCAN_LBA+1
    adc #0
    sta FS_SCAN_LBA+1
    lda FS_SCAN_LBA+2
    adc #0
    sta FS_SCAN_LBA+2
    lda FS_SCAN_LBA+3
    adc #0
    sta FS_SCAN_LBA+3
    clc
    rts
fat32_scan_follow:
    lda FS_SCAN_BOUND
    ora FS_SCAN_BOUND+1
    ora FS_SCAN_BOUND+2
    ora FS_SCAN_BOUND+3
    beq p06_relax_0_2356
    jmp fat32_scan_budget
p06_relax_0_2356:
    jmp fat_bad_chain
fat32_scan_budget:
    sec
    lda FS_SCAN_BOUND+0
    sbc #1
    sta FS_SCAN_BOUND+0
    lda FS_SCAN_BOUND+1
    sbc #0
    sta FS_SCAN_BOUND+1
    lda FS_SCAN_BOUND+2
    sbc #0
    sta FS_SCAN_BOUND+2
    lda FS_SCAN_BOUND+3
    sbc #0
    sta FS_SCAN_BOUND+3
    lda FS_SCAN_CLUSTER+0
    sta FS_CLUSTER+0
    lda FS_SCAN_CLUSTER+1
    sta FS_CLUSTER+1
    lda FS_SCAN_CLUSTER+2
    sta FS_CLUSTER+2
    lda FS_SCAN_CLUSTER+3
    sta FS_CLUSTER+3
    jsr fat_get_entry
    bcs p06_relax_0_2381
    jmp fat32_scan_entry
p06_relax_0_2381:
    rts
fat32_scan_entry:
    jsr fat32_eoc
    bcs p06_relax_0_2385
    jmp fat32_scan_link
p06_relax_0_2385:
    lda #0
    sta FS_SCAN_LEFT
    jmp fat_eof
fat32_scan_link:
    lda FS_VALUE+0
    sta FS_SCAN_CLUSTER+0
    lda FS_VALUE+1
    sta FS_SCAN_CLUSTER+1
    lda FS_VALUE+2
    sta FS_SCAN_CLUSTER+2
    lda FS_VALUE+3
    sta FS_SCAN_CLUSTER+3
    lda #0
    sta FS_SCAN_SECTOR
fat_scan_calc:
    lda FS_SCAN_CLUSTER+0
    sta FS_CURRENT+0
    lda FS_SCAN_CLUSTER+1
    sta FS_CURRENT+1
    lda FS_SCAN_CLUSTER+2
    sta FS_CURRENT+2
    lda FS_SCAN_CLUSTER+3
    sta FS_CURRENT+3
    lda FS_SCAN_SECTOR
    sta FS_SECTOR_IN
    jsr fat_calc_file_lba
    bcs p06_relax_0_2412
    jmp fat32_scan_calced
p06_relax_0_2412:
    rts
fat32_scan_calced:
    lda FS_IO_LBA+0
    sta FS_SCAN_LBA+0
    lda FS_IO_LBA+1
    sta FS_SCAN_LBA+1
    lda FS_IO_LBA+2
    sta FS_SCAN_LBA+2
    lda FS_IO_LBA+3
    sta FS_SCAN_LBA+3
    clc
    rts

fat32_eoc:
    lda FS_VALUE+3
    cmp #$0F
    beq p06_relax_0_2429
    jmp fat32_not_eoc
p06_relax_0_2429:
    lda FS_VALUE+2
    and FS_VALUE+1
    cmp #$FF
    beq p06_relax_0_2433
    jmp fat32_not_eoc
p06_relax_0_2433:
    lda FS_VALUE
    cmp #$F8
    rts
fat32_not_eoc:
    clc
    rts

; Mark FSInfo hints unknown before any FAT mutation. No write on read-only mount.
fat32_invalidate_info:
    lda FS_INFO_DIRTY
    bne p06_relax_0_2444
    jmp fat32_info_start
p06_relax_0_2444:
    clc
    rts
fat32_info_start:
    lda FS_INFO_SECTOR
    ora FS_INFO_SECTOR+1
    bne p06_relax_0_2450
    jmp fat32_info_done
p06_relax_0_2450:
    lda FS_INFO_SECTOR
    ldx FS_INFO_SECTOR+1
    jsr fat32_info_write
    bcs p06_relax_0_2454
    jmp fat32_info_backup
p06_relax_0_2454:
    rts
fat32_info_backup:
    lda FS_BACKUP_INFO
    ora FS_BACKUP_INFO+1
    bne p06_relax_0_2459
    jmp fat32_info_done
p06_relax_0_2459:
    lda FS_BACKUP_INFO
    ldx FS_BACKUP_INFO+1
    jsr fat32_info_write
    bcs p06_relax_0_2463
    jmp fat32_info_done
p06_relax_0_2463:
    rts
fat32_info_done:
    lda #1
    sta FS_INFO_DIRTY
    clc
    rts
fat32_info_write:
    clc
    adc FS_VOLUME
    sta FS_IO_LBA
    txa
    adc FS_VOLUME+1
    sta FS_IO_LBA+1
    lda FS_VOLUME+2
    adc #0
    sta FS_IO_LBA+2
    lda FS_VOLUME+3
    adc #0
    sta FS_IO_LBA+3
    jsr fat_read_meta
    bcs p06_relax_0_2484
    jmp fat32_info_check
p06_relax_0_2484:
    rts
fat32_info_check:
    lda FAT_META_BUFFER
    cmp #$52
    beq p06_relax_0_2489
    jmp fat32_info_skip
p06_relax_0_2489:
    lda FAT_META_BUFFER+1
    cmp #$52
    beq p06_relax_0_2492
    jmp fat32_info_skip
p06_relax_0_2492:
    lda FAT_META_BUFFER+2
    cmp #$61
    beq p06_relax_0_2495
    jmp fat32_info_skip
p06_relax_0_2495:
    lda FAT_META_BUFFER+3
    cmp #$41
    beq p06_relax_0_2498
    jmp fat32_info_skip
p06_relax_0_2498:
    lda FAT_META_BUFFER+484
    cmp #$72
    beq p06_relax_0_2501
    jmp fat32_info_skip
p06_relax_0_2501:
    lda FAT_META_BUFFER+485
    cmp #$72
    beq p06_relax_0_2504
    jmp fat32_info_skip
p06_relax_0_2504:
    lda FAT_META_BUFFER+486
    cmp #$41
    beq p06_relax_0_2507
    jmp fat32_info_skip
p06_relax_0_2507:
    lda FAT_META_BUFFER+487
    cmp #$61
    beq p06_relax_0_2510
    jmp fat32_info_skip
p06_relax_0_2510:
    lda FAT_META_BUFFER+508
    ora FAT_META_BUFFER+509
    beq p06_relax_0_2641
    jmp fat32_info_skip
p06_relax_0_2641:
    lda FAT_META_BUFFER+510
    cmp #$55
    beq p06_relax_0_2644
    jmp fat32_info_skip
p06_relax_0_2644:
    lda FAT_META_BUFFER+511
    cmp #$AA
    beq p06_relax_0_2647
    jmp fat32_info_skip
p06_relax_0_2647:
    lda #$FF
    ldx #7
fat32_info_clear:
    sta FAT_META_BUFFER+488,x
    dex
    bmi p06_relax_0_2516
    jmp fat32_info_clear
p06_relax_0_2516:
    jmp fat_write_meta
fat32_info_skip:
    clc
    rts


; P06: seek within an open read file. FAT_SEEK_OFFSET is a little-endian offset.
; Beyond EOF is rejected without changing the cursor. An I/O/chain failure
; during repositioning closes the read handle; reopen before retry.
fat_seek:
    lda FS_MODE
    cmp #1
    beq p06_seek_mode_ok
    jmp fat_wrong_mode
p06_seek_mode_ok:
    ldx #3
p06_seek_range:
    lda FAT_SEEK_OFFSET,x
    cmp FS_SIZE,x
    bcc p06_seek_range_ok
    beq p06_relax_0_2665
    jmp p06_seek_range_bad
p06_relax_0_2665:
    dex
    bpl p06_seek_range
p06_seek_range_ok:
    jsr fat_reset_cursor
    lda FAT_SEEK_OFFSET
    ora FAT_SEEK_OFFSET+1
    ora FAT_SEEK_OFFSET+2
    ora FAT_SEEK_OFFSET+3
    bne p06_seek_nonzero
    jmp lib_ok
p06_seek_range_bad:
    jmp fat_wrong_mode
p06_seek_nonzero:
    lda FAT_SEEK_OFFSET+0
    sta FS_POSITION+0
    lda FAT_SEEK_OFFSET+1
    sta FS_POSITION+1
    lda FAT_SEEK_OFFSET+2
    sta FS_POSITION+2
    lda FAT_SEEK_OFFSET+3
    sta FS_POSITION+3
    ; Use the preceding byte's sector for exact sector boundaries.
    lda FAT_SEEK_OFFSET
    beq p06_relax_0_2687
    jmp p06_seek_divide
p06_relax_0_2687:
    lda FAT_SEEK_OFFSET+1
    and #1
    beq p06_relax_0_2690
    jmp p06_seek_divide
p06_relax_0_2690:
    sec
    lda FS_POSITION+0
    sbc #1
    sta FS_POSITION+0
    lda FS_POSITION+1
    sbc #0
    sta FS_POSITION+1
    lda FS_POSITION+2
    sbc #0
    sta FS_POSITION+2
    lda FS_POSITION+3
    sbc #0
    sta FS_POSITION+3
p06_seek_divide:
    ldx #9
p06_seek_shift:
    lsr FS_POSITION+3
    ror FS_POSITION+2
    ror FS_POSITION+1
    ror FS_POSITION
    dex
    bne p06_seek_shift
    ; Advance one whole cluster at a time without reading file data.
p06_seek_cluster:
    lda FS_POSITION+3
    ora FS_POSITION+2
    ora FS_POSITION+1
    bne p06_seek_follow
    lda FS_POSITION
    cmp FS_SPC
    bcs p06_relax_0_2721
    jmp p06_seek_sector
p06_relax_0_2721:
p06_seek_follow:
    lda FS_CHAIN_LEFT
    ora FS_CHAIN_LEFT+1
    ora FS_CHAIN_LEFT+2
    ora FS_CHAIN_LEFT+3
    bne p06_seek_budget
    lda #ERR_CHAIN
    sec
    jmp p06_seek_fail
p06_seek_budget:
    sec
    lda FS_CHAIN_LEFT+0
    sbc #1
    sta FS_CHAIN_LEFT+0
    lda FS_CHAIN_LEFT+1
    sbc #0
    sta FS_CHAIN_LEFT+1
    lda FS_CHAIN_LEFT+2
    sbc #0
    sta FS_CHAIN_LEFT+2
    lda FS_CHAIN_LEFT+3
    sbc #0
    sta FS_CHAIN_LEFT+3
    sec
    lda FS_POSITION
    sbc FS_SPC
    sta FS_POSITION
    lda FS_POSITION+1
    sbc #0
    sta FS_POSITION+1
    lda FS_POSITION+2
    sbc #0
    sta FS_POSITION+2
    lda FS_POSITION+3
    sbc #0
    sta FS_POSITION+3
    lda FS_CURRENT+0
    sta FS_CLUSTER+0
    lda FS_CURRENT+1
    sta FS_CLUSTER+1
    lda FS_CURRENT+2
    sta FS_CLUSTER+2
    lda FS_CURRENT+3
    sta FS_CLUSTER+3
    jsr fat_get_entry
    bcc p06_seek_got_entry
    jmp p06_seek_fail
p06_seek_got_entry:
    lda FS_VALUE+0
    sta FS_CURRENT+0
    lda FS_VALUE+1
    sta FS_CURRENT+1
    lda FS_VALUE+2
    sta FS_CURRENT+2
    lda FS_VALUE+3
    sta FS_CURRENT+3
    jmp p06_seek_cluster
p06_seek_sector:
    sta FS_SECTOR_IN
    jsr fat_prepare_file_buffer
    bcc p06_seek_loaded
    jmp p06_seek_fail
p06_seek_loaded:
    lda FAT_SEEK_OFFSET+0
    sta FS_POSITION+0
    lda FAT_SEEK_OFFSET+1
    sta FS_POSITION+1
    lda FAT_SEEK_OFFSET+2
    sta FS_POSITION+2
    lda FAT_SEEK_OFFSET+3
    sta FS_POSITION+3
    lda FAT_SEEK_OFFSET
    sta FS_INDEX
    lda FAT_SEEK_OFFSET+1
    and #1
    sta FS_INDEX+1
    ora FS_INDEX
    bne p06_seek_done
    ; Exact boundary: sector already consumed; next access will follow FAT.
    lda #0
    sta FS_LOADED
    inc FS_SECTOR_IN
p06_seek_done:
    jmp lib_ok
p06_seek_fail:
    pha
    lda #0
    sta FS_MODE
    sta FS_LOADED
    pla
    jmp lib_fail

; Open an existing writable short-name file and append at its EOF.
; Read the final partial sector before switching to write mode.
fat_open_append:
    jsr fat_open_read
    bcc p06_append_opened
    rts
p06_append_opened:
    ; fat_open_read leaves directory entry in metadata buffer.
    jsr fat_dir_ptr
    ldy #11
    lda (FS_PTR),y
    and #1
    beq p06_append_writable
    lda #0
    sta FS_MODE
    jmp fat_wrong_mode
p06_append_writable:
    lda FS_SIZE+0
    sta FAT_SEEK_OFFSET+0
    lda FS_SIZE+1
    sta FAT_SEEK_OFFSET+1
    lda FS_SIZE+2
    sta FAT_SEEK_OFFSET+2
    lda FS_SIZE+3
    sta FAT_SEEK_OFFSET+3
    jsr fat_seek
    bcc p06_append_positioned
    rts
p06_append_positioned:
    lda #2
    sta FS_MODE
    jmp lib_ok

; Delete a closed, writable short-name file. Validate its chain before
; modifying directory/FAT; refuse LFN-associated records and read-only files.
; Directory entry is removed before freeing the chain (I/O failure can leak
; clusters but cannot leave a live file pointing at freed clusters).
fat_delete:
    jsr fat_require_closed
    bcc p06_delete_closed
    rts
p06_delete_closed:
    jsr fat_find
    bcc p06_delete_found
    rts
p06_delete_found:
    lda FAT_DIR_ATTR
    beq p06_delete_short
    jmp fat_wrong_mode
p06_delete_short:
    jsr fat_dir_ptr
    ldy #11
    lda (FS_PTR),y
    and #1
    beq p06_delete_writable
    jmp fat_wrong_mode
p06_delete_writable:
    ; Open read loads first cluster and size, then close before raw mutation.
    jsr fat_open_read
    bcc p06_delete_opened
    rts
p06_delete_opened:
    jsr fat_close
    bcc p06_delete_check
    rts
p06_delete_check:
    lda FS_FIRST+0
    sta FS_CURRENT+0
    lda FS_FIRST+1
    sta FS_CURRENT+1
    lda FS_FIRST+2
    sta FS_CURRENT+2
    lda FS_FIRST+3
    sta FS_CURRENT+3
    lda FS_CLUSTERS+0
    sta FS_CHAIN_LEFT+0
    lda FS_CLUSTERS+1
    sta FS_CHAIN_LEFT+1
    lda FS_CLUSTERS+2
    sta FS_CHAIN_LEFT+2
    lda FS_CLUSTERS+3
    sta FS_CHAIN_LEFT+3
    lda FS_CURRENT
    ora FS_CURRENT+1
    ora FS_CURRENT+2
    ora FS_CURRENT+3
    beq p06_relax_0_2908
    jmp p06_delete_validate
p06_relax_0_2908:
    lda FS_SIZE
    ora FS_SIZE+1
    ora FS_SIZE+2
    ora FS_SIZE+3
    bne p06_relax_0_2905
    jmp p06_delete_mark
p06_relax_0_2905:
    jmp fat_bad_chain
p06_delete_validate:
    jsr p06_delete_next
    bcc p06_delete_checked
    rts
p06_delete_checked:
    jsr p06_is_eoc
    bcc p06_relax_0_2913
    jmp p06_delete_mark
p06_relax_0_2913:
    lda FS_VALUE+0
    sta FS_CURRENT+0
    lda FS_VALUE+1
    sta FS_CURRENT+1
    lda FS_VALUE+2
    sta FS_CURRENT+2
    lda FS_VALUE+3
    sta FS_CURRENT+3
    jmp p06_delete_validate
p06_delete_mark:
    lda FS_DIR_LBA+0
    sta FS_IO_LBA+0
    lda FS_DIR_LBA+1
    sta FS_IO_LBA+1
    lda FS_DIR_LBA+2
    sta FS_IO_LBA+2
    lda FS_DIR_LBA+3
    sta FS_IO_LBA+3
    jsr fat_read_meta
    bcc p06_delete_mark_read
    rts
p06_delete_mark_read:
    jsr fat_dir_ptr
    ldy #0
    lda #$E5
    sta (FS_PTR),y
    jsr fat_write_meta
    bcc p06_delete_marked
    rts
p06_delete_marked:
    lda FS_FIRST+0
    sta FS_CURRENT+0
    lda FS_FIRST+1
    sta FS_CURRENT+1
    lda FS_FIRST+2
    sta FS_CURRENT+2
    lda FS_FIRST+3
    sta FS_CURRENT+3
    lda FS_CLUSTERS+0
    sta FS_CHAIN_LEFT+0
    lda FS_CLUSTERS+1
    sta FS_CHAIN_LEFT+1
    lda FS_CLUSTERS+2
    sta FS_CHAIN_LEFT+2
    lda FS_CLUSTERS+3
    sta FS_CHAIN_LEFT+3
    lda FS_CURRENT
    ora FS_CURRENT+1
    ora FS_CURRENT+2
    ora FS_CURRENT+3
    bne p06_delete_free
    jmp lib_ok
p06_delete_free:
    jsr p06_delete_next
    bcc p06_delete_free_next
    rts
p06_delete_free_next:
    lda FS_VALUE+0
    sta FS_NEW+0
    lda FS_VALUE+1
    sta FS_NEW+1
    lda FS_VALUE+2
    sta FS_NEW+2
    lda FS_VALUE+3
    sta FS_NEW+3
    lda #0
    sta FS_VALUE+0
    sta FS_VALUE+1
    sta FS_VALUE+2
    sta FS_VALUE+3
    jsr fat_set_entry
    bcc p06_delete_freed
    rts
p06_delete_freed:
    lda FS_NEW+0
    sta FS_VALUE+0
    lda FS_NEW+1
    sta FS_VALUE+1
    lda FS_NEW+2
    sta FS_VALUE+2
    lda FS_NEW+3
    sta FS_VALUE+3
    jsr p06_is_eoc
    bcc p06_delete_follow
    jmp lib_ok
p06_delete_follow:
    lda FS_NEW+0
    sta FS_CURRENT+0
    lda FS_NEW+1
    sta FS_CURRENT+1
    lda FS_NEW+2
    sta FS_CURRENT+2
    lda FS_NEW+3
    sta FS_CURRENT+3
    jmp p06_delete_free
p06_delete_next:
    lda FS_CHAIN_LEFT
    ora FS_CHAIN_LEFT+1
    ora FS_CHAIN_LEFT+2
    ora FS_CHAIN_LEFT+3
    bne p06_delete_budget
    jmp fat_bad_chain
p06_delete_budget:
    sec
    lda FS_CHAIN_LEFT+0
    sbc #1
    sta FS_CHAIN_LEFT+0
    lda FS_CHAIN_LEFT+1
    sbc #0
    sta FS_CHAIN_LEFT+1
    lda FS_CHAIN_LEFT+2
    sbc #0
    sta FS_CHAIN_LEFT+2
    lda FS_CHAIN_LEFT+3
    sbc #0
    sta FS_CHAIN_LEFT+3
    lda FS_CURRENT+0
    sta FS_CLUSTER+0
    lda FS_CURRENT+1
    sta FS_CLUSTER+1
    lda FS_CURRENT+2
    sta FS_CLUSTER+2
    lda FS_CURRENT+3
    sta FS_CLUSTER+3
    jmp fat_get_entry

p06_is_eoc:
    jmp fat32_eoc


; Grow a completely full root directory by one zeroed cluster.
; The new cluster is initialized before linking it to the existing root.
fat32_extend_root:
    jsr fat_allocate_cluster
    bcc p06_root_allocated
    rts
p06_root_allocated:
    lda FS_CLUSTER+0
    sta FS_NEW+0
    lda FS_CLUSTER+1
    sta FS_NEW+1
    lda FS_CLUSTER+2
    sta FS_NEW+2
    lda FS_CLUSTER+3
    sta FS_NEW+3
    lda FS_CLUSTER+0
    sta FS_CURRENT+0
    lda FS_CLUSTER+1
    sta FS_CURRENT+1
    lda FS_CLUSTER+2
    sta FS_CURRENT+2
    lda FS_CLUSTER+3
    sta FS_CURRENT+3
    lda #0
    sta FS_SECTOR_IN
    lda #<FAT_FILE_BUFFER
    sta FS_PTR
    lda #>FAT_FILE_BUFFER
    sta FS_PTR+1
    lda #0
    tay
p06_root_clear_1:
    sta (FS_PTR),y
    iny
    bne p06_root_clear_1
    inc FS_PTR+1
p06_root_clear_2:
    sta (FS_PTR),y
    iny
    bne p06_root_clear_2
p06_root_write:
    jsr fat_calc_file_lba
    bcc p06_root_lba
    rts
p06_root_lba:
    lda FS_SECTOR_IN
    beq p06_relax_0_3102
    jmp p06_root_write_sector
p06_relax_0_3102:
    lda FS_IO_LBA+0
    sta FS_DIR_LBA+0
    lda FS_IO_LBA+1
    sta FS_DIR_LBA+1
    lda FS_IO_LBA+2
    sta FS_DIR_LBA+2
    lda FS_IO_LBA+3
    sta FS_DIR_LBA+3
p06_root_write_sector:
    jsr fat_write_file_sector
    bcc p06_root_written
    rts
p06_root_written:
    inc FS_SECTOR_IN
    lda FS_SECTOR_IN
    cmp FS_SPC
    bcc p06_root_write
    lda FS_SCAN_CLUSTER+0
    sta FS_CLUSTER+0
    lda FS_SCAN_CLUSTER+1
    sta FS_CLUSTER+1
    lda FS_SCAN_CLUSTER+2
    sta FS_CLUSTER+2
    lda FS_SCAN_CLUSTER+3
    sta FS_CLUSTER+3
    lda FS_NEW+0
    sta FS_VALUE+0
    lda FS_NEW+1
    sta FS_VALUE+1
    lda FS_NEW+2
    sta FS_VALUE+2
    lda FS_NEW+3
    sta FS_VALUE+3
    jsr fat_set_entry
    bcc p06_root_linked
    rts
p06_root_linked:
    lda #0
    sta FS_DIR_OFFSET
    sta FS_DIR_OFFSET+1
    sta FS_SLOT_END
    lda #1
    sta FS_SLOT_VALID
    jmp lib_ok
