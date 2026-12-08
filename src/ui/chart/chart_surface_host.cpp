// SPDX-License-Identifier: MIT

#include "tessera/rendering/redraw_plan.hpp"
#include "tessera/ui/chart/chart_surface_host.hpp"
#include "tessera/ui/dirty.hpp"
#include "tessera/ui/paint/clipped_paint_sink.hpp"

#include <algorithm>

namespace tessera::ui::chart {
namespace {

constexpr Dirty kRepaint = Dirty::Paint | Dirty::Render;

} // namespace

bool ChartSurfaceHost::attach(Node& node, ChartSurface& surface, float opacity) {
    const auto found = std::find_if(entries_.begin(), entries_.end(),
                                    [&node](const Entry& e) { return e.node->id() == node.id(); });
    if (found != entries_.end()) {
        return false;
    }
    Entry entry;
    entry.node = &node;
    entry.surface = &surface;
    entry.opacity = opacity;
    entry.binding = std::make_unique<ChartAccessibilityBinding>();
    if (!entry.binding->sync(node, surface)) {
        return false;
    }
    node.mark_dirty(kRepaint);
    entries_.push_back(std::move(entry));
    return true;
}

bool ChartSurfaceHost::attach_by_id(Node& root, std::string_view element_id, ChartSurface& surface,
                                    float opacity) {
    if (element_id.empty()) {
        return false;
    }
    if (root.element_id() == element_id) {
        return attach(root, surface, opacity);
    }
    for (const auto& child : root.children()) {
        if (attach_by_id(*child, element_id, surface, opacity)) {
            return true;
        }
    }
    return false;
}

void ChartSurfaceHost::detach(const Node& node) {
    const auto found = std::find_if(entries_.begin(), entries_.end(),
                                    [&node](const Entry& e) { return e.node->id() == node.id(); });
    if (found == entries_.end()) {
        return;
    }
    found->node->mark_dirty(kRepaint);
    entries_.erase(found);
}

ChartHostTick ChartSurfaceHost::tick(double dt, rendering::rhi::Device* device) {
    ChartHostTick result;
    if (restore_pending_ && device != nullptr) {
        std::vector<ChartSurface*> surfaces;
        surfaces.reserve(entries_.size());
        for (const Entry& entry : entries_) {
            surfaces.push_back(entry.surface);
        }
        result.restored = restore_chart_surfaces(*device, surfaces);
        // A device that is not Ready recreates none; keep trying on later ticks.
        restore_pending_ = result.restored < surfaces.size() && !surfaces.empty();
        if (result.restored > 0) {
            // A record may hold the replaced texture's pointer (in-pass route).
            for (const Entry& entry : entries_) {
                entry.node->mark_dirty(kRepaint);
            }
        }
    }
    for (Entry& entry : entries_) {
        // The tween advances first so update() redraws this frame's state; an idle one is a no-op.
        if (dt > 0.0) {
            (void)entry.surface->advance(dt * 1000.0);
        }
        const ChartSurfaceUpdate update = entry.surface->update();
        if (entry.surface->animating()) {
            ++result.animating;
        }
        if (update.failed) {
            ++result.failed;
        }
        if (update.changed) {
            ++result.updated;
            result.bytes += update.bytes;
            entry.a11y_dirty = true;
        }
        if (update.changed || update.failed) {
            entry.node->mark_dirty(kRepaint);
            ++result.damaged;
        }
    }
    if (dt > 0.0) {
        since_a11y_ += dt;
    }
    if (since_a11y_ >= config_.a11y_interval_seconds) {
        bool any = false;
        for (Entry& entry : entries_) {
            if (!entry.a11y_dirty) {
                continue;
            }
            any = true;
            entry.a11y_dirty = false;
            if (entry.binding->sync(*entry.node, *entry.surface)) {
                ++result.a11y_synced;
            }
        }
        // The window restarts only when something was announced, so a quiet chart that starts
        // streaming syncs on its first changed tick.
        if (any) {
            since_a11y_ = 0.0;
        }
    }
    return result;
}

bool ChartSurfaceHost::animating() const noexcept {
    return std::ranges::any_of(entries_, [](const Entry& e) { return e.surface->animating(); });
}

void ChartSurfaceHost::set_in_pass_paint(bool in_pass) {
    if (in_pass_ == in_pass) {
        return;
    }
    in_pass_ = in_pass;
    for (const Entry& entry : entries_) {
        entry.node->mark_dirty(kRepaint);
    }
}

void ChartSurfaceHost::paint_node_content(const Node& node, const rendering::rhi::Rect& border_box,
                                          float opacity, paint::PaintSink& sink) const {
    if (!in_pass_ || !node.visible()) {
        return;
    }
    for (const Entry& entry : entries_) {
        if (entry.node->id() == node.id()) {
            paint_chart_surface(*entry.surface, border_box, sink, opacity * entry.opacity);
            return;
        }
    }
}

std::size_t ChartSurfaceHost::paint(paint::PaintSink& sink,
                                    const rendering::RedrawPlan* plan) const {
    if (in_pass_) {
        return 0;
    }
    std::unique_ptr<paint::ClippedPaintSink> clipped;
    paint::PaintSink* target = &sink;
    if (plan != nullptr && !plan->full_redraw) {
        if (plan->scissors.empty()) {
            return 0;
        }
        clipped = std::make_unique<paint::ClippedPaintSink>(sink, plan->scissors);
        target = clipped.get();
    }
    std::size_t quads = 0;
    for (const Entry& entry : entries_) {
        if (!entry.node->rendered() || !entry.node->visible()) {
            continue;
        }
        quads +=
            paint_chart_surface(*entry.surface, entry.node->world_bounds(), *target, entry.opacity);
    }
    return quads;
}

} // namespace tessera::ui::chart
