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
uses the integer instruction set and the scoped Linux floating-point support
described below. The MMU stays disabled.

## Linux console floating point

The Wasm build includes a scoped implementation of the Motorola coprocessor
operations emitted by the ACK Linux 68K Algol 68S fixtures. It uses Berkeley
SoftFloat 3e for 80-bit register arithmetic and conversions. See the [source
inventory and license](vendor/softfloat-3e/README.md). The build copies the
third-party notice to `SoftFloat-3e-LICENSE.txt` beside the Wasm module.
The board UART path still uses an integer 68000. The Wasm linker consumes
only the new adapter and the selected SoftFloat 3e sources.

The console supports FMOVE between FP registers, signed 32-bit integers and
64-bit memory or immediate inputs, plus FP register stores to signed
32-bit integers and 64-bit memory. It supports FINTRZ, FNEG, FGETEXP,
FGETMAN, FDIV, FADD, FMUL, FSUB, FCMP, FBcc, and individual control-register
transfers with data registers. CPU reset clears the floating-point registers
and control state. Unsupported encodings and enabled FP exception modes
return an error with the guest opcode and PC. This subset has approximate
cycle costs and excludes other FP operations, packed decimal, enabled
exception delivery, and complete NaN payload or status-register fidelity.

The dependency source is checked into this fork, so the build needs no
network access. The smoke tests include a precision check
which distinguishes 80-bit arithmetic from binary64, integer CPU regressions,
register reset and unsupported-instruction reporting.

```sh
./wasm/build.sh
node --test wasm/smoke.test.mjs
MUSASHI_ACK_PACKAGE_DIR=/path/to/verified/ack-release \
MUSASHI_ACK_SOURCE_DIR=/path/to/ack-checkout \
node --test wasm/ack-algol68.test.mjs
```

The optional integration suite builds ACK's greeting and 18-check runtime
fixtures at both optimization levels. The release manifest must identify
commit `ac29fdc5988477925998cc3a63ad9b5840137f14`. Use the source checkout
at the same revision for the fixture files.
