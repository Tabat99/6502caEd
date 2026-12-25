# 6502caEd

**Develop, assemble, run and debug 6502, 65C02 and 65816 assembly programs — with a complete virtual hardware workbench.**

6502caEd is a free, open-source assembly development suite for Linux and Windows. It combines a graphical editor, a terminal editor, a command-line assembler and an integrated hardware simulator in a single project, written in C11.

Whether you are learning 6502 assembly, writing firmware for a homebrew computer or experimenting with the 65816's 24-bit address space, 6502caEd lets you develop and test your code without needing physical hardware. Assemble your program, inspect the generated machine code, connect virtual peripherals and step through instructions as they execute.

[**Download a release**](../../releases) · [User manual](help/help.md) · [Demo programs](help/Examples/README.md) · [Build from source](#building-from-source)

<a href="images/6502caEd-Simulator.png"><img src="images/6502caEd-Simulator.png" alt="6502caEd hardware simulator with LCD, two VIA devices, ACIA, CPU registers and disassembly" width="900"></a>

*The integrated hardware simulator lets you watch your assembly program interact with virtual hardware in real time.*

## Why 6502caEd?

- **Three processor families:** NMOS 6502, CMOS 65C02 and WDC 65816, with optional undocumented NMOS opcodes.
- **An integrated development environment:** edit, assemble, inspect memory, run and debug without switching applications.
- **Configurable virtual hardware:** two VIA devices, a 6551-family ACIA, an HD44780-compatible character LCD and an SPI SD card.
- **Banked 65816 development:** sparse 24-bit assembly, bank-aware binary export, memory inspection and emulation across all 256 banks.
- **Portable machine configurations:** save reusable hardware profiles or embed them as comments directly in assembly source.
- **Native assembly libraries:** reusable LCD, SD-card and FAT filesystem routines, with examples that communicate through emulated hardware.
- **Flexible workflows:** a GTK desktop application, a lightweight terminal editor and a standalone command-line assembler.
- **Open source:** MIT-licensed project code, with offline documentation and examples.

## Choose your edition

| Edition | Executable | Best for |
| --- | --- | --- |
| GTK | `6502caEdGtk` | Graphical editing, assembly, memory inspection and integrated hardware simulation |
| TUI | `6502caEd` | Keyboard-driven editing in a Linux or Windows terminal |
| CLI | `6502ca-cli` | Scripts, build systems and batch assembly |

All three share the same assembler core. The graphical edition uses GTK 4 and GtkSourceView 5; the terminal edition uses ncurses on Linux and PDCurses on Windows. The integrated simulator is available in the GTK edition when built with simulator support.

## Download and install

Download the package for your platform from the [GitHub Releases](../../releases) page.

| Platform | Package | Contents |
| --- | --- | --- |
| Linux (64-bit) | GTK AppImage | Graphical editor and simulator |
| Debian, Ubuntu and Linux Mint | GTK `.deb` | Graphical editor and simulator |
| Debian, Ubuntu and Linux Mint | TUI `.deb` | Terminal editor |
| Debian, Ubuntu and Linux Mint | CLI `.deb` | Command-line assembler |
| Windows (64-bit) | ALL setup executable | Graphical editor, simulator, terminal editor and CLI |

### Linux Mint, Ubuntu and Debian

Open the downloaded `.deb` in your graphical package installer and follow the prompts. Required runtime libraries are resolved by the package manager and downloaded if needed. No compiler or development tools are required.

Alternatively, from the download directory, use:

```bash
sudo apt update
sudo apt install ./6502caEd-1.50-linux-amd64-GTK.deb
```

Substitute the filename of the actual package you downloaded. The TUI and CLI packages can be installed the same way. Use `apt install ./filename.deb` rather than `dpkg -i` to resolve dependencies automatically.

The GTK installer has been tested on a fresh Linux Mint 22.1 virtual machine, including automatic installation of GtkSourceView dependencies.

### Linux AppImage

Make the downloaded GTK AppImage executable through your file manager, then launch it. You can also use `chmod +x` on the downloaded file and run it from a terminal. AppImages may require FUSE support or an extraction-based launch on some distributions.

### Windows

Run the downloaded ALL setup executable and follow the installation wizard. It installs the graphical, terminal and command-line editions together, with their bundled runtime files.

## Getting started

### Assemble your first program

Create a file called `hello.asm`:

```asm
    .cpu 6502
    .org $0800

start:
    LDA #$01
    STA $00
    BRK
```

Open it in either editor and select the assembly command, or install the CLI edition and run:

```bash
6502ca-cli hello.asm -o hello.bin \
  --start '$0800' --end '$0804' \
  --listfile hello.lst --symfile hello.sym
```

The binary contains five bytes: `A9 01 85 00 00`. The listing and symbol files make it easy to inspect the assembled program. Address ranges are inclusive.

### Run a hardware demonstration

For an introduction to the simulator:

1. Open [the four-bit LCD demonstration](help/Examples/LCD/lcd_01_4bit_text.asm) in the GTK editor.
2. Select **Assembly → Assemble & Emulate**.
3. Press **Run** in the simulator.

The example includes a machine profile that configures the LCD and VIA connections. You should see `HELLO 6502` and `LCD 4-BIT READY` displayed on the virtual LCD. No physical LCD or microprocessor is required.

Explore the [example collection](help/Examples/README.md) for more projects involving LCDs, VIA timers and I/O, serial communications, SD cards, CPU instructions and banked memory.

## The graphical editor

The editor is designed specifically for 6502-family assembly development.

- Syntax highlighting for instructions, directives, expressions, labels and comments.
- Live assembly diagnostics with source locations, a Problems panel and error highlighting.
- Multiple document tabs, drag reordering, tab-close controls and reopening recently closed tabs.
- Multi-file Open, recent-file history, session restoration and light/dark themes.
- Find and replace, code folding, include management and integrated instruction references.
- Assembly listings, symbols, binary export, Memory Viewer and Memory Map.
- Direct access to the simulator from the assembly menu.

<a href="images/6502caEd-Editor.png"><img src="images/6502caEd-Editor.png" alt="Assembly source in the graphical editor with syntax highlighting and a comment-based hardware profile" width="760"></a>

*Source editing with an embedded machine profile.*

<a href="images/6502caEd-Aseembly.png"><img src="images/6502caEd-Aseembly.png" alt="Successful assembly with generated machine code and controls for binary export, memory inspection and emulation" width="760"></a>

*Assembly output includes the generated bytes, symbols and access to memory inspection and emulation.*

<a href="images/6502caEd-MemoryViewer.png"><img src="images/6502caEd-MemoryViewer.png" alt="Memory Viewer showing addresses, hexadecimal bytes and decoded text" width="760"></a>

*Inspect code and data in the Memory Viewer. Click any screenshot to view it at full resolution.*

### Assembler capabilities

| Feature | Support |
| --- | --- |
| Processors | NMOS 6502, CMOS 65C02 and 65816 |
| Undocumented instructions | Optional NMOS 6502 opcode support |
| Source language | Labels, expressions, macros, includes, conditional assembly and data directives |
| Diagnostics | Source locations, expression errors, range checking and overwrite warnings |
| Output | Raw binary, assembly listing and symbol table |
| 65816 addressing | Sparse 24-bit images, banked output and bank-aware GTK inspection/emulation |

CLI and GTK support the 65816's full 16 MiB address space through sparse assembly images. The TUI uses the legacy 64 KiB assembly interface.

### Command-line assembler

Run `6502ca-cli --help` to see the supported options.

| Option | Purpose |
| --- | --- |
| `--cpu 6502`, `--cpu 65c02`, `--cpu 65816` | Select a processor |
| `--undoc` | Enable undocumented NMOS 6502 opcodes |
| `-I directory` | Add an include search path |
| `-o file.bin` | Write a raw binary |
| `--start expression`, `--end expression` | Export an inclusive address range |
| `--assembled` | Export the range between the first and last emitted bytes |
| `--full` | Export the entire CPU address space |
| `--bank number` | Export one 64 KiB 65816 bank |
| `--listfile file.lst`, `--nolist` | Save a listing or suppress standard-output listings |
| `--sym`, `--symfile file.sym`, `--symsort name` / `addr` | Display, save or sort symbols |
| `--version`, `--license` | Display version or licence information |

For 6502 and 65C02 programs, the default binary output is a 64 KiB image. For 65816 programs, it extends from bank zero to the end of the highest occupied bank. Unwritten bytes are zero-filled; raw binaries do not contain load-address headers.

For example, the following source demonstrates a cross-bank subroutine:

```asm
    .cpu 65816
    .org $00C000
    JSL routine
    STP

    .org $00FFFC
    EQUW $C000

    .org $018000
routine:
    RTL
```

Save it as `banked.asm` and export the image, bank 1 or just the subroutine:

```bash
6502ca-cli banked.asm --nolist -o all.bin
6502ca-cli banked.asm --nolist --bank 1 -o bank1.bin
6502ca-cli banked.asm --nolist --start '$018000' --end '$018000' -o routine.bin
```

These commands produce 128 KiB, 64 KiB and one byte (`6B`, RTL), respectively. Use distinct input and output paths. See the [user manual](help/help.md) for assembler syntax and the complete output-range rules.

## Integrated hardware simulator

The GTK simulator provides a configurable computer in which your programs interact with emulated components through memory-mapped registers — the same programming model used on real hardware.

### CPU and debugger

- NMOS 6502, CMOS 65C02 and 65816 processor models, including 65816 native and emulation modes.
- Run, Stop, single-step, CPU reset, hardware reset and Reload ROM.
- CPU registers, status flags, cycle counter, disassembly and address breakpoints.
- Configurable memory layout, ROM and RAM, and banked memory.
- Side-effect-free debugger inspection of peripheral registers.
- Console input/output, optional RX-ready/TX-space status, and automatic or program-controlled text cursor.

Clock speeds can be selected from three ranges:

| Range | Available speeds |
| --- | --- |
| Hz | 1, 2, 4, 8, 16, 32, 64, 128, 256, 512 |
| kHz | 1, 2, 4, 8, 16, 32, 64, 128, 256, 512 |
| MHz | 1, 2, 4, 6, 8, 10, 12, 16 |
| MAX | Uncapped execution |

Fixed frequencies are targets; the sustainable rate depends on the host and the workload.

### Emulated hardware

| Device | Capabilities |
| --- | --- |
| VIA1 and VIA2 (6522 family) | GPIO, timers, input latches, PB6/PB7 functions, handshake and control lines, shift-register modes and interactive pin controls |
| ACIA (6551 family) | Generic 6551, W65C51S and W65C51N models; frame-timed transmission and reception, interrupts, TCP and native serial |
| HD44780-compatible LCD | Configurable VIA connections, 4/8-bit interfaces, display and cursor control, busy flag, CGRAM glyphs, 5×8 and single-line 5×10 characters, selectable A00/A02 or custom character ROM |
| SPI SD card | SDSC, SDHC and SDXC card models, image-backed or temporary RAM media, configurable timing, read/write protection and image management |

The integrated **Help → Emulated Hardware** reference describes the supported capabilities and limitations of each device.

### SD cards and filesystems

Develop block-storage and filesystem software without a physical card.

- Single- and multi-block reads/writes, command and data CRC handling, erase operations, capacity reporting and standard/high-speed SPI selection.
- SDSC byte addressing and SDHC/SDXC block addressing; capacity model up to 2 TiB.
- Configurable strict timing for read delay, write/erase busy periods and SPI clock limits.
- Attach, Create, Eject, Duplicate, Wipe and Format controls; read-only protection.
- Create raw, FAT12, FAT16, FAT32 or partitioned exFAT test images.
- Temporary RAM-backed cards, up to 128 MiB per card and 256 MiB in total, subject to memory availability; save or discard the card when ejecting or exiting.

The built-in exFAT formatter creates empty MBR-partitioned test volumes from 32 MiB to 2 TiB. Large formatted images require a sparse-capable host filesystem; raw creation above 32 GiB is disabled, and duplicating a large sparse image may allocate its full size. Formatting and logical wiping require confirmation; wiping is not secure erasure.

Creating a formatted image is different from providing a guest filesystem driver. Native assembly libraries are supplied for FAT16 and FAT32, but not FAT12 or exFAT. Avoid opening a writable card image simultaneously in the simulator and a host filesystem utility.

### Serial communications

Connect the ACIA to a real or USB serial port, or exchange data with an external terminal through raw IPv4 TCP. This is useful for developing monitor programs, serial consoles and hardware communication routines.

For a local PuTTY session, configure **Raw**, host `127.0.0.1`, port `6551`, and turn local echo and local line editing off. Use the matching TCP and ACIA settings in the simulator. The supplied serial examples demonstrate interactive communication and console logging.

### Machine profiles

A profile describes the virtual computer: CPU, frequency, memory, peripheral addresses, connections and storage configuration. Profiles can be saved, imported/exported through the clipboard or embedded in source comments alongside the program.

When a program is assembled and emulated, its source profile overrides the saved settings. Later manual profile selections or changes in the simulator take precedence for that session. Source profiles can select the CPU and, for NMOS 6502 only, turn undocumented opcodes on or off; inappropriate processor/opcode settings are rejected.

Automatic writable SD mounts and automatic ACIA connections require approval by default. The personal **Suppress hardware security warnings** preference can suppress those approval prompts, but destructive operations and unsaved RAM-card confirmations remain. Raw TCP is unauthenticated and defaults to loopback; only expose it to trusted networks.

See the [Source Profile Guide](6502caEd-Source-Profile-Guide.md) for syntax, configuration options and examples.

## Assembly libraries and demo projects

The project includes relocatable, native assembly routines and examples that can be adapted to your own programs. They communicate through the emulated hardware registers rather than host-language display or filesystem calls.

| Library | Features |
| --- | --- |
| [HD44780 LCD](help/Libraries/LCD/HD44780/README.md) | 4/8-bit initialization, bounded busy-flag polling or timed writes, text, cursor positioning, custom characters and display/font controls |
| [FAT16](help/Libraries/SDCARD/fat16/README.md) | Mount, format, list root entries, create, read, write, append, seek, close and delete files |
| [FAT32](help/Libraries/SDCARD/fat32/README.md) | File operations, 28-bit cluster addressing, mirrored FAT updates and root-directory chain growth |
| Raw SD | SPI initialization, card capacity and 512-byte sector access |
| ACIA examples | Serial driver and interactive terminal demonstrations |

The FAT libraries use 512-byte sectors, short 8.3 filenames, root-directory files and one open file at a time. Subdirectories and long filenames are not implemented.

The [demo collection](help/Examples/README.md) includes hardware and CPU examples. LCD demonstrations normally use busy-flag polling; a separate write-only example demonstrates fixed timing for wiring without a read/write connection.

## Building from source

The source is written in C11 and uses CMake 3.20 or newer. Run the following commands from the outer repository root, beside the top-level `CMakeLists.txt`.

### Linux

Install the development dependencies for all editions on Mint, Ubuntu or Debian:

```bash
sudo apt update
sudo apt install build-essential cmake pkg-config \
  libncurses-dev libgtk-4-dev libgtksourceview-5-dev
```

Build the CLI, TUI, GTK editor and simulator:

```bash
cmake -S . -B build \
  -DCMAKE_BUILD_TYPE=Release \
  -DED_BUILD_TUI=ON \
  -DED_BUILD_GTK=ON \
  -DED_BUILD_SIM=ON
cmake --build build --parallel
```

Launch a built executable from the repository root:

```bash
./build/6502caEd/6502caEdGtk
./build/6502caEd/6502caEd hello.asm
./build/6502caEd/6502ca-cli --help
```

For a CLI-only build, only `build-essential` and `cmake` are needed. Set all three `ED_BUILD_*` options to `OFF`.

| CMake option | Default | Purpose |
| --- | --- | --- |
| `ED_BUILD_TUI` | ON | Build the terminal editor |
| `ED_BUILD_GTK` | OFF | Build the GTK graphical editor |
| `ED_BUILD_SIM` | OFF | Include the simulator; requires GTK |

The CLI is always built. Supplied CMake presets use Ninja and require CMake 3.25 or newer.

### Windows

The Windows build uses MSYS2 UCRT64/MinGW, CMake and the bundled PowerShell build workflow. Inno Setup is used for installer packaging. Follow the [Windows build guide](6502caEd_Windows_Build_Guide.md) for the complete prerequisites and setup.

### Building distribution packages

Use `build_Installers.sh` for Linux packages and `build_Windows.ps1` for Windows. Component versions are configured in `versions.txt`. Preview output filenames with `bash build_Installers.sh --list` or `.\build_Windows.ps1 -List` in PowerShell. Generated installers are placed in `installers/`.

## Accuracy and compatibility

6502caEd has undergone extensive automated testing of instruction semantics, arithmetic, cycle totals, interrupt behaviour, banked memory, assembly output, debugging, peripheral models and file handling. CPU results have been checked against independent 6502/65C02 functional tests and selected 65816 single-instruction references; assembly encodings have also been compared against 64tass.

The simulator is intended for software development and learning, not electrical or transistor-level hardware reproduction. Important limitations include:

- **CPU and timing:** not every physical-chip behaviour or 65816 native vector has been independently verified. ABORT, precise bus phases, electrical behaviour and all dummy accesses are not fully modelled. Unstable undocumented NMOS opcodes are representative; peripheral timing advances at instruction boundaries.
- **Memory:** peripheral registers map to bank zero on the 65816. The TUI is limited to the 64 KiB assembly interface.
- **SD:** SPI only; native SD bus, UHS, SD Express and card security features are not emulated. Formatted images are for development/testing rather than certified physical-card formatting.
- **Serial and LCD:** serial operates at frame/byte level rather than modelling electrical signals or all modem features. LCD character shapes and timing are representative.

Validate timing-critical firmware and device interactions on your intended physical hardware before deployment. Platform and installer compatibility should be assessed independently of source-level regression results.

## Documentation and resources

- [User manual](help/help.md) — assembly language, editor features, CPU and simulator configuration.
- [Offline HTML manual](help/help.html) — open locally in a browser or from the installed application.
- [Source Profile Guide](6502caEd-Source-Profile-Guide.md) — embed reproducible hardware settings in your assembly source.
- [HD44780 LCD and VIA guide](help/44780-lcd-via-guide/guide/44780_lcd_via.md) — wiring and programming guidance.
- [Assembly examples](help/Examples/README.md) and [libraries](help/Libraries/).
- [Windows build guide](6502caEd_Windows_Build_Guide.md).
- [Change log](6502caEd-Change-Log.md) and [release notes](RELEASE_NOTES.md).

## Contributing

Bug reports, documentation improvements and focused pull requests are welcome.

When reporting a problem, please include your operating system, application version and a description of the expected and observed behaviour. For assembler issues, a minimal assembly source and the exact command or diagnostic are particularly helpful. For simulator issues, include the CPU, machine profile and steps needed to reproduce the problem.

## Licence

© 2026 MJD. The project's own code is released under the **MIT License**. See [LICENSE](LICENSE).

GTK, GtkSourceView, curses, bundled runtime libraries and other third-party components retain their respective licences. See [THIRD_PARTY_NOTICES.txt](THIRD_PARTY_NOTICES.txt) for attribution and licence details.

The applications do not require licence acceptance at startup. Licence information is available under **Help → About** in the GTK application and through `6502ca-cli --license`.
