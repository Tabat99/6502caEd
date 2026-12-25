; P10 manual smoke test. Assemble & Emulate; press Run. Console prints PASS or FAIL.
; Stop with F6 once the result is displayed.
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
TX = $9030
.org $C000
WIDE = $30
    CLC
    XCE
    REP #WIDE
    LDA #$1234
    CMP #$1234
    BNE bad_native
    LDX #$5678
    CPX #$5678
    BNE bad_native
    SEP #($20)
    LDA #$56
    CMP #$56
    BNE bad_native
    SEC
    XCE
    LDX #$12
    CPX #$12
    BNE fail
    REP #$30       ; cannot widen registers in emulation mode
    LDA #$44
    CMP #$44
    BNE fail
    JMP pass
bad_native:
    SEC
    XCE
    JMP fail

pass:
    LDA #$50
    STA TX
    LDA #$41
    STA TX
    LDA #$53
    STA TX
    STA TX
    JMP newline
fail:
    LDA #$46
    STA TX
    LDA #$41
    STA TX
    LDA #$49
    STA TX
    LDA #$4C
    STA TX
newline:
    LDA #13
    STA TX
    LDA #10
    STA TX
done:
    JMP done
.org $FFFC
    EQUW $C000
