# 6502caEd manual examples

These are selected assembly-language examples from the development regression
suite, arranged by topic. They complement the manual and are not reusable
libraries. The full automated regression suite is separate; this collection
does not replace it.

Open a program in GTK, read its opening comments, and use Assemble & Emulate
unless the program specifically says to assemble only or single-step. Embedded
comment-profiles configure the required hardware. For tests ending in a deliberate
NMOS loop, stop with F6 after reading the result.

## LCD
- `LCD/test_lcd_5x10.asm`: visual 16×1 LCD test, 5×10 custom glyphs and aliases.
  See the [LCD/VIA guide](../44780-lcd-via-guide/guide/44780_lcd_via.html) for
  wiring, commands and example drivers. This is not a standalone LCD library.
- [Seven reusable-library examples](LCD/README.md) demonstrate both bus widths,
  VIA2 shared-port wiring, font switching, scrolling, busy polling, dedicated
  write-only timing and error checks using
  the [HD44780 library](../Libraries/LCD/HD44780/README.md).


## VIA
- `VIA/test_via_p07.asm`: timers and shift register; expect T1, T2, SR and ALL PASS.
- `VIA/test_via_p07_pins.asm`: interactive pin/latch/handshake/pulse/shift-register test. Follow console instructions.

## ACIA and console
- `ACIA/test_acia_p08.asm`: interrupt, transmit buffer and programmed reset, no serial peer.
- `ACIA/test_acia_p08_n.asm`: optional W65C51N transmit fault, no serial peer.
- `ACIA/test_acia_p08_rx.asm`: receive overrun; approve the local TCP listener
  and send AB to 127.0.0.1:6551.
- `Console/test_console_cursor_p09.asm`: blocking input and cursor control.
- The existing [full-duplex ACIA terminal](../acia_terminal.asm) remains at the root
  of the help directory and is not duplicated here.

## SD card and filesystems

**Use fresh, disposable images.** FAT tests create, write, append and delete files.
Do not attach an image containing important data for these examples. The
comment-profiles do not name any host disk image.

- `SDCARD/test_fat16_p06.asm`: attach a fresh writable 32 MiB FAT16 image.
- `SDCARD/test_fat32_p06.asm`: attach a fresh writable 128 MiB FAT32 image.
- `SDCARD/test_fat32_high_p06.asm`: use a fresh writable 128 MiB FAT32 image
  with one sector per cluster.
- `SDCARD/test_ram_sd_fat16.asm`: creates a fresh volatile 32 MiB FAT16 RAM card.
- `SDCARD/test_sd_exfat_boot.asm`: attach a fresh partitioned 64 GiB exFAT image
  (read-only is sufficient). Checks boot sectors, not exFAT file operations.
- `SDCARD/fat_p06_test_body.inc`: shared implementation required by the FAT and
  RAM-card examples; not a standalone program.

The relative include paths resolve to the installed-in-source-tree
[FAT16](../Libraries/SDCARD/fat16/README.md) and
[FAT32](../Libraries/SDCARD/fat32/README.md) libraries. Keep the directory
layout intact. For disk-image examples, attach the indicated card and reset
before running. FAT tests expect ALL PASS; the temporary image must be fresh
for each run.

## CPU and banked assembly
- `CPU/test_p10_6502u.asm`: NMOS undocumented instructions.
- `CPU/test_p10_65c02.asm`: CMOS instructions.
- `CPU/test_p10_65816.asm`: 65816 instruction and width handling.
- `Banked/test_p10h2_banked.asm`: 24-bit assembly and CLI binary export.
- `Banked/test_p10h4_memmap.asm`: assemble-only sparse memory-map example.
- `Banked/test_p10h5_banked.asm`: cross-bank execution; expect PASS.

## Timing and debugger
- `Timing/test_p11_6502u.asm`, `test_p11_65c02.asm`, `test_p11_65816.asm`:
  single-step using F7 and compare the cumulative cycle counts with the comments.
  Do not Run the intentional final loop.
- `Debugger/test_p12_6502.asm`, `test_p12_65816.asm`: follow the detailed
  breakpoint, step, reset, disassembly and memory-edit instructions in each
  file's header.

The five older raw SD diagnostic programs containing a machine-specific image
path, the C/Python regression runners, external reference corpora, logs and
third-party test dependencies remain in the archived development tests.
