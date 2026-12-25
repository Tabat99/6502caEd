; 4-bit busy-polling text and DDRAM readback. Expected HELLO 6502 / LCD 4-BIT READY.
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
    ; Preserve an unrelated output on each port.
    lda #$01
    sta LCD_DATA_DDR
    sta LCD_DATA
    lda #$80
    sta LCD_CTRL_DDR
    sta LCD_CTRL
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
    ldx #<line1
    ldy #>line1
    jsr lcd_puts
    bcc pass_3
    jmp failed
pass_3:
    ldx #0
    ldy #1
    jsr lcd_goto
    bcc pass_4
    jmp failed
pass_4:
    ldx #<line2
    ldy #>line2
    jsr lcd_puts
    bcc pass_5
    jmp failed
pass_5:

    ldx #0
    ldy #0
    jsr lcd_goto
    bcc pass_6
    jmp failed
pass_6:
    jsr lcd_read_status
    bcc pass_7
    jmp failed
pass_7:
    cmp #0
    beq pass_8
    jmp failed
pass_8:
    jsr lcd_read_data
    bcc pass_9
    jmp failed
pass_9:
    cmp #'H'
    beq pass_10
    jmp failed
pass_10:
    lda LCD_DATA
    and #1
    cmp #1
    beq pass_11
    jmp failed
pass_11:
    lda LCD_CTRL
    and #$80
    cmp #$80
    beq pass_12
    jmp failed
pass_12:
    lda #7
    jsr lcd_display
    bcc pass_13
    jmp failed
pass_13:
    ldx #16
    ldy #0
    jsr lcd_goto
    bcs pass_14
    jmp failed
pass_14:
    cmp #LCD_ERR_ARG
    beq pass_15
    jmp failed
pass_15:
    ; Check raw function-set rejection directly.
    ; Raw Function Set rejected; mode changes use lcd_set_mode.
    lda #$38
    jsr lcd_command
    bcs pass_16
    jmp failed
pass_16:
    cmp #LCD_ERR_ARG
    beq pass_17
    jmp failed
pass_17:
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
line1: EQUS "HELLO 6502"
    EQUB 0
line2: EQUS "LCD 4-BIT READY"
    EQUB 0

.include "../../Libraries/LCD/HD44780/library.inc"
.org $FFFA
EQUW start,start,start
