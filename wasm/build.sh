#!/bin/sh
# SPDX-License-Identifier: MIT
set -eu
source_dir=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
output=${1:-"$source_dir/.build/wasm"}
mkdir -p "$output"
output=$(CDPATH= cd -- "$output" && pwd)
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT HUP INT TERM
"${CC:-cc}" -O2 "$source_dir/m68kmake.c" -o "$tmp/generator"
"$tmp/generator" "$tmp" "$source_dir/m68k_in.c"
"${EMCC:-emcc}" -O2 -I"$source_dir" -I"$tmp" -DM68K_TRAP_HAS_CALLBACK=1 -DBW68K_INTEGER_CORE=1 -DM68K_EMULATE_PMMU=0 \
    "$source_dir/wasm/machine.c" "$source_dir/m68kcpu.c" "$tmp/m68kops.c" \
    -lm --no-entry -sMODULARIZE=1 -sEXPORT_ES6=1 \
    -sFILESYSTEM=0 -sEXPORTED_RUNTIME_METHODS=HEAPU8 -o "$output/musashi.mjs"

cp "$source_dir/wasm/linux68k.mjs" "$output/linux68k.mjs"
