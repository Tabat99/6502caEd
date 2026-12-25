; P07 automatic VIA regression. Assemble & Emulate, then Run.
; Expected terminal: T1 PASS, T2 PASS, SR PASS, ALL PASS.
; No SD card, LCD or manual inputs are required.
;[profile]
;cpu = 65c02
;speed = 2 MHz
;[rom0]
;enabled = 1
;bank = -1
;from = C000
;to = FFFF
;[io]
;via1_enable = 1
;via1_addr = 9000
;via2_enable = 0
;simio_tx_enable = 1
;simio_tx_addr = 9030
;[lcd]
;enabled = 0
;[sd]
;enabled = 0
;[/profile]
.cpu 65c02
ORB = $9000
DDRB = $9002
T1CL = $9004
T1CH = $9005
T2CL = $9008
T2CH = $9009
SR = $900A
ACR = $900B
IFR = $900D
IER = $900E
TX = $9030
RESULT = $0F00
STAGE = $0F01
.org $C000
start:
    sei
    cld
    ldx #$FF
    txs
    stz RESULT
    lda #1
    sta STAGE
    lda #$7F
    sta IER
    sta IFR
    lda #$80
    sta DDRB
    sta ORB
    sta ACR
    lda #$C0
    sta IER
    lda #128
    sta T1CL
    stz T1CH
    lda ORB
    bpl t1_low
    jmp fail
t1_low:
    lda #$40
    jsr wait_flag
    lda IFR
    bmi t1_irq
    jmp fail
t1_irq:
    lda ORB
    bmi t1_high
    jmp fail
t1_high:
    lda T1CL
    tax
    nop
    nop
    cpx T1CL
    bne t1_running
    jmp fail
t1_running:
    lda IFR
    and #$40
    beq t1_ack
    jmp fail
t1_ack:
    lda #$C0
    sta ACR
    lda #128
    sta T1CL
    stz T1CH
    lda #$40
    jsr wait_flag
    lda T1CL
    lda #$40
    jsr wait_flag
    lda T1CL
    stz ACR
    lda ORB
    bmi t1_ok
    jmp fail
t1_ok:
    ldx #0
msg1:
    lda t1_msg,x
    beq test2
    sta TX
    inx
    bra msg1
test2:
    lda #2
    sta STAGE
    lda #$7F
    sta IFR
    sta IER
    lda #$A0
    sta IER
    lda #128
    sta T2CL
    stz T2CH
    lda #$20
    jsr wait_flag
    lda T2CL
    tax
    nop
    nop
    cpx T2CL
    bne t2_running
    jmp fail
t2_running:
    lda IFR
    and #$20
    beq t2_ack
    jmp fail
t2_ack:
    lda #$40
    sta DDRB
    sta ORB
    lda #$20
    sta ACR
    lda #3
    sta T2CL
    stz T2CH
    ; The logical model counts actual PB6 transitions even when driven
    ; by ORB, making this a fully automatic digital loopback test.
    stz ORB
    lda #$40
    sta ORB
    stz ORB
    lda IFR
    and #$20
    beq t2_notyet
    jmp fail
t2_notyet:
    lda #$40
    sta ORB
    stz ORB
    lda IFR
    and #$20
    bne t2_pulses
    jmp fail
t2_pulses:
    lda T2CL
    beq t2_ok
    jmp fail
t2_ok:
    stz ACR
    ldx #0
msg2:
    lda t2_msg,x
    beq test3
    sta TX
    inx
    bra msg2
test3:
    lda #3
    sta STAGE
    lda #$7F
    sta IFR
    sta IER
    lda #$A6
    sta SR
    ldx #64
sr_wait_disabled:
    dex
    bne sr_wait_disabled
    lda IFR
    and #4
    beq sr_mode6
    jmp fail
sr_mode6:
    lda #$18
    sta ACR
    lda #$A6
    sta SR
    lda #4
    jsr wait_flag
    lda SR
    cmp #$A6
    beq sr_mode5
    jmp fail
sr_mode5:
    lda #$14
    sta ACR
    lda #8
    sta T2CL
    lda #$5A
    sta SR
    lda #4
    jsr wait_flag
    lda SR
    cmp #$5A
    beq sr_ok
    jmp fail
sr_ok:
    stz ACR
    ldx #0
msg3:
    lda sr_msg,x
    beq success
    sta TX
    inx
    bra msg3
success:
    ldx #0
msg_all:
    lda all_msg,x
    beq done
    sta TX
    inx
    bra msg_all
done:
    lda #1
    sta RESULT
    stp
fail:
    lda #$FF
    sta RESULT
    ldx #0
msg_fail:
    lda fail_msg,x
    beq failed
    sta TX
    inx
    bra msg_fail
failed:
    lda STAGE
    ora #$30
    sta TX
    lda #10
    sta TX
    stp
; Finite timeout in case a timer/shift flag never materialises.
wait_flag:
    sta $00
    ldx #$FF
wait_outer:
    ldy #$FF
wait_inner:
    lda IFR
    and $00
    bne ready
    dey
    bne wait_inner
    dex
    bne wait_outer
    jmp fail
ready:
    rts
t1_msg: EQUS "T1 PASS"
    EQUB 10,0
t2_msg: EQUS "T2 PASS"
    EQUB 10,0
sr_msg: EQUS "SR PASS"
    EQUB 10,0
all_msg: EQUS "ALL PASS"
    EQUB 10,0
fail_msg: EQUS "FAIL STAGE "
    EQUB 0
.org $FFFA
EQUW start,start,start
