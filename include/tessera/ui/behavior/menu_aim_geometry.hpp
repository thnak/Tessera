// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/rendering/rhi/geometry.hpp"

// The pure geometry behind `useMenuAim` (issue #1890, docs/specs/use-menu-aim-v1.md): a dynamic
// triangle from the pointer sample that opened a panel to the two near corners of that panel, and a
// cross-product point-in-triangle test. No square root, no allocation, no clock: two 32-bit float
// points and one rectangle in, booleans out, so a unit test pins every side and corner case.
namespace tessera::ui::behavior {

namespace rhi = tessera::rendering::rhi;

struct AimPoint {
    float x = 0.0f;
    float y = 0.0f;
};

// The aim region of one open panel: the pointer sample that opened it (or last rested on its
// anchor) and the two corners of the panel rect nearest that point. The near corners are picked
// from the live rect every sample, so a panel that flips side, is clamped by the overlay host or
// sits in an RTL layout gets the corners that actually face the pointer.
struct AimTriangle {
    AimPoint apex{};
    AimPoint near_a{};
    AimPoint near_b{};
};

// The triangle from `apex` to the two corners of `panel` nearest `apex`. Ties are broken in a
// fixed order (top-left, top-right, bottom-right, bottom-left) so the result is deterministic.
[[nodiscard]] AimTriangle menu_aim_triangle(AimPoint apex, const rhi::Rect& panel);

// True when `point` is inside or on the edge of `triangle`. A degenerate triangle (zero area, or
// a panel collapsed to a line) never contains anything: a collapsed panel must not trap the
// pointer.
[[nodiscard]] bool menu_aim_in_triangle(AimPoint point, const AimTriangle& triangle);

// Inclusive rect test for the panel box itself. A panel with no area contains nothing.
[[nodiscard]] bool menu_aim_in_rect(AimPoint point, const rhi::Rect& rect);

// True when `point` is inside the rectangle and is one of its four edges (used by tests and the
// edge-inclusive rule of the aim test).
[[nodiscard]] bool menu_aim_on_rect_edge(AimPoint point, const rhi::Rect& rect);

} // namespace tessera::ui::behavior
