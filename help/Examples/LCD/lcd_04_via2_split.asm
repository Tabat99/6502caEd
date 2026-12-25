; 4-bit noncontiguous wiring on a shared VIA2 port, split 16x1 addressing. Expected ABCDEFGHIJKLMNOP.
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
;via1_enable = 0
;via1_addr = 9000
;via2_enable = 1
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
;rows = 1
;strict = 1
;rs = 2A1
;rw = 2A3
;e = 2A5
;d4 = 2A6
;d5 = 2A0
;d6 = 2A4
;d7 = 2A2
;[sd]
;enabled = 0
;[banking]
;enable = 0
;[/profile]
.cpu 6502
LCD_VIA = $9010
LCD_DATA = LCD_VIA+15
LCD_DATA_DDR = LCD_VIA+3
LCD_CTRL = LCD_VIA+15
LCD_CTRL_DDR = LCD_VIA+3
LCD_RS = $02
.def LCD_RW $08
LCD_E = $20
.def LCD_WIDTH 4
LCD_D4 = $40
LCD_D5 = $01
LCD_D6 = $10
LCD_D7 = $04
.def LCD_POLL 1
LCD_CLOCK_KHZ = 16000
.def LCD_COLS 16
.def LCD_ROWS 1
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
    ; PA7 is not an LCD pin: preserve it as an output.
    lda #$80
    sta LCD_DATA_DDR
    sta LCD_DATA
    jsr lcd_init
    bcc pass_1
    jmp failed
pass_1:
    ldx #0
    ldy #0
    jsr lcd_goto
    bcc pass_2
    jmp failed
pass_2:
    ldx #<half1
    ldy #>half1
    jsr lcd_puts
    bcc pass_3
    jmp failed
pass_3:
    ldx #8
    ldy #0
    jsr lcd_goto
    bcc pass_4
    jmp failed
pass_4:
    ldx #<half2
    ldy #>half2
    jsr lcd_puts
    bcc pass_5
    jmp failed
pass_5:

    ldx #8
    ldy #0
    jsr lcd_goto
    bcc pass_6
    jmp failed
pass_6:
    jsr lcd_read_status
    bcc pass_7
    jmp failed
pass_7:
    cmp #$40
    beq pass_8
    jmp failed
pass_8:
    jsr lcd_read_data
    bcc pass_9
    jmp failed
pass_9:
    cmp #'I'
    beq pass_10
    jmp failed
pass_10:
    lda LCD_DATA
    and #$80
    cmp #$80
    beq pass_11
    jmp failed
pass_11:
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
half1: EQUS "ABCDEFGH"
    EQUB 0
half2: EQUS "IJKLMNOP"
    EQUB 0

.include "../../Libraries/LCD/HD44780/library.inc"
.org $FFFA
EQUW start,start,start
