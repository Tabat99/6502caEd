; 4-bit reinitialisation and invalid-argument handling. Expected REINIT PASS / 4-BIT READY.
; Open in 6502caEd: Assemble & Emulate, Run. Follow console prompts.
; PASS means guest checks succeeded; visually inspect LCD. Stop with F6.
;[profile]
;cpu = 6502
;speed = 2 MHz
;[rom0]
;enabled = 1
;bank = -1
;from = C000
;to = FFFF
;[rom1]
;enabled = 0
;[rom2]
;enabled = 0
;[rom3]
;enabled = 0
;[rom_ctrl]
;enabled = 0
;[io]
;via1_enable = 1
;via1_addr = 9000
;via2_enable = 0
;via2_addr = 9010
;acia_enable = 0
;simio_tx_enable = 1
;simio_tx_addr = 9030
;simio_rx_enable = 1
;simio_rx_addr = 9031
;[lcd]
;enabled = 1
;bus_width = 4
;cols = 16
;rows = 2
;strict = 1
;rs = 1B0
;rw = 1B1
;e = 1B2
;d4 = 1A4
;d5 = 1A5
;d6 = 1A6
;d7 = 1A7
;[sd]
;enabled = 0
;[banking]
;enable = 0
;[/profile]
.cpu 6502
.include "../../Libraries/LCD/HD44780/config.inc"
TX = $9030
RX = $9031
RESULT = $0F00
STAGE = $0F01
.org $C000
start:
    sei
    cld
    ldx #$FF
    txs
    lda #0
    sta RESULT
    sta STAGE
    jsr lcd_init
    bcc checked_1
    jmp failed
checked_1:
    lda #3
    jsr lcd_set_mode
    bcs checked_2
    jmp failed
checked_2:
    cmp #LCD_ERR_ARG
    beq checked_3
    jmp failed
checked_3:
    lda #8
    jsr lcd_display
    bcs checked_4
    jmp failed
checked_4:
    cmp #LCD_ERR_ARG
    beq checked_5
    jmp failed
checked_5:
    lda #4
    jsr lcd_entry
    bcs checked_6
    jmp failed
checked_6:
    cmp #LCD_ERR_ARG
    beq checked_7
    jmp failed
checked_7:
    lda #8
    ldx #0
    ldy #0
    jsr lcd_define_char
    bcs checked_8
    jmp failed
checked_8:
    cmp #LCD_ERR_ARG
    beq checked_9
    jmp failed
checked_9:
    lda #0
    ldx #$FC
    ldy #$FF
    jsr lcd_define_char
    bcs checked_10
    jmp failed
checked_10:
    cmp #LCD_ERR_WRAP
    beq checked_11
    jmp failed
checked_11:
    lda #2
    jsr lcd_set_mode
    bcc checked_12
    jmp failed
checked_12:
    lda #4
    ldx #0
    ldy #0
    jsr lcd_define_char
    bcs checked_13
    jmp failed
checked_13:
    cmp #LCD_ERR_ARG
    beq checked_14
    jmp failed
checked_14:
    lda #$41
    jsr lcd_putc
    bcc checked_15
    jmp failed
checked_15:
    jsr lcd_scroll_left
    bcc checked_16
    jmp failed
checked_16:
    ; Re-initialise an already-running 4-bit controller without resetting it.
    jsr lcd_init
    bcc checked_17
    jmp failed
checked_17:
    ldx #<line1
    ldy #>line1
    jsr lcd_puts
    bcc checked_18
    jmp failed
checked_18:
    ldx #0
    ldy #1
    jsr lcd_goto
    bcc checked_19
    jmp failed
checked_19:
    ldx #<line2
    ldy #>line2
    jsr lcd_puts
    bcc checked_20
    jmp failed
checked_20:
    jmp success
success:
    lda #'P'
    sta TX
    lda #'A'
    sta TX
    lda #'S'
    sta TX
    sta TX
    lda #10
    sta TX
    lda #1
    sta RESULT
    jmp halt
failed:
    sta RESULT+2
    lda #'F'
    sta TX
    lda #'A'
    sta TX
    lda #'I'
    sta TX
    lda #'L'
    sta TX
    lda #10
    sta TX
    lda #$FF
    sta RESULT
halt:
    jmp halt
; A=stage marker, printed as a digit followed by a newline. Wait for a key.
pause_stage:
    sta STAGE
    clc
    adc #'0'
    sta TX
    lda #10
    sta TX
    lda RX
    rts
line1: EQUS "REINIT PASS"
    EQUB 0
line2: EQUS "4-BIT READY"
    EQUB 0
.include "../../Libraries/LCD/HD44780/library.inc"
.org $FFFA
EQUW start,start,start
