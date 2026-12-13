#!/bin/bash
# Build the checked NEON helper test (static ARM64); run the binary on a device.
# Usage: bash test-spu-neon-rtz.sh CLANG OUTPUT   (CLANG: NDK .../bin/clang)
set -euo pipefail
root=$(CDPATH='' cd -- "$(dirname -- "$0")/../.." && pwd)
(( $# == 2 )) || { echo "Usage: bash $0 CLANG OUTPUT" >&2; exit 2; }
"$1" --target=aarch64-linux-android33 -static -O2 -std=gnu17 -frounding-math -ffp-contract=off \
    -DSPU_LS_DEBUG_HOOKS=0 -I"$root/port" -I"$root/ps3recomp/runtime/spu" -I"$root/ps3recomp/include" \
    "$root/tests/spu-neon-rtz-test.c" -lm -o "$2"
echo "Built $2"
