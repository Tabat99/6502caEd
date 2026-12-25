; P08 W65C51N fault enabled. Run without a serial peer.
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
;acia_enable = 1
;acia_bank = -1
;acia_addr = 9020
;acia_model = w65c51n
;acia_tx_bug = 1
;acia_transport = tcp
;acia_tcp_address = 127.0.0.1
;acia_tcp_port = 6551
;acia_auto_connect = 0
;simio_tx_enable = 1
;simio_tx_bank = -1
;simio_tx_addr = 9030
;simio_rx_enable = 0
;[lcd]
;enabled = 0
;[sd]
;enabled = 0
;[banking]
;enable = 0
;[/profile]
.cpu 65c02
DATA = $9020
STATUS = $9021
CMD = $9022
CTRL = $9023
TX = $9030
RESULT = $0F00
STAGE = $0F01
.org $C000
start:
    sei
    cld
    ldx #$FF
    txs
    stz RESULT
    stz STAGE
    lda #$1E
    sta CTRL
    lda #1
    sta STAGE
    lda #$65
    sta CMD
    lda STATUS
    bmi fail
    lda #'X'
    sta DATA
    lda STATUS
    and #$90
    cmp #$10
    bne fail
    lda #'Y'
    sta DATA
    lda STATUS
    and #$90
    cmp #$10
    bne fail
    ldx #<n_msg
    ldy #>n_msg
    jsr print

    ldx #<all_msg
    ldy #>all_msg
    jsr print
    lda #1
    sta RESULT
    stp
fail:
    lda #$FF
    sta RESULT
    ldx #<fail_msg
    ldy #>fail_msg
    jsr print
    lda STAGE
    ora #$30
    sta TX
    lda #10
    sta TX
    stp
print:
    stx $00
    sty $01
    ldy #0
print_loop:
    lda ($00),y
    beq print_done
    sta TX
    iny
    bra print_loop
print_done:
    rts
all_msg: EQUS "ALL PASS"
    EQUB 10,0
fail_msg: EQUS "FAIL STAGE "
    EQUB 0
n_msg: EQUS "N TX FAULT PASS"
    EQUB 10,0
.org $FFFA
EQUW start,start,start
