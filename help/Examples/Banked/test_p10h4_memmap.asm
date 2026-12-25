; P10h.4 Memory Map demonstration (assemble only).
.cpu 65816
.org $00FFFE
EQUB $00,$A5
.org $010000
EQUB $42
.res 3,$7E
.org $010010
EQUB $00,$FF
.org $020100
.res 16
.org $FFFFFF
EQUB $EA
