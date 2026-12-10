// SPDX-License-Identifier: MIT
import assert from 'node:assert/strict';
import test from 'node:test';
import {pathToFileURL} from 'node:url';
import {resolve} from 'node:path';

const out = process.env.MUSASHI_WASM_DIR || '.build/wasm';
const url = file => pathToFileURL(resolve(out, file)).href;
test('68000 resets from ROM and sends bytes over the bench UART', async () => {
    const {default: create} = await import(url('musashi.mjs'));
    const output = [];
    const cpu = await create({onSerial: value => output.push(value)});
    cpu._bw68k_init(0);
    cpu.HEAPU8.set([
        0x00, 0x20, 0x00, 0x00, // Initial SP
        0x00, 0x00, 0x00, 0x08, // Initial PC
        0x13, 0xfc, 0x00, 0x41, 0x00, 0xf0, 0x00, 0x02, // MOVE.B #'A',$f00002
        0x60, 0xfe
    ], cpu._bw68k_rom());
    cpu._bw68k_reset(0, 0);
    assert.ok(cpu._bw68k_run(400) > 0);
    assert.deepEqual(output, [65]);
    assert.equal(cpu._bw68k_run(100001), -1);
});

function elfWithInstructions(words) {
    const bytes = new Uint8Array(84 + words.length * 2);
    bytes.set([127, 69, 76, 70, 1, 2, 1]);
    const d = new DataView(bytes.buffer);
    for (const [at, n] of [[16, 2], [18, 4], [40, 52], [42, 32], [44, 1]]) d.setUint16(at, n);
    for (const [at, n] of [[20, 1], [24, 0x08000054], [28, 52], [52, 1],
        [60, 0x08000000], [68, bytes.length], [72, bytes.length], [76, 5]]) d.setUint32(at, n);
    words.forEach((word, i) => d.setUint16(84 + i * 2, word));
    return bytes;
}

test('static ELF runner executes a bounded 68K Linux process', async () => {
    const {runLinux68k} = await import(url('linux68k.mjs'));
    const bytes = elfWithInstructions([0x7001, 0x7207, 0x4e40]); // exit(7)
    assert.equal((await runLinux68k(bytes)).exitCode, 7);
    bytes.set([0x60, 0xfe], 84);
    await assert.rejects(runLinux68k(bytes, {maxCycles: 300}), /cycle limit/);
    new DataView(bytes.buffer).setUint32(24, 0x09000000);
    await assert.rejects(runLinux68k(bytes), /entry point/);
});

test('the 68000 Linux console executes baseline instructions and rejects a 68020 opcode', async () => {
    const {runLinux68k} = await import(url('linux68k.mjs'));
    const exit = [0x7001, 0x7207, 0x4e40]; // exit(7)
    assert.equal((await runLinux68k(elfWithInstructions(exit), {cpu: 68000})).exitCode, 7);
    const extb = elfWithInstructions([0x49c0, ...exit]); // EXTB.L D0, added on the 68020
    assert.equal((await runLinux68k(extb, {cpu: 68040})).exitCode, 7);
    await assert.rejects(runLinux68k(extb, {cpu: 68000}), /Illegal instruction on the 68000 CPU/);
});

test('68000 BCD and DIVU flags match the hardware (SingleStepTests 68000)', async () => {
    const {runLinux68k} = await import(url('linux68k.mjs'));
    const exitWith = words => runLinux68k(elfWithInstructions(
        [0x44fc, 0x0000, ...words, 0x2200, 0x7001, 0x4e40]), {cpu: 68000}); // ... exit(D0)
    // Invalid BCD digits: the decimal correction follows the binary half-carries.
    assert.equal((await exitWith([0x707f, 0x7215, 0xc101])).exitCode, 0x9a); // ABCD $15,$7F
    assert.equal((await exitWith([0x700a, 0x7200, 0x8101])).exitCode, 0x0a); // SBCD 0,$0A
    assert.equal((await exitWith([0x7001, 0x4800])).exitCode, 0x99);         // NBCD with X clear
    // DIVU overflow leaves the register, sets V and always clears C.
    const overflow = [0x7200, 0x203c, 0x0001, 0x0000, 0x44fc, 0x0001, 0x80fc, 0x0001,
        0x55c1, 0x2001]; // MOVE.L #$10000,D0; set C; DIVU #1,D0; SCS D1; MOVE.L D1,D0
    assert.equal((await exitWith(overflow)).exitCode, 0);
});

test('FP registers preserve a bit beyond double precision across arithmetic', async () => {
    const {runLinux68k} = await import(url('linux68k.mjs'));
    const program = elfWithInstructions([
        0xf23c, 0x5400, 0x4340, 0, 0, 0, // FMOVE.D #2^53,FP0
        0xf23c, 0x4022, 0, 1,           // FADD.L #1,FP0
        0xf23c, 0x5428, 0x4340, 0, 0, 0, // FSUB.D #2^53,FP0
        0xf201, 0x6000,                  // FMOVE.L FP0,D1
        0x7001, 0x4e40                  // exit(D1)
    ]);
    assert.equal((await runLinux68k(program)).exitCode, 1);
});

test('CPU reset clears the Wasm console floating-point registers', async () => {
    const {default: create} = await import(url('musashi.mjs'));
    const observed = [];
    const cpu = await create({onTrap: trap => {
        assert.equal(trap, 0);
        observed.push(cpu._bw68k_get(1));
        cpu._bw68k_yield();
        return 1;
    }});
    const first = elfWithInstructions([0xf23c, 0x4000, 0, 17, 0xf201, 0x6000, 0x4e40]);
    const second = elfWithInstructions([0xf201, 0x6000, 0x4e40]);
    cpu._bw68k_init(1);
    for (const program of [first, second]) {
        cpu.HEAPU8.set(program, cpu._bw68k_ram());
        cpu._bw68k_reset(0x08000054, 0x080ffff4);
        assert.ok(cpu._bw68k_run(1000) > 0);
    }
    assert.deepEqual(observed, [17, 0]);
});

test('unsupported floating-point instructions report the guest opcode and PC', async () => {
    const {runLinux68k} = await import(url('linux68k.mjs'));
    const bytes = elfWithInstructions([0xf200, 0x000e]); // FSIN.X FP0,FP0
    await assert.rejects(runLinux68k(bytes), /Unsupported 68K floating-point instruction 0xf200 0x000e at 0x08000054/);
});
