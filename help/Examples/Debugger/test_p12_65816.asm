; P12 65816 debugger demo. Assemble & Emulate and Reset: E=1, SP=FF.
; Add $00:C000, try duplicate C000, and try invalid 100:0000.
; Run stops at C000. Disassembly must already show the 16-bit LDA after
; CLC/XCE/REP, then 8-bit LDA after SEP.
; F7 through the startup code: native flags NVMXDIZC, E=0, DBR=00, D=0000.
; Set RTS Halt before calling sub: the subroutine RTS still returns normally.
; Set BRK Halt; Run halts before BRK, F7 vectors to irq, F7 returns.
; Top-level RTS Halt remains paused; switch Restart and F7: PC=00:C000,
; SP=01FF, cycle counter advances exactly 6. Reset returns E to 1.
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
    CLC
    XCE
    REP #$30
    LDA #$1234
    LDX #$0001
    SEP #$20
    LDA #$56
    REP #$20
    LDA #$5678
    JSR sub
    BRK #$42
    RTS
sub:
    INX
    RTS
irq:
    RTI
.org $FFE6
    EQUW irq
.org $FFFC
    EQUW $C000
    EQUW irq
