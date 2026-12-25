; P09 manual console/cursor test. Set Cursor to Automatic and Run.
; Each prompt asks you to press a key; observe show/hide and F6 behaviour.
; Tests blocking RX first, then optional non-blocking status and ANSI.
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
;via1_enable = 0
;via2_enable = 0
;acia_enable = 0
;acia_bank = -1
;acia_addr = 9020
;acia_model = generic6551
;acia_tx_bug = 0
;acia_transport = tcp
;acia_tcp_address = 127.0.0.1
;acia_tcp_port = 6551
;acia_auto_connect = 0
;simio_tx_enable = 1
;simio_tx_bank = -1
;simio_tx_addr = 9030
;simio_rx_enable = 1
;simio_rx_bank = -1
;simio_rx_addr = 9031
;simio_status_enable = 1
;simio_status_addr = 9032
;[lcd]
;enabled = 0
;[sd]
;enabled = 0
;[banking]
;enable = 0
;[/profile]
.cpu 65c02
TX = $9030
RX = $9031
STATUS = $9032
PTR = $00
.org $C000
start:
    sei
    cld
    ldx #$FF
    txs
    ldx #<auto_msg
    ldy #>auto_msg
    jsr print
    lda RX                ; Cursor blinks while blocked
    sta TX
    jsr newline

    ldx #<show
    ldy #>show
    jsr print
    ldx #<show_msg
    ldy #>show_msg
    jsr print
    jsr poll_input        ; No blocking RX; explicit show remains visible
    sta TX
    jsr newline

    ldx #<hide
    ldy #>hide
    jsr print
    ldx #<hide_msg
    ldy #>hide_msg
    jsr print
    jsr poll_input        ; CPU running, cursor hidden
    sta TX
    jsr newline

    ldx #<done
    ldy #>done
    jsr print
    stp
poll_input:
    lda STATUS
    and #1
    beq poll_input
    lda RX
    rts
newline:
    lda #10
    sta TX
    rts
print:
    stx PTR
    sty PTR+1
    ldy #0
next:
    lda (PTR),y
    beq printed
    sta TX
    iny
    bra next
printed:
    rts
show: EQUB 27
    EQUS "[?25h"
    EQUB 0
hide: EQUB 27
    EQUS "[?25l"
    EQUB 0
auto_msg: EQUS "AUTO: blinking cursor while blocked. Press a letter: "
    EQUB 0
show_msg: EQUS "SHOW: blinking cursor while polling. Press a letter: "
    EQUB 0
hide_msg: EQUS "HIDE: no cursor while polling. Press a letter: "
    EQUB 0
done: EQUS "ALL DONE - reset restores automatic cursor."
    EQUB 10,0
.org $FFFA
EQUW start,start,start
