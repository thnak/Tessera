// SPDX-License-Identifier: MIT

#include "tessera/rendering/redraw_plan.hpp"
#include "tessera/ui/chart/chart_surface_host.hpp"
#include "tessera/ui/dirty.hpp"
#include "tessera/ui/paint/clipped_paint_sink.hpp"
#include "tessera/ui/scene/node_find.hpp"
#include "tessera/ui/scene/structure_epoch.hpp"

#include <algorithm>
#include <cmath>
#include <utility>
#include <vector>

namespace tessera::ui::chart {
namespace {

constexpr Dirty kRepaint = Dirty::Paint | Dirty::Render;

} // namespace

bool ChartSurfaceHost::attach(Node& node, ChartSurface& surface, float opacity) {
    sync_nodes();
    if (entry_of(node) != nullptr) {
        return false;
    }
    Entry entry;
    entry.node = &node;
    entry.serial = node.serial();
    entry.surface = &surface;
    entry.opacity = opacity;
    entry.binding = std::make_unique<ChartAccessibilityBinding>();
    if (!entry.binding->sync(node, surface)) {
        return false;
    }
    // A dormant entry of the same surface is replaced, not kept beside the new one.
    std::erase_if(entries_, [&surface](const Entry& e) {
        return e.node == nullptr && e.surface == &surface;
    });
    node.mark_dirty(kRepaint);
    entries_.push_back(std::move(entry));
    return true;
}

bool ChartSurfaceHost::attach_by_id(Node& root, std::string_view element_id, ChartSurface& surface,
                                    float opacity) {
    Node* node = find_node_by_element_id(root, element_id);
    if (node == nullptr) {
        return false;
    }
    sync_nodes();
    if (const Entry* found = entry_of(*node); found != nullptr) {
        return found->surface == &surface && found->root == &root;
    }
    if (!attach(*node, surface, opacity)) {
        return false;
    }
    entries_.back().root = &root;
    entries_.back().element_id = element_id;
    return true;
}

const ChartSurfaceHost::Entry* ChartSurfaceHost::entry_of(const Node& node) const noexcept {
    const auto it = std::ranges::find_if(entries_, [&node](const Entry& e) {
        return e.node != nullptr && e.serial == node.serial();
    });
    return it == entries_.end() ? nullptr : &*it;
}

void ChartSurfaceHost::detach(const Node& node) {
    sync_nodes();
    const auto found = std::find_if(entries_.begin(), entries_.end(),
                                    [&node](const Entry& e) { return e.serial == node.serial(); });
    if (found == entries_.end()) {
        return;
    }
    if (found->node != nullptr) {
        found->node->mark_dirty(kRepaint);
    }
    entries_.erase(found);
}

std::size_t ChartSurfaceHost::bound() const noexcept {
    sync_nodes();
    return static_cast<std::size_t>(
        std::ranges::count_if(entries_, [](const Entry& e) { return e.node != nullptr; }));
}

void ChartSurfaceHost::sync_nodes() const {
    const std::uint64_t epoch = scene_identity_epoch();
    if (epoch == epoch_) {
        return;
    }
    epoch_ = epoch;
    for (Entry& entry : entries_) {
        if (entry.root == nullptr) {
            continue;
        }
        // The stored pointer may dangle: it is only replaced, never read.
        Node* node =
            entry.node != nullptr ? find_node_by_serial(*entry.root, entry.serial) : nullptr;
        if (node != nullptr) {
            entry.node = node;
            continue;
        }
        entry.node = find_node_by_element_id(*entry.root, entry.element_id);
        if (entry.node == nullptr) {
            continue;
        }
        entry.serial = entry.node->serial();
        entry.binding = std::make_unique<ChartAccessibilityBinding>();
        (void)entry.binding->sync(*entry.node, *entry.surface);
        entry.a11y_dirty = false;
        entry.node->mark_dirty(kRepaint);
        ++rebound_;
    }
}

bool ChartSurfaceHost::box_differs(const Entry& entry, float width, float height) const noexcept {
    if (!config_.follow_box_size || !(width >= 1.0f) || !(height >= 1.0f)) {
        return false;
    }
    const auto w = static_cast<std::uint32_t>(std::lround(width));
    const auto h = static_cast<std::uint32_t>(std::lround(height));
    if (w == entry.surface->width() && h == entry.surface->height()) {
        return false;
    }
    return w != entry.refused_width || h != entry.refused_height;
}

ChartHostTick ChartSurfaceHost::tick(double dt, rendering::rhi::Device* device) {
    ChartHostTick result;
    sync_nodes();
    result.rebound = std::exchange(rebound_, 0);
    resize_pending_ = false;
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
                if (entry.node != nullptr) {
                    entry.node->mark_dirty(kRepaint);
                }
            }
        }
    }
    for (Entry& entry : entries_) {
        if (entry.node == nullptr) {
            continue;
        }
        const rendering::rhi::Rect box = entry.node->world_bounds();
        if (device != nullptr && device->status() == rendering::rhi::DeviceStatus::Ready &&
            box_differs(entry, box.width, box.height)) {
            const auto w = static_cast<std::uint32_t>(std::lround(box.width));
            const auto h = static_cast<std::uint32_t>(std::lround(box.height));
            if (entry.surface->resize(*device, w, h)) {
                ++result.resized;
                entry.node->mark_dirty(kRepaint);
            } else {
                entry.refused_width = w;
                entry.refused_height = h;
            }
        }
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
            if (!entry.a11y_dirty || entry.node == nullptr) {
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
    sync_nodes();
    return resize_pending_ || std::ranges::any_of(entries_, [](const Entry& e) {
               return e.node != nullptr && e.surface->animating();
           });
}

void ChartSurfaceHost::set_in_pass_paint(bool in_pass) {
    if (in_pass_ == in_pass) {
        return;
    }
    in_pass_ = in_pass;
    sync_nodes();
    for (const Entry& entry : entries_) {
        if (entry.node != nullptr) {
            entry.node->mark_dirty(kRepaint);
        }
    }
}

void ChartSurfaceHost::paint_node_content(const Node& node, const rendering::rhi::Rect& border_box,
                                          float opacity, paint::PaintSink& sink) const {
    if (!in_pass_ || !node.visible()) {
        return;
    }
    for (const Entry& entry : entries_) {
        // By serial: a stale entry's pointer is never read here.
        if (entry.serial == node.serial()) {
            resize_pending_ =
                resize_pending_ || box_differs(entry, border_box.width, border_box.height);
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
    sync_nodes();
    for (const Entry& entry : entries_) {
        if (entry.node == nullptr || !entry.node->rendered() || !entry.node->visible()) {
            continue;
        }
        const rendering::rhi::Rect box = entry.node->world_bounds();
        resize_pending_ = resize_pending_ || box_differs(entry, box.width, box.height);
        quads += paint_chart_surface(*entry.surface, box, *target, entry.opacity);
    }
    return quads;
}

} // namespace tessera::ui::chart
