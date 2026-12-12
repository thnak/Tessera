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
thread_local std::unordered_map<const Node*, SnapInsets> g_margins;
thread_local std::unordered_map<const Node*, SnapInsets> g_paddings;

// One wheel/key step recorded since the last directional settle. `dir` is the last non-zero step's
// sign, `origin` the offset that step was measured from, and `delta` the signed sum of the steps in
// that direction (a reversal restarts at the turning point).
struct Gesture {
    float dir_x = 0.0f;
    float dir_y = 0.0f;
    float delta_x = 0.0f;
    float delta_y = 0.0f;
    float origin_x = 0.0f;
    float origin_y = 0.0f;
};
thread_local std::unordered_map<const Node*, Gesture> g_gestures;

// A settle offset this close to a snap position counts as resting on it.
constexpr float kAtSnapEpsilon = 0.01f;

bool insets_zero(const SnapInsets& insets) {
    const auto zero = [](const SnapLength& length) { return length.value == 0.0f; };
    return zero(insets.top) && zero(insets.right) && zero(insets.bottom) && zero(insets.left);
}

void step_axis(float step, float base, float& dir, float& delta, float& origin) {
    if (step == 0.0f) {
        return;
    }
    const float sign = step < 0.0f ? -1.0f : 1.0f;
    if (dir == 0.0f || sign != dir) {
        dir = sign;
        origin = base;
        delta = step;
        return;
    }
    delta += step;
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

    // Directional mode: the nearest position ahead in `dir`, whether `rest` is already on one, and
    // the first `scroll-snap-stop: always` position past the gesture origin in that direction.
    bool directional = false;
    float dir = 0.0f;
    float delta = 0.0f;
    float origin = 0.0f;
    bool at = false;
    bool has_next = false;
    float next = 0.0f;
    bool has_stop = false;
    float stop = 0.0f;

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

    void offer_directional(float position, bool stop_always) {
        if (!directional || dir == 0.0f) {
            return;
        }
        position = std::clamp(position, 0.0f, max_offset);
        if (std::abs(position - rest) <= kAtSnapEpsilon) {
            at = true;
        }
        const bool beyond_rest =
            dir > 0.0f ? position > rest + kAtSnapEpsilon : position < rest - kAtSnapEpsilon;
        if (beyond_rest && (!has_next || (dir > 0.0f ? position < next : position > next))) {
            has_next = true;
            next = position;
        }
        const bool beyond_origin =
            dir > 0.0f ? position > origin + kAtSnapEpsilon : position < origin - kAtSnapEpsilon;
        if (stop_always && beyond_origin &&
            (!has_stop || (dir > 0.0f ? position < stop : position > stop))) {
            has_stop = true;
            stop = position;
        }
    }

    [[nodiscard]] float choose() const {
        if (!active || dir == 0.0f) {
            return rest;
        }
        float candidate = rest;
        if (has_next) {
            if (!at) {
                candidate = next;
            } else {
                // Resting on a snap position: only move on when the gesture overshot it far enough
                // to cross the midpoint toward the following position.
                const float gap = std::abs(next - rest);
                const float overshoot = std::max(0.0f, std::abs(delta) - std::abs(rest - origin));
                if (overshoot >= gap * 0.5f) {
                    candidate = next;
                }
            }
        }
        if (candidate != rest && std::abs(candidate - rest) > limit) {
            candidate = rest; // proximity: the position is outside the reach
        }
        // `scroll-snap-stop: always`: one gesture may not skip past the first such position after
        // its origin, even when the wheel carried the offset beyond it.
        if (has_stop && std::abs(stop - rest) <= limit) {
            const bool before_candidate = dir > 0.0f ? stop <= candidate + kAtSnapEpsilon
                                                     : stop >= candidate - kAtSnapEpsilon;
            if (before_candidate) {
                candidate = stop;
            }
        }
        return candidate;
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
        const float x =
            snap_position(search.x, area.x, left - resolve_inset(area.margin.left, width),
                          right + resolve_inset(area.margin.right, width));
        search.x.offer(x);
        search.x.offer_directional(x, area.stop_always);
    }
    if (search.y.active && area.y != SnapAlign::None) {
        const float height = bottom - top;
        const float y =
            snap_position(search.y, area.y, top - resolve_inset(area.margin.top, height),
                          bottom + resolve_inset(area.margin.bottom, height));
        search.y.offer(y);
        search.y.offer_directional(y, area.stop_always);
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

float resolve_inset(const SnapLength& length, float basis) noexcept {
    return length.percent ? length.value * basis / 100.0f : length.value;
}

bool set_scroll_margin(Node& node, const SnapInsets& margin) {
    if (insets_zero(margin)) {
        return !g_margins.empty() && g_margins.erase(&node) != 0;
    }
    const auto [at, inserted] = g_margins.try_emplace(&node, margin);
    if (inserted) {
        return true;
    }
    const bool changed = !(at->second == margin);
    at->second = margin;
    return changed;
}

bool set_scroll_padding(Node& node, const SnapInsets& padding) {
    if (insets_zero(padding)) {
        return !g_paddings.empty() && g_paddings.erase(&node) != 0;
    }
    const auto [at, inserted] = g_paddings.try_emplace(&node, padding);
    if (inserted) {
        return true;
    }
    const bool changed = !(at->second == padding);
    at->second = padding;
    return changed;
}

const SnapInsets* scroll_margin(const Node& node) noexcept {
    const auto found = g_margins.find(&node);
    return found == g_margins.end() ? nullptr : &found->second;
}

const SnapInsets* scroll_padding(const Node& node) noexcept {
    const auto found = g_paddings.find(&node);
    return found == g_paddings.end() ? nullptr : &found->second;
}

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

namespace {

// Shared by the nearest search (`gesture == nullptr`) and the directional one. Returns true when
// the selected target differs from (x, y); `out_x`/`out_y` always start at (x, y).
bool compute_target(const Node& node, const Gesture* gesture, float x, float y, float& out_x,
                    float& out_y) {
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
        axis.pad_start = resolve_inset(start, extent);
        axis.pad_end = resolve_inset(end, extent);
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
    if (gesture != nullptr) {
        search.x.directional = true;
        search.x.dir = gesture->dir_x;
        search.x.delta = gesture->delta_x;
        search.x.origin = gesture->origin_x;
        search.y.directional = true;
        search.y.dir = gesture->dir_y;
        search.y.delta = gesture->delta_y;
        search.y.origin = gesture->origin_y;
    }
    walk(search, node);
    if (gesture != nullptr) {
        out_x = search.x.choose();
        out_y = search.y.choose();
    } else {
        if (search.x.found) {
            out_x = search.x.best;
        }
        if (search.y.found) {
            out_y = search.y.best;
        }
    }
    return out_x != x || out_y != y;
}

} // namespace

bool target(const Node& node, float x, float y, float& out_x, float& out_y) {
    return compute_target(node, nullptr, x, y, out_x, out_y);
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

void forget_gesture(Node& node) noexcept {
    if (!g_gestures.empty()) {
        g_gestures.erase(&node);
    }
}

void note_gesture_step(Node& node, float dx, float dy, float base_x, float base_y) {
    if (dx == 0.0f && dy == 0.0f) {
        return;
    }
    Gesture& gesture = g_gestures[&node];
    step_axis(dx, base_x, gesture.dir_x, gesture.delta_x, gesture.origin_x);
    step_axis(dy, base_y, gesture.dir_y, gesture.delta_y, gesture.origin_y);
}

bool settle_directional(Node& node) {
    const auto found = g_gestures.find(&node);
    if (found == g_gestures.end()) {
        return false;
    }
    const Gesture gesture = found->second;
    g_gestures.erase(found);
    float tx = 0.0f;
    float ty = 0.0f;
    if (!compute_target(node, &gesture, node.scroll_x(), node.scroll_y(), tx, ty)) {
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
    if (!g_margins.empty()) {
        g_margins.erase(node);
    }
    if (!g_paddings.empty()) {
        g_paddings.erase(node);
    }
    if (!g_gestures.empty()) {
        g_gestures.erase(node);
    }
}

std::size_t size() noexcept {
    return g_containers.size() + g_areas.size();
}

} // namespace tessera::ui::scroll_snap
