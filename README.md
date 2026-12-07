# Musashi for Brickwright

This is CrispStrobe’s fork of Karl Stenerud’s Musashi Motorola 68K emulator. It adds a WebAssembly runtime for Brickwright’s 68K bench and ACK-compiled Linux console programs. The [original Musashi documentation](readme.txt) covers the native C library, its configuration, and the [original license](#original-musashi-license).

## Execution modes

| Mode | Runs | Host interface |
| --- | --- | --- |
| 68000 ROM bench | Bare-metal 68000 programs with reset vectors | Read-only ROM, 1 MiB RAM, and a byte-wide UART |
| Linux 68000 console | Static, big-endian m68k ELF programs built for the plain 68000 | `runLinux68k(bytes, {cpu: 68000})` reports later CPU instructions as illegal |
| Linux 68K console with floating point | Compatible static m68k ELF programs, including the qualified ACK Algol 68S fixtures | `runLinux68k(bytes, {cpu: 68040})`, also the default, exposes the scoped floating-point implementation |

Each Wasm instance has its own guest state. The Linux runner supplies a small set of console, exit, and heap services with cycle and output limits. Other system calls return `ENOSYS`. The Wasm configuration has no MMU, kernel boot, host filesystem, network, or process access. The ROM bench models functional CPU and UART behavior with approximate timing.

Floating-point support uses vendored Berkeley SoftFloat 3e for 80-bit register arithmetic. It covers the instructions exercised by the ACK fixtures, including moves, arithmetic, comparisons, and branches. Unsupported FP encodings produce an error with the guest instruction and program counter. The [Wasm guide](wasm/README.md) lists the supported operations and hardware limits. The [ACK qualification report](wasm/ACK-FPU-QUALIFICATION.md) records the exact fixtures and results.

## Build and test

Install a native C compiler, Emscripten, and Node.js. The published package records its Emscripten version in its manifest. The build uses the checked-in SoftFloat sources.

```sh
./wasm/build.sh
node --test wasm/smoke.test.mjs
MUSASHI_WASM_DIR=dist/web node --test wasm/smoke.test.mjs
```

The first test command uses the fresh build in `.build/wasm`. The second exercises the checked-in distribution. The suite covers UART output, Linux ELF execution and limits, plain 68000 instruction enforcement, floating-point precision and reset, and unsupported instruction reporting. The [Wasm guide](wasm/README.md) also documents the optional ACK cross-toolchain tests.

## Embed in Brickwright or another application

Serve `linux68k.mjs`, `musashi.mjs`, and `musashi.wasm` together from the [web distribution](dist/web/). Run guest code in a dedicated worker so emulation stays off the UI thread. The Linux runner returns `stdout`, `stderr`, `exitCode`, and `cycles`. See the [distribution manifest](dist/web/manifest.json) for the source revision, compiler version, and hashes. Include the [distribution notices](dist/web/NOTICE.txt) and accompanying license files when redistributing the bundle.

## Original Musashi license

Copyright © 1998-2001 Karl Stenerud

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in
all copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN
THE SOFTWARE.
