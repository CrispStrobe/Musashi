/* SPDX-License-Identifier: MIT
 * Single-instruction driver for the SingleStepTests/680x0 68000 suite.
 *
 * Reads tests on stdin in the line format written by sst68000.py:
 *   T <name-without-spaces>
 *   I d0..d7 a0..a6 usp ssp sr pc prefetch0 prefetch1 <n> (addr value)*n
 *   F d0..d7 a0..a6 usp ssp sr pc <n> (addr value)*n <cycles>
 * and prints one line per test: "<name> PASS <cycles>" or
 * "<name> FAIL <cycles> field:actual:expected ...". The CPU is the plain
 * 68000 with the repository's m68kconf.h, i.e. the configuration the
 * Brickwright Wasm bench ships (no prefetch, no address-error emulation).
 * build.sh passes SST_CFLAGS through, so the opt-in address-error emulation
 * can be graded with SST_CFLAGS=-DM68K_EMULATE_ADDRESS_ERROR=M68K_OPT_ON.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "m68k.h"

#define MEM_BYTES (1u << 24)
static unsigned char mem[MEM_BYTES];
static unsigned touched[1 << 16];
static unsigned touched_count;
static int touched_overflow;
static unsigned cpu_written[1 << 12];
static unsigned cpu_written_count;
static int running;

static void touch(unsigned a)
{
    if (touched_count < sizeof touched / sizeof touched[0]) touched[touched_count++] = a;
    else touched_overflow = 1;
    if (running && cpu_written_count < sizeof cpu_written / sizeof cpu_written[0]) cpu_written[cpu_written_count++] = a;
}
unsigned int m68k_read_memory_8(unsigned int a) { return mem[a & 0xffffff]; }
unsigned int m68k_read_memory_16(unsigned int a) { return (m68k_read_memory_8(a) << 8) | m68k_read_memory_8(a + 1); }
unsigned int m68k_read_memory_32(unsigned int a) { return (m68k_read_memory_16(a) << 16) | m68k_read_memory_16(a + 2); }
void m68k_write_memory_8(unsigned int a, unsigned int v) { a &= 0xffffff; mem[a] = (unsigned char)v; touch(a); }
void m68k_write_memory_16(unsigned int a, unsigned int v) { m68k_write_memory_8(a, v >> 8); m68k_write_memory_8(a + 1, v); }
void m68k_write_memory_32(unsigned int a, unsigned int v) { m68k_write_memory_16(a, v >> 16); m68k_write_memory_16(a + 2, v); }
unsigned int m68k_read_disassembler_8(unsigned int a) { return m68k_read_memory_8(a); }
unsigned int m68k_read_disassembler_16(unsigned int a) { return m68k_read_memory_16(a); }
unsigned int m68k_read_disassembler_32(unsigned int a) { return m68k_read_memory_32(a); }

static const m68k_register_t data_regs[15] = {
    M68K_REG_D0, M68K_REG_D1, M68K_REG_D2, M68K_REG_D3, M68K_REG_D4, M68K_REG_D5, M68K_REG_D6, M68K_REG_D7,
    M68K_REG_A0, M68K_REG_A1, M68K_REG_A2, M68K_REG_A3, M68K_REG_A4, M68K_REG_A5, M68K_REG_A6};
static const char *names[19] = {"d0","d1","d2","d3","d4","d5","d6","d7","a0","a1","a2","a3","a4","a5","a6","usp","ssp","sr","pc"};

static int read_u32s(unsigned *out, int n)
{
    for (int i = 0; i < n; i++) if (scanf("%u", &out[i]) != 1) return 0;
    return 1;
}

int main(void)
{
    static unsigned ram_a[1 << 16], ram_v[1 << 16];
    char tag[8], name[256];
    m68k_init();
    m68k_set_cpu_type(M68K_CPU_TYPE_68000);
    m68k_pulse_reset();
    while (scanf("%7s %255s", tag, name) == 2) {
        unsigned init[21], fin[19], n, cycles_expected;
        if (strcmp(tag, "T") || scanf("%7s", tag) != 1 || strcmp(tag, "I") || !read_u32s(init, 21) || scanf("%u", &n) != 1) return 2;
        for (unsigned i = 0; i < touched_count; i++) mem[touched[i]] = 0;
        if (touched_overflow) memset(mem, 0, sizeof mem);
        touched_count = 0; touched_overflow = 0;
        for (unsigned i = 0; i < n; i++) {
            unsigned a, v;
            if (scanf("%u %u", &a, &v) != 2) return 2;
            m68k_write_memory_8(a, v);
        }
        m68k_write_memory_16(init[18], init[19]);
        m68k_write_memory_16(init[18] + 2, init[20]);
        m68k_pulse_reset();
        m68k_execute(0); /* consumes the reset exception's cycles only */
        m68k_set_reg(M68K_REG_SR, init[17]);
        for (int i = 0; i < 15; i++) m68k_set_reg(data_regs[i], init[i]);
        m68k_set_reg(M68K_REG_USP, init[15]);
        m68k_set_reg(M68K_REG_ISP, init[16]);
        m68k_set_reg(M68K_REG_PC, init[18]);
        cpu_written_count = 0;
        running = 1;
        int cycles = m68k_execute(1);
        running = 0;
        if (scanf("%7s", tag) != 1 || strcmp(tag, "F") || !read_u32s(fin, 19) || scanf("%u", &n) != 1) return 2;
        if (n > sizeof ram_a / sizeof ram_a[0]) return 2;
        for (unsigned i = 0; i < n; i++) if (scanf("%u %u", &ram_a[i], &ram_v[i]) != 2) return 2;
        if (scanf("%u", &cycles_expected) != 1) return 2;
        unsigned actual[19];
        for (int i = 0; i < 15; i++) actual[i] = m68k_get_reg(NULL, data_regs[i]);
        actual[15] = m68k_get_reg(NULL, M68K_REG_USP);
        actual[16] = m68k_get_reg(NULL, M68K_REG_ISP);
        actual[17] = m68k_get_reg(NULL, M68K_REG_SR);
        actual[18] = m68k_get_reg(NULL, M68K_REG_PC);
        char out[4096];
        int len = 0, fail = 0;
        for (int i = 0; i < 19 && len < 3800; i++)
            if (actual[i] != fin[i]) { fail = 1; len += snprintf(out + len, sizeof out - len, " %s:%u:%u", names[i], actual[i], fin[i]); }
        /* Every final byte the suite lists, then any byte the core wrote that it does not list. */
        for (unsigned i = 0; i < n && len < 3800; i++)
            if (mem[ram_a[i] & 0xffffff] != ram_v[i]) { fail = 1; len += snprintf(out + len, sizeof out - len, " ram%u:%u:%u", ram_a[i], mem[ram_a[i] & 0xffffff], ram_v[i]); }
        for (unsigned i = 0; i < cpu_written_count && len < 3800; i++) {
            unsigned a = cpu_written[i], listed = 0;
            for (unsigned j = 0; j < n && !listed; j++) listed = (ram_a[j] & 0xffffff) == a;
            if (!listed && mem[a] != 0) { fail = 1; len += snprintf(out + len, sizeof out - len, " stray%u:%u:0", a, mem[a]); }
        }
        printf("%s %s %d %u%s\n", name, fail ? "FAIL" : "PASS", cycles, cycles_expected, fail ? out : "");
    }
    return 0;
}
