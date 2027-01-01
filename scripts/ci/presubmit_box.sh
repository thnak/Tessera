#!/usr/bin/env bash
# Pre-push CI-equivalent run on thnak-server (GCC 15, lavapipe, xvfb): usage presubmit.sh <tgz> <tag>
#
# The source tree and its build stay at one fixed path. Many compile commands carry the tree path in
# a -D macro, so a directory per tag missed ccache on the slowest files and configured from nothing.
# Runs therefore queue on a lock; logs are kept per tag.
set -euo pipefail
tgz=$(realpath "$1"); tag=$2
root=$HOME/presubmit; d=$root/tree; logs=$root/logs/$tag
mkdir -p "$d" "$logs"
exec 9>"$root/lock"; flock 9
u=$(mktemp -d "$root/unpack.XXXXXX")
tar xzf "$tgz" -C "$u"
# By content and without -t: only a changed file gets a new mtime. Unpacking over the tree would
# restore the archive's mtimes, and after a branch switch Ninja could skip a changed file.
rsync -rlpc --delete --exclude=/build/ "$u"/ "$d"/
rm -rf "$u"
cd "$d"
export VK_ICD_FILENAMES=/usr/share/vulkan/icd.d/lvp_icd.json
cmake --preset ci -DTESSERA_WARNINGS_AS_ERRORS=ON -DTESSERA_ENABLE_THORVG=ON -DTESSERA_NET_LOOPBACK_TESTS=ON >"$logs/cfg.log" 2>&1 || { tail -20 "$logs/cfg.log"; exit 3; }
cmake --build --preset ci -j24 >"$logs/build.log" 2>&1 || { grep -E "error:|FAILED:" "$logs/build.log" | head -20; exit 1; }
xvfb-run -a -s "-screen 0 1280x1024x24 -noreset" ctest --preset ci -j24 --output-on-failure >"$logs/ctest.log" 2>&1 || { grep -E "\*\*\*|FAILED|tests failed" "$logs/ctest.log" | head -30; exit 2; }
grep -E "tests passed|Total Test time" "$logs/ctest.log"
