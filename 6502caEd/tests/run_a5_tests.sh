#!/usr/bin/env bash
set -euo pipefail
project_dir="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
src="$project_dir/6502caEd"
tmp="$(mktemp -d "${TMPDIR:-/tmp}/6502caed-a5-tests.XXXXXX")"
trap 'rm -rf "$tmp"' EXIT
"${CC:-cc}" -std=gnu11 -O2 -I "$src" -I "$src/core" \
    "$src/cli/main.c" "$src"/core/*.c -o "$tmp/assembler"
"${CC:-cc}" -std=gnu11 -O2 -pthread -I "$src/core" -I "$src/sim" \
    "$project_dir/tests/a5_core_test.c" "$src"/sim/{sim,cpu,mem,via,acia,sd}.c -o "$tmp/core_test"
"$tmp/core_test"
python3 - "$tmp" <<'PY'
import pathlib, subprocess, sys
root = pathlib.Path(sys.argv[1])
def assemble(source, cpu="65c02", expected=None, error=None):
    inp, out = root/"case.asm", root/"case.bin"
    inp.write_text(source)
    if out.exists(): out.unlink()
    p = subprocess.run([str(root/"assembler"), str(inp), "--cpu", cpu,
                        "--nolist", "-o", str(out)], capture_output=True, timeout=10)
    if error:
        assert p.returncode == 1 and error.encode() in p.stderr, p.stderr[:500]
        assert not out.exists()
    else:
        assert p.returncode == 0, p.stderr[:500]
        image = out.read_bytes()
        assert image[0x8000:0x8000+len(expected)] == expected
        return image
assemble(".org $8000\nCOP #$12\nJSR ($1234,X)\n", "65816", bytes.fromhex("02 12 fc 34 12"))
assemble(".cpu 65816\n.org $8000\nREP #$20\nCOP #$12\n", "6502", bytes.fromhex("c2 20 02 12"))
source = ".org $8000\n"
expected = bytearray()
for bit in range(8):
    for name, base in [("RMB",7),("SMB",0x87),("BBR",15),("BBS",0x8f)]:
        if name.startswith("B"):
            source += f"{name}{bit} $10,target_{name}{bit}\ntarget_{name}{bit}:\n"
            expected.extend((base+16*bit,0x10,0))
        else:
            source += f"{name}{bit} $10\n"
            expected.extend((base+16*bit,0x10))
assemble(source, expected=expected)
for cpu in ["6502","65816"]:
    assemble(source,cpu,error="not available for selected CPU")
assemble(".org $8000\nBBR0 $100,target\ntarget: NOP\n",error="bit branch requires")
assemble(".org $8000\nBBS0 $10,target\n.res 200\ntarget: NOP\n",error="bit branch target out of range")
assemble(".org $FFFF\nEQUW $1234\n",error="crosses $FFFF")
assemble(".org $FFFF\n.res 2\n",error="crosses $FFFF")
assemble(".org $8000\n.res 65536\n",error=".res count must be")
assemble(".org $FFFF\nEQUB $34\nEQUB $12\n",error="crosses $FFFF")
image=assemble(".org $FFFF\nEQUB $34\n.org $0000\nEQUB $12\n",expected=b"")
assert image[-1]==0x34 and image[0]==0x12
assemble(".macro RECURSE\nRECURSE\nRECURSE\n.endmacro\n.org $8000\nRECURSE\n",error="macro expansion too deep")
assemble(".org $8000\n.repeat 65536\nNOP\nNOP\nNOP\nNOP\nNOP\n.endrepeat\n",error="preprocessor expansion limit")
assemble(".org $8000\nEQUB "+"("*10000+"1"+")"*10000+"\n",error="expression nesting limit")
assemble(".org $8000\nEQUB ((2+3)*4)\n",expected=b"\x14")
assemble(".cpu 65816\n.macro TESTMAC\nCOP #$12\n.endmacro\n.org $8000\nTESTMAC\n",expected=b"\x02\x12")
print("PASS: all 34 new opcode encodings, CPU gating, branch ranges, no silent wrap, parser limits and valid macro")
PY
