; P10h.5: Assemble & Emulate, Run. Console should print PASS then halt.
; Covers cross-bank JSL/RTL, long indexed/16-bit reads, PC wrap, bank FF.
;[profile]
;cpu = 65816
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
.cpu 65816
.org $00C000
    CLC
    XCE
    SEP #$30
    LDX #$01
    JSL routine
    CMP #$42
    BNE fail
    REP #$20
    LDA $02FFFF
    CMP #$1234
    BNE fail16
    SEP #$20
    LDA $FFFFFF
    CMP #$A5
    BNE fail
    JML wrap
done:
    LDA #'P'
    STA $9030
    LDA #'A'
    STA $9030
    LDA #'S'
    STA $9030
    STA $9030
    BRA newline
fail16:
    SEP #$20
fail:
    LDA #'F'
    STA $9030
    LDA #'A'
    STA $9030
    LDA #'I'
    STA $9030
    LDA #'L'
    STA $9030
newline:
    LDA #13
    STA $9030
    LDA #10
    STA $9030
    STP
.org $00FFFC
    EQUW $C000
.org $018000
routine:
    LDA $020010,X
    RTL
.org $020010
    EQUB $11,$42
.org $02FFFF
    EQUB $34
.org $030000
    EQUB $12
.org $04FFFF
wrap:
    NOP
.org $040000
    JML done
.org $FFFFFF
    EQUB $A5
