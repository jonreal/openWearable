#!/bin/sh
# srchash.sh -- a short fingerprint of the sources a C66x image is built from.
#
#     sh c66/ow/srchash.sh                  the default image (src/c66loop.c hooks)
#     sh c66/ow/srchash.sh apps/<app>       an app's image    (<app>/c66loop.c hooks)
#
# The Makefile compiles this fingerprint into the image, and the running firmware
# reports it in its mailbox (host/ow_c66_peek.py). Computing it again from the
# tree and comparing answers "is the image on this core built from these sources?";
# the self-test does that. The images are built on another machine and committed
# as binaries, so without it a stale image would go unnoticed.
#
# It covers the framework sources, the linker scripts and the hooks file: the
# code. It does not cover the Makefile, the compiler or the SDK version.
set -e
here="$(cd "$(dirname "$0")" && pwd)"
hooks="$here/src/c66loop.c"
[ -n "${1:-}" ] && hooks="$(cd "$1" && pwd)/c66loop.c"
for f in src/main.c src/ow_c66.c src/ow_c66.h src/c66loop.h src/ow_sciclient_abi3.c src/app_mem_map.h \
         linker/ow_c66_1.cmd linker/ow_c66_2.cmd; do
  sha256sum < "$here/$f"
done > "${TMPDIR:-/tmp}/ow-srchash.$$"
sha256sum < "$hooks" >> "${TMPDIR:-/tmp}/ow-srchash.$$"
sha256sum < "${TMPDIR:-/tmp}/ow-srchash.$$" | cut -c1-16
rm -f "${TMPDIR:-/tmp}/ow-srchash.$$"
