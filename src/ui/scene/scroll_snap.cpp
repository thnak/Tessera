// SPDX-License-Identifier: MIT
//
// Snap target selection (include/tessera/ui/scene/scroll_snap.hpp). Allocation-free after the side
// tables have their entry: one walk over the snap areas, tracking the nearest candidate per axis.

#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/scene/scroll.hpp"
#include "tessera/ui/scene/scroll_snap.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <unordered_map>

namespace tessera::ui::scroll_snap {
namespace {

thread_local std::unordered_map<const Node*, SnapContainer> g_containers;
thread_local std::unordered_map<const Node*, SnapArea> g_areas;

float resolve(const SnapLength& length, float basis) {
    return length.percent ? length.value * basis / 100.0f : length.value;
}

// One axis of the search: the best candidate so far.
struct Axis {
    bool active = false;
    float rest = 0.0f;       // where the container sits
    float max_offset = 0.0f; // scroll range
    float extent = 0.0f;     // scrollport size
    float pad_start = 0.0f;
    float pad_end = 0.0f;
    float limit = 0.0f; // proximity reach, infinite for mandatory
    bool found = false;
    float best = 0.0f;

    void offer(float position) {
        position = std::clamp(position, 0.0f, max_offset);
        const float distance = std::abs(position - rest);
        if (distance > limit) {
            return;
        }
        if (!found || distance < std::abs(best - rest) ||
            (distance == std::abs(best - rest) && position < best)) {
            found = true;
            best = position;
        }
    }
};

// The offset at which an area occupying [start, end] (margin included) sits at the `align` edge of
// the snapport (the scrollport inset by the scroll padding).
float snap_position(const Axis& axis, SnapAlign align, float start, float end) {
    switch (align) {
    case SnapAlign::Start:
        return start - axis.pad_start;
    case SnapAlign::End:
        return end - (axis.extent - axis.pad_end);
    case SnapAlign::Center: {
        const float port = axis.extent - axis.pad_start - axis.pad_end;
        return (start + end) * 0.5f - (axis.pad_start + port * 0.5f);
    }
    case SnapAlign::None:
        break;
    }
    return axis.rest;
}

struct Search {
    const Node& container;
    rhi::Mat3 inverse; // world -> the container's content space
    Axis x;
    Axis y;
};

void offer_area(Search& search, const Node& node, const SnapArea& area) {
    const rhi::Rect world = node.world_bounds();
    float left = 0.0f;
    float top = 0.0f;
    float right = 0.0f;
    float bottom = 0.0f;
    search.inverse.transform_point(world.x, world.y, left, top);
    search.inverse.transform_point(world.x + world.width, world.y + world.height, right, bottom);
    if (search.x.active && area.x != SnapAlign::None) {
        const float width = right - left;
        search.x.offer(snap_position(search.x, area.x, left - resolve(area.margin.left, width),
                                     right + resolve(area.margin.right, width)));
    }
    if (search.y.active && area.y != SnapAlign::None) {
        const float height = bottom - top;
        search.y.offer(snap_position(search.y, area.y, top - resolve(area.margin.top, height),
                                     bottom + resolve(area.margin.bottom, height)));
    }
}

void walk(Search& search, const Node& parent) {
    for (const auto& child : parent.live_children()) {
        if (const auto found = g_areas.find(child.get()); found != g_areas.end()) {
            offer_area(search, *child, found->second);
        }
        // A nested scroll container owns the areas below it.
        if (!child->scrollable_x() && !child->scrollable_y()) {
            walk(search, *child);
        }
    }
}

} // namespace

bool set_container(Node& node, const SnapContainer& container) {
    if (container.axis == SnapAxis::None) {
        return !g_containers.empty() && g_containers.erase(&node) != 0;
    }
    const auto [at, inserted] = g_containers.try_emplace(&node, container);
    if (inserted) {
        return true;
    }
    const bool changed = !(at->second == container);
    at->second = container;
    return changed;
}

bool set_area(Node& node, const SnapArea& area) {
    if (area.x == SnapAlign::None && area.y == SnapAlign::None) {
        return !g_areas.empty() && g_areas.erase(&node) != 0;
    }
    const auto [at, inserted] = g_areas.try_emplace(&node, area);
    if (inserted) {
        return true;
    }
    const bool changed = !(at->second == area);
    at->second = area;
    return changed;
}

const SnapContainer* container(const Node& node) noexcept {
    const auto found = g_containers.find(&node);
    return found == g_containers.end() ? nullptr : &found->second;
}

const SnapArea* area(const Node& node) noexcept {
    const auto found = g_areas.find(&node);
    return found == g_areas.end() ? nullptr : &found->second;
}

bool target(const Node& node, float x, float y, float& out_x, float& out_y) {
    out_x = x;
    out_y = y;
    const SnapContainer* const config = container(node);
    if (config == nullptr || g_areas.empty()) {
        return false;
    }
    Search search{node, {}, {}, {}};
    if (!node.content_transform().try_inverse(search.inverse)) {
        return false;
    }
    const float inf = std::numeric_limits<float>::infinity();
    const auto setup = [&](Axis& axis, bool on, float rest, float max_offset, float extent,
                           SnapLength start, SnapLength end) {
        axis.active = on && max_offset > 0.0f;
        axis.rest = rest;
        axis.max_offset = max_offset;
        axis.extent = extent;
        axis.pad_start = resolve(start, extent);
        axis.pad_end = resolve(end, extent);
        axis.limit =
            config->strictness == SnapStrictness::Mandatory ? inf : kProximityRatio * extent;
    };
    const bool snap_x = config->axis == SnapAxis::X || config->axis == SnapAxis::Both;
    const bool snap_y = config->axis == SnapAxis::Y || config->axis == SnapAxis::Both;
    setup(search.x, snap_x, x, max_scroll_x(node), scrollport_width(node), config->padding.left,
          config->padding.right);
    setup(search.y, snap_y, y, max_scroll_y(node), scrollport_height(node), config->padding.top,
          config->padding.bottom);
    if (!search.x.active && !search.y.active) {
        return false;
    }
    walk(search, node);
    if (search.x.found) {
        out_x = search.x.best;
    }
    if (search.y.found) {
        out_y = search.y.best;
    }
    return out_x != x || out_y != y;
}

bool settle(Node& node) {
    float tx = 0.0f;
    float ty = 0.0f;
    if (!target(node, node.scroll_x(), node.scroll_y(), tx, ty)) {
        return false;
    }
    node.set_scroll_animation_target(tx, ty);
    return true;
}

void forget(const Node* node) noexcept {
    if (!g_containers.empty()) {
        g_containers.erase(node);
    }
    if (!g_areas.empty()) {
        g_areas.erase(node);
    }
}

std::size_t size() noexcept {
    return g_containers.size() + g_areas.size();
}

} // namespace tessera::ui::scroll_snap
