; 8-bit busy polling, custom 5x8 and 5x10 glyphs, mode switching. Press a key after console 1 and 2.
; Open in 6502caEd: Assemble & Emulate, Run. Follow console prompts.
; PASS means guest checks succeeded; visually inspect LCD. Stop with F6.
;[profile]
;cpu = 65c02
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
;bus_width = 8
;cols = 16
;rows = 2
;strict = 1
;rs = 1B0
;rw = 1B1
;e = 1B2
;d0 = 1A0
;d1 = 1A1
;d2 = 1A2
;d3 = 1A3
;d4 = 1A4
;d5 = 1A5
;d6 = 1A6
;d7 = 1A7
;[sd]
;enabled = 0
;[banking]
;enable = 0
;[/profile]
.cpu 65c02
LCD_VIA = $9000
LCD_DATA = LCD_VIA+15
LCD_DATA_DDR = LCD_VIA+3
LCD_CTRL = LCD_VIA+0
LCD_CTRL_DDR = LCD_VIA+2
LCD_RS = $01
.def LCD_RW $02
LCD_E = $04
.def LCD_WIDTH 8
LCD_D4 = $10
LCD_D5 = $20
LCD_D6 = $40
LCD_D7 = $80
.def LCD_POLL 1
LCD_CLOCK_KHZ = 16000
.def LCD_COLS 16
.def LCD_ROWS 2
LCD_START_MODE = 1
LCD_ZP = $60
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
    bcc pass_1
    jmp failed
pass_1:
    lda #0
    ldx #<small
    ldy #>small
    jsr lcd_define_char
    bcc pass_2
    jmp failed
pass_2:
    ldx #0
    ldy #0
    jsr lcd_goto
    bcc pass_3
    jmp failed
pass_3:
    ldx #<line1
    ldy #>line1
    jsr lcd_puts
    bcc pass_4
    jmp failed
pass_4:

    lda #0
    jsr lcd_putc
    bcc pass_5
    jmp failed
pass_5:
    ldx #0
    ldy #1
    jsr lcd_goto
    bcc pass_6
    jmp failed
pass_6:
    ldx #<line2
    ldy #>line2
    jsr lcd_puts
    bcc pass_7
    jmp failed
pass_7:

    lda #1
    jsr pause_stage
    lda #2
    jsr lcd_set_mode
    bcc pass_8
    jmp failed
pass_8:
    jsr lcd_clear
    bcc pass_9
    jmp failed
pass_9:
    lda #0
    ldx #<tall
    ldy #>tall
    jsr lcd_define_char
    bcc pass_10
    jmp failed
pass_10:
    lda #0
    jsr lcd_putc
    bcc pass_11
    jmp failed
pass_11:
    lda #1
    jsr lcd_putc
    bcc pass_12
    jmp failed
pass_12:
    lda #8
    jsr lcd_putc
    bcc pass_13
    jmp failed
pass_13:
    lda #9
    jsr lcd_putc
    bcc pass_14
    jmp failed
pass_14:
    ldx #0
    ldy #1
    jsr lcd_goto
    bcs pass_15
    jmp failed
pass_15:
    cmp #LCD_ERR_ARG
    beq pass_16
    jmp failed
pass_16:
    lda #2
    jsr pause_stage
    lda #1
    jsr lcd_set_mode
    bcc pass_17
    jmp failed
pass_17:
    jsr lcd_clear
    bcc pass_18
    jmp failed
pass_18:
    ldx #0
    ldy #0
    jsr lcd_goto
    bcc pass_19
    jmp failed
pass_19:
    ldx #<line3
    ldy #>line3
    jsr lcd_puts
    bcc pass_20
    jmp failed
pass_20:
    ldx #0
    ldy #1
    jsr lcd_goto
    bcc pass_21
    jmp failed
pass_21:
    ldx #<line4
    ldy #>line4
    jsr lcd_puts
    bcc pass_22
    jmp failed
pass_22:

    ldx #0
    ldy #0
    jsr lcd_goto
    bcc read_ready
    jmp failed
read_ready:
    jsr lcd_read_data
    bcc read_valid
    jmp failed
read_valid:
    cmp #'B'
    beq read_correct
    jmp failed
read_correct:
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
line1: EQUS "5x8 CUSTOM: "
    EQUB 0
line2: EQUS "PRESS KEY"
    EQUB 0
line3: EQUS "BACK TO 5x8"
    EQUB 0
line4: EQUS "TWO LINES"
    EQUB 0
small: EQUB 4,10,17,17,31,17,17,0
tall: EQUB 4,10,17,17,17,31,17,17,17,17,0,0,0,0,0,0

.include "../../Libraries/LCD/HD44780/library.inc"
.org $FFFA
EQUW start,start,start
