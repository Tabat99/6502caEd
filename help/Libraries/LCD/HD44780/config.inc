; HD44780 configuration. Define these symbols yourself instead of including
; this file when using different wiring. Match the emulator comment-profile.
LCD_VIA       = $9000
LCD_DATA      = LCD_VIA+15 ; PA without handshake
LCD_DATA_DDR  = LCD_VIA+3
LCD_CTRL      = LCD_VIA+0  ; PB
LCD_CTRL_DDR  = LCD_VIA+2
LCD_RS        = $01
.def LCD_RW $02        ; set to 0 if wired permanently low
LCD_E         = $04
.def LCD_WIDTH 4          ; 4 or 8
; Four-bit bus: D4..D7 on arbitrary distinct pins of the data port.
LCD_D4        = $10
LCD_D5        = $20
LCD_D6        = $40
LCD_D7        = $80
.def LCD_POLL 1          ; 1 = busy flag; 0 = timed delays
LCD_CLOCK_KHZ = 16000      ; upper bound for CPU clock (1..16000 kHz)
.def LCD_COLS 16
.def LCD_ROWS 2
LCD_START_MODE = 1         ; 0=one line 5x8, 1=two controller lines, 2=5x10
LCD_ZP        = $60        ; 12 bytes of zero page, not shared with caller
