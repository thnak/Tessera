// SPDX-License-Identifier: MIT

#include "tessera/ui/chart/gantt_graph.hpp"

#include <algorithm>

namespace tessera::ui::chart {

namespace {

void report_cycle(std::span<const GanttTask> tasks, GanttGraph& graph) {
    std::vector<std::int32_t> position(tasks.size(), -1);
    std::vector<std::uint32_t> walk;
    std::vector<std::uint8_t> remaining(tasks.size(), 0);
    std::vector<std::uint8_t> done(tasks.size(), 0);
    for (const std::uint32_t n : graph.order) {
        done[n] = 1;
    }
    std::uint32_t start = 0;
    bool found_start = false;
    for (std::uint32_t i = 0; i < tasks.size(); ++i) {
        remaining[i] = done[i] == 0 ? 1 : 0;
        if (remaining[i] != 0 && !found_start) {
            start = i;
            found_start = true;
        }
    }
    // Every task left after the topological pass has a predecessor that is also left, so walking
    // predecessors must revisit a task: the revisited stretch is a cycle.
    std::uint32_t current = start;
    while (position[current] < 0) {
        position[current] = static_cast<std::int32_t>(walk.size());
        walk.push_back(current);
        bool moved = false;
        for (const GanttEdge& edge : graph.preds[current]) {
            if (remaining[edge.task] != 0) {
                current = edge.task;
                moved = true;
                break;
            }
        }
        if (!moved) {
            break; // unreachable by the argument above; keeps the loop bounded regardless
        }
    }
    graph.cycle.assign(walk.begin() + position[current], walk.end());
    std::reverse(graph.cycle.begin(), graph.cycle.end()); // predecessor walk -> dependency order
    std::string chain;
    for (const std::uint32_t n : graph.cycle) {
        chain += tasks[n].id + " -> ";
    }
    chain += tasks[graph.cycle.front()].id;
    graph.diagnostics.push_back(
        {kGanttCycle, tasks[graph.cycle.front()].id, "dependency cycle: " + chain});
}

} // namespace

std::int64_t GanttGraph::index_of(std::string_view id) const noexcept {
    const auto found = index_by_id.find(std::string(id));
    return found == index_by_id.end() ? -1 : static_cast<std::int64_t>(found->second);
}

GanttGraph build_gantt_graph(std::span<const GanttTask> tasks) {
    GanttGraph graph;
    const std::size_t n = tasks.size();
    graph.preds.resize(n);
    graph.succs.resize(n);
    graph.index_by_id.reserve(n);
    for (std::uint32_t i = 0; i < n; ++i) {
        if (tasks[i].id.empty()) {
            continue;
        }
        if (!graph.index_by_id.emplace(tasks[i].id, i).second) {
            graph.diagnostics.push_back({kGanttDuplicateId, tasks[i].id,
                                         "task id '" + tasks[i].id + "' is used more than once"});
        }
    }
    for (std::uint32_t i = 0; i < n; ++i) {
        for (const GanttDependency& dep : tasks[i].depends_on) {
            const auto found = graph.index_by_id.find(dep.task);
            if (found == graph.index_by_id.end()) {
                graph.diagnostics.push_back(
                    {kGanttUnknownDependency, tasks[i].id,
                     "task '" + tasks[i].id + "' depends on unknown task '" + dep.task + "'"});
                continue;
            }
            graph.preds[i].push_back({found->second, dep.kind, dep.lag_us});
            graph.succs[found->second].push_back({i, dep.kind, dep.lag_us});
        }
    }
    std::vector<std::uint32_t> pending(n);
    graph.order.reserve(n);
    for (std::uint32_t i = 0; i < n; ++i) {
        pending[i] = static_cast<std::uint32_t>(graph.preds[i].size());
        if (pending[i] == 0) {
            graph.order.push_back(i);
        }
    }
    for (std::size_t head = 0; head < graph.order.size(); ++head) {
        for (const GanttEdge& edge : graph.succs[graph.order[head]]) {
            if (--pending[edge.task] == 0) {
                graph.order.push_back(edge.task);
            }
        }
    }
    if (graph.order.size() < n) {
        report_cycle(tasks, graph);
    }
    return graph;
}

GanttCriticalPath compute_gantt_critical_path(std::span<const GanttTask> tasks,
                                              const GanttGraph& graph) {
    GanttCriticalPath out;
    const std::size_t n = tasks.size();
    if (!graph.acyclic() || graph.order.size() != n) {
        return out;
    }
    out.valid = true;
    std::vector<std::int64_t> duration(n);
    for (std::size_t i = 0; i < n; ++i) {
        duration[i] = gantt_duration_us(tasks[i]);
    }
    out.early_start_us.assign(n, 0);
    out.early_finish_us.assign(n, 0);
    for (const std::uint32_t i : graph.order) {
        std::int64_t start = 0;
        for (const GanttEdge& edge : graph.preds[i]) {
            start = std::max(start, gantt_required_start_us(
                                        edge.kind, edge.lag_us, out.early_start_us[edge.task],
                                        out.early_finish_us[edge.task], duration[i]));
        }
        out.early_start_us[i] = start;
        out.early_finish_us[i] = gantt_sat_add(start, duration[i]);
        out.duration_us = std::max(out.duration_us, out.early_finish_us[i]);
    }
    out.late_finish_us.assign(n, out.duration_us);
    out.late_start_us.assign(n, 0);
    out.slack_us.assign(n, 0);
    out.critical.assign(n, 0);
    for (std::size_t k = n; k-- > 0;) {
        const std::uint32_t i = graph.order[k];
        out.late_start_us[i] = gantt_sat_sub(out.late_finish_us[i], duration[i]);
        for (const GanttEdge& edge : graph.preds[i]) {
            const std::uint32_t p = edge.task;
            std::int64_t bound = 0;
            switch (edge.kind) {
            case GanttLinkKind::FinishToStart:
                bound = gantt_sat_sub(out.late_start_us[i], edge.lag_us);
                break;
            case GanttLinkKind::StartToStart:
                bound =
                    gantt_sat_add(gantt_sat_sub(out.late_start_us[i], edge.lag_us), duration[p]);
                break;
            case GanttLinkKind::FinishToFinish:
                bound = gantt_sat_sub(out.late_finish_us[i], edge.lag_us);
                break;
            case GanttLinkKind::StartToFinish:
                bound =
                    gantt_sat_add(gantt_sat_sub(out.late_finish_us[i], edge.lag_us), duration[p]);
                break;
            }
            out.late_finish_us[p] = std::min(out.late_finish_us[p], bound);
        }
    }
    for (std::size_t i = 0; i < n; ++i) {
        out.late_start_us[i] = gantt_sat_sub(out.late_finish_us[i], duration[i]);
        out.slack_us[i] = gantt_sat_sub(out.late_start_us[i], out.early_start_us[i]);
        out.critical[i] = out.slack_us[i] <= 0 ? 1 : 0;
    }
    // One longest chain: from the first critical task that finishes last, step to a critical
    // predecessor whose constraint is exactly tight.
    std::int64_t tail = -1;
    for (std::size_t i = 0; i < n && tail < 0; ++i) {
        if (out.critical[i] != 0 && out.early_finish_us[i] == out.duration_us) {
            tail = static_cast<std::int64_t>(i);
        }
    }
    while (tail >= 0) {
        const auto i = static_cast<std::uint32_t>(tail);
        out.chain.push_back(i);
        tail = -1;
        std::uint32_t best = 0;
        for (const GanttEdge& edge : graph.preds[i]) {
            const std::uint32_t p = edge.task;
            const std::int64_t needed = gantt_required_start_us(
                edge.kind, edge.lag_us, out.early_start_us[p], out.early_finish_us[p], duration[i]);
            if (out.critical[p] != 0 && needed == out.early_start_us[i] && (tail < 0 || p < best)) {
                tail = static_cast<std::int64_t>(p);
                best = p;
            }
        }
    }
    std::reverse(out.chain.begin(), out.chain.end());
    return out;
}

} // namespace tessera::ui::chart
