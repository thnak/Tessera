// SPDX-License-Identifier: MIT
//
// GanttChart task model (docs/design/chart-companion-types.md section 4): tasks with an Instant
// start and end, progress, a group label, dependencies of the four link kinds and a milestone flag.
// Pure data and validation; no wall clock. Date-granular schedules are built from DateOnly values
// and a zone with gantt_task_on_days (start at the first day's local midnight, end at the midnight
// after the last day).

#pragma once

#include "tessera/time/date_only.hpp"
#include "tessera/time/instant.hpp"
#include "tessera/time/time_zone.hpp"

#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace tessera::ui::chart {

inline constexpr std::string_view kGanttCycle = "TESSERA_CHART_GANTT_CYCLE";
inline constexpr std::string_view kGanttDuplicateId = "TESSERA_CHART_GANTT_DUPLICATE_ID";
inline constexpr std::string_view kGanttEmptyId = "TESSERA_CHART_GANTT_EMPTY_ID";
inline constexpr std::string_view kGanttUnknownDependency =
    "TESSERA_CHART_GANTT_UNKNOWN_DEPENDENCY";
inline constexpr std::string_view kGanttRange = "TESSERA_CHART_GANTT_RANGE";
inline constexpr std::string_view kGanttProgress = "TESSERA_CHART_GANTT_PROGRESS";
inline constexpr std::string_view kGanttMilestone = "TESSERA_CHART_GANTT_MILESTONE";

struct GanttDiagnostic {
    std::string_view code; // one of the constants above
    std::string task;      // the task id concerned (the first one of a cycle); may be empty
    std::string message;   // one sentence for the developer
};

// What a dependency constrains: the successor's start or finish against the predecessor's start or
// finish. FinishToStart is the usual "B starts after A ends".
enum class GanttLinkKind : std::uint8_t {
    FinishToStart,
    StartToStart,
    FinishToFinish,
    StartToFinish
};

// "FS", "SS", "FF", "SF".
[[nodiscard]] std::string_view gantt_link_name(GanttLinkKind kind) noexcept;
[[nodiscard]] std::optional<GanttLinkKind> gantt_link_from_name(std::string_view name) noexcept;

struct GanttDependency {
    std::string task; // the predecessor's id
    GanttLinkKind kind = GanttLinkKind::FinishToStart;
    std::int64_t lag_us = 0; // may be negative (lead)
};

struct GanttTask {
    std::string id;
    std::string label;
    tessera::time::Instant start;
    tessera::time::Instant end;
    float progress = 0.0f; // 0..1
    std::string group;     // empty: ungrouped
    std::vector<GanttDependency> depends_on;
    bool milestone = false; // drawn as a diamond at start; end is ignored
};

// A task covering the civil days first..last (inclusive) in the zone. nullopt when last is before
// first or a midnight cannot be resolved.
[[nodiscard]] std::optional<GanttTask> gantt_task_on_days(std::string id, std::string label,
                                                          tessera::time::DateOnly first,
                                                          tessera::time::DateOnly last,
                                                          const tessera::time::TimeZone& zone);

// The duration in microseconds: 0 for a milestone or an inverted range, saturated at INT64_MAX.
[[nodiscard]] std::int64_t gantt_duration_us(const GanttTask& task) noexcept;

// Per-task problems: empty id, range, progress, milestone with a different end.
[[nodiscard]] std::vector<GanttDiagnostic> gantt_task_diagnostics(std::span<const GanttTask> tasks);

// Task-level diagnostics plus the graph ones (duplicate ids, unknown dependencies, cycles).
[[nodiscard]] std::vector<GanttDiagnostic> validate_gantt_tasks(std::span<const GanttTask> tasks);

} // namespace tessera::ui::chart
