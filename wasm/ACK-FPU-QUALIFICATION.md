# ACK Algol 68S on Linux 68K

The greeting first reached `FMOVE.L #imm,FP0` at guest PC
`0x08000dea`. The complete runtime case also exercises real arithmetic,
comparisons, branches, truncation, exponent extraction and mantissa
extraction. The opcode and operand formats follow the [M68000 Programmer's
Reference Manual](https://www.nxp.com/docs/en/reference-manual/M68000PRM.pdf).

Build `./wasm/build.sh` with Emscripten 6.0.2. The source pin and per-file
output hashes are in the [distribution manifest](../dist/web/manifest.json).
The [SoftFloat source note](vendor/softfloat-3e/README.md) records the
3e archive hash and selected source files.

The test inputs came from ACK's verified Wasm release and fixtures at
`ac29fdc5988477925998cc3a63ad9b5840137f14`. The [Algol
suite](ack-algol68.test.mjs) checks the source hashes, compiles each fixture
at both optimization levels, and compares exact output and exit status.

| Validation | Result |
| --- | --- |
| ACK greeting, `-O0` and `-O1` | Exact console output and exit 0 in Node, Chromium Worker and macOS WKWebView Worker |
| ACK runtime, `-O0` and `-O1` | 18 checks, 0 failures and exit 0 in the same three environments |
| ACK Fortran and Occam integer console probes, `-O0` and `-O1` | All 8 runs matched exact output and exited 0 in Node |
| Wasm CPU smoke suite | All 5 tests passed, including 68000 UART, integer ELF, 80-bit precision, reset and unsupported-op reporting |

The browser tests used Brickwright's existing `linux-worker.mjs` as the
consumer of the new distribution. They transferred each compiled ELF to a
fresh module worker and ran the same bytes tested in Node.
