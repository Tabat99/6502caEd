; P07 interactive VIA control pin test. Use a new emulator session.
; Follow the terminal instructions and toggle the indicated VIA1 inputs.
; The final SR test requires 8 complete cycles of CB1: low then high.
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
ORA = $9001
DDRB = $9002
DDRA = $9003
T2CL = $9008
T2CH = $9009
SR = $900A
ACR = $900B
PCR = $900C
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
    stz STAGE
    stz DDRA
    stz DDRB
    lda #$7F
    sta IER
    sta IFR
    lda #1
    sta ACR
    lda #7
    sta PCR
    ldx #0
prompt1:
    lda message1,x
    beq wait1
    sta TX
    inx
    bra prompt1
wait1:
    lda #1
    sta STAGE
wait_ca2:
    lda IFR
    and #1
    beq wait_ca2
    lda IFR
    and #2
    bne check_latch
    jmp fail
check_latch:
    lda ORA
    and #1
    bne check_live
    jmp fail
check_live:
    lda ORA
    and #1
    beq check_independent
    jmp fail
check_independent:
    lda IFR
    and #1
    bne stage2
    jmp fail
stage2:
    lda #$7F
    sta IFR
    lda #$20
    sta ACR
    lda #3
    sta T2CL
    stz T2CH
    ldx #0
prompt2:
    lda message2,x
    beq wait2
    sta TX
    inx
    bra prompt2
wait2:
    lda #2
    sta STAGE
wait_pulses:
    lda IFR
    and #$20
    beq wait_pulses
    lda T2CL
    beq stage3
    jmp fail
stage3:
    stz ACR
    lda #$7F
    sta IFR
    lda #$99
    sta PCR
    stz ORA
    stz ORB
    ldx #0
prompt3:
    lda message3,x
    beq wait3
    sta TX
    inx
    bra prompt3
wait3:
    lda #3
    sta STAGE
wait_handshake:
    lda IFR
    and #$12
    cmp #$12
    bne wait_handshake
    lda #$7F
    sta IFR
    stz PCR
    lda #$0C
    sta ACR
    stz SR
    ldx #0
prompt4:
    lda message4,x
    beq wait4
    sta TX
    inx
    bra prompt4
wait4:
    lda #4
    sta STAGE
wait_serial:
    lda IFR
    and #4
    beq wait_serial
    lda SR
    cmp #$FF
    beq success
    jmp fail
success:
    stz ACR
    ldx #0
print_ok:
    lda ok_msg,x
    beq done
    sta TX
    inx
    bra print_ok
done:
    lda #1
    sta RESULT
    stp
fail:
    ldx #0
print_fail:
    lda bad_msg,x
    beq show_stage
    sta TX
    inx
    bra print_fail
show_stage:
    lda STAGE
    ora #$30
    sta TX
    lda #10
    sta TX
    lda #$FF
    sta RESULT
    stp
message1:
    EQUS "1: PA0 to 1, CA1 to 1, PA0 to 0, CA2 to 1."
    EQUB 10,0
message2:
    EQUS "LATCH PASS. 2: click PB6 six times (0-1-0 x3)."
    EQUB 10,0
message3:
    EQUS "PULSE PASS. 3: CA2/CB2 out low. CA1 low-high, CB1 high."
    EQUB 10
    EQUS "Check CA2 and CB2 return high."
    EQUB 10,0
message4:
    EQUS "HANDSHAKE PASS. 4: CB2 to 1, CB1 low-high eight times."
    EQUB 10,0
ok_msg:
    EQUS "EXTERNAL SR PASS"
    EQUB 10
    EQUS "ALL PASS"
    EQUB 10,0
bad_msg:
    EQUS "FAIL STAGE "
    EQUB 0
.org $FFFA
EQUW start,start,start
