#!/bin/sh
# SPDX-License-Identifier: MIT
# Build the SingleStepTests 68000 driver natively, with the repository's
# m68kconf.h and the integer-only core flags the Wasm bench uses.
# Extra compiler flags come from SST_CFLAGS, e.g. the opt-in address-error
# emulation: SST_CFLAGS=-DM68K_EMULATE_ADDRESS_ERROR=M68K_OPT_ON
set -eu
source_dir=$(CDPATH= cd -- "$(dirname -- "$0")/../.." && pwd)
output=${1:-"$source_dir/.build"}
mkdir -p "$output"
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT HUP INT TERM
"${CC:-cc}" -O2 "$source_dir/m68kmake.c" -o "$tmp/generator"
"$tmp/generator" "$tmp" "$source_dir/m68k_in.c" >/dev/null
"${CC:-cc}" -O2 -I"$source_dir" -I"$tmp" -DBW68K_INTEGER_CORE=1 -DM68K_EMULATE_PMMU=0 ${SST_CFLAGS:-} \
    "$source_dir/test/sst68000/sst68000.c" "$source_dir/m68kcpu.c" "$tmp/m68kops.c" \
    -o "$output/sst68000"
