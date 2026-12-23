#!/usr/bin/env bash
# Pre-push CI-equivalent run on thnak-server (GCC 15, lavapipe, xvfb): usage presubmit.sh <tgz> <tag>
set -euo pipefail
tgz=$1; tag=$2; d=$HOME/ps-$tag
rm -rf "$d" && mkdir -p "$d" && tar xzf "$tgz" -C "$d" && cd "$d"
export VK_ICD_FILENAMES=/usr/share/vulkan/icd.d/lvp_icd.json
cmake --preset ci -DTESSERA_WARNINGS_AS_ERRORS=ON -DTESSERA_ENABLE_THORVG=ON -DTESSERA_NET_LOOPBACK_TESTS=ON >cfg.log 2>&1
cmake --build --preset ci -j8 >build.log 2>&1 || { grep -E "error:|FAILED:" build.log | head -20; exit 1; }
xvfb-run -a -s "-screen 0 1280x1024x24 -noreset" ctest --preset ci -j8 --output-on-failure >ctest.log 2>&1 || { grep -E "\*\*\*|FAILED|tests failed" ctest.log | head -30; exit 2; }
tail -3 ctest.log; rm -rf "$d"
