#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
#
# Runs the WebGPU browser gates of the Studio against an assembled site and prints one verdict line per script
# (issues #1020, #1080). Linux, headless Chromium on a software Vulkan: the ICD Chromium ships (SwiftShader) is
# picked by `browser_gpu.mjs` when VK_ICD_FILENAMES is unset; export it to
# /usr/share/vulkan/icd.d/lvp_icd.json to try lavapipe instead. No X server is needed (headless=new).
#
#   npm ci --prefix scripts/ci && npx --prefix scripts/ci playwright install chromium
#   bash scripts/ci/run_webgpu_browser_gates.sh [site-dir]          # default build/pages
#   GATES="layout live_edit" bash scripts/ci/run_webgpu_browser_gates.sh
#
# Exit status is the number of failed scripts. The adapter probe runs first and stops the run with a named
# reason when the host has no adapter, so "no GPU here" is never reported as a pass.
set -u
site="${1:-build/pages}"
here="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
# Scripts that run green against build/pages. override_commit and project_io are stale (see studio-page.md).
gates="${GATES:-layout live_edit author_css css_live_edit canvas_pointer editor viewport}"

node "$here/webgpu_adapter_probe.mjs" || { echo "no WebGPU adapter on this host; nothing was run"; exit 2; }

failed=0
for gate in $gates; do
  case "$gate" in layout|live_edit) site_args=(--site "$site") ;; *) site_args=("$site") ;; esac
  log="${TMPDIR:-/tmp}/webgpu-gate-$gate.log"
  # One retry: a software adapter on a shared runner can lose its device under a script that has no retry policy of its
  # own (browser_gpu.mjs documents why); a script that fails twice has failed.
  if timeout "${GATE_TIMEOUT:-240}" node "$here/preview_browser_$gate.mjs" "${site_args[@]}" >"$log" 2>&1 \
     || { echo "retry $gate"; timeout "${GATE_TIMEOUT:-240}" node "$here/preview_browser_$gate.mjs" "${site_args[@]}" >"$log" 2>&1; }; then
    echo "PASS  $gate"
  else
    echo "FAIL  $gate  (log: $log)"
    grep -E '^FAIL' "$log" | head -5
    failed=$((failed + 1))
  fi
done
exit "$failed"
