# 6502 SD SPI and FAT16 library

A source library for the 6502caEd assembler. The library itself uses NMOS 6502
instructions and runs on the 6502; it does not call host filesystem services.
The simulator's SD device, or an actual SPI-connected SD card, supplies sectors.

The layers are separate: `sd_spi.asm` provides raw 512-byte sector I/O for SDSC
and SDHC, while `fat16.asm` implements file operations on top of it. The raw API
uses little-endian sector numbers for either card type; byte-address conversion
for SDSC is internal. Initialization explicitly enables CRC using CMD59, sends
valid command CRC7 and write CRC16, and checks read CRC16.

## Scope

This library supports FAT16, 512-byte sectors, a volume directly on the
image or the first FAT16 primary MBR partition (types 04/06/0E), and one open
sequential file at a time. Supported file operations are root listing, create
new, open for reading, sequential byte/buffer reads and writes, read seek, append, deletion and close.
Multiple writes before close extend the new file and allocate clusters as
needed. All FAT copies (one or two) are updated. Files may be fragmented.

It intentionally refuses to overwrite an existing filename. P06 adds opening an
existing writable file for append, seeks in read mode, and short-name deletion.
It does not provide truncation, write seek, subdirectory traversal, long-name
creation, FAT12, exFAT, extended partitions or GPT. For FAT32 use the separate
[fat32 library](../fat32/README.md) with the same public API. FAT16 volumes
using the top reserved cluster IDs are rejected; the accepted data-cluster
count is 4,085–65,518. Invalid cluster references and premature end-of-chain return errors; traversal
is bounded, but this is not a full filesystem repair/check utility.

There is no journal or power-fail transaction guarantee. Always check Carry,
and close successfully before removing an image/card. After an I/O error, stop
transferring; a retry of `fat_close` can flush queued data, but media errors may
require remounting or filesystem repair. Do not remount while a file is open.
Use a disposable image for development.

## Configuration and memory

Edit `config.inc`, or define the same symbols in your own configuration.

| Constant | Default | Meaning |
| --- | --- | --- |
| `VIA_BASE` | `$9000` | VIA base, used to define the registers below |
| `VIA_DATA` | `VIA_BASE+0` | Port data register (port B by default) |
| `VIA_DDR` | `VIA_BASE+2` | Direction register (port B by default) |
| `SPI_SCK` | `$01` | SCK mask |
| `SPI_MOSI` | `$02` | MOSI mask |
| `SPI_MISO` | `$04` | MISO mask, configured as input |
| `SPI_CS` | `$08` | Active-low chip-select mask |
| `LIB_ZP` | `$20` | 16-byte zero-page workspace |
| `LIB_WORK` | `$0200` | 170-byte state block |
| `FAT_META_BUFFER` | `$0400` | 512-byte metadata/raw sector buffer |
| `FAT_FILE_BUFFER` | `$0600` | 512-byte file-data buffer |
| `SD_TIMEOUT_BYTES` | `$4000` | Maximum receive-byte polling iterations |
| `FAT_DATE`, `FAT_TIME` | 2026-01-01, 00:00 | DOS timestamps for new/closed files |

Port A normally uses `VIA_DATA=VIA_BASE+1` and `VIA_DDR=VIA_BASE+3`.
`VIA_BASE+15` is the port-A data register without handshake side effects and is
also supported. Any memory-mapped VIA, including VIA2, can be selected. All four
SPI signals must be on the chosen single port; arbitrary separate ports for
individual SPI pins are not supported by this driver.

Masks may be any four distinct individual bits. Unused output values and DDR
bits are preserved. Ordinary port-A reads may acknowledge VIA interrupt flags;
choose its no-handshake register if appropriate. The caller must prevent other
code/interrupt handlers from changing these pins during a call. Match the
simulator profile's VIA address and pin wiring to this configuration.

Buffers do not need page alignment. Compile-time checks reject overlapping
work/buffer ranges, wrapped buffers, zero-page overflow and overlapping pin
masks. The caller must place them in actual writable RAM, outside code, I/O and
other application allocations. General RAM use is 170 + 1,024 = 1,194 bytes,
plus 16 bytes of zero page and the hardware stack. Allow at least 64 free stack
bytes, plus your application's and interrupt handlers' requirements.

Code has no fixed `.org`; place it in your application's ROM/code range. The
complete demo occupies about 6.5 KiB at `$C000`, including its test and strings.
The code can be relocated independently of all RAM addresses. On real hardware,
ensure the CPU/VIA timing keeps SPI within the card's clock limits, especially
during initialization. GPIO timing was tested in simulation, not on a physical
board.

## Including the library

```asm
    .cpu 6502
    .include "lib/fat16/config.inc"
    .org $C000
    jmp start
    .include "lib/fat16/library.inc"

start:
    cld
    ; Set up your stack and application here.
    jsr fat_mount
    bcs storage_error
```

Alternatively include `workspace.inc`, `checks.inc`, `errors.inc`,
`sd_spi.asm` and `fat16.asm` individually, as the demo does. Include the code
once. No heap, OS or C runtime is required. All public calls may clobber A, X,
Y and flags. Decimal mode must be clear. The library is not reentrant.

## Return conventions

Ordinary calls return **Carry clear, A=0** on success; **Carry set, A=error** on
failure. `LIB_ERROR` records the status. `fat_getc` returns the data byte in A
with Carry clear, or `ERR_EOF` with Carry set at end of file. Root enumeration
uses the same EOF convention.

`fat_read` returns success for a short read at EOF; inspect `FAT_TRANSFERRED`.
All 16-/32-bit RAM fields are little-endian. Buffer counts are 16-bit; file
positions/sizes and raw sector numbers are 32-bit. The driver cannot represent
a sector *count* of exactly 2^32, so rejects that capacity instead of wrapping.

## Raw API

| Routine | Parameters and result |
| --- | --- |
| `sd_init` | Initializes VIA/SPI and card, enables CRC; fills `SD_SECTOR_COUNT[4]` |
| `sd_get_capacity` | Refreshes the number of 512-byte sectors in `SD_SECTOR_COUNT[4]` |
| `sd_read_sector` | Read `SD_LBA[4]` into the 512 bytes at `SD_BUFFER[2]` |
| `sd_write_sector` | Write 512 bytes from `SD_BUFFER[2]` to `SD_LBA[4]` |

Calls preserve the parameter fields `SD_LBA` and `SD_BUFFER`, but clobber
internal scratch state. Caller-supplied buffers must not overlap the library's
workspace; raw transfers that would wrap through `$FFFF` are rejected. Call
`fat_close` then `fat_unmount` before performing raw writes to the same medium.
The FAT implementation uses the raw routines internally, so raw and file-level
code share this one device and state block.

## FAT16 API

`fat_mount` initializes the raw device and mounts the volume. It initializes
library state; do not call it to discard an open file.

Set `FAT_NAME[11]` to an uppercase, space-padded 8.3 name without a dot:

```asm
name: .byte "ROUNDTRPTXT"  ; ROUNDTRP.TXT: 8 name bytes + 3 extension bytes
```

For a shorter name use padding, e.g. `"TEST    TXT"`. Supported characters are
A–Z, 0–9, `_`, `-`, `~`, with trailing spaces within each component. The caller
performs any case conversion.

| Routine | Operation |
| --- | --- |
| `fat_create` | Create a new empty root file named by `FAT_NAME`; open for writing |
| `fat_open_read` | Open existing root file named by `FAT_NAME` for reading |
| `fat_putc` | Write the byte supplied in A to the current new file |
| `fat_getc` | Read the next byte into A; Carry set + A=1 means EOF |
| `fat_write` | Write `FAT_COUNT[2]` bytes from `FAT_DATA_PTR[2]` |
| `fat_read` | Read up to `FAT_COUNT[2]` bytes into `FAT_DATA_PTR[2]` |
| `fat_close` | Flush data and update first cluster/file size, then close |
| `fat_open_append` | Open existing writable file at EOF; use fat_putc/fat_write then fat_close |
| `fat_seek` | In read mode, seek to absolute byte offset in FAT_SEEK_OFFSET[4], including EOF |
| `fat_delete` | Delete a closed writable root file selected by FAT_NAME; release its cluster chain |
| `fat_dir_first` | Return first root entry, or EOF |
| `fat_dir_next` | Return next root entry, or EOF |
| `fat_unmount` | Require no file open, invalidate filesystem state; raw API remains ready |

Bulk calls return the byte count in `FAT_TRANSFERRED[2]`. The caller's buffer
and count parameters remain unchanged. A read does not add a string terminator;
use the transferred count. Zero-length files and zero-byte transfers work.
Application buffers must be valid, must not wrap memory and must not overlap
library state or either internal sector buffer. Do not modify internal buffers
while a file is open.

P06 keeps the existing 170-byte FAT16 workspace. `FAT_SEEK_OFFSET` aliases
`FAT_DIR_SIZE` (directory enumeration cannot be interleaved with an open file).
Offsets beyond EOF return ERR_MODE without moving the cursor. I/O/chain errors
during a seek close the read handle; reopen before retrying. Append preserves
the last partial sector and creation timestamp; it requires an existing name.
Deletion refuses read-only files, directories and short aliases preceded by
long-name records. It validates the cluster chain before freeing it and removes
the directory entry before releasing clusters. An interrupted deletion can leak
clusters; this is not a journalled filesystem. Do not use valuable images for tests.

Enumeration requires no open file and outputs `FAT_NAME[11]`,
`FAT_DIR_ATTR[1]` and `FAT_DIR_SIZE[4]`. It skips deleted, volume-label and long
name records; directory attributes may be returned, but opening a directory as
a file is refused. Starting a file operation invalidates the enumeration's
practical use; restart with `fat_dir_first` rather than interleaving it.

## Error codes

| Code | Meaning |
| --- | --- |
| 0 | Success |
| 1 | EOF/end of directory (`fat_read` converts normal EOF to a short successful read) |
| 2 | Card initialization failed/no responding card |
| 3 | Ready/data-token polling failed or timed out |
| 4 | Card response, capacity or sector-range error |
| 5 | CRC mismatch/rejection |
| 6 | Unsupported or invalid FAT16 volume/geometry |
| 7 | File not found |
| 8 | Filename already exists; not overwritten |
| 9 | Root directory full |
| 10 | No free data cluster |
| 11 | Wrong file mode/state; also prevents writing past a failed full-buffer flush |
| 12 | Invalid/incomplete/bounded-out cluster chain |
| 13 | Invalid short filename |
| 14 | Filesystem not mounted |
| 15 | Another file is already open |
| 16 | Transfer buffer range wraps 16-bit memory |

Symbolic constants are supplied by `errors.inc`.

## Historical round-trip example (archived development files)

With the original development example and tests restored, from the project root create a fresh FAT16 image:

```sh
python3 tests/make_fat16_image.py examples/fat16-demo.img
```

Set the absolute image path in the embedded profile in
`examples/fat16_roundtrip.asm`, open that file in the GTK editor and freshly
assemble/emulate it. Enable `$DB=STP` for the simulated 6502 so the test stops.
The example uses `$0800..$08FF` for its cleared application buffer, zero-page
`$10..$11` for printing, `$0F00..$0F02` for result/error/stage, ROM at `$C000`
and console output at `$9030`. These are example allocations, not library
requirements.

It creates `ROUNDTRP.TXT`, writes a string, closes, clears the RAM buffer,
opens the file for reading, reads, closes and compares every byte. Expected:

```text
Mount: PASS
Create: PASS
Write: PASS
Close: PASS
Buffer cleared
Open: PASS
Read: PASS
Close: PASS
Compare: PASS
Done
```

Use another fresh image to repeat it, or remove `ROUNDTRP.TXT` using an external
filesystem tool after unmounting it. Reusing the same image deliberately gives
error 8 at the create step. `$DB` is a simulator stop convention, not a valid
NMOS 6502 halt instruction; replace the example's stop with a board-appropriate
loop/monitor return on real hardware.

## Automated 6502 execution tests (archived)

After restoring the archived tests to their original project locations and building the project's assembler:

```sh
bash tests/run_6502_fat16_tests.sh
# Or choose an assembler explicitly:
ASSEMBLER=/absolute/path/to/6502ca-cli bash tests/run_6502_fat16_tests.sh
```

The suite uses a host C compiler, Python 3, the current project CPU/VIA/SD core
sources and the built assembler. It executes the assembled 6502 library, not a
host FAT filesystem implementation. Temporary image files are freshly created
and removed. See the test output for its complete matrix. The suite checks both
card types, partitioned/unpartitioned volumes, alternative pin/VIA/ROM/RAM maps,
unaligned internal buffers, fragmented and empty files, EOF, raw API operations,
root listing, no-space/no-card/existing-name errors and assembly-time map errors.
An independent Python reader verifies file contents, FAT copies and allocation
chains after each successful run.

The previous 1,598-check SD suite and independent FatFs integration tests remain
separate tests of the SD model itself. They do not substitute for this library's
6502 execution tests. Physical-board validation is still needed.

## Validation record

All 45 native 6502 execution/configuration cases passed on the development
machine. This includes the requested string round trip, 5,000-byte fragmented
files and 650,000-byte fragmented files that cross 64 KiB offsets and FAT-sector
boundaries; root end markers on both sides of a sector boundary; and reuse of a
deleted entry. Each data test verifies the resulting file and allocation state
using a separate Python FAT reader. VIA port B, port A, port A without handshake,
noncontiguous SPI masks and relocated/unaligned RAM buffers were exercised.

The test record is in `tests/fat16_6502_validation.txt`. No physical SD hardware
or Windows test run is claimed. This is an initial library release for review
and testing, rather than a replacement for a mature general-purpose filesystem.

### Optional quick formatter

The library includes `format.asm` as an optional module; existing library
includes and workspace sizes are unchanged. See [Optional formatter](FORMAT.md)
for its nine-byte FORMAT_WORK allocation, capacity limits, destructive
quick-format semantics and `fat_format16` API.


## P06 regression tests (B2 layout)

With the archived regression tests restored, from the inner `6502caEd` source directory (the one with core, sim and cli):

```sh
bash tests/run_p06_fat_tests.sh
```

For a manual test, open `tests/asm/test_fat16_p06.asm`, assemble, attach a fresh
writable 32 MiB FAT16 image in the simulator, reset and run. The console prints
MOUNT, CREATE, WRITE, READ, APPEND, SEEK, DIRECTORY and DELETE PASS, then ALL PASS.
Stop with F6 after ALL PASS (the real NMOS 6502 has no STP instruction). The
program deliberately changes the image and must start with a fresh image.
The automated script also checks FAT32, partitioned images, FAT32 high-numbered
clusters, root directory growth and independent image/FAT verification.
