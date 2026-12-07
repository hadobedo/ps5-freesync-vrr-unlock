#!/bin/sh
# Builds vrr-on.elf and vrr-probe.elf (read-only) with the PS5 payload SDK (https://github.com/ps5-payload-dev/sdk).
# PS5_PAYLOAD_SDK: the SDK's install folder (default /opt/ps5-payload-sdk).
set -e
SDK="${PS5_PAYLOAD_SDK:-/opt/ps5-payload-sdk}"
CC="$SDK/bin/prospero-clang"
cd "$(dirname "$0")"
mkdir -p out
# the payload (src/vrr.c: profiles for tested firmware, the finders in src/find for the rest)
SRC="src/vrr.c src/probe.c src/find/find.c src/find/lde.c"
"$CC" -O2 -Wall -Wextra -DVRR_MODE=1 -o out/vrr-on.elf $SRC -lkernel_sys
"$CC" -O2 -Wall -Wextra -DVRR_MODE=2 -o out/vrr-probe.elf $SRC -lkernel_sys
ls -l out/*.elf
