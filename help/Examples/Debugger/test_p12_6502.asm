; P12 NMOS debugger demo. Assemble & Emulate and Reset. SP should be FF, cycles 0.
; Add C000 and C003 breakpoints; F5 stops at C000; F7 executes LDA and waits.
; While waiting, PC must still be C000 and cycles 0. F7 again does not start
; another instruction. Type Q in the terminal: A=51, PC=C003, cycles=4.
; F7 at C003 stores 51 to $0200 (Memory Go 0200); then F7 echoes Q.
; Set BRK Halt and Run: stops at BRK. F7 vectors to irq, then F7 returns.
; Top-level RTS Restart: a single step returns to C000 with +6 cycles.
; In RTS Halt, it pauses before RTS without consuming cycles.
; Edit $0200 to 42 while paused and click Write; verify the memory display.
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
.cpu 6502
.org $C000
    LDA $9031
    STA $0200
    STA $9030
    BRK #$42
    RTS
irq:
    RTI
.org $FFFC
    EQUW $C000
    EQUW irq
