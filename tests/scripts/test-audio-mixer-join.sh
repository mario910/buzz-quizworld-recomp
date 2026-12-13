#!/bin/sh
# Update 1.02 mixer loop join: exact complete-state comparison of the split
# lift, the joined lift and the native leaf. No game/firmware files enter the repo.
set -eu
root=$(CDPATH='' cd -- "$(dirname -- "$0")/../.." && pwd)
workspace=${1:?Usage: sh tests/scripts/test-audio-mixer-join.sh PREPARED_UPDATE102_WORKSPACE [--x86-rtz|--arm64-local]}
workspace=$(CDPATH='' cd -- "$workspace" && pwd)
audio_generator_flags=
audio_compiler_flags=
if [ "${2:-}" = --x86-rtz ]; then
    audio_generator_flags=--x86-rtz
    audio_compiler_flags='-mavx2 -mfma -frounding-math -DBUZZ_AUDIO_TEST_X86_RTZ=1'
elif [ "${2:-}" = --arm64-local ]; then
    audio_generator_flags=--arm64-local
    audio_compiler_flags='-DBUZZ_AUDIO_TEST_ARM_LOCAL=1'
fi
out=$(mktemp -d)
trap 'rm -rf -- "$out"' EXIT
python3 "$root/tools/codegen/generate-audio-compressor.py" --workspace "$workspace" --include-mixer --include-atrac \
    --update-102 $audio_generator_flags >/dev/null
mixer=$workspace/analysis/native-audio-mixer
compile() {
    "${CC:-cc}" $audio_compiler_flags -O2 -g -ffp-contract=off -DSPU_LS_DEBUG_HOOKS=0 -DSPU_LS_FAST=1 \
        -fsanitize=address,undefined -I"$root/port" -I"$workspace/ps3recomp/runtime/spu" \
        -I"$workspace/ps3recomp/include" "$@"
}
compile -c "$mixer/kernel.c" -o "$out/kernel.o"
compile -c "$mixer/oracle.c" -o "$out/oracle.o"
compile -c "$root/tests/audio-mixer-join-test.c" -o "$out/test.o"
# The other leaves' references and exits are never reached with owned LS.
{
    echo '#include "spu_context.h"'
    echo '#include <stdlib.h>'
    nm -u "$out/kernel.o" "$out/oracle.o" | awk '$2 ~ /^spu_0001_at_00706600_spu_func_/ {print $2}' | sort -u |
        while read -r name; do echo "void $name(spu_context* ctx) { (void)ctx; abort(); }"; done
} > "$out/stubs.c"
# Exit targets must be distinct addresses for the comparison.
sed -i 's/{ (void)ctx; abort(); }/{ (void)ctx; static volatile int used; used = 1; abort(); }/' "$out/stubs.c"
compile -c "$out/stubs.c" -o "$out/stubs.o"
compile "$out/kernel.o" "$out/oracle.o" "$out/test.o" "$out/stubs.o" -lm -o "$out/test"
"$out/test"
