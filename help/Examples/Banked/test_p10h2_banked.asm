; P10h.2 command-line binary export demonstration.
; GTK assembly/viewer/export and emulation support this image.
.cpu 65816
.org $00C000
entry:
    JSL routine
    LDA table
    LDA table,X
    STP

.org $00FFFC
    EQUW $C000

.org $018000
routine:
    RTL

.org $020010
table:
    EQUB $12,$34,$56
