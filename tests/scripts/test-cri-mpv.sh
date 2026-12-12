#!/bin/sh
# Native MPEG-1 picture decoder: VLC tables, IEEE 1180 IDCT accuracy and
# hand-assembled slices. Needs no game files.
set -eu
root=$(CDPATH='' cd -- "$(dirname -- "$0")/../.." && pwd)
out=$(mktemp -d)
trap 'rm -f -- "$out/test"; rm -rf -- "$out/test.dSYM"; rmdir -- "$out"' EXIT
"${CXX:-c++}" -std=c++17 -O2 -g -Wall -Wextra -fsanitize=address,undefined -I"$root/port" \
    "$root/tests/cri-mpv-decoder-test.cpp" -o "$out/test"
"$out/test"
