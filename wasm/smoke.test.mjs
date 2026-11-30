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

test('static ELF runner executes a bounded 68K Linux process', async () => {
    const {runLinux68k} = await import(url('linux68k.mjs'));
    const bytes = new Uint8Array(100);
    bytes.set([127, 69, 76, 70, 1, 2, 1]);
    const d = new DataView(bytes.buffer);
    for (const [at, n] of [[16, 2], [18, 4], [40, 52], [42, 32], [44, 1]]) d.setUint16(at, n);
    for (const [at, n] of [[20, 1], [24, 0x08000054], [28, 52], [52, 1],
        [60, 0x08000000], [68, 100], [72, 100], [76, 5]]) d.setUint32(at, n);
    bytes.set([0x70, 0x01, 0x72, 0x07, 0x4e, 0x40], 84); // exit(7)
    assert.equal((await runLinux68k(bytes)).exitCode, 7);
    bytes.set([0x60, 0xfe], 84);
    await assert.rejects(runLinux68k(bytes, {maxCycles: 300}), /cycle limit/);
    d.setUint32(24, 0x09000000);
    await assert.rejects(runLinux68k(bytes), /entry point/);
});
