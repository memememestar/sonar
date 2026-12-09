#!/bin/sh
# Builds DopplerSim.html: the C engine (../src) compiled to WebAssembly and embedded in one HTML
# file that opens by double-click, offline. Needs clang with the wasm32 target and wasm-ld
# (LLVM clang / Linux; Apple's Xcode clang has no wasm-ld: brew install llvm lld).
set -e
cd "$(dirname "$0")"
CC=${CC:-clang}
SRC=../src; CORE=../../../mac/core
mkdir -p build
$CC --target=wasm32 -O2 -ffreestanding -nostdlib -fvisibility=hidden -Ilibc -I$SRC -I$CORE \
  -Wl,--no-entry -Wl,--export-dynamic -Wl,--allow-undefined -Wl,--initial-memory=4194304 \
  -o build/sim.wasm libc/libc.c api.c $SRC/sc_mlive.c $SRC/sc_doppler.c $SRC/sc_multi.c $CORE/sc_dsp.c
python3 embed.py sim.html build/sim.wasm DopplerSim.html
echo "built $(pwd)/DopplerSim.html"
