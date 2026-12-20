// SPDX-License-Identifier: MIT

#include "tessera/diagnostics/metrics.hpp"
#include "tessera/runtime/diagnostics.hpp"
#include "tessera/runtime/io_task_executor.hpp"

#include <array>
#include <cmath>
#include <string>

namespace tessera::runtime {
namespace {

using LaneIds = std::array<std::size_t, 6>;

[[nodiscard]] std::uint64_t oldest_milliseconds(double seconds) {
    const double milliseconds = seconds * 1000.0;
    if (!std::isfinite(milliseconds) || milliseconds <= 0.0) {
        return 0;
    }
    return static_cast<std::uint64_t>(milliseconds);
}

[[nodiscard]] LaneIds register_lane(tessera::diagnostics::MetricsRegistry& metrics,
                                    const std::string& prefix) {
    return LaneIds{metrics.add_gauge(prefix + ".pending"),
                   metrics.add_gauge(prefix + ".oldest_ms"),
                   metrics.add_gauge(prefix + ".congestion"),
                   metrics.add_counter(prefix + ".rejected"),
                   metrics.add_counter(prefix + ".completions_dropped"),
                   metrics.add_counter(prefix + ".priority_hint_failures")};
}

void publish_lane(tessera::diagnostics::MetricsRegistry& metrics, const LaneIds& ids,
                  const IoLaneHealth& health, const IoLaneStats& stats) {
    metrics.set(ids[0], health.pending);
    metrics.set(ids[1], oldest_milliseconds(health.oldest_age_seconds));
    metrics.set(ids[2], static_cast<std::uint64_t>(health.congestion));
    metrics.set(ids[3], stats.rejected);
    metrics.set(ids[4], stats.completions_dropped);
    metrics.set(ids[5], stats.priority_hint_failures);
}

} // namespace

IoHealthMetrics::IoHealthMetrics(tessera::diagnostics::MetricsRegistry& metrics)
    : metrics_(&metrics),
      interactive_(register_lane(metrics, "io.interactive")),
      background_(register_lane(metrics, "io.background")) {}

void IoHealthMetrics::publish(const IoTaskExecutor& executor) {
    if (metrics_ == nullptr) {
        return;
    }
    const IoHealth health = executor.health();
    publish_lane(*metrics_, interactive_, health.interactive,
                 executor.lane_stats(IoLane::Interactive));
    publish_lane(*metrics_, background_, health.background,
                 executor.lane_stats(IoLane::Background));
}

} // namespace tessera::runtime
