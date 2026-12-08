// SPDX-License-Identifier: MIT

#include "tessera/ui/chart/gantt_layout.hpp"

#include <algorithm>
#include <cmath>
#include <unordered_map>
#include <utility>

namespace tessera::ui::chart {

namespace {

namespace rhi = tessera::rendering::rhi;

constexpr float kFar = 1.0e6f; // x values are clamped so a far-off task stays finite

float clamp_x(double x) {
    if (!(x == x)) {
        return 0.0f;
    }
    return static_cast<float>(std::clamp(x, -static_cast<double>(kFar), static_cast<double>(kFar)));
}

struct GroupAccum {
    std::vector<std::uint32_t> tasks;
    tessera::time::Instant first;
    tessera::time::Instant last;
    bool any = false;
};

} // namespace

GanttLayout layout_gantt(std::span<const GanttTask> tasks, const GanttLayoutOptions& o) {
    GanttLayout out;
    out.width = o.width;
    out.diagnostics = gantt_task_diagnostics(tasks);
    const GanttGraph graph = build_gantt_graph(tasks);
    out.diagnostics.insert(out.diagnostics.end(), graph.diagnostics.begin(),
                           graph.diagnostics.end());
    out.acyclic = graph.acyclic();

    // Group the tasks: first appearance order, tasks in input order inside a group.
    std::unordered_map<std::string, std::uint32_t> group_index;
    std::vector<GroupAccum> accum;
    for (std::uint32_t i = 0; i < tasks.size(); ++i) {
        const auto [it, inserted] =
            group_index.emplace(tasks[i].group, static_cast<std::uint32_t>(accum.size()));
        if (inserted) {
            accum.emplace_back();
            out.groups.push_back(tasks[i].group);
        }
        GroupAccum& g = accum[it->second];
        g.tasks.push_back(i);
        const tessera::time::Instant end = tasks[i].milestone ? tasks[i].start : tasks[i].end;
        if (!g.any) {
            g.first = tasks[i].start;
            g.last = end;
            g.any = true;
        } else {
            g.first = std::min(g.first, tasks[i].start);
            g.last = std::max(g.last, end);
        }
    }

    out.bars.resize(tasks.size());
    std::vector<rhi::Rect> blocks;
    const float bar_inset = (o.row_height - o.bar_height) * 0.5f;
    const float summary_inset = (o.row_height - o.summary_height) * 0.5f;
    const auto x_of = [&](tessera::time::Instant t) {
        return clamp_x(o.view.to_pixel(t, static_cast<double>(o.width)));
    };
    for (std::uint32_t g = 0; g < accum.size(); ++g) {
        const bool header = !out.groups[g].empty();
        if (header) {
            const auto row = static_cast<std::uint32_t>(out.rows.size());
            const float y = o.top + static_cast<float>(row) * o.row_height;
            out.rows.push_back({GanttRowKind::Group, kGanttNoTask, g, y, o.row_height});
            const float x0 = x_of(accum[g].first);
            const float x1 = std::max(x_of(accum[g].last), x0 + o.min_bar_width);
            const rhi::Rect rect{x0, y + summary_inset, x1 - x0, o.summary_height};
            out.group_bars.push_back({g, row, rect});
            blocks.push_back(rect);
        }
        for (const std::uint32_t t : accum[g].tasks) {
            const auto row = static_cast<std::uint32_t>(out.rows.size());
            const float y = o.top + static_cast<float>(row) * o.row_height;
            out.rows.push_back({GanttRowKind::Task, t, g, y, o.row_height});
            GanttBar& bar = out.bars[t];
            bar.task = t;
            bar.row = row;
            bar.milestone = tasks[t].milestone;
            const float x0 = x_of(tasks[t].start);
            if (bar.milestone) {
                bar.rect = {x0 - o.bar_height * 0.5f, y + bar_inset, o.bar_height, o.bar_height};
            } else {
                const float x1 = std::max(x_of(tasks[t].end), x0 + o.min_bar_width);
                bar.rect = {x0, y + bar_inset, x1 - x0, o.bar_height};
                const float done = std::clamp(tasks[t].progress, 0.0f, 1.0f);
                const float pw = done > 0.0f ? bar.rect.width * done : 0.0f;
                bar.progress = {x0, bar.rect.y, pw, o.bar_height};
            }
            bar.visible = bar.rect.right() >= 0.0f && bar.rect.x <= o.width;
            blocks.push_back(bar.rect);
        }
    }
    out.content_height = std::max<float>(1.0f, static_cast<float>(out.rows.size())) * o.row_height;

    if (o.mark_critical && out.acyclic) {
        out.critical_path = compute_gantt_critical_path(tasks, graph);
        for (std::uint32_t i = 0; i < tasks.size(); ++i) {
            out.bars[i].critical = out.critical_path.valid && out.critical_path.critical[i] != 0;
        }
    }

    if (o.show_dependencies) {
        const GanttRouteContext context{std::span<const rhi::Rect>(blocks), o.top, o.row_height,
                                        o.route_gap, 3.0f};
        for (std::uint32_t i = 0; i < tasks.size(); ++i) {
            for (const GanttEdge& edge : graph.preds[i]) {
                const GanttBar& from = out.bars[edge.task];
                const GanttBar& to = out.bars[i];
                GanttRoute route = gantt_route_dependency(context, from.row, from.rect, to.row,
                                                          to.rect, edge.kind);
                route.from = edge.task;
                route.to = i;
                route.critical = from.critical && to.critical;
                float lo = route.points.front().x;
                float hi = lo;
                for (const auto& p : route.points) {
                    lo = std::min(lo, p.x);
                    hi = std::max(hi, p.x);
                }
                route.visible = hi >= 0.0f && lo <= o.width;
                out.routes.push_back(std::move(route));
            }
        }
    }

    const double day_px = static_cast<double>(o.width) *
                          static_cast<double>(tessera::time::kMicrosPerDay) /
                          static_cast<double>(o.view.span_us);
    if (o.calendar != nullptr && day_px >= static_cast<double>(o.min_shading_day_px)) {
        for (const GanttSpan& span : gantt_non_working_spans(*o.calendar, o.view, o.zone)) {
            const float x0 = std::clamp(x_of(span.start), 0.0f, o.width);
            const float x1 = std::clamp(x_of(span.end), 0.0f, o.width);
            if (x1 > x0) {
                out.shading.push_back({x0, o.top, x1 - x0, out.content_height});
            }
        }
    }
    for (const GanttTimelineCell& cell : gantt_timeline_cells(o.view, o.scale, o.zone)) {
        const float x = x_of(cell.start);
        if (x > 0.0f && x < o.width) {
            out.grid_x.push_back(x);
        }
    }
    if (o.now) {
        if (const auto x = gantt_today_x(o.view, *o.now, static_cast<double>(o.width))) {
            out.today_x = static_cast<float>(*x);
        }
    }
    return out;
}

} // namespace tessera::ui::chart
