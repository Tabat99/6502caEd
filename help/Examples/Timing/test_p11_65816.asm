; P11 manual timing test: Assemble & Emulate, Reset, then F7 one instruction at a time.
; Compare the cycle counter with each cumulative total. Stop before executing done.
; Do not press Run: the final loop is intentional.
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
.org $C000
    CLC              ; 2  total 2
    XCE              ; 2  total 4
    REP #$30         ; 3  total 7
    LDA #$0001       ; 3  total 10
    TCD              ; 2  total 12
    LDX #$0001       ; 3  total 15
    LDA $20          ; 5  total 20
    LDA $12FF,X      ; 6  total 26
    SED              ; 2  total 28
    ADC #$0001       ; 3  total 31
    CLD              ; 2  total 33
    ASL $20          ; 8  total 41
    SEP #$30         ; 3  total 44
done:
    JMP done
.org $FFFC
    EQUW $C000
