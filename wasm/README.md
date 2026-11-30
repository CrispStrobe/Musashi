# WebAssembly bench

Build with `./wasm/build.sh`, then run `node --test wasm/smoke.test.mjs`.
The build uses a native C compiler for the opcode generator and Emscripten for
the core. Each module instance has private guest state. Consumers schedule
bounded CPU slices and keep untrusted programs in a dedicated worker.

The functional 68000 bench has read-only reset ROM at 0–0xffff and 1 MiB of
RAM at 0x100000. The byte-wide UART status at 0xf00000 reports transmit ready
in bit 1 and pending input in bit 0. Read or write the data byte at 0xf00002.
The host supplies ROM bytes and consumes the serial output. The bench
does not model the timing or wiring of a particular manufactured computer.

The separate Linux service runner supports a fixed RAM window, static 32-bit
big-endian ELF, and bounded console and heap services. System calls outside
this subset return ENOSYS. It has no host filesystem, network or process
access. This is the ACK console program path. Booting an operating system
requires a hardware board model and its own guest images. The Wasm build
uses the integer instruction set and leaves floating-point and MMU instructions
unsupported. It does not compile Musashi’s legacy SoftFloat implementation.
