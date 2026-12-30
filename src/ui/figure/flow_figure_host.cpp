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
// visibility:hidden/collapse (see node_input_policy.hpp). Parking hides a node's descendants
// without flagging them, so the ancestors are asked too.
bool node_visible(const Node& node) noexcept {
    for (const Node* up = node.parent(); up != nullptr; up = up->parent()) {
        if (up->parked()) {
            return false;
        }
    }
    return node.rendered();
}

// The step a task occupies at time `t` (ADR-135 slice 21), encoded for change detection:
// -1 before the task begins, -2 after it finishes; otherwise 2*k while resting at step k and
// 2*k+1 while travelling the leg that leaves step k (all distinct and non-negative, so the
// sentinels above can never collide with a real state).
std::int32_t step_key_at(const CompiledTask& task, double t) noexcept {
    if (t < task.begin) {
        return -1;
    }
    if (t >= task.finish) {
        return -2;
    }
    for (std::size_t leg = 0; leg < task.legs.size(); ++leg) {
        if (t < task.legs[leg].depart) {
            return static_cast<std::int32_t>(leg * 2); // resting at the leg's source step
        }
        if (t < task.legs[leg].arrive) {
            return static_cast<std::int32_t>(leg * 2 + 1); // travelling that leg
        }
    }
    return static_cast<std::int32_t>((task.spec.steps.size() - 1) * 2);
}

std::string_view node_label(const CompiledFlowFigure& figure, FlowNodeId id) {
    for (const FlowNodeSpec& node : figure.nodes) {
        if (node.id == id) {
            return node.label;
        }
    }
    return {};
}

// The live-region text for the steps occupied at `t`: one clause per active task
// ("<task>: <node>", or "<task>: <from> to <to>" while travelling), joined with "; ".
// Allocates; called only when the step keys actually changed.
std::string announcement_text(const CompiledFlowFigure& figure, double t) {
    std::string out;
    for (const CompiledTask& task : figure.tasks) {
        const std::int32_t key = step_key_at(task, t);
        if (key == -1 || key == -2 || task.spec.steps.empty()) {
            continue; // not begun or finished: no clause
        }
        const std::string_view task_label = task.spec.label;
        std::string clause;
        if (key % 2 != 0) { // travelling leg (key - 1) / 2
            const std::size_t leg = static_cast<std::size_t>((key - 1) / 2);
            const std::string_view from = node_label(figure, task.spec.steps[leg].at);
            const std::string_view to = leg + 1 < task.spec.steps.size()
                                            ? node_label(figure, task.spec.steps[leg + 1].at)
                                            : std::string_view{};
            clause = to.empty() ? std::string(from) : std::string(from) + " to " + std::string(to);
        } else { // resting at step key / 2
            clause = std::string(
                node_label(figure, task.spec.steps[static_cast<std::size_t>(key / 2)].at));
        }
        if (clause.empty()) {
            continue;
        }
        if (!out.empty()) {
            out += "; ";
        }
        if (!task_label.empty()) {
            out += task_label;
            out += ": ";
        }
        out += clause;
    }
    return out;
}

} // namespace

void FlowFigureHost::sync_announcement(Entry& entry) {
    const double t = entry.player->timeline().time();
    bool changed = entry.step_keys.size() != entry.figure.tasks.size();
    if (!changed) {
        for (std::size_t i = 0; i < entry.figure.tasks.size(); ++i) {
            if (step_key_at(entry.figure.tasks[i], t) != entry.step_keys[i]) {
                changed = true;
                break;
            }
        }
    }
    if (!changed) {
        return;
    }
    entry.step_keys.clear();
    entry.step_keys.reserve(entry.figure.tasks.size());
    for (const CompiledTask& task : entry.figure.tasks) {
        entry.step_keys.push_back(step_key_at(task, t));
    }
    // Budget degrade is silent by design: the figure node may already carry the owner's own
    // aria pairs, and a full budget must never fail the figure itself (unlike a chart, whose
    // node exists for the chart). set_aria truncates overlong values for us.
    entry.announcement = announcement_text(entry.figure, t);
    (void)entry.node->set_aria("aria-valuetext", entry.announcement);
}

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
    entry.step_keys.assign(entry.figure.tasks.size(), -1);
    entries_.push_back(std::move(entry));
    // The live region itself is declared once; the value syncs on step transitions only.
    (void)node.set_aria("aria-live", "polite");
    sync_announcement(entries_.back());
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
    sync_announcement(*entry);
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
    sync_announcement(*entry);
    entry->last_state = flow_figure_sample_state(entry->figure, entry->player->timeline());
    entry->have_last = true;
    entry->node->mark_dirty(kRepaint);
    return true;
}

bool FlowFigureHost::pointer_move(const Node& node, rendering::path::PointF world_point) {
    Entry* entry = const_cast<Entry*>(find(node));
    if (entry == nullptr) {
        return false;
    }
    const FlowNodeId hit = node_at(node, world_point);
    if (hit == entry->paint_options.hover_node) {
        return false;
    }
    entry->paint_options.hover_node = hit;
    entry->node->mark_dirty(kRepaint);
    return true;
}

bool FlowFigureHost::pointer_leave(const Node& node) {
    Entry* entry = const_cast<Entry*>(find(node));
    if (entry == nullptr || entry->paint_options.hover_node == kNoFlowNode) {
        return false;
    }
    entry->paint_options.hover_node = kNoFlowNode;
    entry->node->mark_dirty(kRepaint);
    return true;
}

FlowNodeId FlowFigureHost::hover_node(const Node& node) const noexcept {
    const Entry* entry = find(node);
    return entry != nullptr ? entry->paint_options.hover_node : kNoFlowNode;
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
        if (advanced || player_result.finished) {
            sync_announcement(entry);
        }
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
