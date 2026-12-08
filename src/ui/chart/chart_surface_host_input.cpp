// SPDX-License-Identifier: MIT
//
// Input routing of ChartSurfaceHost: world coordinates to the chart's raster pixels, then the
// surface's interaction controller. The redraw itself happens in the next tick() (update() pushes
// the controller's effective spec to the raster).

#include "tessera/ui/chart/chart_surface_host.hpp"
#include "tessera/ui/dirty.hpp"

#include <algorithm>

namespace tessera::ui::chart {

namespace {
constexpr Dirty kRepaint = Dirty::Paint | Dirty::Render;
} // namespace

const ChartSurfaceHost::Entry* ChartSurfaceHost::find(const Node& node) const noexcept {
    const auto it =
        std::ranges::find_if(entries_, [&](const Entry& e) { return e.node->id() == node.id(); });
    return it == entries_.end() || it->surface->interaction() == nullptr ? nullptr : &*it;
}

std::optional<rendering::path::PointF>
ChartSurfaceHost::to_raster(const Entry& entry, float world_x, float world_y) noexcept {
    const rendering::rhi::Rect box = entry.node->world_bounds();
    if (!(box.width > 0.0f) || !(box.height > 0.0f)) {
        return std::nullopt;
    }
    return rendering::path::PointF{
        (world_x - box.x) * static_cast<float>(entry.surface->width()) / box.width,
        (world_y - box.y) * static_cast<float>(entry.surface->height()) / box.height};
}

bool ChartSurfaceHost::pointer_move(const Node& node, float world_x, float world_y) {
    const Entry* entry = find(node);
    const auto p = entry != nullptr ? to_raster(*entry, world_x, world_y) : std::nullopt;
    if (!p) {
        return false;
    }
    const bool changed = entry->surface->set_hover_point(p->x, p->y);
    if (changed) {
        entry->node->mark_dirty(kRepaint);
    }
    return changed;
}

bool ChartSurfaceHost::pointer_leave(const Node& node) {
    const Entry* entry = find(node);
    if (entry == nullptr) {
        return false;
    }
    const bool changed = entry->surface->clear_hover();
    if (changed) {
        entry->node->mark_dirty(kRepaint);
    }
    return changed;
}

bool ChartSurfaceHost::wheel(const Node& node, float world_x, float world_y, double notches) {
    const Entry* entry = find(node);
    const auto p = entry != nullptr ? to_raster(*entry, world_x, world_y) : std::nullopt;
    if (!p || !entry->surface->interaction()->wheel(*p, notches)) {
        return false;
    }
    entry->node->mark_dirty(kRepaint);
    return true;
}

bool ChartSurfaceHost::click(const Node& node, float world_x, float world_y) {
    const Entry* entry = find(node);
    const auto p = entry != nullptr ? to_raster(*entry, world_x, world_y) : std::nullopt;
    if (!p) {
        return false;
    }
    const bool changed = entry->surface->interaction()->click(*p);
    if (changed) {
        entry->node->mark_dirty(kRepaint);
    }
    return changed;
}

bool ChartSurfaceHost::drag_begin(const Node& node, float world_x, float world_y) {
    const Entry* entry = find(node);
    const auto p = entry != nullptr ? to_raster(*entry, world_x, world_y) : std::nullopt;
    return p && entry->surface->interaction()->drag_begin(*p);
}

bool ChartSurfaceHost::drag_move(const Node& node, float world_x, float world_y) {
    const Entry* entry = find(node);
    const auto p = entry != nullptr ? to_raster(*entry, world_x, world_y) : std::nullopt;
    if (!p || !entry->surface->interaction()->drag_move(*p)) {
        return false;
    }
    entry->node->mark_dirty(kRepaint);
    return true;
}

bool ChartSurfaceHost::drag_end(const Node& node, float world_x, float world_y) {
    const Entry* entry = find(node);
    const auto p = entry != nullptr ? to_raster(*entry, world_x, world_y) : std::nullopt;
    if (!p || !entry->surface->interaction()->drag_end(*p)) {
        return false;
    }
    entry->node->mark_dirty(kRepaint);
    return true;
}

ChartTooltipOverlay ChartSurfaceHost::tooltip_overlay(const Node& node) const {
    ChartTooltipOverlay out;
    const Entry* entry = find(node);
    if (entry == nullptr) {
        return out;
    }
    const ChartTooltip& tip = entry->surface->interaction()->tooltip();
    const rendering::rhi::Rect box = entry->node->world_bounds();
    if (!tip.visible || entry->surface->width() == 0 || entry->surface->height() == 0) {
        return out;
    }
    out.visible = true;
    out.tooltip = &tip;
    out.anchor = {box.x + tip.position.x * box.width / static_cast<float>(entry->surface->width()),
                  box.y +
                      tip.position.y * box.height / static_cast<float>(entry->surface->height()),
                  1.0f, 1.0f};
    return out;
}

} // namespace tessera::ui::chart
