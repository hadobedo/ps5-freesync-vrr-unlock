#!/bin/sh
# Builds vrr-on.elf, vrr-check.elf and the read-only probes with the PS5 payload SDK (https://github.com/ps5-payload-dev/sdk).
# PS5_PAYLOAD_SDK: the SDK's install folder (default /opt/ps5-payload-sdk).
set -e
SDK="${PS5_PAYLOAD_SDK:-/opt/ps5-payload-sdk}"
CC="$SDK/bin/prospero-clang"
cd "$(dirname "$0")"
mkdir -p out
"$CC" -O2 -Wall -o out/vrr-probe.elf src/vrr-probe.c -lkernel_sys
"$CC" -O2 -Wall -o "out/vrr-probe-502+.elf" src/vrr-probe-502plus.c -lkernel_sys
# the payload (src/vrr.c: profiles for tested firmware, the finders in src/find for the rest)
for m in on:1 check:2; do
    "$CC" -O2 -Wall -DVRR_MODE=${m#*:} -o out/vrr-${m%:*}.elf src/vrr.c src/find/find.c src/find/lde.c -lkernel_sys
done
ls -l out/*.elf
