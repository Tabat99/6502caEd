; Native NMOS 6502 HD44780 driver. See README.md for calling conventions.
; Keep decimal mode clear. All workspace must be in writable zero page.
LCD_VALUE = LCD_ZP
LCD_SELECT = LCD_ZP+1
LCD_PORT_BITS = LCD_ZP+2
LCD_BYTE = LCD_ZP+3
LCD_RAW = LCD_ZP+4
LCD_NIBBLE = LCD_ZP+5
LCD_MODE = LCD_ZP+6
LCD_PTR = LCD_ZP+7
LCD_REMAIN = LCD_ZP+9
LCD_RESULT = LCD_ZP+10
LCD_SAVED_MODE = LCD_ZP+11
LCD_ERR_TIMEOUT = 1
LCD_ERR_ARG = 2
LCD_ERR_NO_RW = 3
LCD_ERR_WRAP = 4

; Initialise the physical interface, including the single-nibble wakeup
; sequence. X/Y clobbered; A=0 and C clear on success.
lcd_init:
    lda #0
    jsr lcd_ctrl_set
    lda LCD_CTRL_DDR
    ora #LCD_CTRL_MASK
    sta LCD_CTRL_DDR
    jsr lcd_data_output
    ; >50 ms, even at max configuration clock.
    lda #220
    jsr lcd_delay_units
    lda #220
    jsr lcd_delay_units
    lda #220
    jsr lcd_delay_units
    lda #220
    jsr lcd_delay_units
    jsr lcd_boot_three
    lda #100
    jsr lcd_delay_units
    jsr lcd_boot_three
    lda #3
    jsr lcd_delay_units
    jsr lcd_boot_three
    lda #3
    jsr lcd_delay_units
.if LCD_WIDTH==4
    lda #2
    jsr lcd_write_nibble
    lda #3
    jsr lcd_delay_units
.endif
    lda #LCD_START_MODE
    jsr lcd_set_mode
    bcs lcd_init_done
    lda #$08
    jsr lcd_command
    bcs lcd_init_done
    jsr lcd_clear
    bcs lcd_init_done
    lda #$06
    jsr lcd_command
    bcs lcd_init_done
    lda #$0C
    jsr lcd_command
lcd_init_done:
    rts

lcd_boot_three:
.if LCD_WIDTH==4
    lda #3
    jmp lcd_write_nibble
.else
    lda #$30
    jmp lcd_write_pulse
.endif

; A=0 (single 5x8), 1 (two controller lines 5x8), 2 (single 5x10).
; Mode tracking updated only on success. X/Y preserved.
lcd_set_mode:
    cmp #3
    bcc lcd_mode_valid
    jmp lcd_bad_arg
lcd_mode_valid:
    sta LCD_SAVED_MODE
    cmp #1
    beq lcd_mode_two
    cmp #2
    beq lcd_mode_tall
    lda #0
    beq lcd_mode_base
lcd_mode_two:
    lda #8
    bne lcd_mode_base
lcd_mode_tall:
    lda #4
lcd_mode_base:
.if LCD_WIDTH==8
    ora #$30
.else
    ora #$20
.endif
    sta LCD_VALUE
    lda #0
    jsr lcd_write_entry
    bcs lcd_mode_return
    lda LCD_SAVED_MODE
    sta LCD_MODE
    lda #0
lcd_mode_return:
    rts

; Public commands: function-set must be issued through lcd_set_mode.
lcd_command:
    sta LCD_VALUE
    and #$E0
    cmp #$20
    bne lcd_command_valid
    jmp lcd_bad_arg
lcd_command_valid:
    lda #0
    beq lcd_write_entry

lcd_putc:
    sta LCD_VALUE
    lda #LCD_RS
lcd_write_entry:
    sta LCD_SELECT
    txa
    pha
    tya
    pha
    lda LCD_SELECT
    jsr lcd_ctrl_set
    lda LCD_VALUE
    jsr lcd_write_raw
    jsr lcd_finish
    jmp lcd_restore_result

lcd_bad_arg:
    lda #LCD_ERR_ARG
    sec
    rts
lcd_restore_result:
    sta LCD_RESULT
    pla
    tay
    pla
    tax
    lda LCD_RESULT
    rts

lcd_clear:
    lda #1
    jmp lcd_command
lcd_home:
    lda #2
    jmp lcd_command
lcd_scroll_left:
    lda #$18
    jmp lcd_command
lcd_scroll_right:
    lda #$1C
    jmp lcd_command
lcd_cursor_left:
    lda #$10
    jmp lcd_command
lcd_cursor_right:
    lda #$14
    jmp lcd_command

; A bit 2=display, bit 1=cursor, bit 0=blink.
lcd_display:
    cmp #8
    bcc lcd_display_valid
    jmp lcd_bad_arg
lcd_display_valid:
    ora #$08
    jmp lcd_command
; A bit 1=increment, bit 0=shift on write.
lcd_entry:
    cmp #4
    bcc lcd_entry_valid
    jmp lcd_bad_arg
lcd_entry_valid:
    ora #$04
    jmp lcd_command

; X=column, Y=row (zero based). X/Y preserved.
lcd_goto:
    cpx #LCD_COLS
    bcc lcd_goto_col_valid
    jmp lcd_bad_arg
lcd_goto_col_valid:
    cpy #LCD_ROWS
    bcc lcd_goto_row_valid
    jmp lcd_bad_arg
lcd_goto_row_valid:
    lda LCD_MODE
    cmp #1
    beq lcd_goto_two
    cpy #0
    beq lcd_goto_single_valid
    jmp lcd_bad_arg
lcd_goto_single_valid:
    txa
    ora #$80
    jmp lcd_command
lcd_goto_two:
.if (LCD_COLS==16) & (LCD_ROWS==1)
    txa
    cmp #8
    bcc lcd_goto_first
    clc
    adc #$38
    ora #$80
    jmp lcd_command
.else
    cpy #2
    bcc lcd_goto_row
    txa
    clc
    adc #LCD_COLS
    jmp lcd_goto_bank
lcd_goto_row:
    txa
lcd_goto_bank:
    sta LCD_VALUE
    tya
    and #1
    beq lcd_goto_even
    lda LCD_VALUE
    ora #$40
    jmp lcd_goto_first
lcd_goto_even:
    lda LCD_VALUE
.endif
lcd_goto_first:
    ora #$80
    jmp lcd_command

; X/Y = low/high of NUL-terminated string. Pointer cannot wrap $FFFF.
lcd_puts:
    stx LCD_PTR
    sty LCD_PTR+1
lcd_puts_loop:
    ldy #0
    lda (LCD_PTR),y
    bne lcd_puts_nonzero
    jmp lcd_ok
lcd_puts_nonzero:
    jsr lcd_putc
    bcs lcd_puts_exit
    jsr lcd_advance_ptr
    bcc lcd_puts_loop
lcd_puts_exit:
    rts

; A=glyph slot. X/Y = source pointer. 8 bytes for 5x8, 16 for 5x10.
; Low five bits of each row are used. Resets entry mode to increment/no shift,
; leaves cursor at DDRAM address zero. X/Y clobbered.
lcd_define_char:
    stx LCD_PTR
    sty LCD_PTR+1
    pha
    lda LCD_MODE
    cmp #2
    beq lcd_define_tall
    lda #8
    sta LCD_REMAIN
    pla
    cmp #8
    bcs lcd_define_bad
    asl a
    asl a
    asl a
    jmp lcd_define_addr
lcd_define_tall:
    lda #16
    sta LCD_REMAIN
    pla
    cmp #4
    bcs lcd_define_bad
    asl a
    asl a
    asl a
    asl a
lcd_define_addr:
    ora #$40
    pha
    ; Validate the entire source range before touching the LCD.
    lda LCD_REMAIN
    sec
    sbc #1
    clc
    adc LCD_PTR
    lda LCD_PTR+1
    adc #0
    bcs lcd_define_wrap
    lda #2
    jsr lcd_entry
    bcs lcd_define_error
    pla
    jsr lcd_command
    bcs lcd_define_done
lcd_define_loop:
    ldy #0
    lda (LCD_PTR),y
    and #$1F
    jsr lcd_putc
    bcs lcd_define_done
    dec LCD_REMAIN
    beq lcd_define_restore
    jsr lcd_advance_ptr
    bcc lcd_define_loop
    rts
lcd_define_restore:
    lda #$80
    jmp lcd_command
lcd_define_wrap:
    pla
    lda #LCD_ERR_WRAP
    sec
    rts
lcd_define_error:
    tax
    pla
    txa
lcd_define_done:
    rts
lcd_define_bad:
    jmp lcd_bad_arg

lcd_advance_ptr:
    inc LCD_PTR
    bne lcd_ok
    inc LCD_PTR+1
    bne lcd_ok
    lda #LCD_ERR_WRAP
    sec
    rts
lcd_ok:
    lda #0
    clc
    rts

; Wait until ready; in timed mode use >=2 ms conservatively.
lcd_wait_ready:
    txa
    pha
    tya
    pha
.if (LCD_POLL==1) & (LCD_RW!=0)
    jsr lcd_wait_poll
.else
    lda #40
    jsr lcd_delay_units
    jsr lcd_ok
.endif
    jmp lcd_restore_result

; Read status (BF+AC), or data. C set with error on no R/W.
; Data read waits for its completion; returned A is the byte.
lcd_read_status:
.if LCD_RW==0
    lda #LCD_ERR_NO_RW
    sec
    rts
.else
    lda #0
    jsr lcd_read_hw
    clc
    rts
.endif
lcd_read_data:
.if LCD_RW==0
    lda #LCD_ERR_NO_RW
    sec
    rts
.else
    jsr lcd_wait_ready
    bcs lcd_read_done
    lda #LCD_RS
    jsr lcd_read_hw
    pha
    jsr lcd_wait_ready
    bcs lcd_read_fail
    pla
    clc
lcd_read_done:
    rts
lcd_read_fail:
    sta LCD_RESULT
    pla
    lda LCD_RESULT
    sec
    rts
.endif

; -------- internal routines --------
lcd_finish:
.if (LCD_POLL==1) & (LCD_RW!=0)
    jmp lcd_wait_poll
.else
    lda LCD_SELECT
    bne lcd_finish_short
    lda LCD_VALUE
    cmp #1
    bcc lcd_finish_short
    cmp #4
    bcs lcd_finish_short
    lda #40
    bne lcd_finish_delay
lcd_finish_short:
    lda #1
lcd_finish_delay:
    jsr lcd_delay_units
    jmp lcd_ok
.endif

.if (LCD_POLL==1) & (LCD_RW!=0)
; At most 4096 status reads. Both nibbles consumed on every poll.
lcd_wait_poll:
    ldy #16
    ldx #0
lcd_poll_loop:
    lda #0
    jsr lcd_read_hw
    bpl lcd_poll_ok
    dex
    bne lcd_poll_loop
    dey
    bne lcd_poll_loop
    lda #LCD_ERR_TIMEOUT
    sec
    rts
lcd_poll_ok:
    jmp lcd_ok
.endif

; A=control bits, E low. Other port output bits retained.
lcd_ctrl_set:
    sta LCD_PORT_BITS
    lda LCD_CTRL
    and #LCD_CTRL_KEEP
    ora LCD_PORT_BITS
    sta LCD_CTRL
    rts
lcd_data_output:
    lda LCD_DATA_DDR
    ora #LCD_DATA_MASK
    sta LCD_DATA_DDR
    rts

; A=aligned physical data; leave E low.
lcd_write_pulse:
    sta LCD_PORT_BITS
    lda LCD_DATA
    and #LCD_DATA_KEEP
    ora LCD_PORT_BITS
    sta LCD_DATA
    lda LCD_CTRL
    ora #LCD_E
    sta LCD_CTRL
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    and #($FF ^ LCD_E)
    sta LCD_CTRL
    rts

lcd_write_raw:
.if LCD_WIDTH==4
    pha
    lsr a
    lsr a
    lsr a
    lsr a
    jsr lcd_write_nibble
    pla
    and #$0F
lcd_write_nibble:
    tax
    lda lcd_nibble_table,x
.endif
    jmp lcd_write_pulse

.if LCD_RW!=0
; A=RS or 0. Switch only LCD data pins to inputs before asserting RW.
lcd_read_hw:
    sta LCD_BYTE
    lda LCD_DATA_DDR
    and #LCD_DATA_KEEP
    sta LCD_DATA_DDR
    lda LCD_BYTE
    ora #LCD_RW
    jsr lcd_ctrl_set
    jsr lcd_read_pulse
.if LCD_WIDTH==4
    jsr lcd_decode_nibble
    asl a
    asl a
    asl a
    asl a
    sta LCD_BYTE
    jsr lcd_read_pulse
    jsr lcd_decode_nibble
    ora LCD_BYTE
.endif
    pha
    lda #0
    jsr lcd_ctrl_set
    jsr lcd_data_output
    pla
    rts

lcd_read_pulse:
    lda LCD_CTRL
    ora #LCD_E
    sta LCD_CTRL
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    lda LCD_DATA
    and #LCD_DATA_MASK
    sta LCD_RAW
    lda LCD_CTRL
    and #($FF ^ LCD_E)
    sta LCD_CTRL
    lda LCD_RAW
    rts

.if LCD_WIDTH==4
lcd_decode_nibble:
    sta LCD_RAW
    lda #0
    sta LCD_NIBBLE
    lda LCD_RAW
    and #LCD_D4
    beq lcd_decode_5
    inc LCD_NIBBLE
lcd_decode_5:
    lda LCD_RAW
    and #LCD_D5
    beq lcd_decode_6
    lda LCD_NIBBLE
    ora #2
    sta LCD_NIBBLE
lcd_decode_6:
    lda LCD_RAW
    and #LCD_D6
    beq lcd_decode_7
    lda LCD_NIBBLE
    ora #4
    sta LCD_NIBBLE
lcd_decode_7:
    lda LCD_RAW
    and #LCD_D7
    beq lcd_decode_done
    lda LCD_NIBBLE
    ora #8
    sta LCD_NIBBLE
lcd_decode_done:
    lda LCD_NIBBLE
    rts
.endif
.endif

; A=1..255 units, each at least 62.5 us at LCD_CLOCK_KHZ.
; Only internal calls supply a nonzero count. Clobbers X/Y.
lcd_delay_units:
    tay
lcd_delay_outer:
    ldx #LCD_DELAY_LOOPS
lcd_delay_inner:
    dex
    bne lcd_delay_inner
    dey
    bne lcd_delay_outer
    rts

.if LCD_WIDTH==4
lcd_nibble_table:
    EQUB 0,LCD_D4,LCD_D5,LCD_D4|LCD_D5
    EQUB LCD_D6,LCD_D4|LCD_D6,LCD_D5|LCD_D6,LCD_D4|LCD_D5|LCD_D6
    EQUB LCD_D7,LCD_D4|LCD_D7,LCD_D5|LCD_D7,LCD_D4|LCD_D5|LCD_D7
    EQUB LCD_D6|LCD_D7,LCD_D4|LCD_D6|LCD_D7,LCD_D5|LCD_D6|LCD_D7,LCD_DATA_MASK
.endif
