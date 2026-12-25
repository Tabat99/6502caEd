#!/usr/bin/env bash
# Headless verification against the project's actual assembler, CPU, VIA and LCD.
set -euo pipefail
here="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
examples="$(cd "$here/.." && pwd)"
root="$(cd "$here/../../../.." && pwd)"
src="$root/6502caEd"
tmp="$(mktemp -d "${TMPDIR:-/tmp}/caed-lcd-library.XXXXXX")"
trap 'rm -rf "$tmp"' EXIT
flags=()
if [[ "${LCD_TEST_SANITIZE:-0}" == 1 ]]; then
    flags=(-fsanitize=undefined -fno-sanitize-recover=all -g)
fi
if [[ -n "${ASSEMBLER:-}" ]]; then
    assembler="$ASSEMBLER"
else
    assembler="$tmp/assembler"
    "${CC:-cc}" -std=gnu11 -O2 -I "$src" -I "$src/core" \
        "$src/cli/main.c" "$src"/core/*.c -o "$assembler"
fi
bins=()
for name in lcd_01_4bit_text lcd_02_8bit_20x4 lcd_03_font_switch lcd_04_via2_split lcd_05_scroll_cursor lcd_06_reinit_errors lcd_07_write_only; do
    demo="$examples/$name.asm"
    bin="$tmp/$(basename "${demo%.asm}").bin"
    "$assembler" "$demo" --nolist -o "$bin"
    bins+=("$bin")
done
"${CC:-cc}" -std=gnu11 -O2 -Wall -Wextra "${flags[@]}" -I "$src/sim" \
    "$here/lcd_guest_test.c" "$src"/sim/{cpu,via,lcd,simprofile,simcfg,lcd_cfg,spi_cfg,sd}.c -o "$tmp/guest"
"$tmp/guest" "$examples" "${bins[@]}"
python3 "$here/check_config.py" "$assembler" "$root/help/Libraries/LCD/HD44780" "$tmp"
echo "LCD LIBRARY ALL PASS"
