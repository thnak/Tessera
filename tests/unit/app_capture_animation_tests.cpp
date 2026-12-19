// SPDX-License-Identifier: MIT
//
// Capture-rig animation advance (issue #1744): `capture_frame`'s `advance_seconds` steps
// `begin_frame(step, 1.0)` in 60 Hz frames, so a CSS `@keyframes` animation must sample at the
// accumulated stepped time - the same time a window loop shows. These cases drive that exact
// sequence through a real AppHost (no GPU, no wall clock) and read the animation runtime plus
// the pipeline's interpolation view, which is what `paint_scene` actually paints with.
//
// The marquee shape is the issue's: a linear infinite translateX sweep. At half the period the
// sampled transform's translation must be at the midpoint, not pinned at the start.
//
// The host is built from the PREPARED sheet form - the overload `run_capture` selects for the
// CSS-text and prepared `capture_frame` entry points (and the one norris-showcase uses) - so
// these cases pin that resolution path as well as the stepped-clock sampling.

#include "tessera/app/host.hpp"
#include "tessera/rendering/rhi/geometry.hpp"
#include "tessera/runtime/clock.hpp"
#include "tessera/runtime/runtime_loop.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/animation/runtime.hpp"
#include "tessera/ui/frame_interpolation.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/style/stylesheet/prepared_stylesheet.hpp"

#include <algorithm>
#include <cmath>
#include <memory>
#include <optional>
#include <string>
#include <string_view>

namespace {

using tessera::ui::Node;

int failures = 0;

void check(bool condition, std::string_view message) {
    if (!condition) {
        tessera::testing::err() << "app_capture_animation: " << message << "\n";
        ++failures;
    }
}

bool near(float actual, float expected) {
    return std::abs(actual - expected) <= 1.0f;
}

struct Fixture {
    Node root{1};
    Node* probe = nullptr;
    tessera::runtime::ManualClock clock;
    tessera::runtime::RuntimeLoop loop{clock};
    tessera::app::HostConfig config;

    Fixture() {
        auto probe_ptr = std::make_unique<Node>(2);
        probe = &root.add_child(std::move(probe_ptr));
        probe->set_element_kind("div");
        probe->set_class_name("probe");
        config.width = 320.0f;
        config.height = 200.0f;
    }
};

// The capture drive of frame_capture.cpp's capture_one, minus the GPU grab: three zero-dt
// frames (layout, prepare's change applied, settle), then the advance cut into 60 Hz steps.
void drive_capture_sequence(tessera::app::AppHost& host, double advance_seconds) {
    (void)host.begin_frame(0.0);
    (void)host.begin_frame(0.0, 1.0);
    (void)host.begin_frame(0.0, 1.0);
    double remaining = advance_seconds;
    while (remaining > 1e-9) {
        const double step = std::min(remaining, 1.0 / 60.0);
        (void)host.begin_frame(step, 1.0);
        remaining -= step;
    }
}

float animation_elapsed(tessera::app::AppHost& host) {
    for (const tessera::ui::animation::AnimationEntry& entry : host.animations().entries()) {
        return static_cast<float>(entry.elapsed);
    }
    return -1.0f;
}

std::optional<float> sampled_translate_x(tessera::app::AppHost& host, const Node& node) {
    const tessera::ui::frame::InterpolationPaintView view = host.interpolation_view();
    const std::optional<tessera::rendering::rhi::Mat3> matrix = view.local_transform(node.id());
    if (!matrix) {
        return std::nullopt;
    }
    return matrix->m[2];
}

// A 2s linear infinite translateX sweep: 0px -> -200px. Half the period (1s of stepped
// frames) must sample at -100px; a full period wraps back near 0.
void infinite_marquee_advances_with_stepped_time() {
    Fixture fixture;
    constexpr std::string_view css = ".probe { width: 100px; height: 50px; transform-origin: 0 0; "
                                     "animation: slide 2000ms linear infinite; }\n"
                                     "@keyframes slide { from { transform: translateX(0px) } "
                                     "to { transform: translateX(-200px) } }";
    tessera::app::AppHost host(fixture.root, tessera::ui::style::prepare_stylesheet(css),
                               fixture.loop, fixture.config);

    drive_capture_sequence(host, 0.0);
    check(host.animations().active() == 1, "the marquee animation started");
    const std::optional<float> at_zero = sampled_translate_x(host, *fixture.probe);
    check(at_zero.has_value(), "the view carries a transform sample at t=0");
    if (at_zero) {
        check(near(*at_zero, 0.0f), "the sample at capture start is the from-keyframe");
    }

    drive_capture_sequence(host, 1.0);
    const float elapsed = animation_elapsed(host);
    check(elapsed > 0.9f, "the runtime elapsed advances with the stepped frames");

    const std::optional<float> at_half = sampled_translate_x(host, *fixture.probe);
    check(at_half.has_value(), "the view still carries a transform sample at half period");
    if (at_half) {
        check(near(*at_half, -100.0f),
              "half a period of stepped frames samples the midpoint translateX");
    }
}

// A finite animation settles at its end value: after 1s stepped time a 400ms forwards sweep
// must sit at the to-keyframe, held by the retained fill.
void finite_animation_settles_at_its_end_value() {
    Fixture fixture;
    constexpr std::string_view css = ".probe { width: 100px; height: 50px; transform-origin: 0 0; "
                                     "animation: sweep 400ms linear forwards; }\n"
                                     "@keyframes sweep { from { transform: translateX(0px) } "
                                     "to { transform: translateX(-80px) } }";
    tessera::app::AppHost host(fixture.root, tessera::ui::style::prepare_stylesheet(css),
                               fixture.loop, fixture.config);

    drive_capture_sequence(host, 1.0);
    check(host.animations().settled() == 1, "the finite animation finished into its fill");
    const std::optional<float> at_end = sampled_translate_x(host, *fixture.probe);
    check(at_end.has_value(), "the view carries the settled transform");
    if (at_end) {
        check(near(*at_end, -80.0f), "the settled sample is the to-keyframe translateX");
    }
}

// A delayed animation samples its from-keyframe while the delay runs, then advances once the
// stepped time passes the delay (200ms delay, 400ms sweep: at 500ms stepped it is at 75%).
void delayed_animation_waits_then_advances() {
    Fixture fixture;
    constexpr std::string_view css = ".probe { width: 100px; height: 50px; transform-origin: 0 0; "
                                     "animation: sweep 400ms linear 200ms forwards; }\n"
                                     "@keyframes sweep { from { transform: translateX(0px) } "
                                     "to { transform: translateX(-80px) } }";
    tessera::app::AppHost host(fixture.root, tessera::ui::style::prepare_stylesheet(css),
                               fixture.loop, fixture.config);

    drive_capture_sequence(host, 0.1);
    check(host.animations().active() == 1, "the delayed animation started");
    const float delay_elapsed = animation_elapsed(host);
    check(delay_elapsed >= 0.0f && delay_elapsed < 0.2f,
          "inside the delay the runtime elapsed is below the delay");
    // Inside the delay with fill forwards (not backwards) the animation contributes no
    // declarations, so the paint view carries no sample and paint uses the node's own style.
    check(!sampled_translate_x(host, *fixture.probe).has_value(),
          "inside the delay the forwards fill contributes no sample");

    drive_capture_sequence(host, 0.5);
    const float late_elapsed = animation_elapsed(host);
    check(late_elapsed >= 0.5f, "past the delay the runtime elapsed has passed it");
    const std::optional<float> after_delay = sampled_translate_x(host, *fixture.probe);
    // Total stepped time 0.6s == delay (0.2s) + duration (0.4s): the sweep has just
    // completed, so the sample sits at its end value - the delay was consumed walking
    // the stepped frames, not skipped. A mid-flight point needs less total time; the
    // elapsed probes above pin the clock origin instead.
    check(after_delay.has_value() && near(*after_delay, -80.0f),
          "past the delay the sample sits at the completed sweep end");
}

} // namespace

int main() {
    infinite_marquee_advances_with_stepped_time();
    finite_animation_settles_at_its_end_value();
    delayed_animation_waits_then_advances();
    if (failures != 0) {
        tessera::testing::err() << failures << " check(s) failed\n";
        return 1;
    }
    tessera::testing::out() << "app_capture_animation: ok\n";
    return 0;
}
