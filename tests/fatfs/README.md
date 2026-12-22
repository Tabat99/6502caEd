# Independent FatFs / SD SPI integration tests

Apply this test addition after the SDSC/SDHC support update. Extract beside your
project's `6502caEd/` and `tests/` directories. It adds only test files and does
not replace simulator or editor code.

From the project root:

```sh
bash tests/run_fatfs_tests.sh
```

Requirements: a C compiler (`cc` or set `CC`), Python 3 and Bash. The dependencies
are included; the test does not download anything and needs no root privileges,
loop mounts, mkfs tools or physical cards. Linux was tested; MSYS2/Windows was
not tested here.

The runner creates exclusive temporary fixtures and deletes them on exit. It
never accepts a path to an existing personal card image. The C executable also
checks a fixture signature before opening an image for filesystem writes.
Images are sparse: FAT16 uses 16 MiB volumes; FAT32 uses 128 MiB volumes. An MBR
layout adds a 1 MiB gap. Card type is forced independently of image size, as
supported by the simulator's test modes.

## Test matrix

| Filesystem | Layout | SDSC byte addressing | SDHC block addressing |
| --- | --- | --- | --- |
| FAT16 | Unpartitioned volume | PASS | PASS |
| FAT16 | MBR primary partition | PASS | PASS |
| FAT32 | Unpartitioned volume | PASS | PASS |
| FAT32 | MBR primary partition | PASS | PASS |

Each case performs:

1. Initialize the card through SPI, mount the filesystem and list the root.
2. Read and verify a known `HELLO.TXT` made by the independent fixture builder.
3. Create a directory and a binary file, write 12,345 bytes and flush/close.
4. Reopen in append mode and extend to 18,000 bytes across sectors and clusters.
5. Rename the file and create/delete a separate temporary file.
6. Unmount, close/reopen the simulated card, reinitialize and mount afresh.
7. Read back the complete binary file and verify its exact bytes and length.
8. Check that old/deleted filenames are absent.
9. Confirm CMD17, CMD18, CMD24, CMD25 and CMD12 were actually exercised.

A separate Python FAT reader then checks both FAT copies, walks directories and
cluster chains, verifies the original and newly written files, and rejects
cross-links, cycles and orphaned allocated clusters. It does not use FatFs or
any of the SD protocol test helpers.

Expected final line:

```text
All 8 independent FatFs/SPI integration cases PASS.
```

For a C compiler with UndefinedBehaviorSanitizer support:

```sh
SD_TEST_SANITIZE=1 bash tests/run_fatfs_tests.sh
```

Both the normal matrix and the C undefined-behaviour-instrumented matrix passed
in the development environment. This suite accesses the SD pins directly; the
GTK UI, 6502 assembly application and physical hardware are not in this path.
It does not test exFAT, long filenames, malformed external filesystems or full
SD specification compliance. The existing 1,598-check raw SD suite remains
useful for command/error paths and CMD59-enabled CRC testing.

## Independent components and changes

- **FatFs R0.16**, from ChaN's official distribution: `vendor/ff.c`, `ff.h`,
  `diskio.h` are included unchanged. Its `ffconf.h` selects code page 437 and
  fixed timestamps without an RTC; long filenames/exFAT remain disabled.
- **ChaN's bit-banged MMC/SD sample driver**, from
  `ffsample.zip:h8/h8_mmc/mmc_bb.c`. The card initialization, command, block I/O
  and ioctl code is unchanged. Its intended platform-dependent GPIO, delay and
  initialization section is adapted to `sd_update`, `sd_miso` and `sd_tick`.
  The port also includes `ff.h` before `diskio.h` and supplies the sample's card
  type constants. The original source and full adaptation diff are retained.
- `integration.c`, `spi_platform.h`, `fixture.py` and the runner are project
  test glue, under the project's MIT licence.

See `THIRD_PARTY_NOTICES.txt` and the source headers for the upstream permission
notices. These test dependencies retain their own licences. They are not linked
into the editor/CLI and do not add runtime dependencies to packaged applications.

Provenance, archive hashes and file hashes are recorded in
`upstream/PROVENANCE.json`. The vendored revisions are pinned test dependencies,
not a promise to track future upstream patches automatically.

Official sources:

- https://elm-chan.org/fsw/ff/
- https://elm-chan.org/fsw/ff/arc/ff16.zip
- https://elm-chan.org/fsw/ff/ffsample.zip
