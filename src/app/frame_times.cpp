// SPDX-License-Identifier: MIT

#include "tessera/app/frame_times.hpp"
#include "tessera/diagnostics/memory.hpp"

#include <algorithm>

namespace tessera::app {

namespace {

// Linear interpolation between ranks, the same rule as the Qt reference harness.
double percentile(const std::vector<double>& sorted, double p) {
    if (sorted.empty()) {
        return 0.0;
    }
    const double rank = p * static_cast<double>(sorted.size() - 1);
    const auto lo = static_cast<std::size_t>(rank);
    const std::size_t hi = std::min(lo + 1, sorted.size() - 1);
    return sorted[lo] + (sorted[hi] - sorted[lo]) * (rank - static_cast<double>(lo));
}

} // namespace

PresentRecorder::PresentRecorder() {
    intervals_ms_.reserve(kCapacity);
}

void PresentRecorder::reset() {
    intervals_ms_.clear();
    first_seconds_ = 0.0;
    last_seconds_ = 0.0;
    process_age_ms_ = -1.0;
    any_ = false;
}

void PresentRecorder::on_present(double now_seconds) {
    if (!any_) {
        any_ = true;
        first_seconds_ = now_seconds;
        process_age_ms_ = diagnostics::process_age_ms(); // once per run, never per frame
    } else if (intervals_ms_.size() < kCapacity) {
        intervals_ms_.push_back((now_seconds - last_seconds_) * 1000.0);
    }
    last_seconds_ = now_seconds;
}

FrameTimeSummary PresentRecorder::summarize(std::uint32_t warmup) const {
    FrameTimeSummary out;
    out.first_present_seconds = first_seconds_;
    out.first_present_ms_since_process_start = process_age_ms_;
    const std::size_t drop = std::min<std::size_t>(warmup, intervals_ms_.size());
    std::vector<double> sorted(intervals_ms_.begin() + static_cast<std::ptrdiff_t>(drop),
                               intervals_ms_.end());
    std::sort(sorted.begin(), sorted.end());
    out.intervals = static_cast<std::uint32_t>(sorted.size());
    if (sorted.empty()) {
        return out;
    }
    double sum = 0.0;
    for (const double v : sorted) {
        sum += v;
    }
    out.mean_ms = sum / static_cast<double>(sorted.size());
    out.p50_ms = percentile(sorted, 0.50);
    out.p95_ms = percentile(sorted, 0.95);
    out.p99_ms = percentile(sorted, 0.99);
    out.max_ms = sorted.back();
    return out;
}

} // namespace tessera::app
