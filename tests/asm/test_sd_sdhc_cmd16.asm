; test_sd_sdhc_cmd16.asm — SD SDHC OCR/CCS + CMD16 test
;
; Expected output:
;   SD Init:       PASS
;   OCR CCS:       PASS
;   CMD16 512:     PASS
;   CMD16 256:     PASS
;   Done P=04 F=00
;
;[profile]
;cpu        = 6502
;[rom0]
;enabled    = 1
;bank       = -1
;from       = C000
;to         = FFFF
;[io]
;via1_enable     = 1
;via1_addr       = 9000
;simio_tx_enable = 1
;simio_tx_addr   = 9030
;[sd]
;enabled    = 1
;strict     = 1
;card_type  = sdhc
;sck        = 1B0
;mosi       = 1B1
;miso       = 1B2
;cs         = 1B3
;image      = /home/mike/sdcard.img
;[/profile]

        .cpu    6502

VIA1_ORB    = $9000
VIA1_DDRB   = $9002
SIMIO       = $9030

SPI_SCK     = %00000001
SPI_MOSI    = %00000010
SPI_MISO    = %00000100
SPI_CS      = %00001000
SPI_DDRB    = SPI_SCK | SPI_MOSI | SPI_CS

CMD0        = $40
CMD8        = $48
CMD16       = $50
CMD55       = $77
CMD58       = $7A
ACMD41      = $69

ZP_BASE     = $00
ZP_BYTE     = $01
ZP_BITS     = $02
ZP_TMP      = $03
ZP_R1       = $04
ZP_PASS     = $05
ZP_FAIL     = $06
ZP_OCR0     = $07
ZP_PTR      = $0B
ZP_RETRIES  = $0D

        .org    $FFFA
        .word   NMI
        .word   START
        .word   NMI

        .org    $C000

MSG_INIT:   .byte   "SD Init:       ",0
MSG_OCR:    .byte   "OCR CCS:       ",0
MSG_C16A:   .byte   "CMD16 512:     ",0
MSG_C16B:   .byte   "CMD16 256:     ",0
MSG_PASS:   .byte   "PASS",10,0
MSG_FAIL:   .byte   "FAIL got=",0
MSG_EXP:    .byte   " exp=",0
MSG_DONE:   .byte   "Done P=",0
MSG_F:      .byte   " F=",0

START:
        cld
        sei
        ldx     #$FF
        txs

        lda     #0
        sta     ZP_PASS
        sta     ZP_FAIL

        lda     #SPI_DDRB
        sta     VIA1_DDRB
        lda     #SPI_CS | SPI_MOSI
        sta     VIA1_ORB

        lda     #<MSG_INIT
        sta     ZP_PTR
        lda     #>MSG_INIT
        sta     ZP_PTR+1
        jsr     PRINTS

        jsr     SD_INIT
        lda     ZP_R1
        cmp     #0
        beq     INIT_OK
        lda     ZP_R1
        ldx     #0
        jsr     PRINT_FAIL_GOT_EXP
        jmp     REPORT
INIT_OK:
        jsr     PRINT_PASS_COUNT

        lda     #<MSG_OCR
        sta     ZP_PTR
        lda     #>MSG_OCR
        sta     ZP_PTR+1
        jsr     PRINTS

        ; OCR byte 0 should be $80 for ready SDSC, $C0 for ready SDHC.
        lda     ZP_OCR0
        cmp     #$C0
        beq     OCR_OK
        lda     ZP_OCR0
        ldx     #$C0
        jsr     PRINT_FAIL_GOT_EXP
        jmp     DO_CMD16_512
OCR_OK:
        jsr     PRINT_PASS_COUNT

DO_CMD16_512:
        lda     #<MSG_C16A
        sta     ZP_PTR
        lda     #>MSG_C16A
        sta     ZP_PTR+1
        jsr     PRINTS

        ; CMD16 arg = 512 = $00000200, should be accepted.
        jsr     CS_LOW
        lda     #CMD16
        jsr     SENDB
        lda     #$00
        jsr     SENDB
        lda     #$00
        jsr     SENDB
        lda     #$02
        jsr     SENDB
        lda     #$00
        jsr     SENDB
        lda     #$FF
        jsr     SENDB
        jsr     GET_R1
        sta     ZP_R1
        jsr     CS_HIGH

        lda     ZP_R1
        cmp     #0
        beq     C16A_OK
        lda     ZP_R1
        ldx     #0
        jsr     PRINT_FAIL_GOT_EXP
        jmp     DO_CMD16_256
C16A_OK:
        jsr     PRINT_PASS_COUNT

DO_CMD16_256:
        lda     #<MSG_C16B
        sta     ZP_PTR
        lda     #>MSG_C16B
        sta     ZP_PTR+1
        jsr     PRINTS

        ; CMD16(256) is accepted. SDHC memory transfers remain 512 bytes.
        jsr     CS_LOW
        lda     #CMD16
        jsr     SENDB
        lda     #$00
        jsr     SENDB
        lda     #$00
        jsr     SENDB
        lda     #$01
        jsr     SENDB
        lda     #$00
        jsr     SENDB
        lda     #$FF
        jsr     SENDB
        jsr     GET_R1
        sta     ZP_R1
        jsr     CS_HIGH

        lda     ZP_R1
        cmp     #0
        beq     C16B_OK
        lda     ZP_R1
        ldx     #0
        jsr     PRINT_FAIL_GOT_EXP
        jmp     REPORT
C16B_OK:
        jsr     PRINT_PASS_COUNT

REPORT:
        lda     #<MSG_DONE
        sta     ZP_PTR
        lda     #>MSG_DONE
        sta     ZP_PTR+1
        jsr     PRINTS
        lda     ZP_PASS
        jsr     PRINTHEX
        lda     #<MSG_F
        sta     ZP_PTR
        lda     #>MSG_F
        sta     ZP_PTR+1
        jsr     PRINTS
        lda     ZP_FAIL
        jsr     PRINTHEX
        lda     #$0A
        sta     SIMIO
        .byte   $DB             ; STP

SD_INIT:
        lda     #SPI_CS | SPI_MOSI
        sta     VIA1_ORB
        ldx     #80
PU_CLOCKS:
        lda     #SPI_CS | SPI_MOSI
        sta     VIA1_ORB
        lda     #SPI_CS | SPI_MOSI | SPI_SCK
        sta     VIA1_ORB
        dex
        bne     PU_CLOCKS

        ; CMD0 good CRC.
        jsr     CS_LOW
        lda     #CMD0
        jsr     SENDB
        lda     #0
        jsr     SENDB
        jsr     SENDB
        jsr     SENDB
        jsr     SENDB
        lda     #$95
        jsr     SENDB
        jsr     GET_R1
        sta     ZP_R1
        jsr     CS_HIGH
        lda     ZP_R1
        cmp     #1
        beq     CMD8_TEST
        rts

CMD8_TEST:
        ; CMD8 arg $000001AA, good CRC.
        jsr     CS_LOW
        lda     #CMD8
        jsr     SENDB
        lda     #0
        jsr     SENDB
        lda     #0
        jsr     SENDB
        lda     #1
        jsr     SENDB
        lda     #$AA
        jsr     SENDB
        lda     #$87
        jsr     SENDB
        jsr     GET_R1
        jsr     DUMMY
        jsr     DUMMY
        jsr     DUMMY
        jsr     DUMMY
        jsr     CS_HIGH

        lda     #100
        sta     ZP_RETRIES
ACMD41_LOOP:
        jsr     CS_LOW
        lda     #CMD55
        jsr     SENDB
        lda     #0
        jsr     SENDB
        jsr     SENDB
        jsr     SENDB
        jsr     SENDB
        lda     #$FF
        jsr     SENDB
        jsr     GET_R1
        jsr     CS_HIGH

        jsr     CS_LOW
        lda     #ACMD41
        jsr     SENDB
        lda     #$40
        jsr     SENDB
        lda     #0
        jsr     SENDB
        jsr     SENDB
        jsr     SENDB
        lda     #$FF
        jsr     SENDB
        jsr     GET_R1
        sta     ZP_R1
        jsr     CS_HIGH
        lda     ZP_R1
        beq     CMD58_TEST
        dec     ZP_RETRIES
        bne     ACMD41_LOOP
        rts

CMD58_TEST:
        jsr     CS_LOW
        lda     #CMD58
        jsr     SENDB
        lda     #0
        jsr     SENDB
        jsr     SENDB
        jsr     SENDB
        jsr     SENDB
        lda     #$FF
        jsr     SENDB
        jsr     GET_R1
        sta     ZP_R1
        jsr     DUMMY
        sta     ZP_OCR0
        jsr     DUMMY
        jsr     DUMMY
        jsr     DUMMY
        jsr     CS_HIGH
        rts

SENDB:
        sta     ZP_BYTE
        lda     VIA1_ORB
        and     #SPI_CS
        ora     #SPI_MOSI
        sta     ZP_BASE
        lda     #8
        sta     ZP_BITS
SEND_LOOP:
        asl     ZP_BYTE
        lda     ZP_BASE
        bcc     SEND_ZERO
        ora     #SPI_MOSI
        bne     SEND_OUT
SEND_ZERO:
        and     #~SPI_MOSI & $FF
SEND_OUT:
        sta     VIA1_ORB
        ora     #SPI_SCK
        sta     VIA1_ORB
        and     #~SPI_SCK & $FF
        sta     VIA1_ORB
        dec     ZP_BITS
        bne     SEND_LOOP
        rts

DUMMY:
        lda     VIA1_ORB
        and     #SPI_CS
        ora     #SPI_MOSI
        sta     ZP_BASE
        lda     #0
        sta     ZP_BYTE
        lda     #8
        sta     ZP_BITS
DUMMY_LOOP:
        lda     ZP_BASE
        sta     VIA1_ORB
        ora     #SPI_SCK
        sta     VIA1_ORB
        lda     VIA1_ORB
        and     #SPI_MISO
        cmp     #SPI_MISO
        rol     ZP_BYTE
        lda     ZP_BASE
        sta     VIA1_ORB
        dec     ZP_BITS
        bne     DUMMY_LOOP
        lda     ZP_BYTE
        rts

GET_R1:
        ldx     #8
GET_R1_LOOP:
        jsr     DUMMY
        sta     ZP_TMP
        cmp     #$FF
        bne     GET_R1_DONE
        dex
        bne     GET_R1_LOOP
GET_R1_DONE:
        lda     ZP_TMP
        rts

CS_LOW:
        lda     VIA1_ORB
        and     #~SPI_CS & $FF
        sta     VIA1_ORB
        rts

CS_HIGH:
        lda     VIA1_ORB
        ora     #SPI_CS
        sta     VIA1_ORB
        jsr     DUMMY
        rts

PRINT_PASS_COUNT:
        inc     ZP_PASS
        lda     #<MSG_PASS
        sta     ZP_PTR
        lda     #>MSG_PASS
        sta     ZP_PTR+1
        jsr     PRINTS
        rts

PRINT_FAIL_GOT_EXP:
        inc     ZP_FAIL
        pha
        lda     #<MSG_FAIL
        sta     ZP_PTR
        lda     #>MSG_FAIL
        sta     ZP_PTR+1
        jsr     PRINTS
        pla
        jsr     PRINTHEX
        lda     #<MSG_EXP
        sta     ZP_PTR
        lda     #>MSG_EXP
        sta     ZP_PTR+1
        jsr     PRINTS
        txa
        jsr     PRINTHEX
        lda     #$0A
        sta     SIMIO
        rts

PRINTHEX:
        pha
        lsr
        lsr
        lsr
        lsr
        jsr     HEX_DIGIT
        pla
        and     #$0F
HEX_DIGIT:
        cmp     #$0A
        bcc     HEX_NUM
        adc     #$06
HEX_NUM:
        adc     #'0'
        sta     SIMIO
        rts

PRINTS:
        ldy     #0
PRINT_LOOP:
        lda     (ZP_PTR),y
        beq     PRINT_DONE
        sta     SIMIO
        iny
        bne     PRINT_LOOP
PRINT_DONE:
        rts

NMI:
        rti
