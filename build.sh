#!/bin/sh
# Builds vrr-enable.elf, vrr-disable.elf and vrr-probe.elf with the PS5 payload SDK (https://github.com/ps5-payload-dev/sdk).
# PS5_PAYLOAD_SDK: the SDK's install folder (default /opt/ps5-payload-sdk).
set -e
SDK="${PS5_PAYLOAD_SDK:-/opt/ps5-payload-sdk}"
CC="$SDK/bin/prospero-clang"
cd "$(dirname "$0")"
mkdir -p out
"$CC" -O2 -Wall -DVRR_ON=1 -o out/vrr-enable.elf src/vrr-enable.c -lkernel_sys
"$CC" -O2 -Wall -DVRR_ON=0 -o out/vrr-disable.elf src/vrr-enable.c -lkernel_sys
"$CC" -O2 -Wall -o out/vrr-probe.elf src/vrr-probe.c -lkernel_sys
"$CC" -O2 -Wall -o "out/vrr-probe-502+.elf" src/vrr-probe-502plus.c -lkernel_sys
"$CC" -O2 -Wall -DVRR_ON=1 -o out/vrr-test-1360-on.elf src/vrr-test-1360.c -lkernel_sys
"$CC" -O2 -Wall -DVRR_ON=0 -o out/vrr-test-1360-off.elf src/vrr-test-1360.c -lkernel_sys
ls -l out/*.elf
