// SPDX-License-Identifier: MIT

#include "tessera/ui/perf_counters.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/scene/scroll.hpp"
#include "tessera/ui/scene/windowing_probe.hpp"
#include "tessera/ui/style/selector/pseudo_state.hpp"

#include <algorithm>
#include <charconv>
#include <cmath>

namespace tessera::ui {

namespace {

// Rows must meet within this of the gap the first pair showed (sub-pixel layout rounding).
constexpr float kStackTolerance = 0.5f;

Node* vertical_scroller(Node& from) {
    for (Node* node = &from; node != nullptr; node = node->parent()) {
        if (node->scrollable_y()) {
            return node;
        }
    }
    return nullptr;
}

// False when the children are not one column with a constant gap; `gap` is the first pair's.
bool stacks_as_column(const Node& parent, float& gap) {
    const auto& children = parent.live_children();
    gap = 0.0f;
    if (children.size() < 2) {
        return true;
    }
    for (std::size_t i = 1; i < children.size(); ++i) {
        const auto& previous = row_surface(*children[i - 1]).bounds();
        const auto& current = row_surface(*children[i]).bounds();
        const float between = current.y - (previous.y + previous.height);
        if (i == 1) {
            if (between < -kStackTolerance) {
                return false;
            }
            gap = std::max(between, 0.0f);
        } else if (std::fabs(between - gap) > kStackTolerance) {
            return false;
        }
    }
    return true;
}

} // namespace

WindowingProbe probe_windowing(Node& list_parent) {
    WindowingProbe probe;
    probe.scroller = vertical_scroller(list_parent);
    if (probe.scroller == nullptr) {
        // A branch that is built but not attached (a hidden page) ends in a root that is not the
        // scene's: that is "not placed", not "no scroller", and it must not be decided for good.
        const Node* top = &list_parent;
        while (top->parent() != nullptr) {
            top = top->parent();
        }
        // A component host with no parent is a branch a conditional detached (it keeps the boxes of
        // its last placement); the scene root is never a component host.
        const auto& box = top->bounds();
        const bool placed = (box.width > 0.0f || box.height > 0.0f) &&
                            top->element_kind() != ElementKind::Component;
        probe.fallback = placed ? WindowingFallback::NoScroller : WindowingFallback::NoViewport;
        return probe;
    }
    // A child with no box at all (just attached, the layout has not reached it) has nothing to
    // measure: ask again after the layout instead of calling the list not-a-column.
    for (const auto& child : list_parent.live_children()) {
        const auto& box = row_surface(*child).bounds();
        if (!(box.width > 0.0f) && !(box.height > 0.0f)) {
            probe.fallback = WindowingFallback::NoViewport;
            probe.scroller = nullptr;
            return probe;
        }
    }
    if (!stacks_as_column(list_parent, probe.gap)) {
        probe.fallback = WindowingFallback::NotColumn;
        probe.scroller = nullptr;
        return probe;
    }
    probe.scroll = probe.scroller->scroll_y();
    probe.viewport = scrollport_height(*probe.scroller);
    if (!(probe.viewport > 0.0f)) {
        probe.fallback = WindowingFallback::NoViewport;
        return probe;
    }

    const auto& children = list_parent.live_children();
    probe.origin =
        content_top_in(*probe.scroller, children.empty() ? list_parent : *children.front());
    return probe;
}

float content_top_in(Node& scroller, const Node& node) {
    rhi::Mat3 inverse;
    if (!scroller.content_transform().try_inverse(inverse)) {
        return 0.0f;
    }
    const rhi::Rect box = row_surface(node).world_bounds();
    float x = 0.0f;
    float y = 0.0f;
    inverse.transform_point(box.x, box.y, x, y);
    return y;
}

void count_windowing_fallback(WindowingFallback reason) noexcept {
    switch (reason) {
    case WindowingFallback::NotColumn:
        perf::bump(perf::Counter::WindowFallbackNotColumn);
        break;
    case WindowingFallback::NoScroller:
        perf::bump(perf::Counter::WindowFallbackNoScroller);
        break;
    case WindowingFallback::SmallList:
        perf::bump(perf::Counter::WindowFallbackSmall);
        break;
    case WindowingFallback::NoViewport:
        perf::bump(perf::Counter::WindowFallbackNoViewport);
        break;
    case WindowingFallback::None:
        break;
    }
}

const Node& row_surface(const Node& row) {
    const Node* node = &row;
    while (node->element_kind() == ElementKind::Component && node->live_children().size() == 1) {
        const auto& box = node->bounds();
        if (box.width > 0.0f || box.height > 0.0f) {
            break;
        }
        node = node->live_children().front().get();
    }
    return *node;
}

bool subtree_holds_focus(const Node& node) {
    if ((node.pseudo_state() & style::PseudoState::Focus) != style::PseudoState::None) {
        return true;
    }
    for (const auto& child : node.live_children()) {
        if (subtree_holds_focus(*child)) {
            return true;
        }
    }
    return false;
}

void set_row_position(Node& row, RowPositionText& storage, std::size_t pos_in_set,
                      std::size_t set_size) {
    const auto text = [](std::array<char, 24>& into, std::size_t value) {
        const auto end = std::to_chars(into.data(), into.data() + into.size(), value).ptr;
        return std::string_view(into.data(), static_cast<std::size_t>(end - into.data()));
    };
    (void)row.set_aria("aria-posinset", text(storage.pos, pos_in_set));
    (void)row.set_aria("aria-setsize", text(storage.size, set_size));
}

bool shift_scroll_y(Node& scroller, float delta) {
    return scroller.set_scroll_offset(scroller.scroll_x(), scroller.scroll_y() + delta);
}

} // namespace tessera::ui
