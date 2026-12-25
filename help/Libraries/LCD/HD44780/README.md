# Native HD44780 LCD assembly library

A relocatable, native NMOS 6502 driver for HD44780-compatible character
displays connected through 6522 VIA GPIO. It also runs on 65C02 and 65816
in emulation mode (bank zero, 8-bit A/X/Y and direct page zero).
No host-display calls or application C changes are needed.

## Features

- 4-bit or 8-bit interface and full initialization/re-initialization.
- Busy-flag polling with bounded timeout, or conservative timed delays
  (including write-only wiring).
- Character, NUL-terminated string, raw status/data read, and command API.
- Logical column/row addressing for single-line, 2-line, split 16×1 and
  4-line modules (including 16×4 and 20×4).
- Clear, home, cursor and display shifts, display/cursor/blink controls,
  entry mode, programmable CGRAM glyphs, and 5×8 / 5×10 mode selection.

## Files

- `config.inc`: default four-bit VIA1 configuration.
- `library.inc`: include this once in code space, after configuration.
- `checks.inc`: compile-time configuration checks.
- `lcd.asm`: implementation, with no fixed origin.
- `LICENSE`: project MIT licence.

## Quick start

Open `help/Examples/LCD/lcd_01_4bit_text.asm` in 6502caEd. Its comment-profile
matches the default configuration. Assemble & Emulate, then Run.
The LCD should show HELLO 6502 and LCD 4-BIT READY.

To use in your own program, adapt the include paths relative to the source file:

```asm
    .cpu 6502
    .include "help/Libraries/LCD/HD44780/config.inc"
    .org $C000
start:
    sei
    cld
    ldx #$FF
    txs
    jsr lcd_init
    bcs error
    ldx #0
    ldy #0
    jsr lcd_goto
    bcs error
    ldx #<message
    ldy #>message
    jsr lcd_puts
    bcs error
done:
    jmp done
error:
    jmp error
message:
    EQUS "HELLO WORLD"
    EQUB 0
    .include "help/Libraries/LCD/HD44780/library.inc"
    .org $FFFC
    EQUW start,start
```

Set up the matching hardware, either via comment-profile or profile editor.
For the default config, enable VIA1 at $9000, LCD 4-bit 16×2, strict timing,
RS=1B0, RW=1B1, E=1B2 and D4–D7=1A4–1A7. Use RAM at $0060–$006B and a
normal RAM stack. Use the supplied example's full comment-profile as a template.

## Configuration

Copy the settings from `config.inc` directly into your project if you need
different wiring. Do not include the default config as well. Keep the
`.def` directives (conditional assembly requires them) and define the other
symbols as EQU assignments, as shown in the template.

| Setting | Default | Purpose |
|---|---|---|
| LCD_DATA / LCD_DATA_DDR | $900F / $9003 | Data port and direction register |
| LCD_CTRL / LCD_CTRL_DDR | $9000 / $9002 | Control port and direction register |
| LCD_RS / LCD_RW / LCD_E | $01 / $02 / $04 | Single-bit control masks |
| LCD_WIDTH | 4 | Physical bus width, 4 or 8 |
| LCD_D4..LCD_D7 | $10/$20/$40/$80 | Distinct arbitrary data pin masks for 4-bit bus |
| LCD_POLL | 1 | 1 = busy flag polling; 0 = timed delay |
| LCD_CLOCK_KHZ | 16000 | Maximum anticipated clock, integer kHz from 1 through 16000 |
| LCD_COLS / LCD_ROWS | 16 / 2 | Logical display geometry |
| LCD_START_MODE | 1 | 0 = linear 5×8, 1 = two controller lines, 2 = 5×10 |
| LCD_ZP | $60 | Base of 12-byte zero-page workspace |

All data pins must use one VIA port. In 8-bit mode the complete port is
used in normal order (D0 through D7 = bits 0 through 7). In 4-bit mode
D4–D7 can be assigned to any four distinct bits of that port, including
noncontiguous or permuted pins. All control pins use one port, which can be
on another VIA or on the same port as a 4-bit data bus if masks do not
overlap. For PA, use the no-handshake register at base+15 where possible.

The driver changes only LCD-owned DDR bits and preserves unrelated output
levels when the VIA ports are ordinary GPIO. Do not use input latching,
timer-owned outputs or shift-register control on LCD ports/pins. Ordinary
PB access can acknowledge VIA handshake interrupts. Do not let an interrupt
or another task manipulate the LCD bus while a call is active.

Set LCD_RW to 0 and LCD_POLL to 0 for physical write-only wiring, with
LCD R/W tied low. The emulator requires a real profile pin for RW; for a
write-only example, configure an otherwise unused VIA output low before
calling lcd_init, as demonstrated in lcd_07_write_only.asm. When RW is wired
but polling is disabled, reads remain available.

Use strict timing when testing busy polling in the emulator: permissive
mode returns BF=0 early and may report observational busy-write warnings
at high speeds. Set LCD_CLOCK_KHZ at or above the actual CPU frequency.
The default 16 MHz setting is safe across all fixed 1–16 MHz settings but
is intentionally conservative at lower speeds. For faster initialization
at 1 or 2 MHz, set 1000 or 2000. At sub-kHz speeds delays take much longer;
no claim of real-time performance at those settings or MAX speed is made.

## API / calling conventions

Call lcd_init first with decimal mode clear; keep it clear. Calls are
not reentrant. Use the normal hardware stack (allow at least 32 bytes for
this library plus application/interrupt needs). It uses 12 bytes of zero
page, no other RAM buffers, and approximately 0.45–0.8 KiB of code,
depending on configuration.

All public calls return **C clear on success, C set on error**.
Ordinary successful calls return A=0; read calls return the byte in A.
On error A is one of the symbols below. Check Carry, not N/Z. X and Y
are preserved except by lcd_init, lcd_puts and lcd_define_char.
All other flags except C are unspecified.

| Routine | Arguments and effects |
|---|---|
| lcd_init | Initializes the configured bus; clears DDRAM; normal increment mode, display on, cursor/blink off |
| lcd_wait_ready | Waits until ready; timed mode waits at least 2.5 ms at configured maximum |
| lcd_command | A = raw command; Function Set ($20–$3F) rejected; use lcd_set_mode |
| lcd_putc | A = character byte (including custom code 0) |
| lcd_puts | X/Y = low/high address of NUL-terminated string |
| lcd_goto | X = column, Y = row, both zero-based; bounds checked |
| lcd_clear | Clear DDRAM, return cursor/display to origin |
| lcd_home | Return home, reset display shift, preserve DDRAM |
| lcd_cursor_left / lcd_cursor_right | Move cursor one position |
| lcd_scroll_left / lcd_scroll_right | Shift visible display one position |
| lcd_display | A = bits D/C/B (4/2/1), 0–7 |
| lcd_entry | A = bits increment/shift (2/1), 0–3 |
| lcd_set_mode | A = 0 single 5×8, 1 two controller lines 5×8, 2 single 5×10 |
| lcd_define_char | A = slot index; X/Y = low/high glyph table address |
| lcd_read_status | A = busy flag (bit 7) and address (bits 0–6), no wait |
| lcd_read_data | A = data at current address; advances/decrements according to entry mode |

Error codes:
- `LCD_ERR_TIMEOUT = 1`: 4096 complete status reads found BF still set.
  The bus is restored to output with RW and E low; stop issuing operations
  and reinitialize or inspect wiring.
- `LCD_ERR_ARG = 2`: invalid mode, coordinate, glyph slot or command/control argument.
- `LCD_ERR_NO_RW = 3`: read attempted with LCD_RW=0.
- `LCD_ERR_WRAP = 4`: string or glyph source crosses $FFFF. String output
  before the error is not rolled back; glyph range is checked before writing.

The driver waits for completion after each command or data write. Busy
polling always consumes both nibbles of a four-bit read, including on timeout.
The raw command API is provided for operations not covered by shortcuts;
use lcd_set_mode for function set, because changing bus width dynamically is
not supported. Do not access the controller through a second driver at the same time.

### Addressing and mode changes

lcd_goto uses logical row mapping: 0=$00, 1=$40, 2=LCD_COLS,
3=$40+LCD_COLS in two-controller-line mode. A split 16×1 module uses
columns 0–7 at $00–$07 and 8–15 at $40–$47, selected with mode 1.
In single-line and tall mode only row zero is valid. String output follows
the hardware address counter, not a software terminal: explicitly position
at each new logical row (or split segment). Strings do not wrap logically.

lcd_set_mode changes N/F while keeping the configured bus width. It does
not clear the display, redraw text or reset CGRAM. To return from 5×10 to
two-line 5×8, explicitly select mode 1, then clear or position as desired.

### Custom glyphs

Use lcd_define_char with a pointer to 8 bytes for each 5×8 glyph (slots 0–7)
or 16 bytes for each 5×10 glyph (slots 0–3). Only low five bits of each
byte are used. In tall mode rows 0–9 are glyph rows, row 10 is the cursor
row, and rows 11–15 are unused; set the unused bytes to zero. Character
codes 0/1, 2/3, 4/5, 6/7 select the four slots; codes 8–15 mirror them.
5×8 character codes 8–15 mirror codes 0–7.

The helper selects increment/no shift and leaves the DDRAM cursor at address
zero. It does not preserve the previous entry mode or cursor position.
Print glyph code zero using lcd_putc, not lcd_puts (zero terminates strings).

## Verification and limitations

See `help/Examples/LCD/README.md` for seven runnable examples (six busy-polling and one write-only) and an optional
headless test script that compiles and runs the current CPU/VIA/LCD models.
The tests include strict timing, readback, both widths, custom characters,
split addressing, mode switches, shared VIA2 wiring, error checks and timeout.
The library does not drive graphical LCDs, I2C backpacks, unusual dual-E
modules, or arbitrary eight-bit data pin permutations. Physical HD44780
hardware and exact electrical timing have not been independently validated.
Check your module's oscillator timings and wiring before real hardware use.
