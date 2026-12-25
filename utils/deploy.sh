#!/bin/bash
# deploy.sh -- copy this working tree to a board, build it there and test it.
# Run on the development machine, from anywhere inside the repository:
#
#     utils/deploy.sh <board>                  # copy, build, full self-test
#     utils/deploy.sh <board> chain latency    # copy, build, only the named checks
#     utils/deploy.sh <board> --no-test        # copy and build
#
# <board> is how you reach it over ssh as root (a host name or an ssh alias).
#
# What is copied: every file git tracks, plus new files that are not ignored, as
# they are now, committed or not. That is the point: test a change on the board
# before committing it. Nothing is deleted on the board, so a file removed here
# stays there until the board's checkout is reset (git reset --hard).
#
# The board needs the repository at /root/openWearable and to be set up
# (utils/install_ow.sh).

set -eu
[ $# -ge 1 ] || { sed -n '2,16p' "$0" | sed 's/^# \{0,1\}//'; exit 2; }
board="$1"; shift
root="$(git -C "$(dirname "$0")" rev-parse --show-toplevel)"
remote=/root/openWearable

list="$(mktemp "${TMPDIR:-/tmp}/ow-deploy.XXXXXX")"
trap 'rm -f "$list"' EXIT
git -C "$root" ls-files -co --exclude-standard > "$list"
echo "copying $(wc -l < "$list" | tr -d ' ') files to $board:$remote"
rsync -a --files-from="$list" "$root/" "$board:$remote/"

if [ "${1:-}" = "--no-test" ]; then
  ssh "$board" "cd $remote && make > /tmp/ow-deploy-make.log 2>&1 || { grep -E 'error|\*\*\*' /tmp/ow-deploy-make.log | head -20; exit 1; }; echo built"
else
  ssh "$board" "cd $remote && make > /tmp/ow-deploy-make.log 2>&1 || { grep -E 'error|\*\*\*' /tmp/ow-deploy-make.log | head -20; exit 1; }; python3 test/selftest.py --no-build $*"
fi
