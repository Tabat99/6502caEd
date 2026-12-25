; MIT License; Copyright (c) 2026 MJD
; NMOS 6502 raw SD SPI driver. Input SD_LBA is little-endian sector number.
; SD_BUFFER points to a 512-byte RAM buffer. A=0,C=0 on success; else A=error,C=1.
; Public calls clobber A/X/Y and flags. Decimal mode must be clear.
lib_ok:
    lda #0
    sta LIB_ERROR
    clc
    rts
lib_fail:
    sta LIB_ERROR
    sec
    rts
sd_error_buffer:
    lda #16
    jmp lib_fail
sd_error_init:
    lda #2
    jmp lib_fail
sd_error_timeout:
    lda #3
    jmp lib_fail
sd_error_response:
    lda #4
    jmp lib_fail
sd_error_crc:
    lda #5
    jmp lib_fail

; Full-duplex byte. X and Y are preserved; only assigned GPIO output bits change.
sd_exchange:
    sta SD_TX
    lda #0
    sta SD_RX
    lda #8
    sta SD_BITS
sd_exchange_bit:
    asl SD_TX
    lda SD_SHADOW
    and #($FF-SPI_MOSI)
    bcs sd_branch_001
    jmp sd_exchange_zero
sd_branch_001:
    ora #SPI_MOSI
sd_exchange_zero:
    sta SD_SHADOW
    sta VIA_DATA
    ora #SPI_SCK
    sta VIA_DATA
    lda VIA_DATA
    and #SPI_MISO
    cmp #SPI_MISO
    rol SD_RX
    lda SD_SHADOW
    sta VIA_DATA
    dec SD_BITS
    beq sd_branch_002
    jmp sd_exchange_bit
sd_branch_002:
    lda SD_RX
    rts
sd_receive:
    lda #$FF
    jmp sd_exchange
sd_deselect:
    lda VIA_DATA
    and #($FF-SPI_SCK)
    ora #SPI_CS
    sta SD_SHADOW
    sta VIA_DATA
    jsr sd_receive
    rts
sd_select:
    lda SD_SHADOW
    and #($FF-SPI_CS)
    sta SD_SHADOW
    sta VIA_DATA
    rts
sd_wait_ready:
    lda #<SD_TIMEOUT_BYTES
    sta SD_TIMEOUT
    lda #>SD_TIMEOUT_BYTES
    sta SD_TIMEOUT+1
sd_wait_ready_loop:
    jsr sd_receive
    cmp #$FF
    bne sd_branch_003
    jmp sd_wait_ready_ok
sd_branch_003:
    jsr sd_timeout_tick
    beq sd_branch_004
    jmp sd_wait_ready_loop
sd_branch_004:
    sec
    rts
sd_wait_ready_ok:
    clc
    rts
sd_timeout_tick:
    lda SD_TIMEOUT
    beq sd_branch_005
    jmp sd_timeout_low
sd_branch_005:
    dec SD_TIMEOUT+1
sd_timeout_low:
    dec SD_TIMEOUT
    lda SD_TIMEOUT
    ora SD_TIMEOUT+1
    rts
; Update CRC7 then transmit original byte. Used only for command frames.
sd_command_byte:
    pha
    sta SD_CRC_BYTE
    ldx #8
sd_crc7_bit:
    asl SD_CRC7
    lda SD_CRC_BYTE
    eor SD_CRC7
    bmi sd_branch_006
    jmp sd_crc7_no_xor
sd_branch_006:
    lda SD_CRC7
    eor #$09
    sta SD_CRC7
sd_crc7_no_xor:
    lda SD_CRC7
    and #$7F
    sta SD_CRC7
    asl SD_CRC_BYTE
    dex
    beq sd_branch_007
    jmp sd_crc7_bit
sd_branch_007:
    pla
    jmp sd_exchange
; Raw R1 response in A; FF means timeout. Leaves card selected.
sd_command:
    ora #$40
    sta SD_CMD_CODE
    jsr sd_deselect
    jsr sd_select
    jsr sd_wait_ready
    bcc sd_branch_008
    jmp sd_command_timeout
sd_branch_008:
    lda #0
    sta SD_CRC7
    lda SD_CMD_CODE
    jsr sd_command_byte
    ldy #3
sd_command_arg_loop:
    lda SD_ARGUMENT,y
    jsr sd_command_byte
    dey
    bmi sd_branch_009
    jmp sd_command_arg_loop
sd_branch_009:
    lda SD_CRC7
    asl a
    ora #1
    jsr sd_exchange
    ldx #16
sd_command_poll:
    jsr sd_receive
    bmi sd_branch_010
    jmp sd_command_done
sd_branch_010:
    dex
    beq sd_branch_011
    jmp sd_command_poll
sd_branch_011:
sd_command_timeout:
    lda #$FF
sd_command_done:
    rts
sd_clear_argument:
    lda #0
    sta SD_ARGUMENT+0
    sta SD_ARGUMENT+1
    sta SD_ARGUMENT+2
    sta SD_ARGUMENT+3
    rts
; CRC16-CCITT, initial zero, no final XOR. Preserve Y.
sd_crc16_byte:
    eor SD_CRC_HI
    sta SD_CRC_HI
    ldx #8
sd_crc16_bit:
    asl SD_CRC_LO
    rol SD_CRC_HI
    bcs sd_branch_012
    jmp sd_crc16_next
sd_branch_012:
    lda SD_CRC_LO
    eor #$21
    sta SD_CRC_LO
    lda SD_CRC_HI
    eor #$10
    sta SD_CRC_HI
sd_crc16_next:
    dex
    beq sd_branch_013
    jmp sd_crc16_bit
sd_branch_013:
    rts
sd_clear_crc16:
    lda #0
    sta SD_CRC_LO
    sta SD_CRC_HI
    rts
sd_wait_token:
    lda #<SD_TIMEOUT_BYTES
    sta SD_TIMEOUT
    lda #>SD_TIMEOUT_BYTES
    sta SD_TIMEOUT+1
sd_wait_token_loop:
    jsr sd_receive
    cmp #$FE
    bne sd_branch_014
    jmp sd_wait_token_ok
sd_branch_014:
    cmp #$FF
    beq sd_branch_015
    jmp sd_wait_token_fail
sd_branch_015:
    jsr sd_timeout_tick
    beq sd_branch_016
    jmp sd_wait_token_loop
sd_branch_016:
sd_wait_token_fail:
    sec
    rts
sd_wait_token_ok:
    clc
    rts
sd_check_received_crc:
    jsr sd_receive
    cmp SD_CRC_HI
    beq sd_branch_017
    jmp sd_check_crc_fail_high
sd_branch_017:
    jsr sd_receive
    cmp SD_CRC_LO
    beq sd_branch_018
    jmp sd_check_crc_fail
sd_branch_018:
    clc
    rts
sd_check_crc_fail_high:
    jsr sd_receive
sd_check_crc_fail:
    sec
    rts

sd_init:
    lda #0
    sta SD_FLAGS
    sta SD_READY
    lda VIA_DATA
    and #($FF-SPI_SCK)
    ora #(SPI_CS|SPI_MOSI)
    sta SD_SHADOW
    sta VIA_DATA
    lda VIA_DDR
    and #($FF-SPI_MISO)
    ora #(SPI_CS|SPI_MOSI|SPI_SCK)
    sta VIA_DDR
    ldx #10
sd_init_clocks:
    jsr sd_receive
    dex
    beq sd_branch_019
    jmp sd_init_clocks
sd_branch_019:
    jsr sd_clear_argument
    lda #0
    jsr sd_command
    pha
    jsr sd_deselect
    pla
    cmp #1
    beq sd_branch_020
    jmp sd_error_init
sd_branch_020:
    lda #$AA
    sta SD_ARGUMENT
    lda #1
    sta SD_ARGUMENT+1
    lda #8
    jsr sd_command
    cmp #1
    bne sd_branch_021
    jmp sd_init_v2
sd_branch_021:
    cmp #5
    beq sd_branch_022
    jmp sd_init_fail_selected
sd_branch_022:
    jsr sd_deselect
    jmp sd_init_acmd_start
sd_init_v2:
    jsr sd_receive
    jsr sd_receive
    jsr sd_receive
    cmp #1
    beq sd_branch_023
    jmp sd_init_fail_selected
sd_branch_023:
    jsr sd_receive
    cmp #$AA
    beq sd_branch_024
    jmp sd_init_fail_selected
sd_branch_024:
    lda #1
    sta SD_FLAGS
    jsr sd_deselect
sd_init_acmd_start:
    lda #$FF
    sta SD_TRIES
sd_init_acmd_loop:
    jsr sd_clear_argument
    lda #55
    jsr sd_command
    cmp #2
    bcc sd_branch_025
    jmp sd_init_fail_selected
sd_branch_025:
    jsr sd_deselect
    lda SD_FLAGS
    and #1
    bne sd_branch_026
    jmp sd_init_no_hcs
sd_branch_026:
    lda #$40
    sta SD_ARGUMENT+3
sd_init_no_hcs:
    lda #41
    jsr sd_command
    pha
    jsr sd_deselect
    pla
    bne sd_branch_027
    jmp sd_init_ready
sd_branch_027:
    cmp #1
    beq sd_branch_028
    jmp sd_error_init
sd_branch_028:
    dec SD_TRIES
    beq sd_branch_029
    jmp sd_init_acmd_loop
sd_branch_029:
    jmp sd_error_timeout
sd_init_ready:
    jsr sd_clear_argument
    lda #58
    jsr sd_command
    beq sd_branch_030
    jmp sd_init_fail_selected
sd_branch_030:
    jsr sd_receive
    and #$40
    bne sd_branch_031
    jmp sd_init_sc
sd_branch_031:
    lda SD_FLAGS
    ora #2
    sta SD_FLAGS
sd_init_sc:
    jsr sd_receive
    jsr sd_receive
    jsr sd_receive
    jsr sd_deselect
    lda SD_FLAGS
    and #2
    beq sd_branch_032
    jmp sd_init_block_ok
sd_branch_032:
    lda #2
    sta SD_ARGUMENT+1
    lda #16
    jsr sd_command
    pha
    jsr sd_deselect
    pla
    beq sd_branch_033
    jmp sd_error_init
sd_branch_033:
sd_init_block_ok:
    lda #1
    sta SD_READY
    ; Enable SPI command/data CRC checking explicitly (independent of timing).
    jsr sd_clear_argument
    lda #1
    sta SD_ARGUMENT
    lda #59
    jsr sd_command
    beq sd_crc_enable_accepted
    jsr sd_deselect
    lda #0
    sta SD_READY
    jmp sd_error_init
sd_crc_enable_accepted:
    jsr sd_deselect
    jsr sd_get_capacity
    bcs sd_branch_034
    jmp sd_init_capacity_ok
sd_branch_034:
    pha
    lda #0
    sta SD_READY
    pla
    jmp lib_fail
sd_init_capacity_ok:
    jmp lib_ok
sd_init_fail_selected:
    jsr sd_deselect
    jmp sd_error_init

; Read CSD and report number of 512-byte sectors in SD_SECTOR_COUNT.
sd_get_capacity:
    lda SD_READY
    bne sd_branch_035
    jmp sd_error_init
sd_branch_035:
    jsr sd_clear_argument
    lda #9
    jsr sd_command
    beq sd_branch_036
    jmp sd_io_bad_response
sd_branch_036:
    jsr sd_wait_token
    bcc sd_branch_037
    jmp sd_io_timeout
sd_branch_037:
    jsr sd_clear_crc16
    ldy #0
sd_capacity_read:
    jsr sd_receive
    sta SD_CSD,y
    jsr sd_crc16_byte
    iny
    cpy #16
    beq sd_branch_038
    jmp sd_capacity_read
sd_branch_038:
    jsr sd_check_received_crc
    bcc sd_branch_039
    jmp sd_io_bad_crc
sd_branch_039:
    jsr sd_deselect
    lda #0
    sta SD_SECTOR_COUNT+0
    sta SD_SECTOR_COUNT+1
    sta SD_SECTOR_COUNT+2
    sta SD_SECTOR_COUNT+3
    lda SD_CSD
    and #$C0
    bne sd_branch_040
    jmp sd_capacity_v1
sd_branch_040:
    cmp #$40
    beq sd_branch_041
    jmp sd_error_response
sd_branch_041:
    lda SD_CSD+9
    sta SD_SECTOR_COUNT
    lda SD_CSD+8
    sta SD_SECTOR_COUNT+1
    lda SD_CSD+7
    and #$3F
    sta SD_SECTOR_COUNT+2
    clc
    lda SD_SECTOR_COUNT+0
    adc #1
    sta SD_SECTOR_COUNT+0
    lda SD_SECTOR_COUNT+1
    adc #0
    sta SD_SECTOR_COUNT+1
    lda SD_SECTOR_COUNT+2
    adc #0
    sta SD_SECTOR_COUNT+2
    lda SD_SECTOR_COUNT+3
    adc #0
    sta SD_SECTOR_COUNT+3
    ldx #10
    jmp sd_capacity_shift
sd_capacity_v1:
    lda SD_CSD+7
    sta SD_SECTOR_COUNT
    lda SD_CSD+6
    and #3
    sta SD_SECTOR_COUNT+1
    asl SD_SECTOR_COUNT
    rol SD_SECTOR_COUNT+1
    asl SD_SECTOR_COUNT
    rol SD_SECTOR_COUNT+1
    lda SD_CSD+8
    lsr a
    lsr a
    lsr a
    lsr a
    lsr a
    lsr a
    ora SD_SECTOR_COUNT
    sta SD_SECTOR_COUNT
    clc
    lda SD_SECTOR_COUNT+0
    adc #1
    sta SD_SECTOR_COUNT+0
    lda SD_SECTOR_COUNT+1
    adc #0
    sta SD_SECTOR_COUNT+1
    lda SD_SECTOR_COUNT+2
    adc #0
    sta SD_SECTOR_COUNT+2
    lda SD_SECTOR_COUNT+3
    adc #0
    sta SD_SECTOR_COUNT+3
    lda SD_CSD+10
    asl a
    lda SD_CSD+9
    and #3
    rol a
    sta SD_TRIES
    lda SD_CSD+5
    and #15
    cmp #9
    bcs sd_branch_042
    jmp sd_error_response
sd_branch_042:
    cmp #12
    bcc sd_branch_043
    jmp sd_error_response
sd_branch_043:
    clc
    adc SD_TRIES
    sec
    sbc #7
    tax
sd_capacity_shift:
    asl SD_SECTOR_COUNT
    rol SD_SECTOR_COUNT+1
    rol SD_SECTOR_COUNT+2
    rol SD_SECTOR_COUNT+3
    bcc sd_branch_044
    jmp sd_error_response
sd_branch_044:
    dex
    beq sd_branch_045
    jmp sd_capacity_shift
sd_branch_045:
    jmp lib_ok

; Bounds check LBA and translate to the appropriate wire argument.
sd_prepare_lba:
    ; A 512-byte buffer must not wrap from $FFFF back into zero page.
    lda SD_BUFFER+1
    cmp #$FE
    bcs sd_buffer_guard_1
    jmp sd_buffer_range_ok
sd_buffer_guard_1:
    beq sd_buffer_guard_2
    jmp sd_error_buffer
sd_buffer_guard_2:
    lda SD_BUFFER
    beq sd_buffer_guard_3
    jmp sd_error_buffer
sd_buffer_guard_3:
sd_buffer_range_ok:
    lda SD_READY
    bne sd_branch_046
    jmp sd_error_init
sd_branch_046:
    ldx #3
sd_lba_compare:
    lda SD_LBA,x
    cmp SD_SECTOR_COUNT,x
    bcs sd_branch_047
    jmp sd_lba_valid
sd_branch_047:
    beq sd_branch_048
    jmp sd_error_response
sd_branch_048:
    dex
    bmi sd_branch_049
    jmp sd_lba_compare
sd_branch_049:
    jmp sd_error_response
sd_lba_valid:
    lda SD_LBA+0
    sta SD_ARGUMENT+0
    lda SD_LBA+1
    sta SD_ARGUMENT+1
    lda SD_LBA+2
    sta SD_ARGUMENT+2
    lda SD_LBA+3
    sta SD_ARGUMENT+3
    lda SD_FLAGS
    and #2
    beq sd_branch_050
    jmp sd_lba_prepared
sd_branch_050:
    ldx #9
sd_lba_to_bytes:
    asl SD_ARGUMENT
    rol SD_ARGUMENT+1
    rol SD_ARGUMENT+2
    rol SD_ARGUMENT+3
    bcc sd_branch_051
    jmp sd_error_response
sd_branch_051:
    dex
    beq sd_branch_052
    jmp sd_lba_to_bytes
sd_branch_052:
sd_lba_prepared:
    lda SD_BUFFER+0
    sta SD_PTR+0
    lda SD_BUFFER+1
    sta SD_PTR+1
    clc
    rts
sd_io_timeout:
    jsr sd_deselect
    jmp sd_error_timeout
sd_io_bad_response:
    jsr sd_deselect
    jmp sd_error_response
sd_io_bad_crc:
    jsr sd_deselect
    jmp sd_error_crc

sd_read_sector:
    jsr sd_prepare_lba
    bcc sd_branch_053
    jmp sd_public_return
sd_branch_053:
    lda #17
    jsr sd_command
    beq sd_branch_054
    jmp sd_io_bad_response
sd_branch_054:
    jsr sd_wait_token
    bcc sd_branch_055
    jmp sd_io_timeout
sd_branch_055:
    jsr sd_clear_crc16
    ldy #0
sd_read_page0:
    jsr sd_receive
    sta (SD_PTR),y
    jsr sd_crc16_byte
    iny
    beq sd_branch_056
    jmp sd_read_page0
sd_branch_056:
    inc SD_PTR+1
sd_read_page1:
    jsr sd_receive
    sta (SD_PTR),y
    jsr sd_crc16_byte
    iny
    beq sd_branch_057
    jmp sd_read_page1
sd_branch_057:
    jsr sd_check_received_crc
    bcc sd_branch_058
    jmp sd_io_bad_crc
sd_branch_058:
    jsr sd_deselect
    jmp lib_ok
sd_public_return:
    rts
sd_write_sector:
    jsr sd_prepare_lba
    bcc sd_branch_059
    jmp sd_public_return
sd_branch_059:
    jsr sd_clear_crc16
    ldy #0
sd_write_crc0:
    lda (SD_PTR),y
    jsr sd_crc16_byte
    iny
    beq sd_branch_060
    jmp sd_write_crc0
sd_branch_060:
    inc SD_PTR+1
sd_write_crc1:
    lda (SD_PTR),y
    jsr sd_crc16_byte
    iny
    beq sd_branch_061
    jmp sd_write_crc1
sd_branch_061:
    dec SD_PTR+1
    lda #24
    jsr sd_command
    beq sd_branch_062
    jmp sd_io_bad_response
sd_branch_062:
    lda #$FE
    jsr sd_exchange
    ldy #0
sd_write_page0:
    lda (SD_PTR),y
    jsr sd_exchange
    iny
    beq sd_branch_063
    jmp sd_write_page0
sd_branch_063:
    inc SD_PTR+1
sd_write_page1:
    lda (SD_PTR),y
    jsr sd_exchange
    iny
    beq sd_branch_064
    jmp sd_write_page1
sd_branch_064:
    lda SD_CRC_HI
    jsr sd_exchange
    lda SD_CRC_LO
    jsr sd_exchange
    ldx #16
sd_write_response:
    jsr sd_receive
    cmp #$FF
    beq sd_branch_065
    jmp sd_write_response_got
sd_branch_065:
    dex
    beq sd_branch_066
    jmp sd_write_response
sd_branch_066:
    jmp sd_io_timeout
sd_write_response_got:
    and #$1F
    cmp #$0B
    bne sd_branch_067
    jmp sd_io_bad_crc
sd_branch_067:
    cmp #5
    beq sd_branch_068
    jmp sd_io_bad_response
sd_branch_068:
    jsr sd_wait_ready
    bcc sd_branch_069
    jmp sd_io_timeout
sd_branch_069:
    jsr sd_deselect
    jmp lib_ok
