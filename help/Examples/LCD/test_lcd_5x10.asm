; LCD P03 visual test: 16×1, 5×10 custom characters and their aliases.
; Expected: A A B B C C D D A A B B C C D D in four different patterns,
; each with ten glyph rows. Run via Assemble & Emulate with embedded profile.
;[profile]
;cpu = 65c02
;[io]
;via1_enable = 1
;via1_addr = 9000
;via2_enable = 0
;[lcd]
;enabled = 1
;bus_width = 8
;cols = 16
;rows = 1
;strict = 1
;cgrom = a00
;rs = 1B0
;rw = 1B1
;e = 1B2
;d0 = 1A0
;d1 = 1A1
;d2 = 1A2
;d3 = 1A3
;d4 = 1A4
;d5 = 1A5
;d6 = 1A6
;d7 = 1A7
;[sd]
;enabled = 0
;[/profile]
    .cpu 65c02
VIA_ORB = $9000
VIA_ORA = $9001
VIA_DDRB = $9002
VIA_DDRA = $9003
    .org $C000
start:
    sei
    cld
    ldx #$FF
    txs
    stz VIA_ORB
    lda #$FF
    sta VIA_DDRA
    lda #$07
    sta VIA_DDRB
    ; Initialise with delays long enough for the 16 MHz test setting.
    jsr long_delay
    lda #$30
    jsr command
    jsr long_delay
    lda #$30
    jsr command
    jsr long_delay
    lda #$30
    jsr command
    jsr long_delay
    lda #$34             ; 8-bit, N=0, F=1 — 5×10 plus cursor row
    jsr command
    lda #$0C
    jsr command
    lda #$01
    jsr command
    jsr long_delay
    lda #$06
    jsr command
    lda #$40
    jsr command
    ldx #$00
load:
    lda tall_glyphs,x
    jsr data_byte
    inx
    cpx #64
    bne load
    lda #$80
    jsr command
    ldx #0
show:
    txa
    jsr data_byte
    inx
    cpx #16
    bne show
    stp                 ; observe embedded or popped-out LCD
command:
    stz VIA_ORB
    jmp write_byte
data_byte:
    pha
    lda #1
    sta VIA_ORB
    pla
write_byte:
    sta VIA_ORA
    lda VIA_ORB
    ora #4
    sta VIA_ORB
    nop
    nop
    nop
    nop
    nop
    and #$FB
    sta VIA_ORB
    ; > 37 us even at 16 MHz (preserves X).
    ldy #$FF
delay:
    dey
    bne delay
    rts
long_delay:
    ldx #$50
outer:
    ldy #$FF
inner:
    dey
    bne inner
    dex
    bne outer
    rts
tall_glyphs:
    ; Four 16-byte slots: ten glyph rows, cursor row, five unused rows.
    EQUB $04,$0A,$11,$11,$11,$1F,$11,$11,$11,$11,0,0,0,0,0,0
    EQUB $1E,$11,$11,$11,$1E,$11,$11,$11,$11,$1E,0,0,0,0,0,0
    EQUB $0E,$11,$10,$10,$10,$10,$10,$10,$11,$0E,0,0,0,0,0,0
    EQUB $1E,$11,$11,$11,$11,$11,$11,$11,$11,$1E,0,0,0,0,0,0
    .org $FFFA
    EQUW start,start,start
