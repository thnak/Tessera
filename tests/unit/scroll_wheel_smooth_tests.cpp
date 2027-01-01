// SPDX-License-Identifier: MIT
//
// Notched wheel smoothing (docs/specs/interaction-defaults-v1.md section 7.2, issue #1274): the
// notch/continuous classification, the target that accumulates over notches, the 0.3 s cap, the
// reduced-motion jump, chaining against the target, and the router switch that keeps a headless
// dispatcher immediate. Deterministic: a fixed dt, no clock, no GPU.

#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/input.hpp"
#include "tessera/ui/scene/input_dispatch.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/scene/scroll.hpp"

#include <cmath>
#include <cstddef>
#include <memory>

namespace {

using tessera::ui::advance_scroll_animation;
using tessera::ui::apply_wheel_scroll;
using tessera::ui::apply_wheel_scroll_smooth;
using tessera::ui::InputEvent;
using tessera::ui::InputEventType;
using tessera::ui::InputRouter;
using tessera::ui::is_notch_wheel;
using tessera::ui::Node;
using tessera::ui::OverscrollBehavior;
using tessera::ui::scroll_to_programmatic;
using tessera::ui::ScrollBehavior;

constexpr double kStep = 1.0 / 60.0;

bool expect(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "scroll_wheel_smooth: " << message << "\n";
    }
    return condition;
}

bool near(float lhs, float rhs) {
    return std::abs(lhs - rhs) < 0.01f;
}

void configure(Node& node, float content_height) {
    node.set_bounds({0, 0, 100, 200});
    node.set_scrollable_y(true);
    node.set_content_size(100.0f, content_height);
}

// Steps until the animation ends; returns the tick count (capped so a bug cannot hang the test).
std::size_t settle(Node& node) {
    std::size_t ticks = 0;
    while (node.scroll_animation_active() && ticks < 600) {
        (void)advance_scroll_animation(node, kStep);
        ++ticks;
    }
    return ticks;
}

bool classification() {
    return expect(is_notch_wheel(0.0f, 1.0f), "one notch down") &&
           expect(is_notch_wheel(0.0f, -3.0f), "three notches up") &&
           expect(is_notch_wheel(2.0f, 0.0f), "horizontal notches") &&
           expect(is_notch_wheel(1.0f, -1.0f), "diagonal whole notches") &&
           expect(!is_notch_wheel(0.0f, 0.4f), "a fraction of a notch is continuous") &&
           expect(!is_notch_wheel(1.0f, 0.5f), "one fractional component makes it continuous") &&
           expect(!is_notch_wheel(0.0f, 0.0f), "no delta is not a notch") &&
           expect(!is_notch_wheel(std::nanf(""), 1.0f), "a non-finite delta is not a notch");
}

bool one_notch_eases_to_one_step() {
    Node node(1);
    configure(node, 2000.0f);
    if (!expect(apply_wheel_scroll_smooth(node, 0.0f, 1.0f), "a notch starts a move") ||
        !expect(near(node.scroll_y(), 0.0f), "the offset does not jump") ||
        !expect(node.scroll_animation_active(), "an animation is active") ||
        !expect(near(node.scroll_animation_target_y(), 100.0f), "the target is one 100 px step") ||
        !expect(node.scroll_animation_budget() > 0.0f, "the move is bounded")) {
        return false;
    }
    float previous = 0.0f;
    bool monotonic = true;
    std::size_t ticks = 0;
    while (node.scroll_animation_active() && ticks < 600) {
        (void)advance_scroll_animation(node, kStep);
        monotonic = monotonic && node.scroll_y() >= previous && node.scroll_y() <= 100.0f;
        previous = node.scroll_y();
        ++ticks;
    }
    return expect(monotonic, "the offset rises monotonically and never overshoots") &&
           expect(near(node.scroll_y(), 100.0f), "it lands exactly on the target") &&
           expect(ticks > 1, "it takes more than one step") &&
           expect(static_cast<double>(ticks) * kStep <= 0.3 + kStep, "it ends within the cap");
}

bool notches_accumulate_without_a_jump() {
    Node node(2);
    configure(node, 2000.0f);
    (void)apply_wheel_scroll_smooth(node, 0.0f, 1.0f);
    (void)apply_wheel_scroll_smooth(node, 0.0f, 1.0f);
    if (!expect(near(node.scroll_animation_target_y(), 200.0f), "two notches make 200 px")) {
        return false;
    }
    for (int i = 0; i < 4; ++i) {
        (void)advance_scroll_animation(node, kStep);
    }
    const float mid = node.scroll_y();
    (void)apply_wheel_scroll_smooth(node, 0.0f, 1.0f);
    if (!expect(near(node.scroll_y(), mid), "a notch mid-move does not move the offset") ||
        !expect(near(node.scroll_animation_target_y(), 300.0f),
                "it extends the target, not the current offset")) {
        return false;
    }
    (void)settle(node);
    // Reversing direction retargets from the target, so the net is one step back.
    (void)apply_wheel_scroll_smooth(node, 0.0f, -1.0f);
    (void)settle(node);
    return expect(near(node.scroll_y(), 200.0f), "up after three down lands on 200");
}

// A notch that extends a running move must not restart its speed: the frame after it moves about
// as far as the frame before it would have.
bool a_notch_mid_move_keeps_the_velocity() {
    Node node(6);
    configure(node, 4000.0f);
    (void)apply_wheel_scroll_smooth(node, 0.0f, 1.0f);
    float before = 0.0f;
    float step = 0.0f;
    for (int i = 0; i < 4; ++i) {
        before = node.scroll_y();
        (void)advance_scroll_animation(node, kStep);
        step = node.scroll_y() - before;
    }
    (void)apply_wheel_scroll_smooth(node, 0.0f, 1.0f);
    before = node.scroll_y();
    (void)advance_scroll_animation(node, kStep);
    const float next = node.scroll_y() - before;
    return expect(step > 0.0f && next < step * 1.5f, "the speed does not jump at a notch") &&
           expect(next > step * 0.5f, "and does not stall either");
}

bool the_cap_bounds_a_long_move() {
    Node node(3);
    configure(node, 4000.0f);
    (void)apply_wheel_scroll_smooth(node, 0.0f, 10.0f); // 1000 px
    const std::size_t ticks = settle(node);
    return expect(near(node.scroll_y(), 1000.0f), "a long move still lands on its target") &&
           expect(static_cast<double>(ticks) * kStep <= 0.3 + kStep,
                  "a 1000 px move ends within the 0.3 s cap");
}

bool reduced_motion_jumps() {
    Node node(4);
    configure(node, 2000.0f);
    if (!expect(apply_wheel_scroll_smooth(node, 0.0f, 1.0f, true), "reduced motion applies") ||
        !expect(near(node.scroll_y(), 100.0f), "reduced motion jumps one step") ||
        !expect(!node.scroll_animation_active(), "reduced motion starts no animation")) {
        return false;
    }
    return true;
}

bool edges_clamp_and_chain() {
    Node root(10);
    root.set_bounds({0, 0, 300, 300});
    auto outer_ptr = std::make_unique<Node>(11);
    outer_ptr->set_bounds({0, 0, 200, 200});
    outer_ptr->set_scrollable_y(true);
    outer_ptr->set_content_size(200.0f, 500.0f); // max 300
    Node& outer = root.add_child(std::move(outer_ptr));
    auto inner_ptr = std::make_unique<Node>(12);
    inner_ptr->set_bounds({0, 0, 100, 100});
    inner_ptr->set_scrollable_y(true);
    inner_ptr->set_content_size(100.0f, 130.0f); // max 30
    Node& inner = outer.add_child(std::move(inner_ptr));
    auto leaf_ptr = std::make_unique<Node>(13);
    leaf_ptr->set_bounds({0, 0, 20, 20});
    Node& leaf = inner.add_child(std::move(leaf_ptr));

    // One 100 px step: the inner container takes its 30 px and the 70 px remainder chains outward.
    if (!expect(apply_wheel_scroll_smooth(leaf, 0.0f, 1.0f), "the move is accepted") ||
        !expect(near(inner.scroll_animation_target_y(), 30.0f), "inner clamps to its maximum") ||
        !expect(near(outer.scroll_animation_target_y(), 70.0f), "the remainder chains outward")) {
        return false;
    }
    (void)settle(inner);
    (void)settle(outer);

    // contain: nothing reaches the outer container.
    inner.set_overscroll_behavior(OverscrollBehavior::Contain);
    const float outer_before = outer.scroll_y();
    const bool moved = apply_wheel_scroll_smooth(leaf, 0.0f, 1.0f);
    return expect(!moved, "an edge notch with contain changes nothing") &&
           expect(near(outer.scroll_y(), outer_before) && !outer.scroll_animation_active(),
                  "contain drops the remainder");
}

bool programmatic_scroll_keeps_its_constants() {
    Node node(5);
    configure(node, 2000.0f);
    node.set_scroll_behavior(ScrollBehavior::Smooth);
    (void)apply_wheel_scroll_smooth(node, 0.0f, 1.0f);
    (void)scroll_to_programmatic(node, 0.0f, 100.0f);
    return expect(node.scroll_animation_budget() == 0.0f,
                  "a programmatic request drops the wheel budget");
}

InputEvent wheel_event(float dy) {
    InputEvent event;
    event.type = InputEventType::Wheel;
    event.x = 10.0f;
    event.y = 10.0f;
    event.dy = dy;
    return event;
}

bool router_switch() {
    const auto build = [](Node& root, Node*& container) {
        root.set_bounds({0, 0, 100, 200});
        auto ptr = std::make_unique<Node>(21);
        ptr->set_bounds({0, 0, 100, 200});
        ptr->set_scrollable_y(true);
        ptr->set_content_size(100.0f, 2000.0f);
        container = &root.add_child(std::move(ptr));
    };

    Node root_a(20);
    Node* a = nullptr;
    build(root_a, a);
    InputRouter immediate;
    (void)immediate.dispatch(root_a, wheel_event(1.0f));
    if (!expect(near(a->scroll_y(), 100.0f), "the default router scrolls on the event") ||
        !expect(!a->scroll_animation_active(), "and starts no animation")) {
        return false;
    }

    Node root_b(30);
    Node* b = nullptr;
    build(root_b, b);
    InputRouter smooth;
    smooth.set_wheel_smoothing(true);
    (void)smooth.dispatch(root_b, wheel_event(1.0f));
    if (!expect(near(b->scroll_y(), 0.0f), "a smoothing router does not jump on a notch") ||
        !expect(b->scroll_animation_active(), "it starts a move") ||
        !expect(near(b->scroll_animation_target_y(), 100.0f), "toward one step")) {
        return false;
    }

    // A continuous delta is applied 1:1 even with smoothing on (a trackpad is never smoothed
    // twice).
    Node root_c(40);
    Node* c = nullptr;
    build(root_c, c);
    InputRouter continuous;
    continuous.set_wheel_smoothing(true);
    (void)continuous.dispatch(root_c, wheel_event(0.5f));
    return expect(near(c->scroll_y(), 50.0f), "a fractional delta scrolls at once") &&
           expect(!c->scroll_animation_active(), "and is not smoothed again");
}

} // namespace

int main() {
    int failures = 0;
    const auto check = [&failures](bool condition) {
        if (!condition) {
            ++failures;
        }
    };
    check(classification());
    check(one_notch_eases_to_one_step());
    check(notches_accumulate_without_a_jump());
    check(a_notch_mid_move_keeps_the_velocity());
    check(the_cap_bounds_a_long_move());
    check(reduced_motion_jumps());
    check(edges_clamp_and_chain());
    check(programmatic_scroll_keeps_its_constants());
    check(router_switch());
    if (failures != 0) {
        return 1;
    }
    tessera::testing::out() << "scroll_wheel_smooth: ok\n";
    return 0;
}
