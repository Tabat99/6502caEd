; P11 manual timing test: Assemble & Emulate, Reset, then F7 one instruction at a time.
; Compare the cycle counter with each cumulative total. Stop before executing done.
; Do not press Run: the final loop is intentional.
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
.org $C000
    LDX #$01         ; 2  total 2
    LDA $12FF,X      ; 5  total 7
    SED              ; 2  total 9
    ADC #$01         ; 3  total 12
    CLD              ; 2  total 14
    ASL $1200,X      ; 6  total 20
    ASL $12FF,X      ; 7  total 27
    INC $1200,X      ; 7  total 34
    JMP ($C100)      ; 6  total 40
done:
    JMP done
.org $C100
    EQUW done
.org $FFFC
    EQUW $C000
