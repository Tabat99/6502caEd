; test_sd_crc16.asm — SDHC read/write diagnostic with CRC16-CCITT
;
; Expected if good:
;   SD Init:     PASS
;   Block read:  PASS
;   Write+verify:PASS
;   Done P=03 F=00
;
; If write data response fails:
;   Write+verify:FAIL E02 R=xx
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
CMD17       = $51
CMD24       = $58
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
ZP_BLK      = $07
ZP_ERR      = $0A
ZP_PTR      = $0B
ZP_RESP     = $0D
ZP_CRC_LO   = $0E
ZP_CRC_HI   = $0F
ZP_RETRIES  = $10

WBUF        = $0200
RBUF        = $0400

        .org    $FFFA
        .word   NMI
        .word   START
        .word   NMI

        .org    $C000

MSG_INIT:   .byte   "SD Init:     ",0
MSG_READ:   .byte   "Block read:  ",0
MSG_WRITE:  .byte   "Write+verify:",0
MSG_PASS:   .byte   "PASS",10,0
MSG_FAIL:   .byte   "FAIL E",0
MSG_R:      .byte   " R=",0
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
        sta     ZP_ERR
        sta     ZP_RESP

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
        bne     INIT_FAIL

        inc     ZP_PASS
        jsr     PRINT_PASS
        jmp     TEST_READ

INIT_FAIL:
        inc     ZP_FAIL
        lda     #1
        sta     ZP_ERR
        jsr     PRINT_FAIL
        jmp     REPORT

TEST_READ:
        lda     #<MSG_READ
        sta     ZP_PTR
        lda     #>MSG_READ
        sta     ZP_PTR+1
        jsr     PRINTS

        lda     #0
        sta     ZP_BLK
        sta     ZP_BLK+1
        sta     ZP_BLK+2
        sta     ZP_BLK+3

        lda     #<RBUF
        sta     ZP_PTR
        lda     #>RBUF
        sta     ZP_PTR+1

        jsr     SD_READ_BLOCK
        bne     READ_FAIL

        inc     ZP_PASS
        jsr     PRINT_PASS
        jmp     TEST_WRITE

READ_FAIL:
        inc     ZP_FAIL
        lda     #2
        sta     ZP_ERR
        jsr     PRINT_FAIL

TEST_WRITE:
        lda     #<MSG_WRITE
        sta     ZP_PTR
        lda     #>MSG_WRITE
        sta     ZP_PTR+1
        jsr     PRINTS

        ldx     #0
FILL1:
        txa
        sta     WBUF,x
        inx
        bne     FILL1

        ldx     #0
FILL2:
        txa
        eor     #$FF
        sta     WBUF+$100,x
        inx
        bne     FILL2

        ; SDHC uses block addressing: argument 1 selects the second sector.
        lda     #0
        sta     ZP_BLK
        sta     ZP_BLK+1
        sta     ZP_BLK+2
        lda     #1
        sta     ZP_BLK+3

        lda     #<WBUF
        sta     ZP_PTR
        lda     #>WBUF
        sta     ZP_PTR+1

        jsr     SD_WRITE_BLOCK
        bne     WRITE_FAIL

        lda     #<RBUF
        sta     ZP_PTR
        lda     #>RBUF
        sta     ZP_PTR+1

        jsr     SD_READ_BLOCK
        bne     WRITE_FAIL_READBACK

        ldx     #0
VERIFY1:
        lda     RBUF,x
        cmp     WBUF,x
        bne     WRITE_FAIL_VERIFY1
        inx
        bne     VERIFY1

        ldx     #0
VERIFY2:
        lda     RBUF+$100,x
        cmp     WBUF+$100,x
        bne     WRITE_FAIL_VERIFY2
        inx
        bne     VERIFY2

        inc     ZP_PASS
        jsr     PRINT_PASS
        jmp     REPORT

WRITE_FAIL_READBACK:
        lda     #4
        sta     ZP_ERR
        jmp     WRITE_FAIL_COMMON

WRITE_FAIL_VERIFY1:
        lda     #5
        sta     ZP_ERR
        jmp     WRITE_FAIL_COMMON

WRITE_FAIL_VERIFY2:
        lda     #6
        sta     ZP_ERR
        jmp     WRITE_FAIL_COMMON

WRITE_FAIL:
        lda     ZP_ERR
        bne     WRITE_FAIL_COMMON
        lda     #9
        sta     ZP_ERR

WRITE_FAIL_COMMON:
        inc     ZP_FAIL
        jsr     PRINT_FAIL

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
        cmp     #$01
        beq     CMD8_TEST
        rts

CMD8_TEST:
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
        jsr     DUMMY
        jsr     DUMMY
        jsr     DUMMY
        jsr     CS_HIGH
        rts

SD_READ_BLOCK:
        jsr     CS_LOW
        lda     #CMD17
        jsr     SENDB
        lda     ZP_BLK
        jsr     SENDB
        lda     ZP_BLK+1
        jsr     SENDB
        lda     ZP_BLK+2
        jsr     SENDB
        lda     ZP_BLK+3
        jsr     SENDB
        lda     #$FF
        jsr     SENDB

        jsr     GET_R1
        sta     ZP_R1
        lda     ZP_R1
        bne     READ_ERR

        ldx     #0
WAIT_TOKEN:
        jsr     DUMMY
        cmp     #$FE
        beq     TOKEN_OK
        dex
        bne     WAIT_TOKEN
        jmp     READ_ERR

TOKEN_OK:
        ldy     #0
READ_LO:
        jsr     DUMMY
        sta     (ZP_PTR),y
        iny
        bne     READ_LO

        inc     ZP_PTR+1
        ldy     #0
READ_HI:
        jsr     DUMMY
        sta     (ZP_PTR),y
        iny
        bne     READ_HI

        dec     ZP_PTR+1
        jsr     DUMMY
        jsr     DUMMY
        jsr     CS_HIGH
        lda     #0
        rts

READ_ERR:
        jsr     CS_HIGH
        lda     #$FF
        rts

SD_WRITE_BLOCK:
        jsr     CALC_WRITE_CRC
        lda     #0
        sta     ZP_ERR
        sta     ZP_RESP

        jsr     CS_LOW
        lda     #CMD24
        jsr     SENDB
        lda     ZP_BLK
        jsr     SENDB
        lda     ZP_BLK+1
        jsr     SENDB
        lda     ZP_BLK+2
        jsr     SENDB
        lda     ZP_BLK+3
        jsr     SENDB
        lda     #$FF
        jsr     SENDB

        jsr     GET_R1
        sta     ZP_R1
        lda     ZP_R1
        beq     WRITE_GO

        lda     #1
        sta     ZP_ERR
        jmp     WRITE_ERR

WRITE_GO:
        lda     #$FE
        jsr     SENDB

        ldy     #0
WRITE_LO:
        lda     (ZP_PTR),y
        jsr     SENDB
        iny
        bne     WRITE_LO

        inc     ZP_PTR+1
        ldy     #0
WRITE_HI:
        lda     (ZP_PTR),y
        jsr     SENDB
        iny
        bne     WRITE_HI

        dec     ZP_PTR+1

        ; Send CRC16-CCITT over the 512 data bytes (also valid with CMD59 enabled).
        ; The initial value is zero; transmit the high byte first.
        lda     ZP_CRC_HI
        jsr     SENDB
        lda     ZP_CRC_LO
        jsr     SENDB

        jsr     GET_DATA_RESPONSE
        bne     WRITE_ERR

        ldx     #$FF
WAIT_BUSY:
        jsr     DUMMY
        cmp     #$FF
        beq     WRITE_DONE
        dex
        bne     WAIT_BUSY

        lda     #3
        sta     ZP_ERR

WRITE_ERR:
        jsr     CS_HIGH
        lda     #$FF
        rts

WRITE_DONE:
        jsr     CS_HIGH
        lda     #0
        rts

; CRC16-CCITT, polynomial $1021, initial value $0000.
; Calculate over the same 512 bytes sent from ZP_PTR. Y is preserved by
; CRC16_BYTE; X and A are scratch. Restore ZP_PTR before returning.
CALC_WRITE_CRC:
        lda     #0
        sta     ZP_CRC_LO
        sta     ZP_CRC_HI
        ldy     #0
CRC_FIRST_PAGE:
        lda     (ZP_PTR),y
        jsr     CRC16_BYTE
        iny
        bne     CRC_FIRST_PAGE
        inc     ZP_PTR+1
        ldy     #0
CRC_SECOND_PAGE:
        lda     (ZP_PTR),y
        jsr     CRC16_BYTE
        iny
        bne     CRC_SECOND_PAGE
        dec     ZP_PTR+1
        rts

CRC16_BYTE:
        eor     ZP_CRC_HI
        sta     ZP_CRC_HI
        ldx     #8
CRC16_BIT:
        asl     ZP_CRC_LO
        rol     ZP_CRC_HI
        bcc     CRC16_NEXT
        lda     ZP_CRC_LO
        eor     #$21
        sta     ZP_CRC_LO
        lda     ZP_CRC_HI
        eor     #$10
        sta     ZP_CRC_HI
CRC16_NEXT:
        dex
        bne     CRC16_BIT
        rts

GET_DATA_RESPONSE:
        ldx     #16
GDR_LOOP:
        jsr     DUMMY
        sta     ZP_RESP
        cmp     #$FF
        bne     GDR_GOT
        dex
        bne     GDR_LOOP

        lda     #2
        sta     ZP_ERR
        lda     #$FF
        rts

GDR_GOT:
        lda     ZP_RESP
        and     #$1F
        cmp     #$05
        beq     GDR_OK

        lda     #2
        sta     ZP_ERR
        lda     #$FF
        rts

GDR_OK:
        lda     #0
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

PRINT_PASS:
        lda     #<MSG_PASS
        sta     ZP_PTR
        lda     #>MSG_PASS
        sta     ZP_PTR+1
        jsr     PRINTS
        rts

PRINT_FAIL:
        lda     #<MSG_FAIL
        sta     ZP_PTR
        lda     #>MSG_FAIL
        sta     ZP_PTR+1
        jsr     PRINTS
        lda     ZP_ERR
        jsr     PRINTHEX

        lda     #<MSG_R
        sta     ZP_PTR
        lda     #>MSG_R
        sta     ZP_PTR+1
        jsr     PRINTS

        lda     ZP_RESP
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