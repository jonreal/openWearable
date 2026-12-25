#!/bin/sh
# build-all.sh -- build every C66x image in the tree: the default one, and one for
# each app that has its own hooks (apps/<app>/c66loop.c). Run on the x86-64 build
# host, in a copy of the repository; arguments are passed to make:
#
#     sh c66/ow/build-all.sh PSDK=/path/to/ti-processor-sdk-rtos-j721e-evm-11_02_02_04 \
#                            CGT=/path/to/ti-cgt-c6000_8.3.7
#
# It writes c66/ow/firmware/ow_c66_{1,2}.out and apps/<app>/c66_{1,2}.out, the files
# that are committed, and prints the source fingerprint built into each (srchash.sh).
set -e
here="$(cd "$(dirname "$0")" && pwd)"
root="$(cd "$here/../.." && pwd)"

make -C "$here" "$@"
echo "default: sources $(sh "$here/srchash.sh")"
for hooks in "$root"/apps/*/c66loop.c; do
  [ -f "$hooks" ] || continue
  app="$(dirname "$hooks")"
  make -C "$here" APP="$app" "$@"
  echo "$(basename "$app"): sources $(sh "$here/srchash.sh" "$app")"
done
