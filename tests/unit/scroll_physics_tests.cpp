// SPDX-License-Identifier: MIT
//
// Platform scroll physics profiles (issue #1861 slice 3, docs/specs/scroll-and-gestures-v1.md
// section 3): the profile table and platform selection, the app override, and the profile data
// driving the fling clamp/decay, the edge hand-off and the overscroll limit. Reduced motion turns
// edge bounce off and shortens the fling instead of dropping it. Deterministic: fixed dt, no clock.

#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/scene/scroll.hpp"
#include "tessera/ui/scene/scroll_motion.hpp"
#include "tessera/ui/scene/scroll_physics.hpp"

#include <cmath>

namespace {

using namespace tessera::ui;

constexpr double kStep = 1.0 / 60.0;

bool expect(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "scroll_physics: " << message << "\n";
    }
    return condition;
}

bool near(float lhs, float rhs, float eps = 0.01f) {
    return std::abs(lhs - rhs) < eps;
}

// 100 x 200 port, 1000 px content: max offset 800. Default overscroll limit min(200*0.12, 64).
void configure(Node& node) {
    node.set_bounds({0, 0, 100, 200});
    node.set_scrollable_y(true);
    node.set_content_size(100.0f, 1000.0f);
}

// The same port with far more content, so a fling stays away from either edge.
void configure_long(Node& node) {
    node.set_bounds({0, 0, 100, 200});
    node.set_scrollable_y(true);
    node.set_content_size(100.0f, 20000.0f);
}

bool profile_table() {
    if (!expect(scroll_physics_profile(ScrollPlatform::Default) == kDefaultScrollPhysics,
                "the default selection is the neutral profile") ||
        !expect(scroll_physics_profile(ScrollPlatform::Windows) == kWindowsScrollPhysics,
                "Windows selects its own table entry") ||
        !expect(scroll_physics_profile(ScrollPlatform::Android) == kAndroidScrollPhysics,
                "Android selects its own table entry") ||
        !expect(scroll_physics_profile(ScrollPlatform::Linux) == kLinuxScrollPhysics,
                "Linux selects its own table entry")) {
        return false;
    }
#if defined(__linux__)
    if (!expect(current_scroll_platform() == ScrollPlatform::Linux,
                "the running process reports Linux")) {
        return false;
    }
#elif defined(_WIN32)
    if (!expect(current_scroll_platform() == ScrollPlatform::Windows,
                "the running process reports Windows")) {
        return false;
    }
#elif defined(__ANDROID__)
    if (!expect(current_scroll_platform() == ScrollPlatform::Android,
                "the running process reports Android")) {
        return false;
    }
#endif
    // The tuned profiles are distinct data, not aliases of the neutral baseline.
    if (!expect(!(kAndroidScrollPhysics == kLinuxScrollPhysics),
                "Android and Linux are different profiles") ||
        !expect(!(kAndroidScrollPhysics == kDefaultScrollPhysics),
                "Android is not the neutral baseline")) {
        return false;
    }
    // A profile is the app override when given; otherwise the platform selection wins.
    ScrollPhysicsProfile custom = kDefaultScrollPhysics;
    custom.fling_max_speed = 1234.0f;
    return expect(resolve_scroll_physics(ScrollPlatform::Linux, &custom) == custom,
                  "an override profile wins over the platform selection") &&
           expect(resolve_scroll_physics(ScrollPlatform::Linux) == kLinuxScrollPhysics,
                  "a null override resolves the selected platform");
}

bool profile_limits() {
    if (!expect(near(overscroll_limit(200.0f, kDefaultScrollPhysics), 24.0f),
                "default: 12% of 200 px") ||
        !expect(near(overscroll_limit(1000.0f, kDefaultScrollPhysics), 64.0f),
                "default: capped at 64 px") ||
        !expect(near(overscroll_limit(200.0f, kAndroidScrollPhysics), 20.0f),
                "Android: 10% of 200 px") ||
        !expect(near(overscroll_limit(1000.0f, kAndroidScrollPhysics), 48.0f),
                "Android: capped at 48 px") ||
        !expect(near(overscroll_limit(1000.0f, kLinuxScrollPhysics), 64.0f),
                "Linux: capped at 64 px")) {
        return false;
    }
    // The limit flows through the resistance curve of `scroll_continuous`.
    ScrollPhysicsProfile wide = kDefaultScrollPhysics;
    wide.overscroll_max_ratio = 0.5f;
    wide.overscroll_max_px = 100.0f;
    Node node(1);
    configure(node);
    (void)scroll_to(node, 0.0f, 800.0f);
    const ScrollRemainder left = scroll_continuous(node, 0.0f, 100.0f, true, true, &wide);
    return expect(left.dy == 0.0f, "the stretch consumes the pull") &&
           expect(near(node.scroll_motion().stretch[1], 50.0f),
                  "limit 100, raw 100: visual = 100 * 100 / (100 + 100)");
}

bool profile_fling_clamp() {
    Node linux_node(1);
    configure(linux_node);
    (void)scroll_to(linux_node, 0.0f, 800.0f);
    if (!expect(start_fling(linux_node, 0.0f, -9000.0f, &kLinuxScrollPhysics),
                "a Linux fling starts") ||
        !expect(near(linux_node.scroll_motion().fling[1], -7000.0f), "Linux clamps at 7000 px/s")) {
        return false;
    }
    Node android_slow(2);
    configure(android_slow);
    (void)scroll_to(android_slow, 0.0f, 800.0f);
    Node android_fast(3);
    configure(android_fast);
    (void)scroll_to(android_fast, 0.0f, 800.0f);
    return expect(!start_fling(android_slow, 0.0f, -25.0f, &kAndroidScrollPhysics),
                  "Android drops a release below 30 px/s") &&
           expect(start_fling(android_fast, 0.0f, -40.0f, &kAndroidScrollPhysics),
                  "Android accepts a release above 30 px/s") &&
           expect(near(android_fast.scroll_motion().fling[1], -40.0f),
                  "the accepted velocity is kept");
}

bool profile_decay() {
    Node neutral(1);
    configure_long(neutral);
    (void)scroll_to(neutral, 0.0f, 10000.0f);
    Node android(2);
    configure_long(android);
    (void)scroll_to(android, 0.0f, 10000.0f);
    (void)start_fling(neutral, 0.0f, 6000.0f);
    (void)start_fling(android, 0.0f, 6000.0f, &kAndroidScrollPhysics);
    (void)advance_scroll_motion(neutral, kStep); // no profile is the neutral default
    (void)advance_scroll_motion(android, kStep, false, &kAndroidScrollPhysics);
    const float neutral_travel = neutral.scroll_y() - 10000.0f;
    const float android_travel = android.scroll_y() - 10000.0f;
    return expect(neutral_travel > 96.0f && neutral_travel < 98.0f,
                  "the neutral decay is 0.998 ^ dt_ms") &&
           expect(android_travel > 92.0f && android_travel < 95.0f,
                  "the Android decay is 0.996 ^ dt_ms") &&
           expect(neutral_travel > android_travel,
                  "a stronger profile decay shortens one step's travel");
}

bool profile_edge_handoff() {
    ScrollPhysicsProfile generous = kDefaultScrollPhysics;
    generous.fling_edge_share = 0.5f;
    generous.fling_edge_max_speed = 4000.0f;
    Node node(1);
    configure(node);
    (void)scroll_to(node, 0.0f, 799.0f);
    (void)start_fling(node, 0.0f, 3000.0f, &generous);
    (void)advance_scroll_motion(node, kStep, false, &generous);
    const float spring = node.scroll_motion().spring[1];
    Node baseline(2);
    configure(baseline);
    (void)scroll_to(baseline, 0.0f, 799.0f);
    (void)start_fling(baseline, 0.0f, 3000.0f);
    (void)advance_scroll_motion(baseline, kStep);
    const float baseline_spring = baseline.scroll_motion().spring[1];
    return expect(near(node.scroll_y(), 800.0f), "the fling lands on the edge") &&
           expect(spring > 800.0f && spring < 950.0f,
                  "the profile's 50% share reaches the spring, under its cap") &&
           expect(baseline_spring > 300.0f && baseline_spring < 420.0f,
                  "the neutral 20% share stays below 1500 px/s");
}

bool profile_edge_bounce() {
    ScrollPhysicsProfile no_bounce = kDefaultScrollPhysics;
    no_bounce.edge_bounce = false;
    Node node(1);
    configure(node);
    (void)scroll_to(node, 0.0f, 800.0f);
    if (!expect(overscroll_allowed(node, kDefaultScrollPhysics),
                "the neutral profile allows the stretch") ||
        !expect(!overscroll_allowed(node, no_bounce), "edge_bounce = false disables the stretch")) {
        return false;
    }
    const ScrollRemainder left = scroll_continuous(node, 0.0f, 30.0f, true, true, &no_bounce);
    return expect(left.dy == 30.0f, "the unconsumed delta is returned") &&
           expect(node.scroll_motion().at_rest(), "nothing stretched");
}

bool reduced_motion_profile() {
    // Edge bounce is off: an existing stretch and spring go away without moving the offset.
    Node bounce(1);
    configure(bounce);
    (void)scroll_to(bounce, 0.0f, 800.0f);
    (void)scroll_continuous(bounce, 0.0f, 30.0f, true);
    if (!expect(bounce.scroll_motion().stretch[1] > 0.0f, "the edge stretched first") ||
        !expect(!advance_scroll_motion(bounce, kStep, true),
                "reduced motion has no spring to step") ||
        !expect(bounce.scroll_motion().at_rest(), "reduced motion drops the stretch") ||
        !expect(near(bounce.scroll_y(), 800.0f), "the offset stays put")) {
        return false;
    }
    // A fling still coasts, but on the profile's stronger reduced-motion decay.
    Node normal(2);
    configure_long(normal);
    (void)scroll_to(normal, 0.0f, 10000.0f);
    Node reduced(3);
    configure_long(reduced);
    (void)scroll_to(reduced, 0.0f, 10000.0f);
    (void)start_fling(normal, 0.0f, -6000.0f);
    (void)start_fling(reduced, 0.0f, -6000.0f);
    for (int frame = 0; frame < 10; ++frame) {
        (void)advance_scroll_motion(normal, kStep);
        (void)advance_scroll_motion(reduced, kStep, true);
    }
    const float normal_travel = 10000.0f - normal.scroll_y();
    const float reduced_travel = 10000.0f - reduced.scroll_y();
    return expect(normal_travel > 800.0f && normal_travel < 900.0f,
                  "the normal fling coasts the baseline curve") &&
           expect(reduced_travel > 400.0f && reduced_travel < 500.0f,
                  "the reduced fling uses 0.99 ^ dt_ms") &&
           expect(reduced_travel < normal_travel - 100.0f,
                  "the reduced fling is shortened, not dropped");
}

} // namespace

int main() {
    int failures = 0;
    const auto check = [&failures](bool condition) {
        if (!condition) {
            ++failures;
        }
    };
    check(profile_table());
    check(profile_limits());
    check(profile_fling_clamp());
    check(profile_decay());
    check(profile_edge_handoff());
    check(profile_edge_bounce());
    check(reduced_motion_profile());
    if (failures != 0) {
        return 1;
    }
    tessera::testing::out() << "scroll_physics: ok\n";
    return 0;
}
