// SPDX-License-Identifier: MIT
//
// The dependency graph of a Gantt project: predecessor and successor edges per task index, a
// topological order, cycle detection (diagnostic TESSERA_CHART_GANTT_CYCLE), and the critical path
// by the standard forward and backward passes (longest path, slack per task) over all four link
// kinds with lag. Pure and deterministic; every pass is O(tasks + edges).

#pragma once

#include "tessera/ui/chart/gantt_model.hpp"

#include <cstdint>
#include <limits>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace tessera::ui::chart {

[[nodiscard]] constexpr std::int64_t gantt_sat_add(std::int64_t a, std::int64_t b) noexcept {
    constexpr std::int64_t kMax = std::numeric_limits<std::int64_t>::max();
    constexpr std::int64_t kMin = std::numeric_limits<std::int64_t>::min();
    if (b > 0 && a > kMax - b) {
        return kMax;
    }
    if (b < 0 && a < kMin - b) {
        return kMin;
    }
    return a + b;
}

[[nodiscard]] constexpr std::int64_t gantt_sat_sub(std::int64_t a, std::int64_t b) noexcept {
    constexpr std::int64_t kMax = std::numeric_limits<std::int64_t>::max();
    if (b == std::numeric_limits<std::int64_t>::min()) {
        return a >= 0 ? kMax : gantt_sat_add(gantt_sat_add(a, kMax), 1);
    }
    return gantt_sat_add(a, -b);
}

// The earliest start a successor of duration `succ_duration` may have given one dependency on a
// predecessor occupying [pred_start, pred_end] (all in microseconds on one axis):
//   FS: start >= pred_end + lag          SS: start >= pred_start + lag
//   FF: end   >= pred_end + lag          SF: end   >= pred_start + lag   (end = start + duration)
[[nodiscard]] constexpr std::int64_t
gantt_required_start_us(GanttLinkKind kind, std::int64_t lag_us, std::int64_t pred_start,
                        std::int64_t pred_end, std::int64_t succ_duration) noexcept {
    switch (kind) {
    case GanttLinkKind::FinishToStart:
        return gantt_sat_add(pred_end, lag_us);
    case GanttLinkKind::StartToStart:
        return gantt_sat_add(pred_start, lag_us);
    case GanttLinkKind::FinishToFinish:
        return gantt_sat_sub(gantt_sat_add(pred_end, lag_us), succ_duration);
    case GanttLinkKind::StartToFinish:
        return gantt_sat_sub(gantt_sat_add(pred_start, lag_us), succ_duration);
    }
    return pred_end;
}

struct GanttEdge {
    std::uint32_t task = 0; // the other end: a predecessor in preds, a successor in succs
    GanttLinkKind kind = GanttLinkKind::FinishToStart;
    std::int64_t lag_us = 0;
};

struct GanttGraph {
    std::vector<std::vector<GanttEdge>> preds; // per task index
    std::vector<std::vector<GanttEdge>> succs;
    std::vector<std::uint32_t> order; // topological; shorter than the task count when cyclic
    std::vector<std::uint32_t>
        cycle; // task indices of one cycle in dependency order; empty if none
    std::vector<GanttDiagnostic> diagnostics; // duplicate id, unknown dependency, cycle
    std::unordered_map<std::string, std::uint32_t> index_by_id; // the first task of an id wins

    [[nodiscard]] bool acyclic() const noexcept {
        return cycle.empty();
    }
    [[nodiscard]] std::int64_t index_of(std::string_view id) const noexcept; // -1 when unknown
};

// Unknown dependencies and duplicate ids are reported and ignored; a self dependency is a cycle of
// one task.
[[nodiscard]] GanttGraph build_gantt_graph(std::span<const GanttTask> tasks);

// Times are microseconds from the project start (the earliest unconstrained start is 0).
struct GanttCriticalPath {
    bool valid = false; // false when the graph has a cycle (nothing else is filled)
    std::vector<std::int64_t> early_start_us;
    std::vector<std::int64_t> early_finish_us;
    std::vector<std::int64_t> late_start_us;
    std::vector<std::int64_t> late_finish_us;
    std::vector<std::int64_t> slack_us;
    std::vector<std::uint8_t> critical; // 1 when slack is zero
    std::vector<std::uint32_t> chain;   // one longest chain of critical tasks, first to last
    std::int64_t duration_us = 0;       // the length of the longest path
};

[[nodiscard]] GanttCriticalPath compute_gantt_critical_path(std::span<const GanttTask> tasks,
                                                            const GanttGraph& graph);

} // namespace tessera::ui::chart
