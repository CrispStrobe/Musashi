/* SPDX-License-Identifier: MIT */
#include <stdint.h>
#include <string.h>
#include <emscripten.h>
#include "m68k.h"

#define ROM_BYTES (64u * 1024u)
#define RAM_BYTES (1024u * 1024u)
#define BOARD_RAM 0x00100000u
#define LINUX_RAM 0x08000000u
#define UART_STATUS 0x00f00000u
#define UART_DATA 0x00f00002u
#define UART_CAPACITY 256u

static uint8_t rom[ROM_BYTES];
static uint8_t ram[RAM_BYTES];
static uint8_t rx[UART_CAPACITY];
static unsigned head, queued, fault;
static int linux_mode;
#ifdef BW68K_SOFTFLOAT3_CORE
static uint32_t fpu_fault_pc;
static uint32_t fpu_fault_words;

void bw68k_fpu_fault(uint32_t pc, uint16_t opcode, uint16_t extension)
{
    if (!fault) {
        fault = 2;
        fpu_fault_pc = pc;
        fpu_fault_words = ((uint32_t)opcode << 16) | extension;
    }
    m68k_end_timeslice();
}

EMSCRIPTEN_KEEPALIVE uint32_t bw68k_fpu_fault_pc(void) { return fpu_fault_pc; }
EMSCRIPTEN_KEEPALIVE uint32_t bw68k_fpu_fault_words(void) { return fpu_fault_words; }
#endif
static uint32_t entry;

EM_JS(void, emit_byte, (unsigned value), {
    Module['onSerial']?.(value);
});
EM_JS(int, linux_trap, (int trap), {
    return Module['onTrap']?.(trap) ?? 0;
});

static unsigned memory_fault(void)
{
    if (!fault) fault = 1;
    m68k_end_timeslice();
    return 0;
}

unsigned int m68k_read_memory_8(unsigned int address)
{
    const uint32_t base = linux_mode ? LINUX_RAM : BOARD_RAM;
    if (address >= base && address - base < RAM_BYTES)
        return ram[address - base];
    if (address < ROM_BYTES)
        return rom[address];
    if (!linux_mode && address == UART_STATUS)
        return 2u | (queued != 0u ? 1u : 0u);
    if (!linux_mode && address == UART_DATA) {
        if (!queued) return 0;
        const unsigned byte = rx[head];
        head = (head + 1) % UART_CAPACITY;
        queued--;
        return byte;
    }
    return memory_fault();
}

unsigned int m68k_read_memory_16(unsigned int address)
{
    return (m68k_read_memory_8(address) << 8) | m68k_read_memory_8(address + 1);
}

unsigned int m68k_read_memory_32(unsigned int address)
{
    return (m68k_read_memory_16(address) << 16) | m68k_read_memory_16(address + 2);
}

void m68k_write_memory_8(unsigned int address, unsigned int value)
{
    const uint32_t base = linux_mode ? LINUX_RAM : BOARD_RAM;
    if (address >= base && address - base < RAM_BYTES)
        ram[address - base] = (uint8_t)value;
    else if (!linux_mode && address == UART_DATA)
        emit_byte(value & 255);
    else if (linux_mode || address != UART_STATUS)
        memory_fault();
}

void m68k_write_memory_16(unsigned int address, unsigned int value)
{
    m68k_write_memory_8(address, value >> 8);
    m68k_write_memory_8(address + 1, value);
}

void m68k_write_memory_32(unsigned int address, unsigned int value)
{
    m68k_write_memory_16(address, value >> 16);
    m68k_write_memory_16(address + 2, value);
}

unsigned int m68k_read_disassembler_8(unsigned int a) { return m68k_read_memory_8(a); }
unsigned int m68k_read_disassembler_16(unsigned int a) { return m68k_read_memory_16(a); }
unsigned int m68k_read_disassembler_32(unsigned int a) { return m68k_read_memory_32(a); }

EMSCRIPTEN_KEEPALIVE uint8_t *bw68k_rom(void) { return rom; }
EMSCRIPTEN_KEEPALIVE uint8_t *bw68k_ram(void) { return ram; }

EMSCRIPTEN_KEEPALIVE void bw68k_init(int user_mode)
{
    linux_mode = user_mode != 0;
    fault = head = queued = entry = 0;
    memset(rom, 0, sizeof rom);
    memset(ram, 0, sizeof ram);
    m68k_init();
    m68k_set_cpu_type(linux_mode ? M68K_CPU_TYPE_68040 : M68K_CPU_TYPE_68000);
    if (linux_mode) m68k_set_trap_instr_callback(linux_trap);
}

static void vector(unsigned address, uint32_t value)
{
    rom[address] = value >> 24;
    rom[address + 1] = value >> 16;
    rom[address + 2] = value >> 8;
    rom[address + 3] = value;
}

EMSCRIPTEN_KEEPALIVE void bw68k_reset(uint32_t linux_entry, uint32_t linux_sp)
{
    fault = head = queued = 0;
    if (linux_mode) {
        entry = linux_entry;
        vector(0, linux_sp);
        vector(4, entry);
    }
    m68k_pulse_reset();
}

EMSCRIPTEN_KEEPALIVE int bw68k_run(int cycles)
{
    if (fault || cycles < 1 || cycles > 100000) return -1;
    const int used = m68k_execute(cycles);
    return fault ? -(int)fault : used;
}

EMSCRIPTEN_KEEPALIVE uint32_t bw68k_get(unsigned reg)
{
    return m68k_get_reg(NULL, (m68k_register_t)reg);
}

EMSCRIPTEN_KEEPALIVE void bw68k_set(unsigned reg, uint32_t value)
{
    m68k_set_reg((m68k_register_t)reg, value);
}

EMSCRIPTEN_KEEPALIVE void bw68k_yield(void) { m68k_end_timeslice(); }

EMSCRIPTEN_KEEPALIVE int bw68k_rx(unsigned byte)
{
    if (queued == UART_CAPACITY) return 0;
    rx[(head + queued++) % UART_CAPACITY] = (uint8_t)byte;
    return 1;
}
