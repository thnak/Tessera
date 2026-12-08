// SPDX-License-Identifier: MIT
//
// Shared fixtures of the Gantt tests: a Monday-based day axis, task builders and a segment
// intersection check.

#pragma once

#include "tessera/ui/chart/gantt_model.hpp"
#include "time_test_support.hpp"

#include <string>
#include <utility>

namespace tessera::gantt_test {

using tessera::time_test::expect;
using tessera::ui::chart::GanttDependency;
using tessera::ui::chart::GanttLinkKind;
using tessera::ui::chart::GanttTask;

constexpr std::int64_t kDay = tessera::time::kMicrosPerDay;

// Day n counted from Monday 2026-01-05, 00:00 UTC.
[[nodiscard]] inline tessera::time::Instant day(std::int64_t n) {
    return tessera::time::Instant::from_micros(tessera::time::days_from_civil(2026, 1, 5) * kDay +
                                               n * kDay);
}

// A task from day `first` for `days` days.
[[nodiscard]] inline GanttTask task(std::string id, std::int64_t first, std::int64_t days,
                                    float progress = 0.0f, std::string group = {}) {
    GanttTask t;
    t.label = id;
    t.id = std::move(id);
    t.start = day(first);
    t.end = day(first + days);
    t.progress = progress;
    t.group = std::move(group);
    return t;
}

inline GanttTask& after(GanttTask& t, std::string pred,
                        GanttLinkKind kind = GanttLinkKind::FinishToStart,
                        std::int64_t lag_days = 0) {
    t.depends_on.push_back({std::move(pred), kind, lag_days * kDay});
    return t;
}

} // namespace tessera::gantt_test
