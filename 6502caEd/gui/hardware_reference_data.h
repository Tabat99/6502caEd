#pragma once
/* Offline hardware reference: programming-level coverage assessed from the
 * simulator, assembler and supplied libraries. Grouped CPU families and peripheral models. */
typedef enum { HW_NMOS, HW_CMOS, HW_IO, HW_STORAGE_DISPLAY } hardware_group_t;
typedef struct {
    const char *label, *url;
} hardware_reference_link_t;
typedef struct {
    hardware_group_t group;
    const char *name, *model, *overview, *implemented, *variants, *limitations;
    hardware_reference_link_t references[3];
} hardware_reference_entry_t;

static const hardware_reference_entry_t hardware_reference[] = {
    {HW_NMOS, "6502 (NMOS)", "CPU setting: 6502 — shared NMOS core",
     "The original 8-bit 6502 family has a 16-bit address bus (64 KiB), an accumulator, two index registers, zero-page addressing, a page-one stack and interrupt vectors.",
     "• Documented instructions and addressing modes, binary and BCD arithmetic, branches, RESET, IRQ, NMI, BRK and RTI.\n"
     "• NMOS indirect JMP page-wrap behaviour and NMOS decimal flag behaviour. PLP/RTI ignore the saved break bit (B is synthesized when pushing status).\n"
     "• All 256 opcode encodings: official instructions, undocumented operations including ANC, ALR, ARR, XAA, AXS, AHX, TAS, SHY, SHX and LAS, unofficial NOPs and SBC, and JAM/KIL.\n"
     "• The P13 Klaus functional image passed independently. Instruction stepping, breakpoints, memory-mapped I/O and optional external bank switching. P11 tests all 256 base opcode cycle counts, including undocumented operations; memory RMW writes the original byte before the result.",
     "• MOS Technology 6502 (including 6502A/6502B speed grades), Rockwell R6502 and Synertek SY6502 use the same documented programming instruction set; select 6502 for any of these.\n"
     "• No manufacturer-specific undocumented instruction set is selected. Undocumented behaviour may differ between physical chips or revisions. Use 6502u / Allow undocumented opcodes or the NMOS source-profile key allow_undoc = 1 for the supported assembler mnemonics. Setting allow_undoc = 0 disables those mnemonics; omit the key for CMOS CPUs.",
     "• Unstable undocumented operations have a representative deterministic NMOS model (XAA uses an internal $EE mask; immediate LAX loads the operand). Masked stores model high-byte corruption on page crossing; physical chip and bus variations are not reproduced.\n"
     "• The optional $DB=STP setting is an emulator convenience. On NMOS hardware $DB is an undocumented DCP encoding, not STP.\n"
     "• Instruction cycle totals and RMW operand accesses are modelled, but addressing dummy accesses, exact interrupt sampling and sub-instruction peripheral timing are not fully modelled. Code depending on I/O side effects during such accesses or cycle-exact hardware timing requires additional validation.",
     {{"MOS Technology data book (external)", "https://bitsavers.trailing-edge.com/components/mosTechnology/_dataBooks/1982_MOS_Technology_Data_Catalog.pdf#page=33"},
      {"Rockwell / WDC replacement reference (external)", "https://www.westerndesigncenter.com/wdc/AN-007_65xx_Replacements_Cross_Reference.php"},
      {"Synertek reference manual (external)", "https://bitsavers.trailing-edge.com/pdf/synertek/sym/SYM-1_Reference_Manual_198101.pdf#page=166"}}},
    {HW_CMOS, "65C02 (CMOS)", "CPU setting: 65C02 — shared CMOS core",
     "An enhanced 8-bit 6502 with the same 64 KiB logical address space, additional instructions and addressing modes, and changes to arithmetic and interrupt behaviour.",
     "• Standard 6502 instructions, CMOS decimal flags and indirect JMP behaviour. P13 checks valid BCD and WDC-style SBC results for invalid digit encodings; invalid BCD is not portable.\n"
     "• BRA, STZ, TSB, TRB, PHX/PLX, PHY/PLY, accumulator INC/DEC, BIT additions, indexed indirect JMP and zero-page indirect operands.\n"
     "• RMB0–7, SMB0–7, BBR0–7, BBS0–7, WAI and STP.\n"
     "• P11 tests all 256 base opcode cycle counts, decimal ADC/SBC (+1), indexed shifts/rotates (6 or 7 cycles), INC/DEC absolute,X (7) and indirect JMP (6). Memory RMW reads the operand twice and writes the result once.\n"
     "• The P13 Klaus extended CMOS functional image passed independently. Instruction stepping, breakpoints and memory-mapped I/O.",
     "• Rockwell R65C02: includes the bit manipulation and bit branch families RMB, SMB, BBR and BBS; WAI and STP are not part of the R65C02 instruction set.\n"
     "• WDC W65C02S: includes those four bit instruction families as well as WAI and STP.\n"
     "• The assembler and emulator use one shared 65C02 instruction set including all these additions. They do not reject WAI or STP specifically for Rockwell targets. Avoid these instructions when targeting a Rockwell R65C02.",
     "• The shared core uses WDC W65C02S reserved NOP lengths and nominal cycles for all 44 encodings. Other CMOS variants may differ. Dummy bus accesses are not cycle-exact.\n"
     "• Addressing dummy accesses, exact interrupt sampling and sub-instruction peripheral timing are not fully modelled. Cycle-exact I/O side effects and delay routines should be checked on the intended hardware.",
     {{"WDC W65C02S data sheet (external)", "https://www.westerndesigncenter.com/documentation/w65c02s.pdf"},
      {"Rockwell R65C02 data book (external)", "https://ftpmirror.your.org/pub/misc/bitsavers/components/rockwell/_dataBooks/1987_Rockwell_Controller_Products_Databook.pdf#page=19"},
      {"WDC assembler CPU compatibility notes (external)", "https://www.westerndesigncenter.com/wdc/documentation/Assembler_Linker.pdf"}}},
    {HW_CMOS, "65816 (CMOS) — WDC W65C816S", "CPU setting: 65816 — partial native-mode emulation",
     "An 8/16-bit processor with an 8-bit external data bus and a 24-bit address bus (16 MiB). It starts in an 8-bit emulation mode and can enter native mode with selectable register widths and banked addressing.",
     "• Emulation/native mode switching, REP/SEP and accumulator/index width flags.\n"
     "• 16-bit arithmetic/load/store paths, direct page and stack-relative addressing, program/data bank registers and long addressing.\n"
     "• Banked program counter, native interrupt vectors and stack handling, JSL/RTL, JML, COP, PEI/PEA/PER and MVN/MVP block moves.\n"
     "• WAI/STP, memory access up to 24 bits in the simulator, stepping and width-aware disassembly.\n"
     "• P11 tests all 256 base opcode cycle counts in both modes, M/X width and direct-page penalties, branches and interrupt entry/return. Emulation RMW writes the old byte then the result; native wide RMW writes the high result byte before the low byte.",
     "• The 65816 is a distinct CPU target, not simply a 65C02 with wider registers. RMB/SMB and BBR/BBS are not 65816 instructions; their opcodes have other meanings.\n"
     "• The M and X flags affect immediate operand length and register width in native mode.",
     "• P13 adds exhaustive eight-bit and sampled sixteen-bit arithmetic/logic checks, banked addressing, branches and stack/status cases. The P13 reference adapter also passes the selected 65816 emulation/native-mode reference cases with cycle totals. Native-mode instruction semantics are not exhaustively verified against independent hardware vectors; validate timing-sensitive and boundary-dependent routines.\n"
     "• Addressing dummy accesses, exact interrupt sampling, sub-instruction peripheral timing and the ABORT hardware interrupt are not fully modelled.\n"
     "• The 65816 assembler core, CLI and GTK assembly support sparse 24-bit assembly and raw binary export. GTK Memory Viewer can inspect and edit all banks (P10h.3). GTK Memory Map shows all 256 banks, per-bank usage and read-only snapshot navigation (P10h.4). GTK Assemble & Emulate and Reload ROM directly load sparse images into mapped physical banks with conflict validation (P10h.5). Banked TUI assembly remains limited; peripheral registers currently map to bank zero, while ROM overlays support per-bank or mirrored mapping.",
     {{"WDC W65C816S data sheet (external)", "https://www.westerndesigncenter.com/wdc/documentation/w65c816s.pdf"}}},
    {HW_IO, "VIA — 6522 / 65C22", "Logical register-level emulation · up to two VIAs",
     "The Versatile Interface Adapter connects a CPU to parallel I/O and timed peripherals. Each instance contains two programmable 8-bit ports, two timers, interrupt controls, handshaking and a serial shift register.",
     "• Two independently configured VIAs, each with a 16-register memory map, port registers, data direction and input latches.\n"
     "• T1 one-shot and continuous interrupts, PB7 pulse/square-wave output, T2 timed and PB6 falling-edge counting.\n"
     "• CA1/CB1 edge detection; CA2/CB2 dependent/independent interrupts, handshake, pulse and fixed outputs. All four control pins can be observed and manually driven when configured as inputs.\n"
     "• All eight ACR shift modes: disabled, PHI2, T2-derived and external CB1 clocks, serial CB2 input/output and continuous output.\n"
     "• IFR/IER, shared IRQ aggregation and non-destructive debugger reads. Configurable PA/PB wiring to LCD and SPI SD peripherals.",
     NULL,
     "• Common logical model, not separate NMOS and CMOS silicon variants. PB7 timer output requires DDRB7 and ACR7. Electrical loading, bus holding and asynchronous clock glitches are not simulated.\n"
     "• Peripheral cycles are advanced after each CPU instruction. Exact bus-phase timing, simultaneous access/interrupt races and the hardware coupling between T2 counter readback and the serial clock divider are not fully modelled.\n"
     "• External control transitions are supplied as synchronous logical events; the GUI samples fast signals rather than showing each pulse. CB1/CB2 are not part of the LCD or SPI pin-mapping selectors; use PA/PB bit-banged SPI for SD.",
     {{"WDC W65C22 datasheet (external)", "https://www.westerndesigncenter.com/documentation/w65c22.pdf"}}},
    {HW_IO, "ACIA — 6551 / W65C51S / N", "Frame-timed byte-level UART · three selectable models",
     "The Asynchronous Communications Interface Adapter provides serial transmission and reception, programmable framing, interrupt control and modem signals. The simulator offers Generic 6551, W65C51S and W65C51N settings.",
     "• Four mapped registers: DATA, STATUS, COMMAND and CONTROL; receive-ready, overrun, transmit-ready and latched interrupt status. Reading STATUS acknowledges IRQ; DATA clears receive/error flags. Debugger reads do not acknowledge or consume them.\n"
     "• Cycle-scheduled transmit and receive frames, separate holding/shift registers for Generic/S, RX overrun preserving the unread byte, and logical byte echo.\n"
     "• Baud selection 50–19,200, word length 5–8 bits, stop duration and parity-format decoding. W65C51N uses no parity or TX IRQ; its code-zero baud models 115200.\n"
     "• Optional W65C51N fault exposes TDRE while busy and counts replaced in-flight bytes.\n"
     "• Guest programmed reset retains control and parity settings; Reset Hardware clears command/control and pending frames. Configurable IPv4 TCP listener (loopback by default) or native POSIX/Windows serial transport; connection changes approximate modem status. Profiles may request automatic opening with user approval; Stop Listening closes the TCP listener and any client.",
     NULL,
     "• TCP and native transport operate on bytes, not individual UART bits. Parity/framing error injection, independent external clocks, exact break waveforms, full CTS/DSR/DCD handshakes and half-bit echo timing are not modelled. Select internal RX clock (CONTROL bit 4) to receive.\n"
     "• Host polling and CPU instruction boundaries add timing granularity. At very slow speeds a frame takes at least one CPU cycle; MAX uses a nominal 1 MHz for ACIA timing. Host serial driver capabilities vary, and the TX fault discards a byte rather than producing a corrupt waveform.",
     {{"WDC W65C51N datasheet (external)", "https://www.westerndesigncenter.com/wdc/documentation/w65c51n.pdf"},
      {"Rockwell R6551 datasheet (external)", "https://www.retrodocs.fr/wp-content/uploads/pdf/Rockwell-R6551.pdf"}}},
    {HW_STORAGE_DISPLAY, "LCD — HD44780", "Functional character LCD · timing approximation",
     "An HD44780-compatible display accepts commands and data via RS, R/W, E and a parallel data bus, with display memory, character glyphs and programmable custom characters.",
     "• Configurable 4-bit/8-bit VIA wiring, falling-E transfer handling and initialisation tracking.\n"
     "• DDRAM/address counter, CGRAM custom characters, display/cursor/blink controls, entry mode, clear/home, shifts and data reads.\n"
     "• 5×8 and single-line 5×10 rendering, eight or four CGRAM characters and all aliases, with an independent cursor row in 5×10 mode.\n"
     "• A00/A02-style built-in character tables, optional user-loaded 4 KiB character ROM, and common display geometries.\n"
     "• Permissive and strict cycle-based busy timing, warnings for certain invalid transfers and a display panel.",
     NULL,
     "• Built-in character patterns approximate the original ROM. Supply a matching character ROM to test exact glyphs or extended character codes.\n"
     "• Two-line mode uses 5×8; 5×10 uses single-line mode. Unusual module layouts such as dual-controller 40×4 displays may not map correctly.\n"
     "• Strict mode models busy periods but is not a complete test of E-pulse width or data setup/hold times.",
     {{NULL,NULL}}},
    {HW_STORAGE_DISPLAY, "SD Card — SPI", "Functional SPI storage · SDSC, SDHC and SDXC",
     "An SD memory card accessed through SPI mode 0, with chip select, serial clock, MOSI and MISO connected to configurable VIA pins. Sectors are stored in a host image file or a temporary RAM card.",
     "• SDSC byte addressing (up to 2 GiB; 1–512 byte transfers); SDHC/SDXC 512-byte block addressing, with compatible disk images up to 2 TiB.\n"
     "• CMD0/1/8/55/58 and ACMD41 initialisation; CMD9/10 registers; CMD13 status, ACMD13/22/23/42/51; CMD16 block length; CMD17/18 reads; CMD24/25 writes; CMD12 stop; CMD32/33/38 erase; CMD59 CRC control.\n"
     "• CMD6 default/high-speed selection, CRC, read-only images and configurable read/write/erase delays. Strict SPI clock limits: 400 kHz startup, 25 MHz default, up to 50 MHz negotiated high speed (configured ceiling still applies).\n"
     "• Raw and FAT12/16/32 creation; MBR-partitioned exFAT creation from 32 MiB to 2 TiB on disk. Wipe and Format operate on mounted writable images with confirmation. Temporary RAM cards support the same SPI protocol and can be saved or discarded. Automatically mounted writable disk images require approval unless personal hardware security warnings are suppressed; disabled SD devices do not request access.",
     NULL,
     "• The interface is SPI only; drivers using native SD bus transfers, unimplemented commands or card locking/authentication are not supported.\n"
     "• The supplied assembly FAT16/FAT32 libraries support short-name root-directory file operations, not subdirectories, long filenames or exFAT. Host image formatting does not supply a guest filesystem driver. SDXC with FAT32 is intended for compatibility testing.\n"
     "• Card timing is representative and configurable; code relying on exact physical-card performance needs testing on real hardware.\n"
     "• RAM cards are limited to 128 MiB per card and 256 MiB total, subject to available host memory. Unsaved RAM contents are lost on forced termination.",
     {{NULL,NULL}}}
};

#define HARDWARE_REFERENCE_COUNT ((int)(sizeof hardware_reference / sizeof hardware_reference[0]))
#define HARDWARE_REFERENCE_LINK_COUNT 3
