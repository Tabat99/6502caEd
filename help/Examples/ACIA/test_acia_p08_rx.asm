; P08 RX overrun. Approve the TCP listener, Run, then send AB to 127.0.0.1:6551.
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
;acia_model = generic6551
;acia_tx_bug = 0
;acia_transport = tcp
;acia_tcp_address = 127.0.0.1
;acia_tcp_port = 6551
;acia_auto_connect = 1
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
    lda #$09
    sta CMD
    ldx #<prompt
    ldy #>prompt
    jsr print
wait_overrun:
    lda STATUS
    and #$0C
    cmp #$0C
    bne wait_overrun
    lda DATA
    cmp #'A'
    bne fail
    lda STATUS
    and #$0F
    bne fail
    ldx #<rx_msg
    ldy #>rx_msg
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
prompt: EQUS "SEND AB TO TCP 6551"
    EQUB 10,0
rx_msg: EQUS "RX OVERRUN PASS"
    EQUB 10,0
.org $FFFA
EQUW start,start,start
