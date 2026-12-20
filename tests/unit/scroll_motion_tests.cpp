// SPDX-License-Identifier: MIT
//
// Overscroll and fling (issue #1403, docs/specs/interaction-defaults-v1.md sections 7.1 and 7.3):
// the resistance curve, unwinding, the spring return, the trackpad release after 90 ms, the
// release velocity window, the decay curve and the edge hand-off. Deterministic: fixed dt.

#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/scene/scroll.hpp"
#include "tessera/ui/scene/scroll_motion.hpp"

#include <array>
#include <cmath>
#include <memory>

namespace {

using namespace tessera::ui;

constexpr double kStep = 1.0 / 60.0;

bool expect(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "scroll_motion: " << message << "\n";
    }
    return condition;
}

bool near(float lhs, float rhs, float eps = 0.01f) {
    return std::abs(lhs - rhs) < eps;
}

// 100 x 200 port, 1000 px tall content: max offset 800, overscroll limit min(200 * 0.12, 64) = 24.
void configure(Node& node) {
    node.set_bounds({0, 0, 100, 200});
    node.set_scrollable_y(true);
    node.set_content_size(100.0f, 1000.0f);
}

bool curve_and_limit() {
    if (!expect(near(overscroll_limit(200.0f), 24.0f), "the limit is 12% of a 200 px viewport") ||
        !expect(near(overscroll_limit(1000.0f), 64.0f), "capped at 64 px") ||
        !expect(overscroll_limit(0.0f) == 0.0f, "no viewport, no stretch")) {
        return false;
    }
    Node node(1);
    configure(node);
    (void)scroll_to(node, 0.0f, 800.0f); // the end
    // Pulling 24 raw px past the end gives limit * raw / (raw + limit) = 12 px.
    const ScrollRemainder left = scroll_continuous(node, 0.0f, 24.0f, true);
    if (!expect(left.dy == 0.0f, "the stretch consumes the pull") ||
        !expect(near(node.scroll_motion().stretch[1], 12.0f),
                "visual = limit * raw / (raw + limit)") ||
        !expect(node.scroll_motion().idle < 0.0f, "a held pointer has no release yet")) {
        return false;
    }
    // A huge pull never passes the limit.
    (void)scroll_continuous(node, 0.0f, 100000.0f, true);
    return expect(node.scroll_motion().stretch[1] < 24.0f &&
                      node.scroll_motion().stretch[1] > 23.0f,
                  "the stretch approaches the limit and never reaches it");
}

bool unwind_before_scroll() {
    Node node(1);
    configure(node);
    (void)scroll_to(node, 0.0f, 800.0f);
    (void)scroll_continuous(node, 0.0f, 24.0f, true); // 12 px of stretch, 24 raw
    // Pulling back 24 raw px unwinds exactly, and moves no offset.
    (void)scroll_continuous(node, 0.0f, -24.0f, true);
    if (!expect(near(node.scroll_motion().stretch[1], 0.0f) && near(node.scroll_y(), 800.0f),
                "a reversal unwinds the stretch before the offset moves")) {
        return false;
    }
    // More than the stretch: the rest scrolls.
    (void)scroll_continuous(node, 0.0f, 24.0f, true);
    (void)scroll_continuous(node, 0.0f, -34.0f, true);
    return expect(near(node.scroll_y(), 790.0f) && node.scroll_motion().stretch[1] == 0.0f,
                  "the part past the stretch scrolls the content");
}

bool no_effect_cases() {
    Node none(1);
    configure(none);
    none.set_overscroll_effect(OverscrollEffect::None);
    (void)scroll_to(none, 0.0f, 800.0f);
    const ScrollRemainder left = scroll_continuous(none, 0.0f, 30.0f, true);
    if (!expect(near(left.dy, 30.0f) && none.scroll_motion().at_rest(),
                "effect none: the pull is returned, nothing stretches")) {
        return false;
    }
    Node contain(2);
    configure(contain);
    contain.set_overscroll_behavior(OverscrollBehavior::Contain);
    (void)scroll_to(contain, 0.0f, 800.0f);
    (void)scroll_continuous(contain, 0.0f, 30.0f, true);
    if (!expect(contain.scroll_motion().at_rest(), "contain does not animate past the edge")) {
        return false;
    }
    Node fits(3);
    fits.set_bounds({0, 0, 100, 200});
    fits.set_scrollable_y(true);
    fits.set_content_size(100.0f, 150.0f);
    (void)scroll_continuous(fits, 0.0f, 30.0f, true);
    if (!expect(fits.scroll_motion().at_rest(), "content that fits does not stretch")) {
        return false;
    }
    Node wrong_axis(4);
    configure(wrong_axis);
    const ScrollRemainder x = scroll_continuous(wrong_axis, 30.0f, 0.0f, true);
    return expect(near(x.dx, 30.0f) && wrong_axis.scroll_motion().at_rest(),
                  "an axis that does not scroll hands the delta on");
}

bool spring_returns() {
    Node node(1);
    configure(node);
    (void)scroll_to(node, 0.0f, 0.0f);
    (void)scroll_continuous(node, 0.0f, -48.0f, true); // past the start
    if (!expect(node.scroll_motion().stretch[1] < 0.0f, "negative past the start edge")) {
        return false;
    }
    // Held: the spring waits.
    for (int i = 0; i < 30; ++i) {
        (void)advance_scroll_motion(node, kStep);
    }
    if (!expect(node.scroll_motion().stretch[1] < -10.0f, "a held edge does not spring back")) {
        return false;
    }
    release_overscroll(node);
    int frames = 0;
    while (advance_scroll_motion(node, kStep) && frames < 300) {
        ++frames;
    }
    return expect(node.scroll_motion().at_rest(), "the spring settles at rest") &&
           expect(frames > 10 && frames < 120, "within about a second");
}

bool trackpad_release() {
    Node node(1);
    configure(node);
    (void)scroll_to(node, 0.0f, 800.0f);
    (void)apply_wheel_scroll_continuous(node, 0.0f, 0.9f); // 36 px of fractional wheel past the end
    const float pulled = node.scroll_motion().stretch[1];
    if (!expect(pulled > 0.0f && node.scroll_motion().idle == 0.0f,
                "a fractional wheel stretches")) {
        return false;
    }
    // 60 ms of quiet: still held (the pad may send more).
    (void)advance_scroll_motion(node, 0.03);
    (void)advance_scroll_motion(node, 0.03);
    if (!expect(near(node.scroll_motion().stretch[1], pulled), "no return before 90 ms")) {
        return false;
    }
    // New deltas restart the clock.
    (void)apply_wheel_scroll_continuous(node, 0.0f, 0.1f);
    if (!expect(node.scroll_motion().idle == 0.0f, "another delta restarts the release clock")) {
        return false;
    }
    (void)advance_scroll_motion(node, 0.05);
    (void)advance_scroll_motion(node, 0.05); // 100 ms without a delta
    const float after = node.scroll_motion().stretch[1];
    for (int i = 0; i < 3; ++i) {
        (void)advance_scroll_motion(node, kStep);
    }
    return expect(std::abs(node.scroll_motion().stretch[1]) < std::abs(after) + 0.01f &&
                      std::abs(node.scroll_motion().stretch[1]) < pulled,
                  "after 90 ms of quiet the spring returns");
}

bool release_velocity_window() {
    std::array<PanSample, 6> samples{};
    for (std::size_t i = 0; i < samples.size(); ++i) {
        samples[i] = {1.0 + 0.02 * static_cast<double>(i), 0.0f, 10.0f * static_cast<float>(i)};
    }
    // Six samples 20 ms apart move 50 px in 0.1 s: 500 px/s.
    const PanVelocity fresh = pan_release_velocity(samples, 1.10);
    if (!expect(near(fresh.y, 500.0f, 1.0f) && fresh.x == 0.0f, "velocity over the last 100 ms")) {
        return false;
    }
    const PanVelocity stale = pan_release_velocity(samples, 1.10 + 0.09);
    if (!expect(stale.x == 0.0f && stale.y == 0.0f, "a newest sample older than 80 ms: no fling")) {
        return false;
    }
    // Only the samples inside the window count.
    std::array<PanSample, 3> old_then_fast{
        {{0.0, 0.0f, 0.0f}, {0.95, 0.0f, 0.0f}, {1.0, 0.0f, 100.0f}}};
    const PanVelocity windowed = pan_release_velocity(old_then_fast, 1.0);
    if (!expect(near(windowed.y, 2000.0f, 1.0f), "samples older than 100 ms are ignored")) {
        return false;
    }
    const std::array<PanSample, 1> one{{{1.0, 0.0f, 0.0f}}};
    return expect(pan_release_velocity(one, 1.0).y == 0.0f, "one sample is no velocity");
}

bool fling_decay_and_stop() {
    Node node(1);
    configure(node);
    node.set_overscroll_effect(OverscrollEffect::None);
    if (!expect(start_fling(node, 0.0f, 1000.0f) && flinging(node), "a fling starts")) {
        return false;
    }
    // After 0.5 s the speed is 1000 * 0.998^500 = 367 px/s.
    for (int i = 0; i < 30; ++i) {
        (void)advance_scroll_motion(node, kStep);
    }
    const float v = node.scroll_motion().fling[1];
    if (!expect(near(v, 1000.0f * std::pow(0.998f, 500.0f), 8.0f), "v *= 0.998 ^ dt_ms")) {
        return false;
    }
    // It ends below 20 px/s: about ln(20/1000)/ln(0.998) = 1955 ms.
    int frames = 30;
    while (advance_scroll_motion(node, kStep) && frames < 600) {
        ++frames;
    }
    const double seconds = static_cast<double>(frames) * kStep;
    if (!expect(!flinging(node) && seconds > 1.8 && seconds < 2.1, "stops below 20 px/s")) {
        return false;
    }
    // The distance is the integral of the decaying speed: v0 / -ln(0.998) / 1000 per ms ~ 500 px.
    if (!expect(node.scroll_y() > 450.0f && node.scroll_y() < 520.0f, "travels about 500 px")) {
        return false;
    }
    // Speed is clamped, and a slow fling does not start.
    Node fast(2);
    configure(fast);
    (void)start_fling(fast, 0.0f, 50000.0f);
    Node slow(3);
    configure(slow);
    return expect(near(fast.scroll_motion().fling[1], 8000.0f), "clamped to 8000 px/s") &&
           expect(!start_fling(slow, 0.0f, 10.0f), "below 20 px/s nothing starts");
}

bool fling_edge_handoff() {
    Node node(1);
    configure(node);
    (void)scroll_to(node, 0.0f, 700.0f);
    (void)start_fling(node, 0.0f, 3000.0f);
    int frames = 0;
    while (node.scroll_motion().fling[1] != 0.0f && frames < 100) {
        (void)advance_scroll_motion(node, kStep);
        ++frames;
    }
    if (!expect(near(node.scroll_y(), 800.0f), "the fling lands on the edge")) {
        return false;
    }
    const ScrollMotion m = node.scroll_motion();
    // min(20% of v, 1500) of the speed at the edge, which is below the launch speed after decay.
    if (!expect(m.spring[1] > 100.0f && m.spring[1] <= 600.0f,
                "a share of the speed goes to the spring")) {
        return false;
    }
    float peak = 0.0f;
    int settle = 0;
    while (advance_scroll_motion(node, kStep) && settle < 300) {
        peak = std::max(peak, node.scroll_motion().stretch[1]);
        ++settle;
    }
    if (!expect(peak > 2.0f && peak <= 24.0f, "the edge stretches, within the limit") ||
        !expect(node.scroll_motion().at_rest(), "and settles")) {
        return false;
    }
    // With effect none the fling just stops at the edge.
    Node none(2);
    configure(none);
    none.set_overscroll_effect(OverscrollEffect::None);
    (void)scroll_to(none, 0.0f, 700.0f);
    (void)start_fling(none, 0.0f, 3000.0f);
    for (int i = 0; i < 60; ++i) {
        (void)advance_scroll_motion(none, kStep);
    }
    return expect(near(none.scroll_y(), 800.0f) && none.scroll_motion().at_rest(),
                  "effect none: stops at the edge with no spring");
}

bool reduced_motion_and_chain() {
    Node node(1);
    configure(node);
    (void)scroll_to(node, 0.0f, 800.0f);
    (void)scroll_continuous(node, 0.0f, 30.0f, true);
    (void)start_fling(node, 0.0f, -2000.0f);
    int reduced_frames = 0;
    while (advance_scroll_motion(node, kStep, true) && reduced_frames < 300) {
        ++reduced_frames;
    }
    if (!expect(node.scroll_motion().at_rest(),
                "reduced motion ends the shortened fling at rest") ||
        !expect(node.scroll_motion().stretch[1] == 0.0f && node.scroll_motion().spring[1] == 0.0f,
                "reduced motion turns edge bounce off") ||
        !expect(reduced_frames > 5 && reduced_frames < 60, "the reduced fling is shortened") ||
        !expect(node.scroll_y() > 500.0f && node.scroll_y() < 700.0f,
                "the shortened fling travels less than the normal curve")) {
        return false;
    }
    // Nested: the inner container is at its end, the outer one has room, so the outer scrolls and
    // nothing stretches; with both at the end only the outer (last) stretches.
    Node outer(10);
    outer.set_bounds({0, 0, 200, 300});
    outer.set_scrollable_y(true);
    outer.set_content_size(200.0f, 900.0f);
    auto inner_ptr = std::make_unique<Node>(11);
    inner_ptr->set_bounds({0, 0, 100, 100});
    inner_ptr->set_scrollable_y(true);
    inner_ptr->set_content_size(100.0f, 300.0f);
    Node& inner = outer.add_child(std::move(inner_ptr));
    (void)scroll_to(inner, 0.0f, 200.0f);
    (void)apply_wheel_scroll_continuous(inner, 0.0f, 0.5f);
    if (!expect(near(outer.scroll_y(), 20.0f) && inner.scroll_motion().at_rest() &&
                    outer.scroll_motion().at_rest(),
                "an exhausted inner container chains to the outer without stretching")) {
        return false;
    }
    (void)scroll_to(outer, 0.0f, 600.0f);
    (void)apply_wheel_scroll_continuous(inner, 0.0f, 0.5f);
    return expect(inner.scroll_motion().at_rest() && outer.scroll_motion().stretch[1] > 0.0f,
                  "only the last container of the chain stretches");
}

// Issue #1861: fling momentum follows `overscroll-behavior` when the inner container reaches its
// edge: `auto` hands the remaining velocity (and this step's overshoot) to the scroll ancestor,
// while `contain` and `none` stop it. Parent-first stepping matches the host/registry order.
struct Nested {
    Node outer{10};
    Node* inner = nullptr;
    Nested(OverscrollBehavior behavior) {
        outer.set_bounds({0, 0, 200, 300});
        outer.set_scrollable_y(true);
        outer.set_content_size(200.0f, 900.0f); // max 600
        auto inner_owner = std::make_unique<Node>(11);
        inner = inner_owner.get();
        outer.add_child(std::move(inner_owner));
        inner->set_bounds({0, 0, 100, 100});
        inner->set_scrollable_y(true);
        inner->set_content_size(100.0f, 300.0f); // max 200
        inner->set_overscroll_behavior(behavior);
        (void)scroll_to(*inner, 0.0f, 190.0f);
    }
};

bool nested_fling_momentum() {
    // auto: the inner fling crosses its edge in one step; the outer takes the overshoot and keeps
    // the momentum on the next tick.
    Nested auto_chain(OverscrollBehavior::Auto);
    if (!expect(start_fling(*auto_chain.inner, 0.0f, 3000.0f), "a nested auto fling starts")) {
        return false;
    }
    const std::size_t moving = advance_scroll_motions(auto_chain.outer, kStep);
    if (!expect(near(auto_chain.inner->scroll_y(), 200.0f),
                "the inner container lands on its edge") ||
        !expect(auto_chain.outer.scroll_y() > 30.0f && auto_chain.outer.scroll_y() < 50.0f,
                "the outer takes this step's overshoot") ||
        !expect(flinging(auto_chain.outer), "the outer receives the remaining momentum") ||
        !expect(moving >= 1, "the hand-off still counts as active for the frame loop")) {
        return false;
    }
    const float outer_before = auto_chain.outer.scroll_y();
    (void)advance_scroll_motions(auto_chain.outer, kStep);
    if (!expect(auto_chain.outer.scroll_y() > outer_before + 20.0f,
                "the next frame continues the outer fling")) {
        return false;
    }

    // contain and none stop at the inner edge: no outer offset, no outer fling, no stretch.
    for (const OverscrollBehavior behavior :
         {OverscrollBehavior::Contain, OverscrollBehavior::None}) {
        Nested blocked(behavior);
        (void)start_fling(*blocked.inner, 0.0f, 3000.0f);
        (void)advance_scroll_motions(blocked.outer, kStep);
        if (!expect(near(blocked.inner->scroll_y(), 200.0f),
                    "the blocked fling lands on the edge") ||
            !expect(blocked.outer.scroll_y() == 0.0f, "no outer offset for contain/none") ||
            !expect(!flinging(blocked.outer), "no momentum reaches the outer container") ||
            !expect(blocked.inner->scroll_motion().at_rest(),
                    "contain/none do not stretch at the edge")) {
            return false;
        }
    }
    return true;
}

} // namespace

int main() {
    int failures = 0;
    const auto check = [&failures](bool condition) {
        if (!condition) {
            ++failures;
        }
    };
    check(curve_and_limit());
    check(unwind_before_scroll());
    check(no_effect_cases());
    check(spring_returns());
    check(trackpad_release());
    check(release_velocity_window());
    check(fling_decay_and_stop());
    check(fling_edge_handoff());
    check(reduced_motion_and_chain());
    check(nested_fling_momentum());
    if (failures != 0) {
        return 1;
    }
    tessera::testing::out() << "scroll_motion: ok\n";
    return 0;
}
