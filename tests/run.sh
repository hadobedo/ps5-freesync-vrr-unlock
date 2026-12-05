#!/bin/sh
# Host tests for src/find (the firmware-agnostic finders). Builds tests/hostfind with the PC's C compiler and runs it
# on each vrr-probe-502+ memory copy given (a folder with map.txt and the .bin files). The copies are Sony's code and
# are not part of this repository.
#   tests/run.sh <dump folder> [<dump folder>...]
set -e
cd "$(dirname "$0")/.."
OUT="${TMPDIR:-/tmp}/ps5-vrr-unlock-tests"
mkdir -p "$OUT"
${CC:-cc} -O2 -Wall -Wextra -o "$OUT/hostfind" tests/hostfind.c src/find/find.c src/find/lde.c
fail=0
for d in "$@"; do
    "$OUT/hostfind" "$d" || fail=1
    echo
done
[ "$fail" = 0 ] && echo "PASS" || { echo "FAIL"; exit 1; }
