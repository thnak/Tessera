// SPDX-License-Identifier: MIT

#include "tessera/ui/chart/chart_surface_scene.hpp"
#include "tessera/ui/dirty.hpp"
#include "tessera/ui/figure/flow_figure_host.hpp"
#include "tessera/ui/scene/node.hpp"

#include <algorithm>

namespace tessera::ui::figure {
namespace {

constexpr Dirty kRepaint = Dirty::Paint | Dirty::Render;

// `rendered()` already folds in the programmatic visibility gate and CSS
// visibility:hidden/collapse, so it is the whole predicate (see node_input_policy.hpp).
bool node_visible(const Node& node) noexcept {
    return node.rendered();
}

} // namespace

bool FlowFigureHost::attach(Node& node, CompiledFlowFigure figure,
                            animation::TimelinePlayer& player) {
    if (find(node) != nullptr) {
        return false;
    }
    Entry entry;
    entry.node = &node;
    entry.figure = std::move(figure);
    entry.player = &player;
    entry.player->set_visible(node_visible(node));
    entry.last_state = flow_figure_sample_state(entry.figure, entry.player->timeline());
    entry.have_last = true;
    entries_.push_back(std::move(entry));
    refresh_chart_users();
    node.mark_dirty(kRepaint);
    return true;
}

bool FlowFigureHost::attach_chart(const Node& node, FlowNodeId node_id,
                                  chart::ChartSurface& surface) {
    const Entry* entry = find(node);
    if (entry == nullptr) {
        return false;
    }
    bool known = false;
    for (const FlowNodeSpec& node_spec : entry->figure.nodes) {
        if (node_spec.id == node_id) {
            known = true;
            break;
        }
    }
    if (!known) {
        return false;
    }
    Entry* mutable_entry = const_cast<Entry*>(entry);
    for (auto& chart : mutable_entry->charts) {
        if (chart.first == node_id) {
            chart.second = &surface;
            mutable_entry->node->mark_dirty(kRepaint);
            return true;
        }
    }
    mutable_entry->charts.emplace_back(node_id, &surface);
    mutable_entry->node->mark_dirty(kRepaint);
    return true;
}

bool FlowFigureHost::detach_chart(const Node& node, FlowNodeId node_id) {
    Entry* entry = const_cast<Entry*>(find(node));
    if (entry == nullptr) {
        return false;
    }
    const auto found =
        std::find_if(entry->charts.begin(), entry->charts.end(),
                     [node_id](const std::pair<FlowNodeId, chart::ChartSurface*>& c) {
                         return c.first == node_id;
                     });
    if (found == entry->charts.end()) {
        return false;
    }
    entry->charts.erase(found);
    entry->node->mark_dirty(kRepaint);
    return true;
}

bool FlowFigureHost::has_chart(const Node& node, FlowNodeId node_id) const noexcept {
    const Entry* entry = find(node);
    if (entry == nullptr) {
        return false;
    }
    for (const auto& chart : entry->charts) {
        if (chart.first == node_id) {
            return true;
        }
    }
    return false;
}

void FlowFigureHost::paint_chart_into(void* user, FlowNodeId node_id,
                                      const rendering::rhi::Rect& rect, float opacity,
                                      paint::PaintSink& sink) {
    const Entry* entry = static_cast<const Entry*>(user);
    if (entry == nullptr) {
        return;
    }
    for (const auto& chart : entry->charts) {
        if (chart.first == node_id && chart.second != nullptr) {
            (void)chart::paint_chart_surface(*chart.second, rect, sink, opacity);
            return;
        }
    }
}

void FlowFigureHost::detach(const Node& node) {
    const auto found = std::find_if(entries_.begin(), entries_.end(),
                                    [&node](const Entry& entry) { return entry.node == &node; });
    if (found == entries_.end()) {
        return;
    }
    found->node->mark_dirty(kRepaint);
    entries_.erase(found);
    refresh_chart_users();
}

std::optional<rendering::path::PointF>
FlowFigureHost::to_local(const Entry& entry, rendering::path::PointF world) noexcept {
    const rendering::rhi::Rect box = entry.node->world_bounds();
    if (!(box.width > 0.0F) || !(box.height > 0.0F)) {
        return std::nullopt;
    }
    const FlowFigureViewTransform view =
        flow_figure_view_transform(entry.figure, box, entry.paint_options.fit);
    return view.to_local(world);
}

FlowNodeId FlowFigureHost::node_at(const Node& node,
                                   rendering::path::PointF world_point) const noexcept {
    const Entry* entry = find(node);
    if (entry == nullptr) {
        return kNoFlowNode;
    }
    const std::optional<rendering::path::PointF> local = to_local(*entry, world_point);
    if (!local) {
        return kNoFlowNode;
    }
    // Reverse order: later nodes paint above earlier ones, so they win the hit.
    for (std::size_t i = entry->figure.nodes.size(); i > 0; --i) {
        const FlowNodeSpec& spec = entry->figure.nodes[i - 1];
        const rendering::rhi::Rect& box = spec.box;
        if (local->x >= box.x && local->x < box.right() && local->y >= box.y &&
            local->y < box.bottom()) {
            return spec.id;
        }
    }
    return kNoFlowNode;
}

bool FlowFigureHost::click(const Node& node, rendering::path::PointF world_point) {
    Entry* entry = const_cast<Entry*>(find(node));
    if (entry == nullptr || entry->player == nullptr) {
        return false;
    }
    const FlowNodeId hit = node_at(node, world_point);
    if (hit == kNoFlowNode) {
        return false;
    }
    // Earliest rest at the node: a task's first step rests from its begin; a later step rests
    // from the previous leg's arrival. Seek there so the dot is settled on the clicked node.
    bool found = false;
    double best = 0.0;
    for (const CompiledTask& task : entry->figure.tasks) {
        for (std::size_t step = 0; step < task.spec.steps.size(); ++step) {
            if (task.spec.steps[step].at != hit) {
                continue;
            }
            const double at = step == 0 ? task.begin
                                        : (step - 1 < task.legs.size() ? task.legs[step - 1].arrive
                                                                       : task.finish);
            if (!found || at < best) {
                best = at;
                found = true;
            }
        }
    }
    if (!found) {
        return false;
    }
    entry->player->seek(best);
    entry->last_state = flow_figure_sample_state(entry->figure, entry->player->timeline());
    entry->have_last = true;
    entry->node->mark_dirty(kRepaint);
    return true;
}

bool FlowFigureHost::drag_to(const Node& node, rendering::path::PointF world_point) {
    Entry* entry = const_cast<Entry*>(find(node));
    if (entry == nullptr || entry->player == nullptr) {
        return false;
    }
    const std::optional<rendering::path::PointF> local = to_local(*entry, world_point);
    const double duration = entry->player->timeline().duration();
    if (!local || !(duration > 0.0)) {
        return false;
    }
    // The scrub axis is the figure width; a sizeless figure falls back to the slot width (the
    // same fallback the task-label flip uses) so the mapping never divides by zero.
    const float axis = entry->figure.size.width > 0U ? static_cast<float>(entry->figure.size.width)
                                                     : entry->node->world_bounds().width;
    if (!(axis > 0.0F)) {
        return false;
    }
    const double ratio =
        std::clamp(static_cast<double>(local->x) / static_cast<double>(axis), 0.0, 1.0);
    entry->player->seek(ratio * duration);
    entry->last_state = flow_figure_sample_state(entry->figure, entry->player->timeline());
    entry->have_last = true;
    entry->node->mark_dirty(kRepaint);
    return true;
}

bool FlowFigureHost::set_fit(const Node& node, FlowFigureFit fit) {
    Entry* entry = const_cast<Entry*>(find(node));
    if (entry == nullptr) {
        return false;
    }
    entry->paint_options.fit = fit;
    entry->node->mark_dirty(kRepaint);
    return true;
}

bool FlowFigureHost::animating() const noexcept {
    for (const Entry& entry : entries_) {
        if (entry.node != nullptr && entry.player != nullptr && node_visible(*entry.node) &&
            entry.player->playing()) {
            return true;
        }
    }
    return false;
}

void FlowFigureHost::set_reduced_motion(bool enabled) {
    if (reduced_motion_ == enabled) {
        return;
    }
    reduced_motion_ = enabled;
    // Players are distinct per entry today, but the dedupe keeps one player ever being re-seeked
    // more than once if the host later allows a shared timeline, matching MotionFigureHost.
    for (std::size_t i = 0; i < entries_.size(); ++i) {
        animation::TimelinePlayer* const player = entries_[i].player;
        if (player == nullptr) {
            continue;
        }
        bool seen = false;
        for (std::size_t j = 0; j < i; ++j) {
            if (entries_[j].player == player) {
                seen = true;
                break;
            }
        }
        if (!seen) {
            player->set_reduced_motion(enabled);
        }
    }
}

bool FlowFigureHost::advance(double dt_seconds) {
    (void)tick(dt_seconds);
    return animating();
}

FlowFigureHostTick FlowFigureHost::tick(double dt) {
    FlowFigureHostTick result;
    for (Entry& entry : entries_) {
        entry.player->set_visible(node_visible(*entry.node));
        const double before = entry.player->timeline().time();
        const animation::TimelineTickResult player_result = entry.player->tick(dt);
        const bool advanced = entry.player->visible() && entry.player->timeline().time() != before;
        if (advanced) {
            ++result.advanced;
        }
        if (player_result.finished) {
            ++result.finished;
        }
        // Damage is whole-frame: any sampled change (dot, reveal, cue, emphasis) repaints,
        // and a finishing tick always gets one final frame.
        FlowFigureFrameState state =
            flow_figure_sample_state(entry.figure, entry.player->timeline());
        const bool changed = !entry.have_last || flow_figure_frame_changed(entry.last_state, state);
        if ((changed && advanced) || player_result.finished) {
            if (changed || player_result.finished) {
                entry.node->mark_dirty(kRepaint);
                ++result.damaged;
            }
        }
        entry.last_state = std::move(state);
        entry.have_last = true;
    }
    return result;
}

void FlowFigureHost::paint_node_content(const Node& node, const rendering::rhi::Rect& border_box,
                                        float opacity, paint::PaintSink& sink) const {
    if (!node_visible(node)) {
        return;
    }
    const Entry* entry = find(node);
    if (entry == nullptr || entry->player == nullptr) {
        return;
    }
    paint_flow_figure(entry->figure, entry->player->timeline(), border_box, opacity, sink,
                      entry->paint_options);
}

void FlowFigureHost::refresh_chart_users() noexcept {
    for (Entry& entry : entries_) {
        entry.paint_options.chart = {&FlowFigureHost::paint_chart_into, &entry};
    }
}

const FlowFigureHost::Entry* FlowFigureHost::find(const Node& node) const noexcept {
    for (const Entry& entry : entries_) {
        if (entry.node == &node) {
            return &entry;
        }
    }
    return nullptr;
}

} // namespace tessera::ui::figure
