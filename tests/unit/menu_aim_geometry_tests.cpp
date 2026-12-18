// SPDX-License-Identifier: MIT
//
// The pure geometry behind `useMenuAim` (issue #1890): near-corner selection for a panel on any
// side (LTR, RTL, above, below, clamped), the cross-product point-in-triangle test with edges and
// degenerate cases, and the inclusive panel rect. No scene, no clock.

#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/behavior/menu_aim_geometry.hpp"

#include <string>

namespace {

using tessera::rendering::rhi::Rect;
using tessera::ui::behavior::AimPoint;
using tessera::ui::behavior::AimTriangle;
using tessera::ui::behavior::menu_aim_in_rect;
using tessera::ui::behavior::menu_aim_in_triangle;
using tessera::ui::behavior::menu_aim_on_rect_edge;
using tessera::ui::behavior::menu_aim_triangle;

bool expect(bool condition, const std::string& message) {
    if (!condition) {
        tessera::testing::err() << "menu_aim_geometry: " << message << "\n";
    }
    return condition;
}

bool same(AimPoint lhs, AimPoint rhs) {
    return lhs.x == rhs.x && lhs.y == rhs.y;
}

// A panel to the right of the apex: the two near corners are its left edge (TL, BL).
bool test_panel_on_end_side() {
    const AimTriangle triangle =
        menu_aim_triangle(AimPoint{100.0f, 70.0f}, Rect{160, 20, 120, 100});
    return expect(same(triangle.apex, {100.0f, 70.0f}), "the apex is the pointer") &&
           expect(same(triangle.near_a, {160.0f, 20.0f}), "near corner A is the top-left") &&
           expect(same(triangle.near_b, {160.0f, 120.0f}), "near corner B is the bottom-left");
}

// RTL: the submenu opens to the left of the anchor, so the near corners are the right edge.
bool test_panel_on_start_side_rtl() {
    const AimTriangle triangle = menu_aim_triangle(AimPoint{300.0f, 70.0f}, Rect{20, 20, 120, 100});
    return expect(same(triangle.near_a, {140.0f, 20.0f}), "RTL near corner A is the top-right") &&
           expect(same(triangle.near_b, {140.0f, 120.0f}), "RTL near corner B is the bottom-right");
}

// Flipped above or below: the near corners are the top edge or the bottom edge.
bool test_panel_above_and_below() {
    const AimTriangle above = menu_aim_triangle(AimPoint{160.0f, 200.0f}, Rect{100, 20, 120, 100});
    const AimTriangle below = menu_aim_triangle(AimPoint{160.0f, 20.0f}, Rect{100, 120, 120, 100});
    return expect(same(above.near_a, {220.0f, 120.0f}) && same(above.near_b, {100.0f, 120.0f}),
                  "a panel above picks its bottom corners in tie order") &&
           expect(same(below.near_a, {100.0f, 120.0f}) && same(below.near_b, {220.0f, 120.0f}),
                  "a panel below picks its top corners");
}

// Ties break in a fixed corner order, so a pointer on the axis of symmetry is deterministic.
bool test_tie_break_is_deterministic() {
    const AimTriangle left = menu_aim_triangle(AimPoint{100.0f, 70.0f}, Rect{100, 20, 120, 100});
    const AimTriangle top = menu_aim_triangle(AimPoint{160.0f, -20.0f}, Rect{100, 20, 120, 100});
    return expect(same(left.near_a, {100.0f, 20.0f}) && same(left.near_b, {100.0f, 120.0f}),
                  "a left-axis apex picks the left edge in TL/BL order") &&
           expect(same(top.near_a, {100.0f, 20.0f}) && same(top.near_b, {220.0f, 20.0f}),
                  "an above-axis apex picks the top edge in TL/TR order");
}

// Inside and outside of the cone from an anchor-side apex to the near edge.
bool test_point_in_triangle() {
    const AimTriangle triangle =
        menu_aim_triangle(AimPoint{100.0f, 70.0f}, Rect{160, 20, 120, 100});
    bool ok = expect(menu_aim_in_triangle(AimPoint{130.0f, 70.0f}, triangle),
                     "the midpoint of the cone is inside");
    ok = expect(menu_aim_in_triangle(AimPoint{100.0f, 70.0f}, triangle),
                "the apex itself is inside the closed triangle") &&
         ok;
    ok = expect(menu_aim_in_triangle(AimPoint{160.0f, 20.0f}, triangle),
                "a near corner is inside the closed triangle") &&
         ok;
    // A point on the top edge from apex (100,70) to (160,20): halfway is (130,45).
    ok = expect(menu_aim_in_triangle(AimPoint{130.0f, 45.0f}, triangle),
                "a point on an edge counts as inside") &&
         ok;
    ok = expect(!menu_aim_in_triangle(AimPoint{160.0f, 190.0f}, triangle),
                "a point below the cone is outside") &&
         ok;
    ok = expect(!menu_aim_in_triangle(AimPoint{90.0f, 70.0f}, triangle),
                "a point behind the apex is outside") &&
         ok;
    ok = expect(!menu_aim_in_triangle(AimPoint{200.0f, 70.0f}, triangle),
                "a point beyond the panel edge is outside the triangle") &&
         ok;
    // A panel shifted below the path flips the cone: a point below the old center is inside.
    const AimTriangle low = menu_aim_triangle(AimPoint{100.0f, 120.0f}, Rect{160, 80, 120, 100});
    ok = expect(menu_aim_in_triangle(AimPoint{140.0f, 130.0f}, low),
                "a flipped-below panel cone contains the diagonal point") &&
         ok;
    return ok;
}

// A collapsed panel (zero area) never traps the pointer.
bool test_degenerate_triangle_is_outside() {
    const AimTriangle collapsed = menu_aim_triangle(AimPoint{100.0f, 70.0f}, Rect{160, 20, 0, 100});
    const AimTriangle flat = menu_aim_triangle(AimPoint{100.0f, 20.0f}, Rect{160, 20, 120, 0});
    return expect(!menu_aim_in_triangle(AimPoint{160.0f, 70.0f}, collapsed),
                  "a zero-width panel never contains a point") &&
           expect(!menu_aim_in_triangle(AimPoint{160.0f, 20.0f}, flat),
                  "a zero-height panel never contains a point");
}

// The panel rect test is inclusive of its edges and excludes a zero-area rect.
bool test_rect_inclusive_edges() {
    const Rect panel{160, 20, 120, 100};
    bool ok =
        expect(menu_aim_in_rect(AimPoint{160.0f, 20.0f}, panel), "the top-left corner is inside");
    ok = expect(menu_aim_in_rect(AimPoint{280.0f, 120.0f}, panel),
                "the bottom-right corner is inside") &&
         ok;
    ok =
        expect(!menu_aim_in_rect(AimPoint{159.9f, 20.0f}, panel), "just outside left is out") && ok;
    ok =
        expect(menu_aim_on_rect_edge(AimPoint{160.0f, 50.0f}, panel), "the left edge is an edge") &&
        ok;
    ok = expect(!menu_aim_on_rect_edge(AimPoint{200.0f, 50.0f}, panel),
                "an interior point is not an edge") &&
         ok;
    ok = expect(!menu_aim_in_rect(AimPoint{160.0f, 20.0f}, Rect{160, 20, 0, 100}),
                "a zero-area rect contains nothing") &&
         ok;
    return ok;
}

} // namespace

int main() {
    bool ok = test_panel_on_end_side();
    ok = test_panel_on_start_side_rtl() && ok;
    ok = test_panel_above_and_below() && ok;
    ok = test_tie_break_is_deterministic() && ok;
    ok = test_point_in_triangle() && ok;
    ok = test_degenerate_triangle_is_outside() && ok;
    ok = test_rect_inclusive_edges() && ok;
    if (!ok) {
        tessera::testing::err() << "menu_aim_geometry: FAILED\n";
        return 1;
    }
    tessera::testing::out() << "menu_aim_geometry: ok\n";
    return 0;
}
