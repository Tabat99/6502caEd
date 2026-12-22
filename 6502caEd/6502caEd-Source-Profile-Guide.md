# 6502caEd: simulator profiles in assembly source

A profile describes the simulated machine: its memory map, enabled peripherals,
wiring and device options. Your assembly program still initialises and operates
those devices.

## Contents

1. [Writing and using a source profile](#writing-and-using-a-source-profile)
2. [CPU and profile identity](#cpu-and-profile-identity)
3. [ROM ranges](#rom-ranges)
4. [ROM protection control register](#rom-protection-control-register)
5. [VIA1](#via1)
6. [VIA2](#via2)
7. [Simulator console and PC keyboard](#simulator-console-and-pc-keyboard)
8. [HD44780 LCD](#hd44780-lcd)
9. [6551 ACIA serial interface](#6551-acia-serial-interface)
10. [SD card over SPI](#sd-card-over-spi)
11. [Banking fields](#banking-fields)
12. [Combined profile](#combined-profile)
13. [Troubleshooting](#troubleshooting)

## Writing and using a source profile

Place **one complete profile block** near the beginning of the main assembly
source file. The opening marker also starts the `[profile]` section:

```asm
;[profile]
;name = My machine
;cpu = 6502
;[io]
;simio_tx_enable = 1
;simio_tx_addr = 9030
;simio_rx_enable = 1
;simio_rx_addr = 9031
;[/profile]
```

Use **Assembly → Assemble & Emulate** to apply it. The editor extracts the
commented settings and opens the simulator with that configuration. These comments
do not emit machine code. A CLI assembly alone does not launch this GUI workflow.
The examples in individual device sections below are fragments to place **inside**
the same block; the combined example supplies the complete block.

### Syntax rules

- Begin with exactly `;[profile]` and end with `;[/profile]`.
- Prefix every section header and setting with `;`.
- Use lower-case section names and keys as shown.
- Write one `key = value` per line. Do not put explanatory comments after values.
- Use `0` for disabled and `1` for enabled.
- Write addresses and memory sizes in hexadecimal: `9000`, `C000`, `4000`.
  Do not use the assembly `$` prefix in profile values.
- Write timing values, SPI frequency, TCP ports, bit numbers, bank numbers and
  display dimensions in decimal.
- Write names and paths without quotation marks. Spaces within a path are allowed.
- Avoid repeating a key. Where accepted repeatedly, later values take precedence.
- Put an LCD's `bus_width` before its data-pin entries.

For explanation within the block, a hash-comment line works:

```asm
;# LCD on VIA1; SD card on VIA2
```

Unrecognised keys are generally ignored rather than reported as assembly errors.
A successful assembly therefore does not prove that every profile setting applied.

### Inheritance and saved settings

The editor starts with the last-selected/default saved machine profile and then
applies the settings in the source block. If no saved profile is available, it
uses built-in profile defaults. Omitted fields retain those inherited values.
Explicitly disable unused devices when distributing a self-contained example.

ACIA model, fault and connection fields fall back to saved `sim.cfg` preferences
if neither the source nor the base machine profile specifies them. SD settings
come from the base `.simprofile` or its built-in defaults.

Loading a source profile does not rewrite the saved profile or save its ACIA
model/connection overrides as your personal defaults. Deliberately changing ACIA
controls or clicking Connect retains the GUI's normal preference-saving behavior.

A simulator Reset keeps the active session configuration. A fresh Assemble &
Emulate reapplies the source settings, so edit the source block if you want a
lasting change to that example.

## CPU and profile identity

These fields belong directly after the opening marker:

```asm
;[profile]
;name = LCD and SD development board
;description = Two VIAs, LCD, ACIA and SD card
;cpu = 6502
```

| Key | Meaning |
|---|---|
| `name` | Short machine/profile name. |
| `description` | Description of its purpose. |
| `cpu` | Parsed values: `6502`, `6502u`, `65c02`, `65816`. |
| `global` | Saved-profile scope metadata; normally omit in source examples. |

The profile's CPU field is separate from the assembler directive:

```asm
    .cpu 6502
```

Keep the assembly directive, profile and simulator CPU selection consistent.
In the current GTK launch path, the configured simulator CPU takes precedence
when the window is created; the profile field alone is not sufficient to switch
CPU execution mode. 65816 simulation is incomplete.

## ROM ranges

Up to four ranges are available: `[rom0]`, `[rom1]`, `[rom2]`, `[rom3]`.
A typical example maps its program and vectors into the top 16 KiB:

```asm
;[rom0]
;enabled = 1
;bank = -1
;from = C000
;to = FFFF
;rw_bit = -1
;lock_bit = -1
```

| Key | Meaning |
|---|---|
| `enabled` | Enable this ROM range. |
| `bank` | `-1` for all banks; use this for ordinary flat-memory examples. |
| `from`, `to` | Inclusive hexadecimal address range. |
| `rw_bit` | Control-register bit 0–7, or `-1` for no control connection. |
| `lock_bit` | Control-register bit 0–7, or `-1` for no lock connection. |

This setting does not assemble or relocate the program. Your code still needs a
matching origin and vectors, for example `.org $C000` and vectors at `$FFFA`.
The editor loads the assembled image separately.

The current ROM model keeps a ROM snapshot for reads. In ROM mode, writes go to
underlying shadow RAM while reads continue to return ROM contents. In RAM-overlay
mode, reads return that underlying RAM and writes are discarded. This is the
simulator's implemented overlay behavior; it is not ordinary writable RAM mode.

Do not place a ROM range across device registers, zero page or the stack in a
basic example. Disable inherited ranges you do not intend to use:

```asm
;[rom1]
;enabled = 0
;[rom2]
;enabled = 0
;[rom3]
;enabled = 0
```

## ROM protection control register

This optional register controls the `rw_bit` and `lock_bit` connections above.
For normal examples, leave it disabled:

```asm
;[rom_ctrl]
;enabled = 0
;bank = -1
;addr = 7FFF
```

For an overlay experiment, enable it and assign separate control bits:

```asm
;[rom0]
;enabled = 1
;bank = -1
;from = C000
;to = FFFF
;rw_bit = 0
;lock_bit = 1
;[rom_ctrl]
;enabled = 1
;bank = -1
;addr = 7FFF
```

A write to `$7FFF` uses bit 0 to select that range's read source: `0` = ROM,
`1` = shadow RAM. Setting bit 1 locks the range's control state until reset.
Use bits 0–7 only, avoid accidental sharing between ranges, and keep this register
outside the ROM/device regions it must coexist with.

## VIA1

VIA1 occupies 16 registers starting at its base address:

```asm
;[io]
;via1_enable = 1
;via1_bank = -1
;via1_addr = 9000
```

This maps VIA1 to `$9000–$900F`. Useful register offsets are:

| Register | Offset | With base `$9000` |
|---|---|---|
| Port B | `+0` | `$9000` |
| Port A, handshake register | `+1` | `$9001` |
| Data-direction register B | `+2` | `$9002` |
| Data-direction register A | `+3` | `$9003` |
| Timer 1 counter low/high | `+4`, `+5` | `$9004`, `$9005` |
| Auxiliary control register | `+B` | `$900B` |
| Peripheral control register | `+C` | `$900C` |
| Interrupt flag register | `+D` | `$900D` |
| Interrupt enable register | `+E` | `$900E` |

The profile does not configure data directions, timers, edge detection or interrupt
enables. Your code writes those registers. For example, an 8-bit LCD using all of
port A and B0–B2 normally needs DDRA = `$FF` and those three DDRB bits set as outputs.

A pin string such as `1A3` means **VIA1, port A, bit 3**. Pin strings identify the
VIA instance, independently of its register address.

## VIA2

VIA2 has the same register layout:

```asm
;[io]
;via2_enable = 1
;via2_bank = -1
;via2_addr = 9010
```

This maps VIA2 to `$9010–$901F`. A pin such as `2B3` means **VIA2, port B, bit 3**.
Both the LCD and SD card can use VIA2.

To move an LCD from VIA1 to VIA2, enable VIA2, change its LCD pin strings from
`1...` to `2...`, and change the assembly driver's VIA base address to match.
Changing only `via1_addr` to `via2_addr` does not change the peripheral pin wiring.

Give enabled VIAs distinct, non-overlapping register ranges.

## Simulator console and PC keyboard

The simple simulator console is separate from the ACIA. It is convenient for
prompts, progress messages and interactive menus without a serial client.

```asm
;[io]
;simio_tx_enable = 1
;simio_tx_bank = -1
;simio_tx_addr = 9030
;simio_rx_enable = 1
;simio_rx_bank = -1
;simio_rx_addr = 9031
```

| Operation | Default address | Effect |
|---|---|---|
| CPU write | `$9030` | Sends a character to the simulator console. |
| CPU read | `$9031` | Waits for a queued keyboard character while running. |

For example:

```asm
CONSOLE_TX = $9030
CONSOLE_RX = $9031

    lda #'>'
    sta CONSOLE_TX
    lda CONSOLE_RX
    sta CONSOLE_TX
```

Focus the simulator console when entering keys. Keyboard input through this
interface does not automatically become ACIA receive data.

Keep TX and RX adjacent, with RX = TX + 1, as shown: the current GUI mapper uses
a shared two-byte region. Avoid relying on TX/RX as completely independent
hardware channels; the implementation also shares its legacy enable state.
To turn the simple console off, disable both fields.

## HD44780 LCD

The LCD connects through VIA pins; it has no separate CPU memory-map base address.

### 8-bit wiring example

This uses VIA1 port A for data and B0–B2 for control:

```asm
;[lcd]
;enabled = 1
;bus_width = 8
;cols = 16
;rows = 2
;strict = 0
;rs = 1B0
;rw = 1B1
;e = 1B2
;d0 = 1A0
;d1 = 1A1
;d2 = 1A2
;d3 = 1A3
;d4 = 1A4
;d5 = 1A5
;d6 = 1A6
;d7 = 1A7
```

### 4-bit wiring example

This connects the LCD's D4–D7 to VIA1 A4–A7:

```asm
;[lcd]
;enabled = 1
;bus_width = 4
;cols = 16
;rows = 2
;strict = 0
;rs = 1B0
;rw = 1B1
;e = 1B2
;d4 = 1A4
;d5 = 1A5
;d6 = 1A6
;d7 = 1A7
```

| Key | Meaning |
|---|---|
| `enabled` | Enable LCD emulation/display. |
| `bus_width` | Physical connection width: `4` or `8`. |
| `cols`, `rows` | Display geometry; common choices are `16`/`2` and `20`/`4`. |
| `strict` | `1` enforces the implemented LCD busy timing; `0` is permissive. |
| `rs`, `rw`, `e` | Register select, read/write and enable control pins. |
| `d0`–`d7` | Data pins for an 8-bit connection. |
| `d4`–`d7` | Data pins for a 4-bit connection. |

Put `bus_width` before the data-pin lines because it affects how the parser stores
the mapping. The mapped VIA must also be enabled in `[io]`.

Your program must set VIA directions, send the LCD initialisation sequence and
allow sufficient command delays. `enabled = 1` does not initialise the controller.
For write-only operation, map RW and hold that VIA output low in your driver.

The connection width and controller mode are related but distinct. With all eight
data wires connected, software can switch the controller between 8-bit and 4-bit
operation. A profile describing only four wires cannot provide an 8-bit data bus.

Do not assign the same control pins to the LCD and SD card unless you deliberately
implement and understand shared wiring. The combined example uses separate VIAs.

## 6551 ACIA serial interface

The ACIA occupies four consecutive registers. Model and connection fields also
belong in `[io]`.

### Generic 6551 over TCP

```asm
;[io]
;acia_enable = 1
;acia_bank = -1
;acia_addr = 9020
;acia_model = generic6551
;acia_tx_bug = 0
;acia_transport = tcp
;acia_tcp_port = 6551
```

| Register | With base `$9020` |
|---|---|
| Data | `$9020` |
| Status on read / reset on write | `$9021` |
| Command | `$9022` |
| Control | `$9023` |

The simulator starts its TCP listener when ACIA is enabled. Connect the external
serial test client to `127.0.0.1:6551`. The program must still initialise the ACIA
registers and handle data; typing in the simulator's simple console does not feed
this TCP connection.

### W65C51S

Use the same mapping and connection fields, changing:

```asm
;acia_model = w65c51s
;acia_tx_bug = 0
```

### W65C51N and its transmit fault

```asm
;acia_model = w65c51n
;acia_tx_bug = 1
```

| Model | Implemented behavior |
|---|---|
| `generic6551` | Normal transmit-readiness polling, parity and basic TX IRQ support. |
| `w65c51s` | Normal readiness, parity and basic TX IRQ support in the current model. |
| `w65c51n` | WDC N model restrictions, with the transmit fault independently switchable. |

With W65C51N and `acia_tx_bug = 1`, TDRE reads as ready even while transmitting.
An early data write replaces the unfinished byte and restarts its simulated frame
timing. Software must pace writes according to baud and frame length, including
allowing the final byte time to leave.

With `acia_tx_bug = 0`, readiness reads normally and writes while busy are ignored.
The chip remains W65C51N: its other implemented restrictions, including no parity
and no TX IRQ, remain. The option has no effect on Generic 6551 or W65C51S.
The GUI shows the active checkbox and ON/OFF status.

These are byte-level transport models, not complete electrical models. Early
sample/lot-specific faults are excluded. Generic/S do not model a complete separate
TDR/shift-register pipeline, and the transport does not reproduce corrupt wire bits.

### Physical serial port

For Linux:

```asm
;acia_transport = serial
;acia_serial_device = /dev/ttyUSB0
```

For Windows:

```asm
;acia_transport = serial
;acia_serial_device = COM3
```

The profile populates the connection controls. Click **Connect** to open the
physical port; loading source alone does not open it. **Force Disconnect** closes
an active physical connection, or drops the current TCP client while retaining
the listener. It is an action, not a profile key.

| Connection key | Values |
|---|---|
| `acia_transport` | `tcp` or `serial`. |
| `acia_tcp_port` | Decimal 1–65535; used for TCP. |
| `acia_serial_device` | Operating-system device path/name; used for serial. |

Baud rate, data bits, parity and stop bits come from the emulated ACIA's registers,
not extra profile fields. Keep those register settings compatible with the peer.
An OS serial port being open does not prove that a remote device has responded.

## SD card over SPI

The SD card connects through VIA pins and uses an existing raw disk-image file.
It does not have a separate CPU address range.

### Writable SDSC image on VIA2

```asm
;[sd]
;enabled = 1
;card_type = sdsc
;image = cards/test.img
;read_only = 0
;strict = 1
;read_us = 100
;write_us = 2000
;erase_us = 10000
;max_spi_hz = 25000000
;sck = 2B0
;mosi = 2B1
;miso = 2B2
;cs = 2B3
```

Enable VIA2 separately in `[io]`. Your SPI driver must use its matching base
address. For this wiring, B0, B1 and B3 are outputs, B2 is input: a simple full-port
DDRB value is `$0B`. Keep CS high when the card is deselected.

| Key | Meaning |
|---|---|
| `enabled` | Enable the SD peripheral. |
| `card_type` | `auto`, `sdsc`, or `sdhc`. |
| `image` | Existing raw image path, or empty to specify no inserted card. |
| `read_only` | `1` opens read-only and rejects emulated writes/erase; `0` permits writes. |
| `strict` | Enforce implemented startup clocks, SPI limits and operation delays. |
| `sck` | Clock output from VIA. |
| `mosi` | Data output from VIA to card. |
| `miso` | Data input to VIA from card. |
| `cs` | Active-low chip select output from VIA. |

### Card type and filesystem are different choices

| `card_type` | Addressing |
|---|---|
| `sdsc` | Byte addressed; supports the implemented variable block-length behavior. |
| `sdhc` | 512-byte block addressed. |
| `auto` | SDSC through 2 GiB; SDHC above 2 GiB. |

A small, suitably aligned image can be forced to SDHC for driver testing. The
image still needs a size representable by the selected card model. SDHC images
must be multiples of 512 KiB; SDSC capacity is limited to 2 GiB and its supported
CSD geometry. Use an image produced by the application's Create dialog when unsure.

FAT12, FAT16 and FAT32 describe the image's filesystem, not the card type. There is
no `[sd] fat = 16` key. Select/create the filesystem separately. The supplied native
6502 FAT16 library needs a valid FAT16 image unless using its explicit formatter.

### Image paths and mounting

`image = cards/test.img` resolves relative to the main assembly source directory.
For `/home/mike/demos/menu.asm`, it refers to
`/home/mike/demos/cards/test.img`. An ordinary standalone `.simprofile` instead
resolves relative image paths against that profile file's directory.

Absolute paths also work:

```asm
;image = /home/mike/sd images/test.img
```

Or on Windows:

```asm
;image = C:/6502caEd/cards/test.img
```

Do not surround the path with quotes. If the file cannot be opened, no card is
mounted and the application logs a warning. The profile does not create, format
or resize the image.

To explicitly start with no card:

```asm
;[sd]
;enabled = 1
;image =
```

To disable the peripheral entirely:

```asm
;[sd]
;enabled = 0
```

Those settings differ: an enabled slot with no card allows no-card testing.

### Read-only testing

```asm
;[sd]
;enabled = 1
;image = cards/reference.img
;read_only = 1
```

Reads remain available. Guest single/multi-block writes and erase commands are
rejected, and reset retains write protection. The SD status shows read-only and
the profile editor has a matching checkbox. Use a writable copy when running
create/write/format examples.

### Timing

| Field | Units | Representative default | Accepted range |
|---|---|---|---|
| `read_us` | Microseconds | `100` | 0–1000000 |
| `write_us` | Microseconds | `2000` | 0–1000000 |
| `erase_us` | Microseconds | `10000` | 0–10000000 |
| `max_spi_hz` | Hz | `25000000` | 0–25000000 |

Timing enforcement requires `strict = 1`. Startup also requires at least 74 clocks
with CS high; before initialisation, a nonzero SPI limit is capped at 400 kHz.
With strict mode, excessive clock speed causes transfers to fail until CS is
released. `max_spi_hz = 0` disables clock-limit checking, including that startup
limit. It does not disable the other strict-mode rules.

These defaults are representative presets, not measured speeds for every SDSC or
SDHC card. Delays use simulated CPU cycles, so your bit-banged SPI code and delay
routines must account for the selected CPU speed. There is no separate profile
key for CPU clock speed or strict initialisation checking in this format.

## Banking fields

The parser accepts this advanced section:

```asm
;[banking]
;enable = 0
;bank = -1
;addr = 7FF0
;window = 8000
;window_sz = 4000
;num_banks = 4
```

| Key | Meaning |
|---|---|
| `enable` | Enable bank-register handling; note the singular `enable`. |
| `bank` | Bank metadata for the control register. |
| `addr` | Hexadecimal bank-register address. |
| `window` | Hexadecimal start of banked window. |
| `window_sz` | Hexadecimal window size in bytes. |
| `num_banks` | Decimal number of banks. |

Leave banking disabled for the examples in this guide. Parsing this section does
not itself load a banked ROM image. The current GTK path requires a populated
banked ROM backing store. ROM ranges respect their selected bank (or All) in
6502/65C02 bank-switching profiles. For a flat 65816 memory map, ROM ranges
use the physical 24-bit bank; All applies the address range independently in
each bank, without aliasing bank zero. The legacy bank register remains
disabled for the 65816. Other peripheral bank fields are still partial
support; this is not a general 24-bit peripheral mapping configuration.

## Combined profile

This example combines:

- A flat 6502 program ROM at `$C000–$FFFF`.
- VIA1 at `$9000`, driving an 8-bit 20×4 LCD.
- VIA2 at `$9010`, driving the SD card over SPI.
- Generic 6551 ACIA at `$9020`, listening on TCP port 6551.
- Console output at `$9030` and PC keyboard input at `$9031`.
- Explicitly disabled extra ROM ranges, ROM controls and banking.

The LCD and SD pins do not overlap:

| Device | VIA | Pins |
|---|---|---|
| LCD data D0–D7 | VIA1 | A0–A7 |
| LCD RS / RW / E | VIA1 | B0 / B1 / B2 |
| SD SCK / MOSI / MISO / CS | VIA2 | B0 / B1 / B2 / B3 |

Paste this **single block** into the main source:

```asm
;[profile]
;name = LCD ACIA SD development board
;description = VIA1 LCD, VIA2 SD, ACIA and console
;cpu = 6502
;[rom0]
;enabled = 1
;bank = -1
;from = C000
;to = FFFF
;rw_bit = -1
;lock_bit = -1
;[rom1]
;enabled = 0
;[rom2]
;enabled = 0
;[rom3]
;enabled = 0
;[rom_ctrl]
;enabled = 0
;bank = -1
;addr = 7FFF
;[io]
;via1_enable = 1
;via1_bank = -1
;via1_addr = 9000
;via2_enable = 1
;via2_bank = -1
;via2_addr = 9010
;acia_enable = 1
;acia_bank = -1
;acia_addr = 9020
;acia_model = generic6551
;acia_tx_bug = 0
;acia_transport = tcp
;acia_tcp_port = 6551
;simio_tx_enable = 1
;simio_tx_bank = -1
;simio_tx_addr = 9030
;simio_rx_enable = 1
;simio_rx_bank = -1
;simio_rx_addr = 9031
;[lcd]
;enabled = 1
;bus_width = 8
;cols = 20
;rows = 4
;strict = 0
;rs = 1B0
;rw = 1B1
;e = 1B2
;d0 = 1A0
;d1 = 1A1
;d2 = 1A2
;d3 = 1A3
;d4 = 1A4
;d5 = 1A5
;d6 = 1A6
;d7 = 1A7
;[sd]
;enabled = 1
;card_type = sdsc
;image = cards/test.img
;read_only = 0
;strict = 1
;read_us = 100
;write_us = 2000
;erase_us = 10000
;max_spi_hz = 25000000
;sck = 2B0
;mosi = 2B1
;miso = 2B2
;cs = 2B3
;[banking]
;enable = 0
;bank = -1
;addr = 7FF0
;window = 8000
;window_sz = 4000
;num_banks = 4
;[/profile]
```

Make the program's constants agree with that map:

```asm
    .cpu 6502

VIA1_BASE = $9000
VIA2_BASE = $9010
ACIA_BASE = $9020
CONSOLE_TX = $9030
CONSOLE_RX = $9031

    .org $C000
```

These constants are separate from the profile comments. Changing a profile address
does not automatically change a driver's constants or included configuration.

Before running, supply a supported image at `cards/test.img`, or change `image =`
to leave the slot empty. Then your program must initialise the VIAs, LCD, ACIA and
SD card. Enabling all devices does not run any of their driver routines.

For the W65C51N transmit test, change only these two lines in the combined block:

```asm
;acia_model = w65c51n
;acia_tx_bug = 1
```

For a 4-bit LCD, replace the complete `[lcd]` section with the 4-bit example,
retaining `cols = 20` and `rows = 4` if required, and use a matching 4-bit driver.

## Troubleshooting

| Symptom | Check |
|---|---|
| A setting seems ignored | Exact key/section spelling, one source block, no inline value comments, and latest patch installed. |
| GUI changes disappear on a new run | Assemble & Emulate reapplies explicit source settings. Edit the source. |
| A supposedly disabled device appears | Disable it explicitly; omitted values can inherit a saved profile. |
| VIA2 does not operate the LCD/SD | VIA2 enabled, `2...` pin strings, correct driver base, correct DDR settings. |
| LCD is enabled but blank | LCD initialisation sequence, correct wiring/width, DDR registers and command delays. |
| Simple console has no input | RX enabled at TX+1, simulator running, console focused, code reading RX. |
| ACIA receives nothing | Correct transport/port, TCP client connected or physical Connect pressed, matching ACIA registers and driver base. |
| W65C51N loses burst output | Check `acia_tx_bug`; the enabled fault requires software pacing. |
| SD shows no card | Existing image, correct source-relative path, compatible geometry and permissions. |
| SD reads work but writes fail | `read_only`, image permissions, driver errors and strict timing limits. |
| SD initialisation fails only in strict mode | At least 74 startup clocks with CS high, CS handling and SPI frequency no greater than the startup limit. |
| Two peripherals interfere | Overlapping CPU address ranges or shared VIA pins/direction changes. |

This guide was checked against the patched profile parser and GTK application
paths. Its device snippets describe configuration; they are not complete driver
programs. Hardware-model limitations still apply.
