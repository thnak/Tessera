// SPDX-License-Identifier: MIT

#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

namespace tessera::app {

// Present-to-present intervals of one WindowHost::run(), summarized for the benchmark harness
// (docs/design/benchmark-vs-qt.md). The interval series is taken at the same point Qt's
// frameSwapped is: after the present call returned, so a vsync-paced run reports pacing, not cost.
// Intervals dropped before summarizing, the same default as the Qt reference harness.
inline constexpr std::uint32_t kBenchWarmupFrames = 10;

struct FrameTimeSummary {
    std::uint32_t intervals = 0; // intervals summarized, after the warmup drop
    double mean_ms = 0.0;
    double p50_ms = 0.0;
    double p95_ms = 0.0;
    double p99_ms = 0.0;
    double max_ms = 0.0;
    // Steady-clock seconds of the first present (0 when nothing presented), so a caller can
    // measure from its own start stamp, and milliseconds since the process was created (negative
    // where the platform gives no creation time).
    double first_present_seconds = 0.0;
    double first_present_ms_since_process_start = -1.0;
};

// Records present timestamps into storage reserved at construction: `on_present` never allocates,
// so it is safe on the frame path. Once `kCapacity` intervals are held further presents only
// move the "last" stamp. The summary is computed once, after the run.
class PresentRecorder {
public:
    static constexpr std::size_t kCapacity = 16384;

    PresentRecorder();

    void reset();
    void on_present(double now_seconds);

    // Drops the first `warmup` intervals (the Qt harness does the same) and sorts a copy.
    [[nodiscard]] FrameTimeSummary summarize(std::uint32_t warmup) const;

private:
    std::vector<double> intervals_ms_;
    double first_seconds_ = 0.0;
    double last_seconds_ = 0.0;
    double process_age_ms_ = -1.0;
    bool any_ = false;
};

} // namespace tessera::app
