; MIT License; Copyright (c) 2026 MJD
; Edit this file, or supply the same constants in your own config include.
VIA_BASE       = $9000
; Port B: DATA=base+0, DDR=base+2. Port A: DATA=base+1, DDR=base+3.
VIA_DATA       = VIA_BASE + 0
VIA_DDR        = VIA_BASE + 2
SPI_SCK        = $01
SPI_MOSI       = $02
SPI_MISO       = $04
SPI_CS         = $08
LIB_ZP         = $20       ; 16 bytes, $20..$2F
LIB_WORK       = $0200     ; 170 bytes (see workspace.inc)
FAT_META_BUFFER= $0400     ; 512 bytes
FAT_FILE_BUFFER= $0600     ; 512 bytes
SD_TIMEOUT_BYTES = $4000   ; bounded clock polling
FAT_DATE       = $5C21     ; 2026-01-01, DOS date; replace as appropriate
FAT_TIME       = $0000     ; 00:00:00
