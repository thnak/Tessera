#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
#
# Runs guibench with the whole process pinned to one core (default 2), so the UI thread does not
# migrate between cores or share a physical core with the software rasterizer's worker threads
# (llvmpipe starts one per core). Without it the UI-thread CPU numbers on a many-core box are 2 to 3
# times larger and bimodal from run to run (see docs/design/perf-adr-085-089-baseline.md, "Isolating
# the UI thread"). In this mode the wall-clock columns mean nothing (the rasterizer time-slices with
# the UI thread); read main_cpu_median_ms, act_cpu_median_ms and engine_cpu_median_ms.
#
#   samples/guibench/bench-isolated.sh --rows 3000 --bench 40 --bench-only filter
#
# Run it from samples/guibench (the library sheets, theme and fonts load from the project root).
# CPU=N picks the core; GUIBENCH=path picks the binary.

set -eu
cpu="${CPU:-2}"
binary="${GUIBENCH:-./build/release/guibench}"
exec taskset -c "$cpu" "$binary" "$@"
