#!/bin/sh
# Builds vrr-on.elf and vrr-probe.elf (read-only) with the PS5 payload SDK (https://github.com/ps5-payload-dev/sdk).
# PS5_PAYLOAD_SDK: the SDK's install folder (default /opt/ps5-payload-sdk).
# VRR_VERSION: the version shown in the popup and the logs (default: git's tag or commit, "-dirty" with local changes).
set -e
SDK="${PS5_PAYLOAD_SDK:-/opt/ps5-payload-sdk}"
CC="$SDK/bin/prospero-clang"
cd "$(dirname "$0")"
mkdir -p out
VERSION="${VRR_VERSION:-$(git describe --tags --always --dirty 2>/dev/null || echo unknown)}"
# it goes into a C string: letters, digits and . _ + - only
case "$VERSION" in *[!A-Za-z0-9._+-]*) echo "bad version: $VERSION" >&2; exit 1 ;; esac
# the payload (src/vrr.c: profiles for tested firmware, the finders in src/find for the rest)
# + the LFC daemon (src/lfc/lfcd.c: low framerate compensation for VRR, offset-free, DCN registers)
# + in vrr-on only, 1440p in the Resolution setting on firmware 3.00 to 4.51 (src/1440p)
SRC="src/vrr.c src/probe.c src/find/find.c src/find/lde.c src/lfc/lfcd.c"
"$CC" -O2 -Wall -Wextra -DVRR_MODE=1 "-DVRR_VERSION=\"$VERSION\"" -o out/vrr-on.elf $SRC src/1440p/1440p.c -lkernel_sys -lSceSystemService
"$CC" -O2 -Wall -Wextra -DVRR_MODE=2 "-DVRR_VERSION=\"$VERSION\"" -o out/vrr-probe.elf $SRC -lkernel_sys -lSceSystemService
echo "version $VERSION"
ls -l out/*.elf
