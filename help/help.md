---
title: "6502caEd Help"
---

*MJD 2026*

A 6502/65C02/65816 assembler and editor available in two interfaces: a GTK
graphical editor and a TUI (terminal) editor. Both share the same assembler core.

---

> **Developer examples and tests:** Commands and paths referring to `tests/`
> below require the archived development regression suite restored to its
> original project locations. They are not required to use the installed
> application.

## Introduction

The 6502caEd suite is designed for writing 6502-based assembly programs,
released for general use.

It consists of:

- **Core assembler** — command-line assembler, also used by both editors
- **TUI editor** — terminal-based editor with the assembler built in
- **GTK editor** — full graphical editor with the assembler built in

All three share the assembler core. Output agrees for the same source and
settings within the supported interface; the terminal editor still uses
the legacy 64 KiB assembly API.

The entire suite supports:

- 6502 instruction set
- 6502 undocumented instruction set (all encodings; unstable operations use a representative model)
- WDC 65C02 instruction set
- WDC 65816 instruction set

Both editors feature customisable colour coding for instructions, labels,
definitions, the memory viewer, and assembler output.

---

## Getting Started

### Opening a File

**GTK:** Use **File → Open** (Ctrl+O) or drag a file onto the editor window. In the Open dialog, use Ctrl-click or Shift-click to select multiple source files; each opens in its own tab. An already-open file is focused rather than duplicated. The first new file can reuse an empty, unmodified untitled tab.
Recent files are listed under **File → Open Recent**. Choose **Clear history** below the divider and confirm to remove all recent entries (Cancel leaves history unchanged). Right-click an individual entry and choose **Clear from history** to remove just that entry immediately, without confirmation. Neither action deletes files on disk or closes open tabs.

**TUI:** Press **F10** to open the menu bar, navigate to **File → Open**, or
press **Ctrl+O** directly.

### Your First Assembly

Create a new file (**Ctrl+N**) and write some code. The `.cpu` directive
selects the target processor (`6502`, `6502u`, `65c02`, or `65816`):

```asm
    .cpu 6502
    .org $0800

start:
    LDA #$01
    STA $00
    BRK
```

Press **F5** to check for errors, or **F9** to assemble and produce a binary.
Errors and warnings appear in the Problems panel.

### Saving

- **Ctrl+S** — Save
- **Ctrl+Shift+S** — Save As

---

## The GTK Editor

The GTK editor is the full graphical interface. It supports multiple tabs,
syntax highlighting, find/replace with scope, a memory viewer, an include
manager, and code folding.

### Window Layout

- **Menu bar** — File, Edit, View, Assembly, Preferences, Help
- **Tab bar** — one tab per open file; click × to close
- **Editor area** — main editing area with line numbers and syntax colouring
- **Problems panel** — shows assembler errors and warnings (toggle with **F8**)

### Tabs

Open multiple files simultaneously using tabs. Switch between them by clicking
the tab labels. Each tab maintains its own undo history, fold state, and cursor
position.

The GTK tab strip wraps onto additional rows when the window is too narrow.
Long names are shortened visually (hover over a tab to see its full path),
a blue underline marks the selected tab, and a bullet (•) marks unsaved changes.
If many tabs are open, scroll the tab strip vertically; it uses at most roughly
one third of the window height, without forcing fullscreen mode.

- Click **+** at the right to create a new tab, or the small **×** on a tab to close it.
- Drag a tab's filename onto another tab to change its order. The new order
  is used when restoring the session.
- Right-click a named tab and choose **Open Containing Folder** to open its
  directory without switching to it.

**File → Tabs** contains:

| Command | Purpose |
|---|---|
| Close Current (Ctrl+W) | Close the selected tab. |
| Close All to Left / Right | Close tabs before or after the selected tab. |
| Close All but Current | Keep only the selected tab. |
| Close All | Close every tab, leaving an empty untitled tab. |
| Reopen Closed Tab (Ctrl+Shift+T) | Reopen the most recently closed file and restore its cursor position. |

Closing modified tabs asks whether to Save, Discard or Cancel. Group closes
ask for all decisions before removing tabs; cancelling leaves every tab open,
though any saves already approved remain saved. A failed or cancelled Save As
also leaves the tabs open. Close a tab's Memory Viewer before closing that tab.
Up to 16 file-backed closures are remembered for the current application
session; reopening reads the saved file from disk, not discarded edits.

When you click an entry in the Problems panel, the editor automatically switches
to the correct tab (or opens the file if not already open) and jumps to the
relevant line.

### Syntax Highlighting

The editor colours code automatically:

- **Instructions** — highlighted in the instruction colour
- **Directives** — `.org`, `.byte`, `.macro`, `.pragma`, `.halt` etc.
- **Labels** — definitions and references
- **Comments** — `;` or `//` to end of line
- **Numbers** — decimal, `$hex`, `&hex`, `%binary`
- **Strings** — double-quoted

Colours are customisable via the `.colours` config file (see [Configuration Files](#configuration-files)).

### Live Error Checking

Both editors run a background assembly check as you type. Errors and warnings
appear as inline underlines and in the Problems panel within 50 ms of you
stopping typing. The line currently being edited is suppressed to avoid false
errors mid-keystroke; errors reappear as soon as the cursor moves off that line.

### Zoom

- **Ctrl++** or **Ctrl+=** — Zoom in
- **Ctrl+-** — Zoom out
- **Ctrl+0** — Reset zoom

Hold **Ctrl** and scroll the mouse wheel to zoom.

### Dark and Light Mode

Toggle between dark and light themes with **Ctrl+Shift+L** or via
**Preferences → Dark mode**.

---

## The TUI Editor

The TUI editor runs entirely in the terminal using ncurses. Launched with:

```
6502caEd [filename]
```

### Navigation

- **F1** — Open the menu bar
- **Arrow keys** — Move cursor
- **Ctrl+Arrow** — Move by word
- **Home / End** — Start/end of line
- **Ctrl+Home / Ctrl+End** — Start/end of file
- **Page Up / Page Down** — Scroll by page

### Status Bar

The bottom of the screen shows the current file name, line/column position,
and status messages (errors, save confirmations, search results).

---

## Editing

### Selection

Click and drag, or hold **Shift** and press arrow keys, to select text.
**Backspace**, **Delete**, or typing any character while a selection is active
replaces the selection — standard editor behaviour.

### Undo and Redo

- **Ctrl+Z** — Undo
- **Ctrl+Y** (or **Ctrl+Shift+Z** in GTK) — Redo

Undo history is maintained per file and persists while the file is open.

### Cut, Copy, Paste

- **Ctrl+X** — Cut selection
- **Ctrl+C** — Copy selection
- **Ctrl+V** — Paste

Right-clicking in the GTK editor shows a context menu with Cut, Copy,
Copy without Comments, and Paste. These work correctly with the current
text selection.

### Comments

Toggle line comments with:

- **GTK:** Ctrl+/ (toggles the comment marker on the current or selected lines)
- **TUI:** Ctrl+K, then C to comment or U to uncomment

The comment marker (`;` or `//`) is configurable in
**Preferences → Comment marker**.

### Comment Alignment

When **Keep comment column aligned** is enabled, inline comments are
automatically aligned to a fixed column. The target column is set via
**Preferences → Comment align column** (default: column 40).

### Auto Indent

When enabled (**Preferences → Auto indent**, Ctrl+Shift+I), pressing Enter
automatically indents the new line to match the current line's indentation.

### Tab Width

Set the tab stop width via **Preferences → Tab width** (Ctrl+Alt+T).

### Format Layout

**Edit → Format layout** re-formats the current file: aligns operands,
normalises spacing, and optionally aligns comments.

### Case Conversion

**Edit → Auto formatter → Upper case / Lower case** converts the selected
text or current line to upper or lower case.

### Duplicate Line Removal

**Edit → Remove duplicate lines** removes any lines that are exact duplicates
of earlier lines in the file.

### Unicode Replacement

**Edit → Replace common Unicode** replaces typographic characters (smart
quotes, dashes, etc.) with their ASCII equivalents.

---

## Assembly

### Checking vs Assembling

There are two assembly actions:

- **F5 — Check:** runs the full assembler pipeline, reports all errors and
  warnings, but writes no binary output. Use this while editing to validate
  your code quickly.

- **F9 — Assemble:** runs the full assembler pipeline and, on success, offers
  to save the binary output.

### Project Assembly (GTK, multiple tabs)

When more than one file is open, pressing **F9** presents a choice:

- **Assemble Project** — finds the project root file (the file that includes
  all others, even if it is not currently open as a tab) and assembles from
  there. This is the correct choice for multi-file projects.
- **Assemble This Tab** — assembles only the current tab's content, ignoring
  other files.

The project root is located automatically using the Include Manager's root
detection (see [Include Manager](#include-manager)).

### Errors and Warnings

Errors prevent binary output. Warnings are informational and do not stop
assembly. Both appear in the Problems panel (**F8**) and as inline underlines
in the editor. Diagnostic highlighting uses the original source position, including
inside conditional expressions after define substitution. Missing tokens at
the end of a line retain the gutter marker without colouring the next line.

Clicking an entry in the Problems panel jumps directly to the relevant line,
switching tabs or opening the file if necessary.

### Binary Output

After successful assembly, you are prompted to save the binary:

- **Assembled range** — only the bytes that were written
- **Specify range** — enter a custom start/end address
- **Entire 64KB** — the full 64KB address space
- **16K page** — a 16KB region (shown when applicable)

The default binary extension is configurable via
**Assembly → Default extensions → Binary extension**.

### 65816 banked assembly core (P10h.1)

The new C API `asm_assemble_image` accepts a preprocessed 65816 source and
produces a sparse image covering `$000000`–`$FFFFFF`. Its legacy counterpart,
`asm_assemble`, still produces a 64 KiB buffer. The CLI uses the sparse API (P10h.2), as do GTK assembly, binary export and Memory Viewer (P10h.3). GTK Memory Map also supports all 256 banks (P10h.4). GTK Assemble & Emulate and Reload ROM also accept sparse 24-bit images (P10h.5). Banked TUI assembly remains limited to the legacy interface.

Banked-source rules for the CLI and callers of the new API:

- Use a separate `.org $018000` (or `ORG` / `*=`) to select an absolute
  24-bit address. Start a new origin before emitting across a bank boundary.
  Labels must be inside the selected bank and separate from origin directives.
- Labels and anonymous labels retain their entire address; listings and
  exported symbol files display six hexadecimal digits.
- Where available, a memory operand resolving above $FFFF selects absolute
  long or absolute long,X automatically. Unsupported long modes are errors.
  Explicit masking (e.g. `label & $FFFF`) selects a 16-bit address; the
  programmer is responsible for the runtime data bank.
- Short JMP/JSR and relative branches (including BRL/PER) require a target in
  the same program bank. Use full 24-bit target expressions or labels in
  nonzero banks, JML/JSL for inter-bank transfers, and RTL to return from JSL.
  Relative offsets wrap within the program bank; emitted instructions must
  not cross its physical end.
- Layout expressions (origin, reserve/alignment counts, binary import offsets
  and lengths) must resolve at their declaration, as must REP/SEP operands
  needed for width tracking. This applies to all CPU families. EQU constants
  in instruction/data operands may refer forward to other EQU constants or
  address labels; circular dependencies are diagnosed.
- Only banks receiving bytes are allocated. Each allocated bank contains
  64 KiB of data plus two 64 KiB byte masks (written and explicit).
  Unallocated banks read as zero/unwritten. Guard and overlap tracking use
  full addresses.
- 6502 and 65C02 retain 16-bit output addressing.

For C callers: initialize an `asm_image_t` with zeroes or `asm_image_init`,
call `asm_assemble_image`, inspect its inclusive ranges and `has_bytes`
flag and use `asm_image_read`. Release with `asm_image_free`. Failed
assemblies clear the image. Calls must be serialized as with the legacy
assembler. The older parse-only helper is not the banked assembly API.

Automated verification: `bash tests/run_p10h1_tests.sh` from the source root.

### Output file protection (P10h.6)

The CLI and GTK assembly retain the main source, expanded include files
(including nested includes) and imported binary paths from the successful
assembly. Saving a binary over one of these inputs is rejected, including
existing hard-link or symbolic-link aliases. CLI listing and symbol file
destinations are checked too. Assembly errors do not truncate existing
listing or symbol files. This protects against accidental overwrite of
assembly inputs; it does not restrict deliberate exports to other files or
provide a filesystem sandbox.

CLI source and include files must be readable regular files; the assembler
rejects disk-loaded source files larger than 16 MiB (the existing preprocessor expansion
limit). Binary imports also require regular files and reject overlong
filenames, failed seeks and incomplete reads rather than assembling a
partial or unintended file.

### 65816 CLI binary export (P10h.2)

Use the command-line assembler `6502ca-cli` with the 65816 selected
(`.cpu 65816`, source comment-profile CPU, or `--cpu 65816`).

| Option | Raw binary layout |
| --- | --- |
| Default | From bank 0 to the end of the last occupied bank; at least 64 KiB |
| `--start expr --end expr` | Inclusive physical addresses; labels and expressions are accepted |
| `--assembled` | First through last emitted byte; requires at least one byte |
| `--full` | Full address space: 16 MiB for the 65816, 64 KiB for the 6502/65C02 |
| `--bank number` | One complete 64 KiB bank; 65816 only, numbers 0–255 |

If only `--start` is supplied, the end defaults to the end of the last
occupied bank, or the bank containing the selected start if higher.
If only `--end` is supplied, the start is zero.
The three named modes are mutually exclusive and cannot be combined with
explicit start/end options. Holes and unwritten banks are zero-filled
without allocating a flat 16 MiB image. Raw binaries do not include a
load address; offset zero corresponds to the selected start and the
CLI prints the address range. It warns if the selected output omits
any emitted bytes. Completely empty banks can be exported explicitly.
Listing and symbol addresses use six hex digits for 65816.

Examples (from the source root, using the installed CLI):

```sh
6502ca-cli tests/asm/test_p10h2_banked.asm --nolist -o all.bin
6502ca-cli tests/asm/test_p10h2_banked.asm --nolist --bank 1 -o bank1.bin
6502ca-cli tests/asm/test_p10h2_banked.asm --nolist --start '$018000' --end '$018000' -o routine.bin
```

Expected sizes: 192 KiB, 64 KiB and one byte (`6B`), respectively.
Bank numbers accept decimal or hexadecimal using `$`, `&` or `0x`
prefixes; quote dollar-prefixed values in POSIX shells.
Existing bank-zero programs retain their 64 KiB default output. Protection
directives (`.halt`, `.alert`) are active in the CLI. Choose output files
distinct from source and include files; existing outputs may be replaced.
A write failure may leave incomplete binary output.

Automated verification: `bash tests/run_p10h2_tests.sh`.
GTK Save Binary now also accepts 24-bit ranges for 65816: assembled range, specified inclusive range, all 16 MiB, bank 00 only (64 KiB), or 16 KiB from the assembly start (clamped at the address-space end). Holes export as zeroes. Selecting a shorter range intentionally omits bytes outside it. Use hexadecimal addresses (e.g. `018000` or `01:8000`). GTK Assemble & Emulate loads all written banks directly from the assembled image; exporting a binary is not required.

### Memory Viewer

After assembly, **Assembly → Memory Viewer** (Ctrl+M) opens a hex viewer
showing the assembled memory image for that source tab. For 65816, all 256 banks are selectable; for 6502/65C02 the viewer remains 64 KiB. See the Memory Viewer section below for navigation and editing.

### Allow Undocumented Opcodes

**Assembly → Allow undocumented opcodes** enables support for undocumented
6502 instructions (e.g. LAX, SAX, DCP). Disabled by default. Changing the option refreshes the editor assembly checks automatically; the 6502 disassembler also honours the option. All 256 NMOS encodings are recognised by the simulator and (with the option enabled) disassembler. The assembler supports ANC, ANC2, ALR, ARR, XAA, AXS, AHX, TAS, SHY, SHX, LAS, USBC and JAM/KIL in addition to the existing families and canonical unofficial NOP forms. Use EQUB for alternate encodings without a distinct mnemonic. Unstable operations use a deterministic representative model, not chip-specific electrical behaviour. XAA uses an internal $EE mask; immediate LAX loads its operand. Masked stores model high-byte corruption when crossing a page. The shared 65C02 core follows WDC W65C02S reserved NOP lengths and nominal cycles; other CMOS variants can differ.

A source comment-profile can explicitly set `cpu = 6502` and `allow_undoc = 1` (enable) or `0` (disable). It overrides the menu preference during assembly and initial emulation. The key is invalid for CMOS 65C02 and 65816, even with value 0; omit it for these CPUs. See **Help → Source Profile Guide**.

### Jump to Definition

Place the cursor on a label and press **Ctrl+F12** to jump to where that label
is defined.

### Find References

Place the cursor on a label and press **Shift+F11** (GTK) or **Ctrl+F11** (TUI)
to list all references to that label in the current file.

### Jump History

- **F12** — Jump forward in navigation history
- **Shift+F12** — Jump back in navigation history

---

## Include Manager

**Assembly → Includes Manager** (Ctrl+I) shows the complete include tree for
the current project — all files brought in via `.include` directives, their
nesting relationships, and whether each file is currently open in the editor.

### Root Detection

The include manager automatically finds the project root file. It first checks
open tabs, then scans sibling `.asm`/`.s` files on disk to find which file
includes the current one. This means the tree is correctly rooted on
`os_init.asm` (for example) even if that file is not open as a tab.

### Opening Files

Double-clicking any file in the tree opens it in the editor. If the file is
already open in a tab, that tab is activated instead of opening a duplicate.

### Open File Highlighting

Files that are currently open as tabs are highlighted in the tree so you can
see at a glance which project files you have loaded.

---

## Find and Replace

Open the find bar with **Ctrl+F** (Find) or **Ctrl+H** (Find and Replace).

### Scope

The find bar includes a **scope selector** that controls which files are searched:

| Scope | Description |
|-------|-------------|
| **This Tab** | Search only the currently active editor tab |
| **All Tabs** | Search across every open tab |
| **All Linked Files** | Search the current file and all files reachable via `.include` from the project root |

The scope selector applies to both Find (Prev/Next) and Replace All.

- **Find with scope > This Tab:** when the search reaches the end of the
  current tab, it continues automatically in the next tab.
- **Replace All with All Linked Files:** files that are open as tabs are
  modified in their live buffers; files not open are modified on disk directly.

### Find Options

- **Match case** — toggles case-sensitive matching
- **Prev / Next** — step through matches
- **Enter** — find next; **Shift+Enter** — find previous

### Replace

- **Replace** — replace the current match and advance
- **Replace All** — replace all matches in the current scope

---

## Memory Map

After a successful assembly, click **Memory Map** in the GTK assembly listing.
The map shows the immutable assembly snapshot (not live simulator RAM or
later Memory Viewer edits). The 6502/65C02 show one 64 KiB map; 65816 shows
an overview of all 256 banks plus a detailed map of the selected bank.

### Banks and detailed map

- For 65816, click a bank in the 16×16 overview or choose it from the bank
  drop-down. Every bank is selectable, including empty banks. The first
  occupied bank is selected initially.
- The detailed map displays 256 rows of 256 bytes (one row per page).
  Addresses are four hexadecimal digits for 6502/65C02 and six for 65816.
- **Blue** — bytes marked explicit by the assembler (code/data after an
  origin); **Amber** — other emitted bytes, such as `.res` fill or bytes
  emitted before the first origin; **Dark** — unwritten. An explicit zero
  byte is blue, not empty. A bank with any explicit byte is blue in the
  overview; a bank containing only other emitted bytes is amber.
  These colours use the assembler's written/explicit masks. When a later
  emission overwrites an address, the colour reflects the final emission;
  for example, a later `.res` fill replaces an earlier blue code/data byte
  with amber. They do not classify contents as executable ROM or RAM.
- Click an address in the detailed grid or enter a hexadecimal address and
  press Enter. The selection shows the byte value and category. A 65816
  address may be entered as `018000` or `01:8000`.

### Usage and range table

The summary shows occupied banks, written bytes, explicit versus other
emitted bytes, percentage of the CPU address space used, and contiguous
physical ranges. The bank summary shows the same byte categories for the
selected 64 KiB bank. Counts include reservations/fill and explicitly
written zeroes, but not holes between ranges.

The range table lists inclusive start/end addresses and byte counts within
the selected bank (up to the first 256 ranges). Counts remain exact even
if the list is capped. Adjacent written addresses across a bank boundary
count as one physical range overall, but appear separately in each bank.

### Open in Memory Viewer

Click **Open in Memory Viewer** to inspect the selected address in an
independent, read-only viewer of that exact assembly snapshot. It remains
valid if you close the listing, change tabs, reassemble or close the source.
The normal **Assembly → Memory Viewer** (Ctrl+M) is still editable and
belongs to the active source tab.

Multi-bank assembly can be mapped, exported or loaded into the emulator.

---

## Directives Reference

Directives are case-insensitive. The leading `.` is optional for most.

### Origin and CPU

| Directive | Description |
|-----------|-------------|
| `.cpu 6502` | Select NMOS 6502 CPU type. |
| `.cpu 6502u` | Select NMOS 6502 with undocumented instructions. |
| `.cpu 65c02` | Select CMOS 65C02 CPU type. |
| `.cpu 65816` | Select CMOS 65816 (aka `65c816`) type. |
| `.longa on/off` | 16-bit / 8-bit accumulator immediate mode (65816 only). |
| `.longi on/off` | 16-bit / 8-bit index register immediate mode (65816 only). |
| `.org $addr` | Set the program counter to `$addr`. Also `*=` or `.pc=`. |

### Data

| Directive | Example | Description |
|-----------|---------|-------------|
| `.byte` | `.byte $01, $02, "hello"` | Define one or more bytes. Accepts numbers, strings, expressions. |
| `.word` | `.word $1234, label` | Define 16-bit little-endian words. |
| `.dword` | `.dword $12345678` | Define 32-bit little-endian doublewords. |
| `.res` | `.res 256, $00` | Reserve N bytes, filled with optional value (default 0). |
| `.align` | `.align 256` | Advance PC to the next multiple of N. |
| `.incbin` | `.incbin "file.bin"` | Include raw binary file. Optional offset and length: `.incbin "f.bin", 0, 128` |

### Guard Directives

Guard directives let you define address ranges that trigger an error or
warning when the assembler tries to write a byte there. This is useful for
catching accidental writes into reserved or ROM-mapped regions.

```asm
.halt  $C000-$CFFF "write to OS ROM: $%s"
.alert $0200-$02FF "caution: write to page 2: $%s"
.unhalt  $C000         ; remove the halt guard starting at $C000
.unalert $0200         ; remove the alert guard starting at $0200
```

- **`.halt`** — emits an **error** (halts assembly) if a byte is written to
  the specified range
- **`.alert`** — emits a **warning** (assembly continues) if a byte is written
  to the specified range
- **`.unhalt` / `.unalert`** — remove a guard by its start address (either
  keyword removes either type)

The address range is `start-end` (inclusive). A single address with no `-end`
guards a single byte.

**Message format specifiers:**

| Specifier | Expands to |
|-----------|------------|
| `%s` | 4-digit hex of the actual write address |
| `%r` | Range as `XXXX-YYYY` |

Guards only fire during an explicit **F5 check** or **F9 assemble** — they are
silent during the live background syntax check. Each guard range emits at most
5 diagnostics before suppressing further hits with a `...` message.

### Include Guards

Use `.pragma once` at the top of any file that may be included more than once.
The preprocessor ensures the file's content is only assembled once per build,
no matter how many times it appears in `.include` chains:

```asm
; definitions.asm
.pragma once

MY_CONST = $1234
OTHER    = $5678
```

This is the preferred alternative to the `.ifndef` / `.def` / `.endif` guard
pattern, which causes the editor to grey out the file contents. `.pragma once`
has no visual side-effects.

`#pragma once` (C-style prefix) is also accepted.

### Symbols

```asm
NAME = value        ; define a constant (EQU-style)
NAME .= value       ; define only if not already defined
```

For instruction/data operands, forward constant chains and references to
later address labels are supported:

```asm
answer = base + 2
base = 40
LDA #answer
```

Constants are resolved against the converged layout in their declaration scope.
Circular definitions, undefined references, duplicate symbols and excessive
dependency depth produce errors. Values must be in the range 0..$FFFFFF.
Layout-changing operands such as `.org`, `.res`, `.align` and binary-import
offsets/lengths still require values known at the point of use; the assembler
does not solve circular address/size equations.

The current program counter can be captured as a symbol:

```asm
block_start = *     ; * = current PC
block_end   = *
block_size  = block_end - block_start
```

### Definitions (Preprocessor Symbols)

Preprocessor symbols are handled before assembly and used mainly to drive
conditional assembly. For compatibility, a numeric definition also emits an
assembler-visible constant (`NAME = value`).
Both `#` and `.` prefixes work identically for all preprocessor directives,
and all keywords are case-insensitive.

```asm
.def NAME value      ; define NAME with a text value
.def NAME            ; define NAME with value 1 (true flag)
#def NAME value      ; identical — # and . are interchangeable

.define NAME value   ; longer spelling, same effect
#define NAME value   ; identical

.undef NAME          ; remove a definition
#undef NAME          ; identical
```

Notes:
- `cpu` is a reserved name — use `.cpu` to set it, not `.def cpu`.
- Redefining the same name is an error; the first definition wins.
- `.undef` removes the preprocessor definition for later conditionals and
  `$NAME` substitutions, not the assembler-visible constant. Use unique names
  rather than redefining an assembler constant after `.undef`.
- Preprocessor definitions are processed in source order, including those in
  invoked macros and included files.
- A `.def` without a value defaults to `1`.

### Conditionals

All conditional directives accept either a `.` or `#` prefix. All keywords
are case-insensitive.

#### Existence tests

```asm
.ifdef  NAME         ; assemble block if NAME has been .def'd
.ifndef NAME         ; assemble block if NAME has NOT been .def'd
```

#### Expression test

```asm
.if expression       ; assemble block if expression evaluates to non-zero
```

#### Chaining and else

```asm
.elif  expression    ; else-if
.else                ; unconditional else branch
```

#### Closing

```asm
.endif               ; end the conditional block
```

#### Full example

```asm
.def PLATFORM 2
.def DEBUG

.ifdef DEBUG
    nop             ; only assembled when DEBUG is defined
.endif

.if PLATFORM == 1
    lda #$01
.elif PLATFORM == 2
    lda #$02
.else
    lda #$FF
.endif
```

#### Rules and errors

- `.elif` / `.else` after a `.else` is an error.
- `.elif` / `.else` / `.endif` with no matching `.if` is an error.
- Nesting is supported up to 64 levels.

### Conditional Expressions

`.if` and `.elif` evaluate a full numeric expression.

#### `defined()` function

```asm
.if defined(NAME)    ; 1 if NAME has been .def'd, 0 otherwise
.if !defined(NAME)   ; inverse
```

#### Operators (highest precedence first)

| Operator | Description |
|----------|-------------|
| `!` `~` `-` `+` | Unary logical NOT, bitwise NOT, negate, identity |
| `<` `>` | Unary low byte / high byte |
| `*` `/` `%` | Multiply, divide, modulo |
| `+` `-` | Add, subtract |
| `<<` `>>` | Shift left, shift right |
| `&` | Bitwise AND |
| `^` | Bitwise XOR |
| `\|` | Bitwise OR |
| `==` `!=` `<` `>` `<=` `>=` | Comparison (result 0 or 1) |
| `&&` | Logical AND |
| `\|\|` | Logical OR |

Natural-language aliases: `.or`, `.and`, `.not` (also without dot).

#### CPU type in conditionals

| `.cpu` setting | `cpu` value |
|----------------|-------------|
| `6502` | `6502` |
| `6502u` | `6502u` |
| `65c02` | `6503` |
| `65816` | `65816` |

```asm
.cpu 65c02
.if cpu == 6503      ; 65C02 uses numeric value 6503
    stz $00
.endif
```

### Procedures and Scopes

```asm
.proc name          ; begin procedure — labels inside are local to name
    local_label:    ; accessible as name::local_label from outside
.endproc

.scope name         ; select an enclosing namespace for @local labels
.endscope
```

### Local Labels

Labels beginning with `@` are local to the surrounding `.proc`, nearest
named `.scope`, or the preceding global label. Leaving a nested scope
restores the enclosing local-label context. Ordinary labels in a procedure
can be referenced externally as `procedure::label`; ordinary labels in a
named scope outside a procedure remain global.

```asm
.proc myroutine
@loop:
    DEX
    BNE @loop
.endproc
```

### Macros

```asm
.macro MYMACRO arg1, arg2
    LDA arg1
    STA arg2
.endmacro

    MYMACRO $10, $20    ; invoke macro
```

### Repeat

```asm
.repeat 4
    NOP
.endrepeat
```

Repeats the enclosed block N times (N must be a resolved preprocessor integer,
0–65536). Repeats may be nested and may invoke macros. Each iteration is
preprocessed in source order; a zero-count repeat does not read its includes.
Macro bodies are processed when called, not when defined. Conditionals and
macro/repeat blocks must be balanced within their file or expanded body.

### Include

```asm
.include "filename.asm"     ; include relative to the current file's directory
```

Includes another source file. The path is resolved relative to the directory
of the **current** file.

```asm
.includeroot "directory/"   ; set the root include search directory (root file only)
```

`.includeroot` sets a base directory that subsequent `.include` directives will
search when the path has no directory separator. May only appear in the root file.

For multi-file projects, place `.pragma once` at the top of each included file
so it is safe to include from multiple places without double-assembling:

```asm
; io.asm
.pragma once
.include "definitions.asm"

; ... io routines ...
```

Binary imports (`.incbin "file.bin", offset, length`) also resolve
relative to the current source file. The offset and length must be
nonnegative resolved integers within the file; excess arguments or invalid
slices are rejected. A reserve fill must be a byte (0–255).
Includes are expanded only when their directive is active. For example:

```asm
.if cpu == 6502
    .include "nmos.asm"
.else
    .include "other.asm"
.endif
```

Only the selected file needs to exist. Both `#include` and `.include` work.
An include within a macro is resolved relative to the **invoking** file.
Errors in included source identify that file and line; errors in generated
macro statements identify the invocation line. `.pragma once` takes effect
only when it is reached in an active branch. In maintainable sources, keep
conditionals balanced in each file rather than spanning an include boundary.

### Assertions and Diagnostics

```asm
.assert condition, "message"    ; halt assembly with message if condition is false
.assert condition, warning, "message" ; warn if condition is false
.error "message"                ; always emit an error
.warning "message"              ; always emit a warning
```

---

## Expression Syntax

Expressions can appear anywhere a value is expected.

### Number Literals

| Format | Example | Notes |
|--------|---------|-------|
| Decimal | `255` | Plain integer |
| Hex | `$FF` or `&FF` | Both forms accepted |
| Binary | `%11001100` | |
| Character | `'A'` | ASCII value of character |

### Operators

| Operator | Description |
|----------|-------------|
| `+` `-` `*` `/` | Arithmetic |
| `%` | Modulo |
| `<<` `>>` | Bit shift left / right |
| `&` `\|` `^` | Bitwise AND, OR, XOR |
| `~` | Bitwise NOT (unary) |
| `==` `!=` `<` `>` `<=` `>=` | Comparison (result is 0 or 1) |
| `&&` `\|\|` `!` | Logical AND, OR, NOT |
| `(` `)` | Grouping |

### Special Symbols

| Symbol | Description |
|--------|-------------|
| `*` or `.` | Current program counter |
| `<expr` | Low byte of expression (bits 0–7) |
| `>expr` | High byte of expression (bits 8–15) |
| `.lobyte(expr)` | Low byte of expression |
| `.hibyte(expr)` | High byte of expression |
| `.bankbyte(expr)` | Bank byte (bits 16–23) |

### Examples

```asm
block_start = *             ; capture current PC
LDA #<address               ; low byte of address
LDA #>address               ; high byte of address
LDA #(end-start)            ; length of a region
patch_target = * + 1        ; address of next instruction's operand byte
```

---

## Addressing Modes

### 6502 Modes

| Mode | Syntax | Example |
|------|--------|---------|
| Implied | — | `CLC` |
| Accumulator | `A` | `LSR A` or just `LSR` |
| Immediate | `#value` | `LDA #$FF` |
| Zero page | `$addr` (0..255) | `LDA $10` |
| Zero page, X | `$addr,X` | `LDA $10,X` |
| Zero page, Y | `$addr,Y` | `LDX $10,Y` |
| Absolute | `$addr` (256+) | `LDA $1000` |
| Absolute, X | `$addr,X` | `LDA $1000,X` |
| Absolute, Y | `$addr,Y` | `LDA $1000,Y` |
| Indirect | `($addr)` | `JMP ($FFFC)` |
| (Indirect, X) | `($addr,X)` | `LDA ($10,X)` |
| (Indirect), Y | `($addr),Y` | `LDA ($10),Y` |
| Relative | label | `BNE loop` |

### 65C02 Additional Modes

| Mode | Syntax | Example |
|------|--------|---------|
| Zero page indirect | `($addr)` | `LDA ($10)` |
| Absolute indexed indirect | `($addr,X)` | `JMP ($1000,X)` |
| Relative (always) | label | `BRA target` |

### 65816 Additional Modes

| Mode | Syntax | Example | Notes |
|------|--------|---------|-------|
| Absolute long | `$AABBCC` | `LDA $018000` | 24-bit address |
| Absolute long, X | `$AABBCC,X` | `LDA $018000,X` | |
| Direct page indirect long | `[$dp]` | `LDA [$20]` | |
| Direct page indirect long, Y | `[$dp],Y` | `LDA [$20],Y` | |
| Stack relative | `offset,S` | `LDA 3,S` | |
| Stack relative indirect, Y | `(offset,S),Y` | `LDA (3,S),Y` | |
| Long relative | label | `BRL target` | 16-bit relative |
| Block move | `src,dst` | `MVN $01,$02` | Integer bank numbers 0–255 |

---

## 65816 Support

Enable 65816 mode with `.cpu 65816`. The 65816 is fully backwards-compatible
with 6502 and 65C02.

### Native Mode

```asm
    CLC
    XCE             ; switch to native mode
    REP #$30        ; 16-bit accumulator and index registers
```

### Register Width

| Instruction | Effect |
|-------------|--------|
| `REP #$20` | M=0 — accumulator is 16-bit |
| `SEP #$20` | M=1 — accumulator is 8-bit (default) |
| `REP #$10` | X=0 — index registers are 16-bit |
| `SEP #$10` | X=1 — index registers are 8-bit (default) |
| `REP #$30` | Both 16-bit |
| `SEP #$30` | Both 8-bit |

The assembler tracks `REP`/`SEP` integer expressions and source-order
`CLC`/`SEC` followed by `XCE`. At reset it assumes emulation mode, where
REP cannot widen registers. Define mask constants before use. For example:

```asm
    WIDE = $30
    CLC
    XCE
    REP #WIDE
    LDA #$1234
    SEC
    XCE
    LDA #$12
```

This is source-order tracking, not control-flow analysis. Use `.longa on/off`
and `.longi on/off` to assert runtime widths after control-flow joins, calls,
or status changes that cannot be inferred (such as PLP). Unknown immediate
widths after ambiguous mode/status changes produce an error rather than silently
emitting the wrong number of bytes. A directive enabling a 16-bit width also
asserts native mode; it does not change the CPU at runtime.

`BRK #$42` explicitly emits the two-byte BRK/signature instruction on all CPUs.
Bare `BRK` continues to emit one byte for existing programs; supply a padding
or signature byte manually if needed. The disassembler presents both bytes
because RTI resumes after the signature. BRL and PER accept any 16-bit target
within the current program bank, including bank-offset wraparound.

### Long Addressing

```asm
    LDA $018000         ; 24-bit address: bank 1, offset $8000
    JSL $019000         ; call subroutine in bank 1
    RTL                 ; return from long subroutine
    BRL far_label       ; ±32KB relative branch
```

### Block Move

```asm
    CLC
    XCE
    REP #$30
    LDA #$00FF          ; count-1
    LDX #$2000          ; source offset
    LDY #$1000          ; destination offset
    MVN $02,$01         ; move bank $02 → bank $01
```

---

## Code Folding

Code folding hides blocks of comment lines or macro definitions, replacing
them with a summary line. The file is always saved in fully unfolded form.

### What Can Be Folded

- **Comment blocks** — consecutive comment-only lines (`;` or `//`)
- **Macro definitions** — from `.macro` to `.endmacro`

### Toggling

**GTK:** Click the line number of a fold-start line, or press **Ctrl+]**
with the cursor on that line.

**TUI:** Press **Ctrl+]** with the cursor on the first line of a foldable block.

### Enable/Disable All

**GTK — Preferences → Fold:**

- **Fold Comments** / **Unfold Comments**
- **Fold Macros** / **Unfold Macros**

---

## Memory Viewer

**Assembly → Memory Viewer** (Ctrl+M) opens the last successfully assembled
image for the active source tab. Each tab has its own image and viewer.
6502/65C02 use four-digit addresses; 65816 uses six-digit physical
addresses from `000000` through `FFFFFF`.

### Navigation

- **Bank** (65816 only) — select one of the 256 banks; an asterisk marks a bank occupied when the viewer opened. Unallocated banks display zeroes.
- **F1**, hexadecimal address, **Enter** — go to the address (e.g. `018000` for bank 01, address 8000).
- **Left / Right** — move one byte; **Up / Down** — move one row or instruction.
- **Page Up / Page Down** — move 256 bytes.
- **Ctrl+Home / Ctrl+End** — jump to the lowest/highest physical address.
- 65816 navigation crosses banks and stops at the ends of the 24-bit address space.

### Display and editing

**Tab** cycles HEX, DISASM, ASCII and BYTES. **End** toggles hex/ASCII entry
outside disassembly; click a byte to select it. The disassembly shows up to
four instruction bytes for the 65816. Unwritten bytes and incomplete
instructions are displayed as raw bytes in disassembly. The 65816
**16-bit A** and **16-bit X/Y** controls set static disassembly assumptions;
they do not track runtime changes to M/X/E.

On closing an edited viewer choose Keep or Discard. Keep updates only that
tab's in-memory image, not source files or the existing listing's binary
export snapshot. Reassembly replaces that image with newly assembled bytes.
Close the viewer before closing or reassembling its source tab.

The Memory Map and assembled-ROM loading support all 256 banks. The
assembler snapshot, not separately edited Memory Viewer bytes, is loaded.
---

## Simulator

The GTK editor includes an integrated 6502/65C02/65816 simulator. Use
**Assembly → Assemble & Emulate** to assemble the source and open the
emulator. Editor F5 checks source; simulator F5 starts or resumes execution.
See **Help → Emulated Hardware** for the supported CPU families and peripheral
capabilities and **Help → Source Profile Guide** for configuration examples.

### Toolbar

| Control | Action |
|---|---|
| Run (F5) | Start or resume execution |
| Stop (F6) | Pause execution, including a blocked console read |
| Step (F7) | Execute one instruction; stepping past a breakpoint is supported |
| Reset (Ctrl+R) | Reset the CPU, clear the console and leave execution paused |
| Reset Hardware | Pause and reset All, VIA1, VIA2, ACIA or SD Card independently; preserve CPU state and RAM/ROM |
| Reload ROM | Reload the latest successfully assembled binary and reset the CPU without closing the simulator |
| Speed | Fixed Hz, kHz or MHz, or MAX |
| $DB=STP | Optional halt interpretation of $DB for 6502 only |

Speed menu: **MHz** offers 1, 2, 4, 6, 8, 10, 12 and 16; **KHz** and **Hz**
offer 1, 2, 4, 8, 16, 32, 64, 128, 256 and 512 in each unit. MAX is uncapped.
Fixed speeds are targets; high clock rates and complex peripherals depend on
host performance. High-speed graphical refresh can be reduced to keep the
interface responsive. For exact hardware bus timing, verify on a real target.

### Debugger

- **Breakpoints:** enter a hexadecimal address, optionally prefixed with `$`
  or `0x`. For 65816, a 24-bit address or bank:offset (e.g. `02:C020`)
  is supported. A four-digit address refers to bank zero. Duplicate,
  invalid and out-of-range addresses are rejected; up to 32 may be active.
  Switching to a 16-bit-address CPU removes breakpoints outside bank zero.
  Breakpoints stop before the instruction; Step or Run can proceed once
  without immediately re-hitting the same address.
- **Register display:** PC, registers, cycle total and disassembly use a
  consistent instruction-boundary snapshot. In 65816 native mode the flags
  are N,V,M,X,D,I,Z,C; E, DBR and D are also displayed for the 65816.
  Registers are read-only. The forward disassembly is a linear preview,
  not predicted execution. It follows known REP, SEP and XCE width changes
  and stops if subsequent widths cannot be determined (e.g. native PLP).
- **Memory panel:** 128 bytes per page, with hex/ASCII. Readable peripheral
  registers can be inspected without acknowledging interrupts or consuming
  received data; peripheral bytes are read-only, unreadable bytes show
  `--`. While paused, RAM or ROM backing bytes can be edited, then committed
  with Write. Edits target the actual active bank and mapping, not an I/O
  callback; ROM edits patch the in-memory snapshot, not the source file.
  Navigation, Run, Step, Reset, Reload ROM and profile changes discard
  uncommitted edits. Bank switching may replace the active bank's working
  bytes; debugger changes do not save a bank image to disk.
- **Step:** requests one instruction (or interrupt/wait event), including
  its cycles. If the instruction waits for console input, the register
  display holds the pre-instruction snapshot and disassembly indicates the
  wait. Type a key to finish it, or Stop to release the blocked read.
  Further Run/Step requests are ignored until the current step finishes.
  A fresh Run or Step cancels any outstanding throttle delay from a
  previous run, including at 1 Hz.
- **Reload ROM:** first assemble the edited source successfully in the
  editor, then click Reload ROM. It uses the latest successful assembly,
  not unsaved/unassembled changes, clears pending console input/output,
  preserves breakpoints, and leaves execution paused. Reload validates the
  latest assembly against the active CPU and hardware profile before
  changing live memory. Reset and Reload restore ROM-control state before
  fetching the reset vector. Neither injects a synthetic subroutine frame.

### Loading banked programs (P10h.5)

For a 65816 program, use **Assembly → Assemble & Emulate**, or **Emulate**
from a successful assembly listing. All written physical addresses from
bank 00 through FF are loaded directly into RAM/ROM backing storage without
creating temporary binary files. Reset fetches the normal bank-zero vector
at `00FFFC–00FFFD`; include that vector or provide it in an independent
external ROM. Code can use JSL/RTL, JML and long data addressing to access
other banks. The default 65816 backing size is 16 MiB; a non-default
configured smaller size must cover every emitted address.

The active profile controls ROM overlays and writable RAM as before.
Peripheral registers (VIA, ACIA, console, ROM control) are currently mapped
in bank zero; profile ROM ranges may select a specific bank or all banks.
The loader rejects assembly bytes targeting device registers, unmapped or
aliased memory, an incompatible CPU or insufficient backing memory. It also
rejects overlapping profile ROM ranges, ambiguous peripheral mappings
(except an intentionally shared console TX/RX), and physical external ROM
file overlaps. A `.res` byte, including zero fill, counts as written.
Reload also revalidates independently loaded physical ROMs against the
current hardware map. If a manual map change places a register or alias
over such a ROM, reload is refused until the conflict is resolved; the
previous image remains in memory and emulation remains paused.

The assembled image replaces configured ROM slot 0. Additional enabled
physical ROM file slots load separately, must be readable regular files,
and must not overlap the assembly, one another or device registers. Legacy
6502/65C02 software-banked ROM slots still use the configured bank window.

After a successful 65816 reload, newly assembled bytes are loaded, addresses
owned by the previous assembly but no longer emitted are cleared to zero,
and unrelated RAM and independently loaded ROM contents are preserved.
A 6502/65C02 reload retains its usual bank-zero RAM reset, excluding the
independent ROM and hardware addresses. The immutable ROM readback snapshot
is refreshed without copying unrelated runtime shadow writes into ROM.

Reload does not reapply a source profile: the profile or settings selected
inside the emulator remain active. If the latest assembly is incompatible,
a diagnostic identifies the conflicting address or CPU and the existing
image is retained, paused. Assemble & Emulate opens a new simulator using
the source comment-profile precedence and hardware security approvals.

Verification: `bash tests/run_p10h5_tests.sh`. The manual example
`tests/asm/test_p10h5_banked.asm` prints PASS after executing across banks.

At high speeds, registers and the short disassembly remain synchronised;
some peripheral rendering is reduced and unchanged memory cells are not
repainted. CPU speed remains a target, dependent on host performance.

Run `bash tests/run_p12_tests.sh` from the application directory to check
debugger behaviour headlessly. See the manual debugger examples under
`tests/asm/test_p12_*.asm`.

### CPU functional correctness (P13)

The P13 headless suite checks binary ADC/SBC for every eight-bit operand
pair and carry input, all valid two-digit BCD combinations, sampled
sixteen-bit arithmetic/logic, WDC-style 65C02 SBC across all byte inputs,
memory addressing, branches, status restoration, bank boundaries and
stack behaviour. It checks results and flags independently of the CPU
core helpers. It does not simulate or certify every hardware bus phase.

The 6502 and 65C02 synthesize the B bit when saving status; PLP and RTI
do not restore it as a physical processor flag. The WDC CMOS decimal
SBC correction for invalid digits is different from that on NMOS and
65816; use valid decimal digits for portable assembly. The 65816
indexed-indirect JSR uses the full stack address for its intermediate
pushes in emulation mode, then restores the stack pointer's page-one
invariant. Native status display uses NVMXDIZC.

Run `bash tests/run_p13_tests.sh` for the built-in CPU tests. Optional external
reference adapters are documented in `tests/P13_reference_tests.md`. The 65816 reference adapter
normalizes only the initial emulation-mode stack page and M/X bits, reporting
these adjustments. Final stack and memory remain independently checked.
Native-mode reference initialization is unchanged.
They accept locally obtained SingleStepTests JSON and Klaus Dormann
functional-test binaries, and do not download or bundle third-party
data. The external adapter reports differences, not just pass counts.
The supplied local suite is not a claim of complete cross-validation
against these external corpora.

### Assembler correctness (P14)

Run `bash tests/run_p14_tests.sh` for exact-byte and error-handling checks
of expressions, addressing and branch limits, binary imports, scopes,
macros, assertions and malformed inputs. The assembler rejects unresolved
layout expressions rather than silently generating incorrect addresses.
The parsed statement limit is 262,144 per assembly, including colon-separated
statements. P14b adds forward EQU dependencies and source-order
conditional includes, macro/repeat expansion, and bounded preprocessing.
Run `bash tests/run_p14b_tests.sh` for its regressions.
P14c adds an independently specified opcode encoding matrix and an optional
live comparison with 64tass. Run `bash tests/run_p14c_tests.sh --golden-only`
for standalone checks; use `--require-external` to require the installed
reference assembler. Direct-page-only indexed stores (STY zp,X, STX zp,Y
and undocumented SAX zp,Y) are sized correctly even with forward references.
One-byte address operands, including indirect and stack-relative offsets,
must be nonnegative and at most 255; signed immediate literals still work.

See `tests/P14_assembler_tests.md`, `tests/P14b_preprocessor_tests.md` and
`tests/P14c_differential_tests.md` for coverage, dialect differences and
remaining limitations.

### CPU cycle accounting

The cycle counter reports emulated processor cycles, not elapsed host time.
P11 regression tests cover all 256 opcode encodings for NMOS 6502, WDC
65C02 and both 65816 modes, including register-width and direct-page penalties,
taken branches and page crossings, decimal arithmetic and interrupt cycles.

- WDC 65C02 decimal ADC/SBC adds one cycle; NMOS and 65816 do not. Absolute,X
  shifts/rotates take six cycles, or seven on crossing a page; INC/DEC
  absolute,X always takes seven. Indirect JMP takes six cycles on 65C02.
- 65816 wide memory/immediate operands add one cycle (memory RMW adds two);
  unaligned direct-page addressing adds one. Indexed reads with a page-cross
  penalty add one if the index is 16-bit or the address crosses a page, not both.
  Branch page penalties apply in emulation mode only.
- NMOS and 65816 emulation-mode memory read-modify-write instructions write
  the original byte before writing the result. The 65C02 reads the operand
  twice instead; 65816 native mode has an internal modify cycle, and a
  16-bit RMW writes the result's high byte before its low byte.
- A CPU Reset from the toolbar starts the cycle counter at zero. A reset-line
  event handled by the core contributes seven cycles to the existing total.

This is instruction-level timing with selected operand bus accesses, not
pin-level emulation. Addressing dummy accesses, exact interrupt sampling,
WAI wake phase and bus/peripheral interactions within a single instruction
are not fully modelled. Peripheral timers advance after each CPU instruction.
Verify cycle-exact I/O on the intended hardware.

From the application directory, run `bash tests/run_p11_tests.sh` for the
headless regression tests. The `tests/asm/test_p11_*.asm` programs can also be
assembled and single-stepped to compare the displayed cumulative cycle count
with each instruction's comment. Stop stepping when the program reaches
`done`.

### Simulator Profiles

Profiles define CPU, optional fixed clock, ROM ranges and controls, device
enables and addresses, LCD and SD wiring and banking. Saved profiles use
`.simprofile` files in `~/.6502caed/profiles/` (global) or the project directory.
Use the gear next to the profile selector to edit, **+** to create a profile,
and the delete button to remove one.

- **Export to Clipboard…** copies a complete assembly comment-profile, after
  warning that it replaces the clipboard and may contain local device/image
  paths. No file is created.
- **Import from Clipboard…** validates a complete comment-profile, reports
  erroneous lines and allows Cancel or Import All Except Errors. Confirm the
  overwrite of the editor draft. Save or Apply is required to affect the
  saved profile or simulator.
- Console TX/RX are independently enabled; an optional Console status register
  can be enabled at a free address. Other I/O ranges must also be mapped without
  overlap.

### Embedded Profiles in Source Files

A single comment block in the main assembly source overrides the selected
saved/default profile at **Assemble & Emulate**. Unspecified fields inherit.
A manually selected profile or hardware change in the running emulator takes
precedence for that session; a fresh Assemble & Emulate reapplies the source.
The `.cpu` directive controls assembly; `cpu` in the profile controls the
initial emulated CPU. Keep them consistent.

```asm
;[profile]
;name = Console board
;cpu = 6502
;speed = 2 MHz
;[io]
;via1_enable = 0
;via2_enable = 0
;acia_enable = 0
;simio_tx_enable = 1
;simio_tx_addr = 9030
;simio_rx_enable = 1
;simio_rx_addr = 9031
;simio_status_enable = 1
;simio_status_addr = 9032
;[lcd]
;enabled = 0
;[sd]
;enabled = 0
;[/profile]
```

Saved profile file paths (absolute, including the filename) are limited to 511 bytes. Longer paths are rejected rather than truncated. If a global default cannot be saved, the built-in default remains usable without a saved file.

Keep one opening and closing marker and one key/value per comment line.
An explicit CPU applies to assembly and initial emulation; a conflicting .cpu
family is an error. On NMOS 6502, allow_undoc = 1 or 0 overrides the
normal opcode setting. Omit that key for 65C02 and 65816.
Addresses are hexadecimal without the assembly `$` prefix; speeds and TCP
ports use decimal units. Unsupported fixed speeds are rejected. MAX is a
runtime menu option, not a source-profile clock. See
[Source Profile Guide](../6502caEd-Source-Profile-Guide.md) for the complete field
reference.

### Hardware Security Warnings

By default an automatically requested writable disk SD image or ACIA TCP
listener/physical serial device requires permission. Declining SD write
access leaves the image read-only; declining ACIA keeps it disconnected.
Disabled devices do not request permission.

**Preferences → Suppress hardware security warnings** is off by default.
The setting persists in personal application settings and cannot be set by
a source profile. When ticked, these host-access requests are allowed without
asking; use only trusted code and profiles. Wipe, Format, and discarding
unsaved temporary RAM cards still require confirmation. Invalid settings
and actual host connection errors are not suppressed.

### Simulator Console and Cursor

The emulator console is separate from the ACIA. Click its text area to enter
keyboard characters; the guest prints by writing to console TX. The following
addresses are examples and may be configured in the profile.

| Address | Operation | Meaning |
|---|---|---|
| `$9030` | Write | Output one character |
| `$9031` | Read | Blocks while running if no keyboard character is available |
| `$9032` | Read/peek (optional) | Bit 0: RX character available; bit 1: TX queue has space; bits 2–7 zero |

Status mapping is disabled in old profiles; enable it at an unused address
(only bank zero is mapped). Writes to status are ignored, and status
reads do not remove a key. Poll bit 0 before RX to avoid blocking.

```asm
CONSOLE_RX     = $9031
CONSOLE_STATUS = $9032

poll_key:
    lda CONSOLE_STATUS
    and #$01
    beq no_key
    lda CONSOLE_RX     ; character in A; process it here
no_key:
    ; continue other tasks
```

Choose **Cursor: Automatic** (default), **Always visible** or **Always hidden**
above the console. The saved setting is independent of profiles. Automatic
blinks at the output position when a blocking RX is waiting; the label
**Waiting for input** indicates this state. It hides when paused.

A polling program can request a blinking cursor or hide it by sending the
following bytes to console TX (not ACIA):

| Sequence | Effect in Automatic mode |
|---|---|
| ESC [ ? 2 5 h | Show cursor |
| ESC [ ? 2 5 l | Hide cursor |

For example, send the six bytes below using a zero-terminated string output routine.

```asm
cursor_show:
    EQUB 27
    EQUS "[?25h"
    EQUB 0
cursor_hide:
    EQUB 27
    EQUS "[?25l"
    EQUB 0
```

The trailing zero is a string terminator, not part of the escape sequence.
The two sequences are consumed rather than displayed. Manual cursor settings
override guest commands. Reset, Reload ROM and changing profile restore
automatic guest behaviour. This is not a general ANSI/VT100 emulator.

The archived developer regression suite includes `tests/asm/test_console_cursor_p09.asm`
for blocking input and explicit cursor show/hide while polling. The source checkout
provides `help/acia_terminal.asm` for full-duplex console/ACIA communication.

### VIA Panels

Each enabled VIA occupies 16 registers. Port A and B rows show input and output
bits; click an input bit to toggle it. T1/T2 timers, IFR/IER, CA1/CA2/CB1/CB2
controls and logical shift-register behaviour are supported. Output control
pins are driven by the configured PCR/ACR mode rather than by a manual input
click. Supported modes include T1 one-shot/free-running and PB7 output,
T2 timed/PB6 pulse count, input latching, handshake/pulse/fixed outputs,
and eight shift modes. Electrical and bus-phase timing is approximate.

### ACIA Panel

Select Generic 6551, W65C51S or W65C51N. Generic/S model buffered transmission,
baud-paced reception and receive overrun. N models its distinctive transmit
fault (optional), no parity and no TX IRQ. The guest configures the four
registers (default DATA=$9020, STATUS=$9021, COMMAND=$9022, CONTROL=$9023).
Reading the status acknowledges interrupts and reading DATA consumes the
receive byte. Poll TDRE/RDRF appropriately. The internal receive clock must
be enabled in CONTROL bit 4.

Use **Connection settings** to select TCP or a native serial device. TCP
listens on numeric IPv4: `127.0.0.1` (this computer), a specific local interface
address, or `0.0.0.0` (all IPv4 interfaces). Default port: 6551.
**Connect / Listen** opens the selected resource. **Force Disconnect** drops
a TCP client while retaining the listener, or closes a serial device.
**Stop Listening** closes the TCP listener and client. The status distinguishes
Not listening, Listening — awaiting connection, Connected and Connection failed.
Incoming TCP connections are accepted while the CPU runs.

Profile fields include `acia_enable`, `acia_model`, `acia_tx_bug`,
`acia_transport`, `acia_tcp_address`, `acia_tcp_port`, `acia_serial_device`
and `acia_auto_connect` (1 requests automatic opening; 0 configures without
opening). Enabled explicit profiles normally request automatic connection;
the built-in fallback does not. See Hardware Security Warnings above.

#### PuTTY test

1. In the outer project folder, open `help/acia_terminal.asm` and Assemble & Emulate.
2. Approve the listener if prompted, then Run (F5).
3. In PuTTY choose Raw TCP, host `127.0.0.1`, port `6551`.
   Under Terminal set Local echo and Local line editing to Force off.
4. Open the connection. The panel should show Connected and both windows
   display the greeting. Type in either window at any time.

The example uses a 2 MHz CPU, Generic 6551, 9600 8N1, and the optional console
status register. Characters from both sources interleave in one transcript;
it is ASCII interactive text, not a bulk transfer protocol.
PuTTY Raw does not need a local serial baud setting. TCP is unencrypted and
unauthenticated; use non-loopback addresses only on a trusted private network.

### LCD Display (HD44780) {#lcd-display}

Enable the LCD in the profile editor, choose geometry, data bus width and
VIA pin mapping. Each pin uses the format `1B2` (VIA1 port B bit 2).
The companion [HD44780 VIA guide](44780-lcd-via-guide/guide/44780_lcd_via.html)
includes initialization, commands and sample drivers.

A reusable native 6502 HD44780 driver is provided in the source checkout under
`help/Libraries/LCD/HD44780/` (see its README for configuration, API, memory
requirements and timing). It supports 4-bit and 8-bit VIA interfaces, busy
polling or timed delays, text output, positioning, scrolling, display control
and 5×8/5×10 custom glyphs. Seven runnable examples (six with busy-flag polling and one dedicated
write-only timed-delay example) and optional automated
verification are under `help/Examples/LCD/`. The source examples are separate
from the installed offline manuals.


| Feature | Support |
|---|---|
| Bus | 8-bit or 4-bit; high nibble first in 4-bit mode |
| Font | 5×8 or single-line 5×10; two-line mode forces 5×8 |
| Custom characters | 8 × 8-byte slots (5×8) or 4 × 16-byte slots (5×10), including aliases |
| Character ROM | Approximate A00/A02 tables; optional user-supplied 4 KiB ROM for exact glyphs |
| Timing | Strict cycle-based busy periods or permissive mode |

Initialize the controller with the normal 8-bit or 4-bit wake-up sequence.
When polling the busy flag, set RS=0, RW=1, make the data pins inputs, read
while E is high, and complete both nibble strobes in 4-bit mode. Strict
timing models approximately 37 µs for ordinary commands and 1.52 ms for
Clear Display and Return Home. See the LCD guide for conservative real-hardware
delays. The controller's DDRAM mapping is not a linear screen row buffer.

### SD Card over SPI

SD cards connect through VIA SCK, MOSI, MISO and CS signals. SDSC uses byte
addressing; SDHC and SDXC use 512-byte block addressing. Strict timing models
startup clocks, read/write/erase delays and SPI frequency limits. Default SPI
maximum is 25 MHz (400 kHz during startup); high-speed CMD6 can select up to
50 MHz subject to the configured ceiling.

The panel has Attach, Create, Eject, Duplicate, Wipe and Format controls
and a Read-only checkbox. Changing Read-only pauses execution and resets
the card; reset/reinitialize the guest before continuing. Wipe clears logical
sectors to zero (not secure erasure); Format creates an empty filesystem.
Both require confirmation and a writable mounted card.

Create offers disk images or temporary RAM cards. Supported image formats
include raw, FAT12, FAT16, FAT32 and MBR-partitioned exFAT. RAM cards are
limited to 128 MiB each and 256 MiB total, subject to available host memory.
Normal exit/eject offers Save image, Discard or Cancel. Forced termination
can lose volatile contents.

```asm
;[profile]
;speed = 2 MHz
;[sd]
;enabled = 1
;card_type = auto
;read_only = 0
;ram = 32 MiB FAT16
;[/profile]
```

The native assembly libraries support FAT16 and FAT32 short-name root file
operations, including append, absolute read seek and delete. Creating an
exFAT image does not supply an exFAT guest filesystem driver. Use a spare
writable test image. A disabled SD peripheral never attaches a card or asks
for writable permission. Do not open the same writable image in the emulator
and another host filesystem tool at once.

### Halt Instructions

- `JMP *` loops until Stop (F6).
- `STP` ($DB) halts a 65C02 or 65816 and pauses the emulator.
- **$DB=STP** is an optional emulator-only halt on NMOS 6502.
- BRK Halt stops before the instruction during Run. Step or Run from that
  stop executes BRK normally and vectors to the appropriate handler.
- Top-level RTS (stack at reset value) can halt or restart at the reset
  vector, consuming six cycles on restart without modifying the stack.
  Ordinary subroutine RTS is unchanged. To leave a top-level RTS halted
  in Halt mode, select Restart or reset the CPU.
- STP can be continued as an emulator convenience. An NMOS JAM/KIL requires
  Reset or Reload ROM; Run/Step do not accumulate spurious cycles while jammed.

### Startup Diagnostics

Remembered documents are restored after the first window frame, reading files
off the GUI thread. To collect timing diagnostics on Linux, launch the editor
with `CAED_STARTUP_TIMING=1 6502caEdGtk`. The timings distinguish initialization,
first frame, tab restoration and initial highlighting/semantic checking; actual
speed varies with the host and number of open files.

---

## Configuration Files

6502caEd uses plain-text configuration files for colours and theme, found in:

- **Installed (deb):** `/etc/6502caEd/`
- **User override:** `~/.config/6502caEd/`

User files take precedence over system files.

### Colour File (`6502caEd.colours`)

Controls syntax highlighting colours. Each line is `token_kind = #RRGGBB`:

```
instruction = #4fc3f7
directive   = #ce93d8
comment     = #546e7a
label       = #a5d6a7
number      = #ffb74d
string      = #ef9a9a
```

### Theme File (`6502caEd.theme`)

Controls the editor's overall appearance:

```
background  = #1e1e1e
foreground  = #d4d4d4
gutter_bg   = #252526
gutter_fg   = #858585
```

### Config Files Dialog

**GTK: Preferences → Config Files** — view, edit, copy, and create
configuration files without leaving the editor.

---

## Keyboard Shortcuts — GTK

### File

| Action | Shortcut |
|--------|----------|
| New file | Ctrl+N |
| Open file | Ctrl+O |
| Save | Ctrl+S |
| Save As | Ctrl+Shift+S |
| Quit | Ctrl+Q |

### Edit

| Action | Shortcut |
|--------|----------|
| Undo | Ctrl+Z |
| Redo | Ctrl+Shift+Z or Ctrl+Y |
| Cut | Ctrl+X |
| Copy | Ctrl+C |
| Paste | Ctrl+V |
| Find | Ctrl+F |
| Find and Replace | Ctrl+H |
| Go to line | Ctrl+G |

### View

| Action | Shortcut |
|--------|----------|
| Toggle Problems panel | F8 |
| Zoom in | Ctrl++ |
| Zoom out | Ctrl+- |
| Reset zoom | Ctrl+0 |
| Toggle dark mode | Ctrl+Shift+L |

### Assembly

| Action | Shortcut |
|--------|----------|
| Check (no binary) | F5 |
| Assemble (with binary) | F9 |
| Memory Viewer | Ctrl+M |
| Includes Manager | Ctrl+I |

### Navigation

| Action | Shortcut |
|--------|----------|
| Jump to definition | Ctrl+F12 |
| Find references | Shift+F11 |
| Jump forward | F12 |
| Jump back | Shift+F12 |

### Preferences

| Action | Shortcut |
|--------|----------|
| Toggle auto indent | Ctrl+Shift+I |
| Toggle error underline | Ctrl+Shift+U |
| Toggle comment aligned | Ctrl+Shift+K |
| Toggle comment marker | Ctrl+/ |
| Set tab width | Ctrl+Alt+T |
| Set comment align column | Ctrl+Alt+C |

### Folding

| Action | Shortcut |
|--------|----------|
| Toggle fold at cursor | Ctrl+] |

---

## Keyboard Shortcuts — TUI

### File

| Action | Shortcut |
|--------|----------|
| New file | Ctrl+N |
| Open file | Ctrl+O |
| Save | Ctrl+S |
| Save As | Ctrl+Shift+S |
| Quit | Ctrl+Q |

### Edit

| Action | Shortcut |
|--------|----------|
| Undo | Ctrl+Z |
| Redo | Ctrl+Y |
| Find | Ctrl+F |
| Find next | F3 |
| Find previous | Shift+F3 |
| Replace | Ctrl+R |
| Go to line | Ctrl+G |
| Comment line(s) | Ctrl+K, then C |
| Uncomment line(s) | Ctrl+K, then U |

### Navigation

| Action | Shortcut |
|--------|----------|
| Menu bar | F10 |
| Next error/warning | F8 |
| Previous error/warning | Shift+F8 |
| Jump to definition | Ctrl+F12 |
| Find references | Ctrl+F11 |
| Jump forward | F12 |
| Jump back | Shift+F12 |

### Assembly

| Action | Shortcut |
|--------|----------|
| Check (no binary) | F5 |
| Assemble (with binary) | F9 |

### Folding

| Action | Shortcut |
|--------|----------|
| Toggle fold at cursor | Ctrl+] |

---

## Installation

Use the installer matching your platform and interface. Examples below
use version 1.10 and amd64; substitute the filenames actually generated by
your build. Install one or more Debian packages using your system package
manager so dependencies are resolved.

```bash
sudo apt install ./6502caEd-1.10-linux-amd64-GTK.deb
sudo apt install ./6502caEd-1.10-linux-amd64-TUI.deb
sudo apt install ./6502caEd-1.10-linux-amd64-CLI.deb
```

Launch `6502caEdGtk`, `6502caEd myfile.asm`, or `6502ca-cli --help`.
The GTK package includes the simulator and its own offline Help; it
does not require the TUI package for Help. To uninstall, use
`sudo apt remove 6502caed-gtk`, `sudo apt remove 6502caed` or
`sudo apt remove 6502caed-cli`.

The x86_64 Linux AppImage is a separate graphical application:
make the downloaded file executable and launch it. The Windows ALL
installer bundles the three applications and their runtime files.
Use the installed Help menu or open the bundled `help/help.html`.

### Building from source

From the outer project directory, beside `versions.txt` and the top-level
CMakeLists.txt:

```bash
sudo apt install build-essential cmake ninja-build pkg-config \
    libgtk-4-dev libgtksourceview-5-dev libncurses-dev
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release \
    -DED_BUILD_TUI=ON -DED_BUILD_GTK=ON -DED_BUILD_SIM=ON
cmake --build build
```

Binaries are produced in `build/6502caEd/`. The simulator option is
required to enable Assemble & Emulate. For packaging, consult the
repository README and Windows build guide. Source builds require CMake
3.20 or newer; the supplied presets use schema 6 and require 3.25.


<script>
/* Syntax highlighting fix for 6502caEd help pages.
 *
 * Pandoc uses fasm syntax highlighting which has two problems:
 *
 * 1. Partially recognised keywords: pandoc wraps the word but leaves the
 *    leading dot as a bare text node, e.g.  "."<span class="pp">if</span>
 *    The dot ends up white. We find those bare dots and colour them too.
 *
 * 2. Unrecognised keywords: .ifdef .ifndef .elif .elseif .endif .endifdef
 *    .def .define .undef .cpu — appear as plain text with no span at all.
 *    We wrap them in <span class="pp">.
 */
(function () {

  /* ── Step 1: colour bare dots preceding an existing .pp span ─────────── */
  document.querySelectorAll('pre code span.pp').forEach(function (span) {
    var prev = span.previousSibling;
    if (prev && prev.nodeType === Node.TEXT_NODE) {
      var t = prev.textContent;
      /* The bare text node often ends with "." possibly preceded by spaces */
      if (t.slice(-1) === '.') {
        var dot = document.createElement('span');
        dot.className = 'pp';
        dot.textContent = '.';
        prev.textContent = t.slice(0, -1);
        span.parentNode.insertBefore(dot, span);
      }
    }
  });

  /* ── Step 2: wrap unrecognised directive keywords in plain text nodes ── */
  var DIRECTIVES = [
    '.ifdef', '.ifndef', '.elif', '.elseif',
    '.endif', '.endifdef', '.endmacro', '.endproc', '.endscope', '.endrepeat',
    '.def', '.define', '.undef',
    '.cpu', '.pragma',
    '.halt', '.unhalt', '.alert', '.unalert',
    '#ifdef', '#ifndef', '#elif', '#elseif',
    '#endif', '#endifdef',
    '#def', '#define', '#undef',
    '#if', '#else', '#pragma',
  ];

  /* Sort longest-first so .endifdef matches before .endif etc. */
  DIRECTIVES.sort(function (a, b) { return b.length - a.length; });

  /* Build regex: match any directive followed by whitespace, end-of-string,
     comma, semicolon, or open-paren.  Case-insensitive. */
  var escaped = DIRECTIVES.map(function (d) {
    return d.replace(/\./g, '\\.').replace(/#/g, '#');
  });
  var RE = new RegExp('(' + escaped.join('|') + ')(?=[\\s,;(\\r\\n]|$)', 'gi');

  function wrapTextNode(node) {
    var text = node.textContent;
    RE.lastIndex = 0;
    if (!RE.test(text)) return;
    RE.lastIndex = 0;

    var frag = document.createDocumentFragment();
    var last = 0, m;
    while ((m = RE.exec(text)) !== null) {
      if (m.index > last) {
        frag.appendChild(document.createTextNode(text.slice(last, m.index)));
      }
      var sp = document.createElement('span');
      sp.className = 'pp';
      sp.textContent = m[1];
      frag.appendChild(sp);
      last = m.index + m[1].length;
    }
    if (last < text.length) {
      frag.appendChild(document.createTextNode(text.slice(last)));
    }
    node.parentNode.replaceChild(frag, node);
  }

  function walkCode(node) {
    /* Skip existing spans — only process raw text nodes */
    if (node.nodeType === Node.TEXT_NODE) {
      wrapTextNode(node);
    } else if (node.nodeType === Node.ELEMENT_NODE && node.tagName !== 'SPAN') {
      /* Clone childNodes list before iterating — DOM mutates during walk */
      Array.from(node.childNodes).forEach(walkCode);
    }
  }

  document.querySelectorAll('pre code').forEach(function (code) {
    Array.from(code.childNodes).forEach(walkCode);
  });

})();
</script>

## Verification and release notes

### P15a — Parser and diagnostic reliability

Saved profiles are applied only if the entire file is successfully loaded.
Recognised values must satisfy the same validation rules as comment-profiles.
Unknown key/value settings and sections are ignored for compatibility.
Malformed lines, embedded NUL bytes, files exceeding 256 KiB and physical
lines exceeding 1023 bytes are rejected. Existing valid saved profiles,
including CRLF and UTF-8 BOM files, remain supported. A rejected load does
not modify the previous profile.

Command-line diagnostics retain their exact line and column numbers, but
long source lines are shortened to a nearby excerpt (up to 240 source
bytes with ellipses). A missing source line is not displayed as a different
line. This changes diagnostic presentation only, not assembly source limits.

The automated regression suite is `bash tests/run_p15a_tests.sh`; use
`P15_TEST_SANITIZE=1` for compiler sanitizer checks. See
`tests/P15a_parser_tests.md` for coverage and limitations.

### P15b — SD image and configuration file reliability

Duplicate copies the disk image already mounted by the emulator, rather
than opening its filename again. It preserves the stream position and
refuses to replace an existing destination. If the mounted file has
changed size or a guest erase is unfinished, the copy fails.

Changing Read-only verifies that the reopened disk file is the same
image with the same capacity. If the image has been moved, replaced or
resized, the current mount and protection mode are retained. Restore the
original image or eject and attach the intended card. Do not modify a
mounted image simultaneously in another program.

Simulator configuration loading now preserves the complete supported ROM
and serial paths (511 bytes) and last-profile path (767 bytes). Overlong
path fields, physical lines exceeding 1023 bytes and embedded NUL bytes
are rejected without partially applying settings. Configuration saving
reports write and close errors.

Run `bash tests/run_p15b_tests.sh` for regression checks, optionally using
`P15_TEST_SANITIZE=1`. The existing SD SPI suite is
`bash tests/run_sd_tests.sh`. See `tests/P15b_file_tests.md`.

### P15c — Emulator worker and clock reliability

The emulator maintains a single worker thread. Repeated starts are harmless;
stopping the worker joins it once and leaves emulation paused with no pending
Step or Reset. A subsequent start begins paused.

Blocking console input now sleeps until input or a control event arrives.
Stop, Reset and emulator shutdown wake the console wait. Clock pacing waits
are also interruptible by control events and speed selection; at low frequencies
the worker no longer repeatedly polls the clock every 5 ms. Waiting for a
console key is not included in a catch-up clock budget.

The selected fixed-frequency clock remains a target, not a host performance
guarantee. CPU and peripheral workloads, host scheduling and updates determine
the actual achievable speed; MAX intentionally remains uncapped.

The simulator closes an initialised ACIA transport when finally freed, and
Windows TCP resources are initialised on listener open and released on close.

Run `bash tests/run_p15c_tests.sh`, optionally with
`P15_TEST_SANITIZE=1`, for the lifecycle and clock checks.
See `tests/P15c_lifecycle_tests.md` for manual GUI verification.

### P16 — Master regression tests

From the source tree's `tests` directory run
`bash ./run_all_tests.sh` to execute the existing automated regression
suites sequentially. The runner writes individual logs and text/JSON
summaries to a unique directory under `tests/regression-results`.
It continues after a failed suite.

Use `--sanitize` to enable supported sanitizer modes, `--list` to
list suite IDs, and `--only ID` (repeatable) to select suites.
`--external` includes available local Klaus, 65816 reference and 64tass
comparisons; nothing is downloaded. Missing optional dependencies are
reported as skips, or as failures with `--require-external`. Independent
FatFs/exFAT tests require the existing FatFs vendor files.
`--no-large-sd` skips large SD image tests and the P05 exFAT guest test.
See `tests/P16_master_tests.md` for requirements and options.

Automated test success does not replace manual GTK or Windows
verification, or physical hardware validation.


### P17 — Release preparation

The Linux maintainer's P16 run passed all 35 suites when independent
reference tests were required; the sanitizer-mode run passed all 32 default
suites (three external suites intentionally skipped). Sanitizers apply only
where a suite supports them. These results are not proof of exhaustive CPU
or peripheral compatibility.

For a release, also verify the installed GTK/TUI/CLI applications,
offline Help, licences, fresh and upgraded installs and Windows COM/TCP
operation. Source-tree results do not certify installers. The repository
contains RELEASE_NOTES.md and RELEASE_CHECKLIST.md for this process.
Instruction cycle totals are modelled, not all bus phases or electrical
behaviour.
