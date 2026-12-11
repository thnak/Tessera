// SPDX-License-Identifier: MIT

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
    node.mark_dirty(kRepaint);
    return true;
}

void FlowFigureHost::detach(const Node& node) {
    const auto found = std::find_if(entries_.begin(), entries_.end(),
                                    [&node](const Entry& entry) { return entry.node == &node; });
    if (found == entries_.end()) {
        return;
    }
    found->node->mark_dirty(kRepaint);
    entries_.erase(found);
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

const FlowFigureHost::Entry* FlowFigureHost::find(const Node& node) const noexcept {
    for (const Entry& entry : entries_) {
        if (entry.node == &node) {
            return &entry;
        }
    }
    return nullptr;
}

} // namespace tessera::ui::figure
