// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/app/window.hpp"

#include <cstdint>
#include <string>
#include <string_view>

namespace tessera::app {

// The one-line JSON report of a windowed run, in the schema of the Qt reference apps
// (tools/bench/qt, docs/design/benchmark-vs-qt.md): first-frame latency, frame-time percentiles,
// presents, process memory and GPU memory by category. `warmup` is the interval drop the stats were
// summarized with (`WindowFrameStats::frame_times`); `main_start_seconds` is the steady-clock stamp
// the app took at the top of main, or a negative value to report that field as null. The window
// driver is Vulkan, so the `rhi` field is fixed.
[[nodiscard]] std::string format_bench_json(std::string_view app, const WindowFrameStats& stats,
                                            std::uint32_t warmup, double main_start_seconds);

// Writes `json` plus a newline to `path`; "-" means stdout. Returns false when the file cannot be
// opened. Call after run() returns: this allocates and does I/O.
bool write_bench_report(std::string_view path, std::string_view json);

} // namespace tessera::app
