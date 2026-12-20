// SPDX-License-Identifier: MIT
//
// Scroll built-in double-tap zoom (issue #1861, docs/specs/scroll-and-gestures-v1.md section 5.4):
// the arena double tap toggles the neutral scale and the step about the tap point, the animation is
// deterministic and anchored, clamping and pinned limits are no-ops, reduced motion applies
// immediately, a non-zoomable container ignores the tap, and starting the zoom cancels a fling.
// Synthetic gesture streams only: no wall clock, no device, no paint.

#include "scroll_zoom_test_support.hpp"
#include "tessera/ui/scene/scroll_motion.hpp"

namespace {

using namespace tessera::testing::scroll_zoom_fixture;

bool double_tap_toggles_and_anchors() {
    ZoomScene scene;
    scene.container->set_content_size(1000.0f, 1000.0f);
    scene.container->set_zoomable(true);
    Harness harness;
    const float focus_x = 20.0f; // container-local: the tap is at world (30, 30)
    const float focus_y = 20.0f;
    const float content_x_before =
        (focus_x + scene.container->scroll_x()) / scene.container->zoom();
    const float content_y_before =
        (focus_y + scene.container->scroll_y()) / scene.container->zoom();

    feed_double_tap(harness, scene.root, 30.0f, 30.0f, 0.0);
    if (!expect(harness.double_taps() == 1, "the arena emits one double tap") ||
        !expect(scene.container->scroll_zoom_animation().active(),
                "a double tap starts the zoom animation") ||
        !expect(near(scene.container->zoom(), 1.0f), "the animation starts at the current scale")) {
        return false;
    }
    // A mid-animation frame keeps the tapped content point under the finger.
    if (!expect(tessera::ui::advance_scroll_zoom_animation(*scene.container, 1.0 / 60.0),
                "the animation is still running after one frame")) {
        return false;
    }
    const float mid_content_x = (focus_x + scene.container->scroll_x()) / scene.container->zoom();
    const float mid_content_y = (focus_y + scene.container->scroll_y()) / scene.container->zoom();
    if (!expect(scene.container->zoom() > 1.0f && scene.container->zoom() < 2.0f,
                "the scale moves monotonically inside the start and the step") ||
        !expect(near(mid_content_x, content_x_before) && near(mid_content_y, content_y_before),
                "the tapped content point stays under the finger through the animation")) {
        return false;
    }
    if (run_zoom_animation(*scene.container)) {
        return expect(false, "the animation settles");
    }
    if (!expect(near(scene.container->zoom(), 2.0f), "the double tap lands on the step") ||
        !expect(near(scene.container->scroll_x(), 20.0f) &&
                    near(scene.container->scroll_y(), 20.0f),
                "the final offset is the focal-point anchored one") ||
        !expect(!scene.container->scroll_zoom_animation().active(),
                "the finished animation is cleared")) {
        return false;
    }
    // A second double tap returns to the neutral scale, again anchored at the tap point.
    feed_double_tap(harness, scene.root, 30.0f, 30.0f, 1.0);
    if (!expect(scene.container->scroll_zoom_animation().active(),
                "the second double tap starts the zoom-out") ||
        !expect(near(tessera::ui::double_tap_zoom_target(*scene.container), 1.0f),
                "a scaled container toggles back to 1x")) {
        return false;
    }
    (void)run_zoom_animation(*scene.container);
    return expect(near(scene.container->zoom(), 1.0f), "the zoom-out lands at 1x") &&
           expect(near(scene.container->scroll_x(), 0.0f) &&
                      near(scene.container->scroll_y(), 0.0f),
                  "the neutral scale has no offset to keep the point");
}

bool double_tap_clamps_and_respects_bounds() {
    ZoomScene scene;
    scene.container->set_zoomable(true);
    scene.container->set_zoom_limits(1.0f, 1.5f);
    Harness harness;
    feed_double_tap(harness, scene.root, 30.0f, 30.0f, 0.0);
    (void)run_zoom_animation(*scene.container);
    if (!expect(near(scene.container->zoom(), 1.5f), "the step clamps to maxZoom") ||
        !expect(near(tessera::ui::double_tap_zoom_target(*scene.container), 1.0f),
                "a clamped-in container toggles to the neutral scale")) {
        return false;
    }
    // A neutral scale pinned by the limits: the target equals the current scale, so nothing starts
    // and the double tap is a no-op.
    ZoomScene fixed;
    fixed.container->set_zoomable(true);
    fixed.container->set_zoom_limits(1.0f, 1.0f);
    Harness fixed_harness;
    feed_double_tap(fixed_harness, fixed.root, 30.0f, 30.0f, 0.0);
    if (!expect(!fixed.container->scroll_zoom_animation().active(),
                "at the pinned limits a double tap starts no animation") ||
        !expect(near(fixed.container->zoom(), 1.0f), "the pinned scale stays 1") ||
        !expect(!tessera::ui::start_scroll_zoom_animation(*fixed.container, 1.0f, 20.0f, 20.0f),
                "an at-the-limit request is a no-op")) {
        return false;
    }
    // The floor above the step also makes the toggle a no-op.
    fixed.container->set_zoom_limits(3.0f, 3.0f);
    return expect(!tessera::ui::start_scroll_zoom_animation(*fixed.container, 3.0f, 20.0f, 20.0f),
                  "a step below minZoom resolves to the current scale") &&
           expect(near(fixed.container->zoom(), 3.0f), "the floor clamp holds");
}

bool double_tap_reduced_motion_is_immediate() {
    ZoomScene scene;
    scene.container->set_content_size(1000.0f, 1000.0f);
    scene.container->set_zoomable(true);
    Harness harness;
    harness.pump.set_reduced_motion(true);
    feed_double_tap(harness, scene.root, 30.0f, 30.0f, 0.0);
    if (!expect(near(scene.container->zoom(), 2.0f),
                "reduced motion applies the target in the same pump") ||
        !expect(!scene.container->scroll_zoom_animation().active(),
                "reduced motion starts no animation") ||
        !expect(near(scene.container->scroll_x(), 20.0f) &&
                    near(scene.container->scroll_y(), 20.0f),
                "the immediate zoom still anchors the tap point")) {
        return false;
    }
    return expect(!tessera::ui::advance_scroll_zoom_animation(*scene.container, 1.0 / 60.0, true),
                  "there is nothing left to advance");
}

bool double_tap_non_zoomable_is_ignored() {
    ZoomScene scene{false};
    Harness harness;
    feed_double_tap(harness, scene.root, 30.0f, 30.0f, 0.0);
    return expect(harness.double_taps() == 1, "the gesture callback still sees the double tap") &&
           expect(near(scene.container->zoom(), 1.0f),
                  "a plain scroll container ignores double-tap zoom") &&
           expect(!scene.container->scroll_zoom_animation().active(), "nothing animates");
}

bool double_tap_cancels_a_fling() {
    ZoomScene scene;
    scene.container->set_content_size(1000.0f, 1000.0f);
    scene.container->set_zoomable(true);
    if (!expect(tessera::ui::start_fling(*scene.container, 0.0f, 3000.0f),
                "a fling starts on the container") ||
        !expect(tessera::ui::flinging(*scene.container), "the fling is active")) {
        return false;
    }
    // Starting the zoom directly (not through a pointer down, which would catch the fling first)
    // proves the zoom's own cancellation rule.
    if (!expect(tessera::ui::start_scroll_zoom_animation(*scene.container, 2.0f, 20.0f, 20.0f),
                "the zoom starts") ||
        !expect(!tessera::ui::flinging(*scene.container), "the zoom cancels the fling")) {
        return false;
    }
    // The same through the gesture stream: a double tap during a fling leaves no fling running.
    (void)tessera::ui::start_fling(*scene.container, 0.0f, 3000.0f);
    Harness harness;
    feed_double_tap(harness, scene.root, 30.0f, 30.0f, 0.0);
    return expect(!tessera::ui::flinging(*scene.container), "a double tap does not fight a fling");
}

} // namespace

int main() {
    struct Case {
        const char* name;
        bool (*run)();
    };
    const Case cases[] = {
        {"double_tap_toggles_and_anchors", double_tap_toggles_and_anchors},
        {"double_tap_clamps_and_respects_bounds", double_tap_clamps_and_respects_bounds},
        {"double_tap_reduced_motion_is_immediate", double_tap_reduced_motion_is_immediate},
        {"double_tap_non_zoomable_is_ignored", double_tap_non_zoomable_is_ignored},
        {"double_tap_cancels_a_fling", double_tap_cancels_a_fling},
    };
    int failures = 0;
    for (const Case& test : cases) {
        if (!test.run()) {
            tessera::testing::err() << "FAIL: " << test.name << "\n";
            ++failures;
        }
    }
    if (failures != 0) {
        tessera::testing::err() << failures << " scroll_zoom_double_tap case(s) failed\n";
        return 1;
    }
    tessera::testing::out() << "scroll_zoom_double_tap: all cases passed\n";
    return 0;
}
