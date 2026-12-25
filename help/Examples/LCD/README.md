# HD44780 library demonstrations and tests

These seven examples use the common
[HD44780 driver](../../Libraries/LCD/HD44780/README.md), not copied
driver routines. The older test_lcd_5x10.asm (if present) is independent.

Open a file in 6502caEd GTK, Assemble & Emulate, then Run (F5).
The embedded source-profile sets CPU, speed (2 MHz), VIA wiring, geometry
and strict LCD timing. Open the LCD panel or its pop-out window to see
the results. No SD card, ACIA or other host hardware is requested.
The programs deliberately loop after PASS/FAIL; use F6 to stop.

Examples 01–06 use busy-flag polling (LCD_POLL=1). Example 07 is the
dedicated write-only demonstration (LCD_RW=0, LCD_POLL=0); it keeps R/W
low and uses timed delays instead. All examples retain the startup delays
needed before the controller can be read.

| Program | Expected result |
|---|---|
| lcd_01_4bit_text.asm | HELLO 6502 / LCD 4-BIT READY, cursor/blink enabled; DDRAM readback and preserved unrelated VIA outputs |
| lcd_02_8bit_20x4.asm | ROW ONE, ROW TWO, ROW THREE, ROW FOUR; busy polling and DDRAM readback |
| lcd_03_font_switch.asm | Stage 1: 5×8 custom glyph and two lines; press a console key. Stage 2: four aliases of a 5×10 glyph on one line; press a key. Final: BACK TO 5x8 / TWO LINES |
| lcd_04_via2_split.asm | ABCDEFGHIJKLMNOP on split 16×1; arbitrary noncontiguous 4-bit data pins share VIA2 port A with control pins |
| lcd_05_scroll_cursor.asm | Stage 1: two alphabetic/numeric lines; press a key. Stage 2: shifted left two places; press a key. Stage 3: home, cursor at column 3 with blink; press a key. Final: SCROLL PASS |
| lcd_06_reinit_errors.asm | REINIT PASS / 4-BIT READY; rejects invalid modes, glyph slots and wrapping glyph pointer and reinitializes without hardware reset |
| lcd_07_write_only.asm | WRITE ONLY / TIMED DELAYS / R/W HELD LOW / 8-BIT READY; verifies no reads are attempted and read routines return LCD_ERR_NO_RW |

For interactive stages the terminal prints 1, 2 or 3. Focus the emulator
console and press one key at each requested stage. All tests report PASS or
FAIL in the console; the framebuffer results in the table can be inspected
visually. On FAIL, inspect $0F02 for the routine result or unexpected
byte captured at the failed assertion.

## Optional automated checks (full source checkout, Linux)

From the outer 6502caEd folder:

```bash
bash help/Examples/LCD/Validation/run_lcd_library_tests.sh
```

Dependencies: a C compiler and Python 3. The script builds the project CLI
and a small headless hardware runner in a temporary directory, or uses
`ASSEMBLER=/path/to/6502ca-cli` if provided. It parses all seven source profiles,
executes each assembled program at 2 MHz and 16 MHz, checks LCD memory,
visible output, modes and GPIO direction, verifies that each polling demo actually reads a busy flag that is set,
checks zero LCD reads in the write-only demo, tests forced busy flag
timeouts on both bus widths,
and checks invalid configuration diagnostics. No host hardware or disk
images are opened. Optional `LCD_TEST_SANITIZE=1` enables UBSan on the runner.
