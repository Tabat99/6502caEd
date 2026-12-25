# Optional native FAT16 quick formatter

**Warning:** Call this routine only on a disposable writable image or after making a backup. The caller must obtain confirmation before invoking the routine; the library does not prompt.

It replaces the whole card's filesystem/partition layout with an unpartitioned
FAT16 volume, destroying directory access to existing files. It quick-formats
metadata; old data sectors are not erased. Use a disposable image or a copy.
It accepts 16 MiB through 2 GiB inclusive and refuses other capacities before
writing. The model still supports larger SDHC images for other uses.

The formatter invalidates sector zero first, zeroes both FATs and the root,
initialises reserved FAT entries, writes the final boot sector last, then mounts
the result. A failure after the first write can leave an unformatted card.
It uses 512-byte sectors, 1,024 reserved sectors, two 256-sector FATs, 512 root
entries and a size-dependent power-of-two sectors-per-cluster value. This
simple geometry uses about 784 KiB of metadata/reserved space. The boot label
is NO NAME. It is a data filesystem, not a bootable system disk.

The optional formatter is `format.asm`, exported as `fat_format16`.
Define `FORMAT_WORK` (nine bytes of writable RAM), include it after `library.inc`,
start with decimal mode clear, and initialise `FS_MODE`/`FS_MOUNTED` to zero before
first library use. C clear means success; C set and A carry the library error.
It refuses formatting while a file is open ($0F), preserves unused VIA pins,
uses the existing CRC-protected raw API and mounts the new volume on success.
It is not automatically added to library.inc, so existing programs keep their
previous footprint unless they explicitly include it.

