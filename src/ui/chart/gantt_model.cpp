// SPDX-License-Identifier: MIT

#include "tessera/ui/chart/gantt_graph.hpp"
#include "tessera/ui/chart/gantt_model.hpp"

#include <cmath>
#include <limits>
#include <utility>

namespace tessera::ui::chart {

std::string_view gantt_link_name(GanttLinkKind kind) noexcept {
    switch (kind) {
    case GanttLinkKind::FinishToStart:
        return "FS";
    case GanttLinkKind::StartToStart:
        return "SS";
    case GanttLinkKind::FinishToFinish:
        return "FF";
    case GanttLinkKind::StartToFinish:
        return "SF";
    }
    return "FS";
}

std::optional<GanttLinkKind> gantt_link_from_name(std::string_view name) noexcept {
    for (const GanttLinkKind kind : {GanttLinkKind::FinishToStart, GanttLinkKind::StartToStart,
                                     GanttLinkKind::FinishToFinish, GanttLinkKind::StartToFinish}) {
        if (gantt_link_name(kind) == name) {
            return kind;
        }
    }
    return std::nullopt;
}

std::optional<GanttTask> gantt_task_on_days(std::string id, std::string label,
                                            tessera::time::DateOnly first,
                                            tessera::time::DateOnly last,
                                            const tessera::time::TimeZone& zone) {
    using tessera::time::DateOnly;
    using tessera::time::LocalDateTime;
    if (last < first) {
        return std::nullopt;
    }
    const auto after = DateOnly::from_days_since_epoch(last.days_since_epoch() + 1);
    if (!after) {
        return std::nullopt;
    }
    const auto start = zone.to_instant(LocalDateTime::from_date(first));
    const auto end = zone.to_instant(LocalDateTime::from_date(*after));
    if (!start || !end) {
        return std::nullopt;
    }
    GanttTask task;
    task.id = std::move(id);
    task.label = std::move(label);
    task.start = start->instant;
    task.end = end->instant;
    return task;
}

std::int64_t gantt_duration_us(const GanttTask& task) noexcept {
    if (task.milestone || task.end <= task.start) {
        return 0;
    }
    const auto span = task.start.micros_until(task.end);
    return span ? *span : std::numeric_limits<std::int64_t>::max();
}

std::vector<GanttDiagnostic> gantt_task_diagnostics(std::span<const GanttTask> tasks) {
    std::vector<GanttDiagnostic> out;
    for (const GanttTask& task : tasks) {
        if (task.id.empty()) {
            out.push_back({kGanttEmptyId, task.id, "a task has an empty id and cannot be linked"});
        }
        if (task.end < task.start) {
            out.push_back({kGanttRange, task.id, "task '" + task.id + "' ends before it starts"});
        }
        if (!(task.progress >= 0.0f && task.progress <= 1.0f)) {
            out.push_back({kGanttProgress, task.id,
                           "task '" + task.id + "' has a progress outside 0..1 (it is clamped)"});
        }
        if (task.milestone && task.end != task.start) {
            out.push_back({kGanttMilestone, task.id,
                           "milestone '" + task.id + "' has an end different from its start"});
        }
    }
    return out;
}

std::vector<GanttDiagnostic> validate_gantt_tasks(std::span<const GanttTask> tasks) {
    std::vector<GanttDiagnostic> out = gantt_task_diagnostics(tasks);
    const GanttGraph graph = build_gantt_graph(tasks);
    out.insert(out.end(), graph.diagnostics.begin(), graph.diagnostics.end());
    return out;
}

} // namespace tessera::ui::chart
