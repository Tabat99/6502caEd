"""Check compile-time rejection of invalid driver configurations."""
import pathlib
import subprocess
import sys

assembler, lib, work = map(pathlib.Path, sys.argv[1:])
assembler = assembler.resolve()
lib = lib.resolve()
template = (lib / "config.inc").read_text()
cases = [
    (".def LCD_WIDTH 4", ".def LCD_WIDTH 5", "LCD_WIDTH must be 4 or 8"),
    ("LCD_CLOCK_KHZ = 16000", "LCD_CLOCK_KHZ = 16001", "LCD clock must be 1..16000 kHz"),
    (".def LCD_ROWS 2", ".def LCD_ROWS 3", "LCD rows must be 1, 2 or 4"),
    ("LCD_ZP        = $60", "LCD_ZP        = $F8", "LCD zero-page workspace wraps"),
    ("LCD_RS        = $01", "LCD_RS        = $04", "LCD control masks overlap"),
    (".def LCD_RW $02", ".def LCD_RW 0", "Busy polling requires R/W wiring"),
    ("LCD_D7        = $80", "LCD_D7        = $40", "LCD data masks overlap"),
]
# Same data and control pins must be rejected: make all eight pins data,
# and share PA for controls. Use a dedicated combined replacement.
cases.append((".def LCD_WIDTH 4", ".def LCD_WIDTH 8", "LCD data and control pins overlap"))
for index, (old, new, expected) in enumerate(cases):
    assert old in template, old
    cfg = template.replace(old, new, 1)
    if index == len(cases) - 1:
        cfg = cfg.replace("LCD_CTRL      = LCD_VIA+0", "LCD_CTRL      = LCD_VIA+15")
        cfg = cfg.replace("LCD_CTRL_DDR  = LCD_VIA+2", "LCD_CTRL_DDR  = LCD_VIA+3")
    source = work / f"invalid-{index}.asm"
    binary = source.with_suffix(".bin")
    source.write_text('.cpu 6502\n'+cfg+'\n.org $C000\n.include "'+
                      (lib/"library.inc").as_posix()+'"\n')
    proc = subprocess.run([str(assembler), str(source), "--nolist", "-o", str(binary)],
                          capture_output=True, text=True)
    assert proc.returncode and expected in proc.stderr and not binary.exists(), (index, proc.stderr)
print(f"PASS: {len(cases)} invalid library configurations rejected")
