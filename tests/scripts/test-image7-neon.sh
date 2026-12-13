#!/bin/bash
# ARM64 image-7 bulk conversion: exhaustive color proof and full-state tests.
# Usage: bash test-image7-neon.sh WORKSPACE CLANG OUTPUT_DIRECTORY
#   WORKSPACE   prepared tree with port/spu (the generator reads the pinned lift)
#   CLANG       aarch64 clang, e.g. NDK .../bin/clang (clang++ beside it)
# Copy the two static binaries to the device and run them there.
set -euo pipefail
root=$(CDPATH='' cd -- "$(dirname -- "$0")/../.." && pwd)
(( $# == 3 )) || { echo "Usage: bash $0 WORKSPACE CLANG OUTPUT_DIRECTORY" >&2; exit 2; }
workspace=$(CDPATH='' cd -- "$1" && pwd)
cc=$2; cxx=${2%clang}clang++
mkdir -p -- "$3"; out=$(CDPATH='' cd -- "$3" && pwd)
target=(--target=aarch64-linux-android33 -static)
flags=(-fno-strict-aliasing -fwrapv -frounding-math -ffp-contract=off -DSPU_LS_DEBUG_HOOKS=0
       -I"$root/port" -I"$root/ps3recomp/runtime/spu")
mkdir -p "$out/generated/port"
ln -sfn "$workspace/port/spu" "$out/generated/port/spu"
python3 "$root/tools/codegen/generate-image7-native.py" --workspace "$out/generated"
generated="$out/generated/analysis/native-image7"
# 1.02 workspaces carry the 0x8638 leaf with exchanged U/V registers.
layout=0x86b8; [[ -d "$workspace/port/spu/spu_0006_at_007E7500" ]] && layout=0x8638
"$cxx" "${target[@]}" -std=c++17 -O3 "${flags[@]}" "$root/tests/image7-simd-color-test.cpp" -o "$out/image7-color"
"$cc" "${target[@]}" -std=gnu17 -O2 "${flags[@]}" -I"$generated" -DBUZZ_IMAGE7_NEON=1 \
    -c "$generated/kernel_8638.c" -o "$out/kernel.o"
"$cc" "${target[@]}" -std=gnu17 -O2 "${flags[@]}" -I"$generated" -c "$generated/oracle_8638.c" -o "$out/oracle.o"
"$cxx" "${target[@]}" -std=c++17 -O2 -g "${flags[@]}" -I"$generated" -DBUZZ_IMAGE7_SIMD_NEON=1 -DIMAGE7_LAYOUT=$layout \
    "$root/tests/image7-neon-bulk-test.cpp" "$root/port/native_image7.cpp" "$root/port/native_image7_simd.cpp" \
    "$out/kernel.o" "$out/oracle.o" -o "$out/image7-bulk"
echo "Built $out/image7-color and $out/image7-bulk"
