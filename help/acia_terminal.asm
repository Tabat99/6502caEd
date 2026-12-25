; 6502caEd P09 - full-duplex ACIA / PuTTY shared terminal
; Assemble & Emulate, approve listener, Run, connect PuTTY Raw TCP
; 127.0.0.1:6551. Local echo and local line editing OFF in PuTTY.
; Click either console and type at any time. Enter starts a new line.
; Both streams share one character transcript (simultaneous text interleaves).
; Backspace edits the last shared character. ASCII only; not a VT100 editor.
; 255-byte TX queue for interactive traffic; not a bulk file-transfer protocol.
; Requires P09 optional console status register.
; ANSI cursor show/hide applies to the 6502caEd console only.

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
.cpu 6502
ACIA_DATA   = $9020
ACIA_STATUS = $9021
ACIA_CMD    = $9022
ACIA_CTRL   = $9023
CONSOLE_OUT = $9030
CONSOLE_IN  = $9031
CONSOLE_ST  = $9032

HEAD        = $00
TAIL        = $01
PTR         = $02
LOCAL_CR    = $04
REMOTE_CR   = $05
SOURCE      = $06
AT_COLUMN   = $07
QUEUE       = $0200

.org $C000
start:
    sei
    cld
    ldx #$FF
    txs
    lda #0
    sta ACIA_STATUS
    lda #$1E
    sta ACIA_CTRL
    lda #$0B
    sta ACIA_CMD
waiting:
    lda #0
    sta HEAD
    sta TAIL
    sta LOCAL_CR
    sta REMOTE_CR
    sta AT_COLUMN
    ldx #<hide_cursor
    ldy #>hide_cursor
    jsr console_print
    ldx #<waiting_msg
    ldy #>waiting_msg
    jsr console_print
wait_carrier:
    lda ACIA_STATUS
    and #$20
    bne wait_carrier
    ldx #<welcome
    ldy #>welcome
    jsr both_print
    ldx #<show_cursor
    ldy #>show_cursor
    jsr console_print

; Every pass services TX, remote RX and local RX. No blocking read
; unless CONSOLE_ST has reported a waiting character.
main:
    lda ACIA_STATUS
    and #$20
    beq online
    jmp waiting
online:
    jsr service_tx
    jsr room
    bcc main
    lda CONSOLE_ST
    and #2
    beq main
    lda ACIA_STATUS
    and #8
    beq local_poll
    ldx #1
    stx SOURCE
    lda ACIA_DATA
    jsr handle
local_poll:
    jsr service_tx
    jsr room
    bcc main
    lda CONSOLE_ST
    and #3
    cmp #3
    bne main
    ldx #0
    stx SOURCE
    lda CONSOLE_IN
    jsr handle
    jmp main

; Reserve three bytes for CR/LF or destructive backspace.
room:
    lda TAIL
    sec
    sbc HEAD
    sec
    sbc #1
    cmp #3
    rts

enqueue:
    ldx HEAD
    sta QUEUE,x
    inc HEAD
    rts

service_tx:
    ldx TAIL
    cpx HEAD
    beq tx_done
    lda ACIA_STATUS
    and #$10
    beq tx_done
    lda QUEUE,x
    sta ACIA_DATA
    inc TAIL
tx_done:
    rts

; CR/LF normalization separately for each input source.
handle:
    ldx SOURCE
    cmp #10
    bne not_lf
    pha
    lda LOCAL_CR,x
    beq lf_newline
    lda #0
    sta LOCAL_CR,x
    pla
    rts
lf_newline:
    pla
    jmp newline
not_lf:
    cmp #13
    bne ordinary
    lda #1
    sta LOCAL_CR,x
    jmp newline
ordinary:
    pha
    lda #0
    sta LOCAL_CR,x
    pla
    cmp #8
    beq backspace
    cmp #127
    beq backspace
    cmp #32
    bcc ignored
    cmp #127
    bcs ignored
    sta CONSOLE_OUT
    jsr enqueue
    inc AT_COLUMN
    bne ignored
    dec AT_COLUMN         ; saturate rather than wrap
ignored:
    rts

newline:
    lda #0
    sta AT_COLUMN
    lda #13
    jsr enqueue
    lda #10
    sta CONSOLE_OUT
    jmp enqueue

backspace:
    lda AT_COLUMN
    beq ignored
    dec AT_COLUMN
    lda #8
    sta CONSOLE_OUT
    jsr enqueue
    lda #32
    jsr enqueue
    lda #8
    jmp enqueue

; Startup messages only. X/Y preserved by acia_putc.
acia_putc:
    pha
tx_wait:
    lda ACIA_STATUS
    and #$10
    beq tx_wait
    pla
    sta ACIA_DATA
    rts
both_print:
    stx PTR
    sty PTR+1
    ldy #0
both_loop:
    lda (PTR),y
    beq print_done
    sta CONSOLE_OUT
    jsr acia_putc
    iny
    bne both_loop
print_done:
    rts
console_print:
    stx PTR
    sty PTR+1
    ldy #0
console_loop:
    lda (PTR),y
    beq print_done
    sta CONSOLE_OUT
    iny
    bne console_loop
    rts

show_cursor: EQUB 27
    EQUS "[?25h"
    EQUB 0
hide_cursor: EQUB 27
    EQUS "[?25l"
    EQUB 0
waiting_msg: EQUS "Waiting for PuTTY on 127.0.0.1:6551..."
    EQUB 13,10,0
welcome: EQUB 13,10
    EQUS "6502caEd full-duplex terminal - 9600 8N1"
    EQUB 13,10
    EQUS "Type in either window. Enter starts a new line."
    EQUB 13,10,0
.org $FFFA
EQUW start,start,start
