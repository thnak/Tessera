// SPDX-License-Identifier: MIT

#include "tessera/ui/chart/gantt_edit.hpp"

#include <algorithm>
#include <cstdlib>
#include <limits>

namespace tessera::ui::chart {

namespace {

constexpr std::int64_t kNone = std::numeric_limits<std::int64_t>::min();
constexpr std::int64_t kInf = std::numeric_limits<std::int64_t>::max();

std::int64_t start_us(const GanttTask& t) {
    return t.start.micros();
}
std::int64_t end_us(const GanttTask& t) {
    return t.milestone ? t.start.micros() : t.end.micros();
}

void shift(GanttTask& task, std::int64_t delta) {
    task.start = tessera::time::Instant::from_micros(gantt_sat_add(task.start.micros(), delta));
    task.end = tessera::time::Instant::from_micros(gantt_sat_add(task.end.micros(), delta));
}

std::int64_t snap_delta(std::int64_t delta, std::int64_t snap) {
    if (snap <= 0) {
        return delta;
    }
    std::int64_t q = delta / snap;
    const std::int64_t r = delta % snap;
    if (r > snap / 2 || (r == snap / 2 && snap % 2 == 0 && r != 0)) {
        ++q;
    } else if (r < -(snap / 2) || (r == -(snap / 2) && snap % 2 == 0 && r != 0)) {
        --q;
    }
    if (q != 0 && std::llabs(q) > kInf / snap) {
        return delta;
    }
    return q * snap;
}

// The latest of the lower bounds a task's predecessors put on its start (links that constrain the
// start: FS and SS) and on its end (FF and SF); kNone when there is none.
void predecessor_bounds(std::span<const GanttTask> tasks, const GanttGraph& graph, std::uint32_t i,
                        std::int64_t& min_start, std::int64_t& min_end) {
    min_start = kNone;
    min_end = kNone;
    for (const GanttEdge& edge : graph.preds[i]) {
        const GanttTask& p = tasks[edge.task];
        const std::int64_t bound =
            gantt_required_start_us(edge.kind, edge.lag_us, start_us(p), end_us(p), 0);
        if (edge.kind == GanttLinkKind::FinishToStart || edge.kind == GanttLinkKind::StartToStart) {
            min_start = std::max(min_start, bound);
        } else {
            min_end = std::max(min_end, bound);
        }
    }
}

} // namespace

std::vector<std::uint32_t> gantt_push_dependents(std::span<GanttTask> tasks,
                                                 const GanttGraph& graph, std::uint32_t moved) {
    std::vector<std::uint32_t> changed;
    if (!graph.acyclic() || moved >= tasks.size() || graph.order.size() != tasks.size()) {
        return changed;
    }
    std::vector<std::uint8_t> reach(tasks.size(), 0);
    std::vector<std::uint32_t> stack{moved};
    reach[moved] = 1;
    while (!stack.empty()) {
        const std::uint32_t n = stack.back();
        stack.pop_back();
        for (const GanttEdge& edge : graph.succs[n]) {
            if (reach[edge.task] == 0) {
                reach[edge.task] = 1;
                stack.push_back(edge.task);
            }
        }
    }
    for (const std::uint32_t n : graph.order) {
        if (n == moved || reach[n] == 0) {
            continue;
        }
        GanttTask& task = tasks[n];
        const std::int64_t duration = gantt_duration_us(task);
        std::int64_t required = kNone;
        for (const GanttEdge& edge : graph.preds[n]) {
            const GanttTask& p = tasks[edge.task];
            required =
                std::max(required, gantt_required_start_us(edge.kind, edge.lag_us, start_us(p),
                                                           end_us(p), duration));
        }
        if (required != kNone && start_us(task) < required) {
            shift(task, required - start_us(task));
            changed.push_back(n);
        }
    }
    return changed;
}

GanttEditResult apply_gantt_edit(std::span<GanttTask> tasks, const GanttGraph& graph,
                                 std::uint32_t index, GanttEditKind kind, std::int64_t delta_us,
                                 const GanttEditConstraints& constraints) {
    GanttEditResult result;
    if (index >= tasks.size() || graph.preds.size() != tasks.size()) {
        result.status = GanttEditStatus::InvalidTask;
        return result;
    }
    if (!graph.acyclic()) {
        result.status = GanttEditStatus::Cyclic;
        return result;
    }
    GanttTask& task = tasks[index];
    if (task.milestone && kind != GanttEditKind::Move) {
        result.status = GanttEditStatus::InvalidEdit;
        return result;
    }
    const std::int64_t delta = snap_delta(delta_us, constraints.snap_us);
    const std::int64_t duration = gantt_duration_us(task);
    std::int64_t min_start = kNone;
    std::int64_t min_end = kNone;
    if (constraints.respect_predecessors) {
        predecessor_bounds(tasks, graph, index, min_start, min_end);
    }
    const std::int64_t s = start_us(task);
    const std::int64_t e = end_us(task);
    // Bounds on the delta of the moving edge(s).
    std::int64_t lo = -kInf;
    std::int64_t hi = kInf;
    const auto raise = [&](std::int64_t value, std::int64_t current) {
        if (value != kNone) {
            lo = std::max(lo, gantt_sat_sub(value, current));
        }
    };
    const auto cap = [&](std::int64_t value, std::int64_t current) {
        hi = std::min(hi, gantt_sat_sub(value, current));
    };
    const std::int64_t before = constraints.not_before ? constraints.not_before->micros() : kNone;
    switch (kind) {
    case GanttEditKind::Move:
        raise(before, s);
        raise(min_start, s);
        raise(min_end == kNone ? kNone : gantt_sat_sub(min_end, duration), s);
        if (constraints.not_after) {
            cap(constraints.not_after->micros(), e);
        }
        break;
    case GanttEditKind::ResizeStart:
        raise(before, s);
        raise(min_start, s);
        cap(duration >= constraints.min_duration_us ? gantt_sat_sub(e, constraints.min_duration_us)
                                                    : s,
            s);
        break;
    case GanttEditKind::ResizeEnd:
        raise(min_end, e);
        cap(constraints.not_after ? constraints.not_after->micros() : kInf, e);
        raise(duration >= constraints.min_duration_us
                  ? gantt_sat_add(s, constraints.min_duration_us)
                  : e,
              e);
        break;
    }
    if (lo > hi) {
        result.status = GanttEditStatus::InvalidEdit;
        return result;
    }
    const std::int64_t applied = std::clamp(delta, lo, hi);
    result.clamped = applied != delta;
    if (applied == 0) {
        result.status = GanttEditStatus::Unchanged;
        return result;
    }
    switch (kind) {
    case GanttEditKind::Move:
        shift(task, applied);
        break;
    case GanttEditKind::ResizeStart:
        task.start = tessera::time::Instant::from_micros(gantt_sat_add(s, applied));
        break;
    case GanttEditKind::ResizeEnd:
        task.end = tessera::time::Instant::from_micros(gantt_sat_add(e, applied));
        break;
    }
    result.status = GanttEditStatus::Applied;
    result.changed.push_back(index);
    if (constraints.push_dependents) {
        const std::vector<std::uint32_t> pushed = gantt_push_dependents(tasks, graph, index);
        result.changed.insert(result.changed.end(), pushed.begin(), pushed.end());
    }
    return result;
}

} // namespace tessera::ui::chart
