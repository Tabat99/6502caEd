/* Headless A5 regression tests: PEI, ROM reload, ROM mapping, opcode decode. */
#include "sim.h"
#include "opcode_disasm.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static uint8_t ram[1u << 24];
static uint8_t read_ram(uint32_t a, void *ud) { (void)ud; return ram[a]; }
static void write_ram(uint32_t a, uint8_t v, void *ud) { (void)ud; ram[a] = v; }
static uint8_t read_marker(uint32_t a, void *ud) { (void)a; return *(uint8_t *)ud; }
static void write_marker(uint32_t a, uint8_t v, void *ud) { (void)a; *(uint8_t *)ud = v; }

static void check_pei(void) {
    for (int emu = 0; emu <= 1; ++emu) {
        for (int aligned = 0; aligned <= 1; ++aligned) {
            cpu_state_t c; cpu_init(&c, CPU_65816);
            c.emulation = emu; c.SP = 0x1ff; c.PC = 0x8000;
            c.D = aligned ? 0x1200 : 0x12ff;
            ram[0x8000] = 0xd4; ram[0x8001] = aligned ? 0xff : 0;
            ram[0x12ff] = 0x34; ram[0x1300] = 0x56; ram[0x1200] = 0x99;
            assert(cpu_step(&c,read_ram,write_ram,NULL) == 6 + !aligned);
            assert(ram[0x1ff] == 0x56 && ram[0x1fe] == 0x34);
        }
    }
}
static void check_reload(void) {
    sim_t s; assert(sim_init(&s,CPU_65816,sizeof ram));
    assert(mem_add_ram(&s.mem,0,sizeof ram,0,"RAM"));
    ram[0x18000] = 0x42;
    assert(sim_reload_rom(&s,ram,sizeof ram));
    s.mem.ram[0x18000] = 0x99;
    assert(sim_reload_rom(&s,ram,65536));
    assert(s.rom_image[0x18000] == 0x42);
    assert(s.mem.ram[0x18000] == 0x99);
    assert(sim_reload_rom(&s,ram,sizeof ram));
    sim_free(&s);
}
static void check_maps(void) {
    mem_t m; assert(mem_init(&m,sizeof ram));
    assert(mem_add_ram(&m,0,sizeof ram,0,"RAM"));
    uint8_t a = 0x42, b = 0x73;
    m.ram[0x8000] = 0x10; m.ram[0x18000] = 0x20;
    assert(mem_add_banked_io_peek(&m,0x8000,1,1,true,NULL,NULL,read_marker,write_marker,read_marker,&a,"ROM"));
    assert(mem_read(0x8000,&m) == 0x10 && mem_read(0x18000,&m) == 0x42);
    assert(mem_peek(&m,0x18000) == 0x42);
    mem_write(0x18000,0x44,&m); assert(a == 0x44 && m.ram[0x8000] == 0x10);
    assert(mem_add_banked_io_peek(&m,0xc000,1,-1,true,NULL,NULL,read_marker,write_marker,read_marker,&b,"ROM"));
    assert(mem_read(0xffc000,&m) == 0x73 && mem_read(0xc000,&m) == 0x73);
    mem_clear_io(&m);
    bool enabled = false; uint8_t bank = 1;
    assert(mem_add_banked_io_peek(&m,0x8000,1,0,false,&enabled,&bank,read_marker,write_marker,read_marker,&a,"ROM"));
    assert(mem_add_banked_io_peek(&m,0x8000,1,1,false,&enabled,&bank,read_marker,write_marker,read_marker,&b,"ROM"));
    assert(mem_read(0x8000,&m) == a);
    enabled = true; assert(mem_read(0x8000,&m) == b);
    bank = 2; assert(mem_read(0x8000,&m) == 0x10);
    mem_free(&m);
}
static void check_decode(void) {
    const char *names[] = {"RMB","SMB","BBR","BBS"};
    unsigned bases[] = {7,0x87,15,0x8f};
    for (unsigned n=0;n<4;++n) for (unsigned bit=0;bit<8;++bit) {
        char expected[8]; snprintf(expected,sizeof expected,"%s%u",names[n],bit);
        unsigned opcode = bases[n]+bit*16;
        op_t op = opcode_decode(OP_CPU_65C02,opcode,false,false);
        assert(op.mn && strcmp(op.mn,expected)==0);
        op = opcode_decode(OP_CPU_65816,opcode,false,false);
        assert(op.mn && strcmp(op.mn,expected)!=0);
    }
    assert(!strcmp(opcode_decode(OP_CPU_65816,2,false,false).mn,"COP"));
    assert(!strcmp(opcode_decode(OP_CPU_65816,0xfc,false,false).mn,"JSR"));
}
int main(void) {
    check_pei(); check_reload(); check_maps(); check_decode();
    puts("PASS: PEI (native/emulation, aligned/unaligned), snapshot integrity, ROM bank mapping and opcode decode");
    return 0;
}
