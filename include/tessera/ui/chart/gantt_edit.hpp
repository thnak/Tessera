// SPDX-License-Identifier: MIT
//
// Scheduling and editing of a Gantt project as pure functions over the task vector (the UI wiring
// comes later). gantt_push_dependents moves successors later until every dependency holds again
// (durations are kept; a task never moves earlier by itself). apply_gantt_edit applies a drag as
// move, resize-start or resize-end with snapping, a minimum duration, an allowed window and the
// task's own predecessors as limits, then pushes the dependents.

#pragma once

#include "tessera/time/instant.hpp"
#include "tessera/ui/chart/gantt_graph.hpp"
#include "tessera/ui/chart/gantt_model.hpp"

#include <cstdint>
#include <optional>
#include <span>
#include <vector>

namespace tessera::ui::chart {

// Moves every transitive successor of `moved` that now violates a dependency later by the least
// amount that satisfies it, in topological order. Returns the indices that changed (not `moved`
// itself), ascending by topological order. Nothing moves when the graph has a cycle.
[[nodiscard]] std::vector<std::uint32_t>
gantt_push_dependents(std::span<GanttTask> tasks, const GanttGraph& graph, std::uint32_t moved);

enum class GanttEditKind : std::uint8_t { Move, ResizeStart, ResizeEnd };

struct GanttEditConstraints {
    // The delta is rounded to a multiple of this many microseconds (0: no snapping). A day is
    // 24 hours here; a zone with DST should pass a delta that already counts civil days.
    std::int64_t snap_us = tessera::time::kMicrosPerDay;
    std::int64_t min_duration_us = tessera::time::kMicrosPerDay; // resizing keeps at least this
    std::optional<tessera::time::Instant> not_before; // the task stays inside this window
    std::optional<tessera::time::Instant> not_after;
    bool respect_predecessors = true; // a task never starts or ends before its links allow
    bool push_dependents = true;
};

enum class GanttEditStatus : std::uint8_t {
    Applied,
    Unchanged,   // the edit rounds or clamps to no change
    InvalidTask, // the index is out of range
    InvalidEdit, // a milestone resize, or limits that cannot all hold
    Cyclic       // dependencies form a cycle; nothing changed
};

struct GanttEditResult {
    GanttEditStatus status = GanttEditStatus::Unchanged;
    bool clamped = false;               // a limit shortened the requested change
    std::vector<std::uint32_t> changed; // the edited task first, then pushed dependents
};

// Applies the edit to tasks[index] in place.
[[nodiscard]] GanttEditResult apply_gantt_edit(std::span<GanttTask> tasks, const GanttGraph& graph,
                                               std::uint32_t index, GanttEditKind kind,
                                               std::int64_t delta_us,
                                               const GanttEditConstraints& constraints = {});

} // namespace tessera::ui::chart
