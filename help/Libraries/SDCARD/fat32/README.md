# Native 6502 FAT32 library (P06)

This is an NMOS 6502 assembly library, not host filesystem code. It uses the
existing FAT16 library's CRC-enabled raw SPI driver. Include it instead of
FAT16 (not both) in your program:

```asm
.cpu 6502
.include "fat32/config.inc"
.org $C000
jmp start
.include "fat32/library.inc"
start:
    cld
    jsr fat_mount
    ; Carry set means error; A is the error code.
```

## Supported

- FAT32 superfloppies or the first primary MBR FAT32 partition (0B/0C).
- 512-byte sectors, 1–128 sectors per cluster, one or two mirrored FATs.
- Full 28-bit FAT32 cluster addressing and 32-bit sector numbers, including
  fragmented file chains, FAT sectors above 65535 and root clusters above 65535.
- Root directory enumeration, creation, sequential byte/buffer I/O, append,
  absolute read seek, deletion, and automatic root directory growth.
- Existing FAT16 public symbols, parameters, error codes and calling conventions.
  See [FAT16 API](../fat16/README.md), including the P06 additions.
- FAT entry reserved high bits preserved, FAT copies updated, valid primary
  and backup FSInfo free-count and allocation hints invalidated on first FAT
  mutation (unknown is permitted; future filesystem software can recalculate).

## Configuration and limitations

Use `config.inc` as a template. The default VIA/SPI pin mapping is unchanged.
The FAT32 state block occupies **214 bytes** at LIB_WORK, plus 16 zero-page bytes,
two 512-byte buffers and the hardware stack. Public symbols should be used
rather than hardcoded offsets. Existing FAT16 state remains 170 bytes.
Allow at least 64 free stack bytes. Code and data must fit in real RAM/ROM.
The library supports one open file and is not reentrant; keep decimal mode clear.

8.3 uppercase names and the root directory only. No subdirectory traversal,
mkdir, long filename creation, truncate, writing at arbitrary offsets, native
exFAT/FAT12, GPT, extended partitions, or single-active nonmirrored FAT32.
Deletion refuses read-only files and LFN-associated short aliases. A FAT32
cluster count of at least 65,525 is required; reserved cluster IDs are excluded.
A card with exactly 2^32 sectors cannot be addressed by the raw SPI capacity
API. This is not a filesystem checker or a crash-safe transactional filesystem.
After write/close failure stop transfers; use disposable cards and unmount before
removing the card. Physical board performance has not been tested.

## Tests

With the archived regression tests restored, from the inner source directory (containing core, sim, cli):

```sh
bash tests/run_p06_fat_tests.sh
```

For a manual test, open `tests/asm/test_fat32_p06.asm`, assemble, create a fresh
128 MiB FAT32 image in the simulator and attach it writable. Match the embedded
profile (VIA1 $9000, console TX $9030, SPI port B bits 0–3), reset and run at 2 MHz
or faster. After ALL PASS, use F6 to stop the intentional NMOS halt loop.
The test writes to the image; use a fresh disposable image each run.
`test_fat32_high_p06.asm` additionally forces the allocation hint to cluster
65,536; run that on a fresh 128 MiB image made by 6502caEd (one sector per cluster).

The automated test executes the 6502 instructions on the B2 emulator, ticking
VIA and SD at the reported instruction cycle counts. It runs FAT16 and FAT32
simulator-formatted images and independently constructed MBR-partitioned images.
High-numbered FAT32 data and root clusters, reserved bits, FAT mirrors, FSInfo,
directory growth, byte contents and released space are independently verified
by Python. The expected result is P06 ALL FIVE CASES PASS.
