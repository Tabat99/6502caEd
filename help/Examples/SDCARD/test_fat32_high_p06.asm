; P06 FAT32 high-cluster addressing test. Use a 128 MiB 1-sector/cluster image. Use a fresh, writable FAT32 image (128 MiB recommended).
;[profile]
;cpu = 6502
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
;sck = 1B0
;mosi = 1B1
;miso = 1B2
;cs = 1B3
;[/profile]
.cpu 6502
.def P06_HIGH_CLUSTER 1
.include "../../Libraries/SDCARD/fat32/config.inc"
.include "fat_p06_test_body.inc"
.include "../../Libraries/SDCARD/fat32/library.inc"
.org $FFFC
.word start,start
