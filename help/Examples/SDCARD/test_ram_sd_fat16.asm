; RAM SD test: creates a fresh volatile writable FAT16 card on launch.
;[profile]
;cpu = 6502
;speed = 2 MHz
;[rom0]
;enabled = 1
;bank = -1
;from = C000
;to = FFFF
;[io]
;via1_enable = 1
;via1_addr = 9000
;simio_tx_enable = 1
;simio_tx_addr = 9030
;[sd]
;enabled = 1
;read_only = 0
;strict = 1
;card_type = auto
;ram = 32 MiB FAT16
;sck = 1B0
;mosi = 1B1
;miso = 1B2
;cs = 1B3
;[/profile]
.cpu 6502
.def P06_HIGH_CLUSTER 0
.include "../../Libraries/SDCARD/fat16/config.inc"
.include "fat_p06_test_body.inc"
.include "../../Libraries/SDCARD/fat16/library.inc"
.org $FFFC
.word start,start
