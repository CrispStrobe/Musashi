// SPDX-License-Identifier: MIT
import assert from 'node:assert/strict';
import {createHash} from 'node:crypto';
import {readFile} from 'node:fs/promises';
import {resolve} from 'node:path';
import test from 'node:test';
import {pathToFileURL} from 'node:url';

const packageDir = process.env.MUSASHI_ACK_PACKAGE_DIR;
const sourceDir = process.env.MUSASHI_ACK_SOURCE_DIR;
assert.ok(packageDir && sourceDir, 'Set MUSASHI_ACK_PACKAGE_DIR and MUSASHI_ACK_SOURCE_DIR');
const wasmDir = process.env.MUSASHI_WASM_DIR || '.build/wasm';
const url = (dir, file) => pathToFileURL(resolve(dir, file));
const manifest = JSON.parse(await readFile(url(packageDir, 'manifest.json'), 'utf8'));
assert.equal(manifest.source.revision, 'ac29fdc5988477925998cc3a63ad9b5840137f14');
const {createCompiler} = await import(url(packageDir, 'ack.mjs'));
const {runLinux68k} = await import(url(wasmDir, 'linux68k.mjs'));

for (const [fixture, name, line, hash] of [
    ['hello.8', 'main.8', 'ACK Algol 68',
        '64853559583784bafd6fd2ea58d8bd5f35d8c13956657299f5a51baf68d90dc4'],
    ['runtime.8', 'main.a68', 'Algol 68 runtime: 18 checks, 0 failures',
        'f69be1fef98269c50baafc9a4a84bb8278700a67e9b82d5c33230b47bd915526']
]) {
    const source = await readFile(url(sourceDir, 'tests/a68-bootstrap/' + fixture), 'utf8');
    assert.equal(createHash('sha256').update(source).digest('hex'), hash, fixture);
    for (const optimize of [0, 1]) {
        test(`ACK Algol 68S ${fixture} (-O${optimize}) runs through Linux 68K`, async () => {
            const compiler = createCompiler({timeoutMs: 120000});
            try {
                const {artifact} = await compiler.compile({
                    target: 'linux68k', language: 'algol68', optimize,
                    files: {[name]: source}, entrypoints: [name], output: 'fixture.exe'
                });
                const {stdout, stderr, exitCode} = await runLinux68k(artifact);
                assert.equal(stdout, `STARTING ...\n${line}\n\n ... AND YET ANOTHER ALGOL68 PROGRAM RUNS TO COMPLETION\n`);
                assert.equal(stderr, '');
                assert.equal(exitCode, 0);
            } finally { compiler.dispose(); }
        });
    }
}
