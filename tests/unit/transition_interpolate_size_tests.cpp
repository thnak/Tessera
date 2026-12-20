// SPDX-License-Identifier: MIT
//
// `interpolate-size` and intrinsic sizing keywords (issue #1313). With `allow-keywords` and a
// measured used box, a `width`/`height` transition to or from `auto`, `min-content`,
// `max-content`, `fit-content` or the identity form of `calc-size()` resolves the keyword to the
// used size and interpolates; with the default `numeric-only` it stays discrete, exactly as before.

#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/animation/animation_style.hpp"
#include "tessera/ui/animation/keyframes.hpp"
#include "tessera/ui/animation/style_overlay.hpp"
#include "tessera/ui/animation/transition_runtime.hpp"
#include "tessera/ui/style/computed/computed_style.hpp"

#include <string>

namespace {

using tessera::ui::animation::AnimationRuntime;
using tessera::ui::animation::apply_animation_result;
using tessera::ui::animation::parse_style_transitions;
using tessera::ui::animation::start_style_transitions;
using tessera::ui::animation::TransitionEndpoints;
using tessera::ui::animation::UsedBoxSize;
using tessera::ui::style::ComputedStyle;

int failures = 0;

void expect(bool condition, const std::string& message) {
    if (!condition) {
        tessera::testing::err() << "transition_interpolate_size: " << message << "\n";
        ++failures;
    }
}

// A used box whose content and border sizes differ, so a box-sizing test can tell them apart.
UsedBoxSize box_of(float content_width, float content_height, float border_width,
                   float border_height) {
    return UsedBoxSize{content_width, content_height, border_width, border_height};
}

TransitionEndpoints measured(UsedBoxSize before, UsedBoxSize after) {
    return TransitionEndpoints{true, before, after};
}

struct Started {
    std::size_t count = 0;
    std::string mid; // the shown value half way through, empty when nothing ran
};

// Starts the declared transitions from `before` to `after` with `endpoints`, then samples the
// half-way value `property` displays (the overlay applied to `before`, as the pipeline does).
Started run(const ComputedStyle& before, const ComputedStyle& after, const char* transition,
            const char* property, TransitionEndpoints endpoints) {
    ComputedStyle declared = after;
    declared.set("transition", transition);
    const auto parsed = parse_style_transitions(declared);
    AnimationRuntime runtime;
    const std::size_t started =
        start_style_transitions(runtime, 9, parsed.transitions, before, after, {}, endpoints)
            .size();
    ComputedStyle shown = before;
    apply_animation_result(shown, runtime.tick(0.5), 9);
    const auto value = shown.find(property);
    return Started{started, value != nullptr ? std::string(*value) : std::string()};
}

ComputedStyle style_with(const char* property, const char* value) {
    ComputedStyle style;
    style.set(property, value);
    return style;
}

} // namespace

int main() {
    // The default (numeric-only, and the no-measurement case) keeps the intrinsic change discrete.
    {
        ComputedStyle before = style_with("height", "auto");
        ComputedStyle after = style_with("height", "100px");
        expect(run(before, after, "height 1s linear", "height",
                   measured(box_of(0, 120, 0, 120), box_of(0, 100, 0, 100)))
                       .count == 0,
               "numeric-only: height auto to 100px starts nothing");
        after.set("interpolate-size", "allow-keywords");
        expect(run(before, after, "height 1s linear", "height", TransitionEndpoints{}).count == 0,
               "allow-keywords without measured endpoints starts nothing");
    }

    // auto -> length: the from side resolves to the before-change used content height.
    {
        ComputedStyle before = style_with("height", "auto");
        ComputedStyle after = style_with("height", "200px");
        after.set("interpolate-size", "allow-keywords");
        const Started started = run(before, after, "height 1s linear", "height",
                                    measured(box_of(0, 120, 0, 120), box_of(0, 200, 0, 200)));
        expect(started.count == 1, "allow-keywords: auto to 200px starts");
        expect(started.mid == "160px",
               "auto to 200px interpolates from the used 120px (got " + started.mid + ")");
    }

    // length -> auto: the to side resolves to the after-change used content height.
    {
        ComputedStyle before = style_with("height", "100px");
        ComputedStyle after = style_with("height", "auto");
        after.set("interpolate-size", "allow-keywords");
        const Started started = run(before, after, "height 1s linear", "height",
                                    measured(box_of(0, 100, 0, 100), box_of(0, 140, 0, 140)));
        expect(started.count == 1, "allow-keywords: 100px to auto starts");
        expect(started.mid == "120px",
               "100px to auto interpolates to the used 140px (got " + started.mid + ")");
    }

    // Keyword to keyword: both ends resolve.
    {
        ComputedStyle before = style_with("height", "auto");
        ComputedStyle after = style_with("height", "max-content");
        after.set("interpolate-size", "allow-keywords");
        const Started started = run(before, after, "height 1s linear", "height",
                                    measured(box_of(0, 100, 0, 100), box_of(0, 180, 0, 180)));
        expect(started.count == 1 && started.mid == "140px",
               "auto to max-content interpolates 100 to 180 (got " + started.mid + ")");
    }

    // Width under border-box uses the border box, not the content box.
    {
        ComputedStyle before = style_with("width", "auto");
        before.set("box-sizing", "border-box");
        ComputedStyle after = style_with("width", "200px");
        after.set("box-sizing", "border-box");
        after.set("interpolate-size", "allow-keywords");
        const Started started = run(before, after, "width 1s linear", "width",
                                    measured(box_of(90, 0, 100, 0), box_of(200, 0, 200, 0)));
        expect(started.count == 1 && started.mid == "150px",
               "border-box width resolves to the border box (got " + started.mid + ")");
    }

    // The identity form of calc-size() resolves like the keyword it wraps.
    {
        ComputedStyle before = style_with("height", "calc-size(auto, size)");
        ComputedStyle after = style_with("height", "200px");
        after.set("interpolate-size", "allow-keywords");
        const Started started = run(before, after, "height 1s linear", "height",
                                    measured(box_of(0, 120, 0, 120), box_of(0, 200, 0, 200)));
        expect(started.count == 1 && started.mid == "160px",
               "calc-size(auto, size) resolves to the used size (got " + started.mid + ")");
    }

    // calc-size() arithmetic needs the size keyword in a calculation this engine does not model:
    // it is not silently interpolated, and allow-discrete still flips it at the midpoint.
    {
        ComputedStyle before = style_with("height", "calc-size(auto, size + 10px)");
        ComputedStyle after = style_with("height", "200px");
        after.set("interpolate-size", "allow-keywords");
        const TransitionEndpoints endpoints =
            measured(box_of(0, 120, 0, 120), box_of(0, 200, 0, 200));
        expect(run(before, after, "height 1s linear", "height", endpoints).count == 0,
               "calc-size arithmetic stays discrete under normal");
        expect(run(before, after, "height 1s linear allow-discrete", "height", endpoints).mid ==
                   "200px",
               "allow-discrete flips calc-size arithmetic at the midpoint");
    }

    // A percentage (or font-relative) partner is not added to a px used value.
    {
        ComputedStyle before = style_with("height", "auto");
        ComputedStyle after = style_with("height", "50%");
        after.set("interpolate-size", "allow-keywords");
        expect(run(before, after, "height 1s linear", "height",
                   measured(box_of(0, 120, 0, 120), box_of(0, 60, 0, 60)))
                       .count == 0,
               "auto to 50% stays discrete");
        before = style_with("height", "2em");
        after = style_with("height", "auto");
        after.set("interpolate-size", "allow-keywords");
        expect(run(before, after, "height 1s linear", "height",
                   measured(box_of(0, 20, 0, 20), box_of(0, 120, 0, 120)))
                       .count == 0,
               "2em to auto stays discrete");
    }

    // min-content / max-content / fit-content all resolve; only width and height do (min-height is
    // not measured here, so it remains discrete even with allow-keywords).
    {
        for (const char* keyword : {"min-content", "max-content", "fit-content"}) {
            ComputedStyle before = style_with("height", keyword);
            ComputedStyle after = style_with("height", "100px");
            after.set("interpolate-size", "allow-keywords");
            expect(run(before, after, "height 1s linear", "height",
                       measured(box_of(0, 60, 0, 60), box_of(0, 100, 0, 100)))
                           .count == 1,
                   std::string("a ") + keyword + " height resolves");
        }
        ComputedStyle before = style_with("min-height", "auto");
        ComputedStyle after = style_with("min-height", "100px");
        after.set("interpolate-size", "allow-keywords");
        expect(run(before, after, "min-height 1s linear", "min-height",
                   measured(box_of(0, 60, 0, 60), box_of(0, 100, 0, 100)))
                       .count == 0,
               "min-height is not measured, so it stays discrete");
    }

    // The resolved endpoints are real px values the keyframe sampler blends, not a 50% flip.
    {
        ComputedStyle before = style_with("height", "auto");
        ComputedStyle after = style_with("height", "200px");
        after.set("interpolate-size", "allow-keywords");
        const TransitionEndpoints endpoints =
            measured(box_of(0, 120, 0, 120), box_of(0, 200, 0, 200));
        const Started quarter = run(before, after, "height 1s linear", "height", endpoints);
        expect(quarter.count == 1 && quarter.mid != "auto" && quarter.mid != "200px",
               "the midpoint is a blended length, not either endpoint");
    }

    return failures == 0 ? 0 : 1;
}
