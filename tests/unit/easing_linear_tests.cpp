// SPDX-License-Identifier: MIT

#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/animation/animation_shorthand.hpp"
#include "tessera/ui/animation/easing.hpp"
#include "tessera/ui/animation/transition.hpp"

#include <cmath>
#include <string>

namespace {

using tessera::ui::animation::ease;
using tessera::ui::animation::Easing;
using tessera::ui::animation::EasingKind;
using tessera::ui::animation::parse_easing;

bool expect(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "easing_linear: " << message << "\n";
    }
    return condition;
}

bool near(float lhs, float rhs, float tolerance = 0.0005f) {
    return std::abs(lhs - rhs) <= tolerance;
}

bool bad(const char* text) {
    return !parse_easing(text).ok;
}

} // namespace

int main() {
    // CSS Easing 2: linear(0, 0.25, 1) spaces the unpositioned middle stop at 50%.
    const auto even = parse_easing("linear(0, 0.25, 1)");
    if (!expect(even.ok && even.easing.kind == EasingKind::LinearStops, "kind") ||
        !expect(even.easing.stops && even.easing.stops->size() == 3, "three points") ||
        !expect(near((*even.easing.stops)[1].input, 0.5f), "even spacing") ||
        !expect(near(ease(even.easing, 0.25f), 0.125f), "first segment") ||
        !expect(near(ease(even.easing, 0.5f), 0.25f), "middle") ||
        !expect(near(ease(even.easing, 0.75f), 0.625f), "second segment")) {
        return 1;
    }

    // linear(0, 0.25 75%, 1) and linear(0, 0.25 25%, 1) place the middle stop explicitly.
    const auto late = parse_easing("linear(0, 0.25 75%, 1)");
    const auto early = parse_easing("linear(0, 0.25 25%, 1)");
    if (!expect(near(ease(late.easing, 0.75f), 0.25f), "explicit 75%") ||
        !expect(near(ease(early.easing, 0.25f), 0.25f), "explicit 25%") ||
        !expect(near(ease(early.easing, 0.625f), 0.625f), "explicit 25% second segment")) {
        return 1;
    }

    // Two percentages produce a plateau: linear(0, 0.5 25% 75%, 1).
    const auto plateau = parse_easing("linear(0, 0.5 25% 75%, 1)");
    if (!expect(plateau.ok && plateau.easing.stops->size() == 4, "plateau points") ||
        !expect(near(ease(plateau.easing, 0.25f), 0.5f), "plateau start") ||
        !expect(near(ease(plateau.easing, 0.5f), 0.5f), "plateau middle") ||
        !expect(near(ease(plateau.easing, 0.75f), 0.5f), "plateau end") ||
        !expect(near(ease(plateau.easing, 0.125f), 0.25f), "before plateau")) {
        return 1;
    }

    // Spring-like overshoot is preserved; endpoints stay exact.
    const auto bounce = parse_easing("linear(0, 1.25 40%, 1)");
    if (!expect(near(ease(bounce.easing, 0.4f), 1.25f), "overshoot") ||
        !expect(near(ease(bounce.easing, 0.0f), 0.0f), "start") ||
        !expect(near(ease(bounce.easing, 1.0f), 1.0f), "end")) {
        return 1;
    }

    // Non-monotonic positions clamp to the largest previous input (step jump).
    const auto clamped = parse_easing("linear(0, 0.5 60%, 0.8 40%, 1)");
    if (!expect(clamped.ok, "clamped parses") ||
        !expect(near((*clamped.easing.stops)[2].input, 0.6f), "clamped to previous") ||
        !expect(near((*clamped.easing.stops)[3].input, 1.0f), "last at 100%")) {
        return 1;
    }

    // Last stop below 100% keeps its position and extrapolates beyond it.
    const auto short_end = parse_easing("linear(0, 1 50%)");
    if (!expect(short_end.ok, "short end parses") ||
        !expect(near(ease(short_end.easing, 0.25f), 0.5f), "short end inside") ||
        !expect(near((*short_end.easing.stops)[1].input, 0.5f), "explicit last stays")) {
        return 1;
    }
    const auto first_late = parse_easing("linear(0 20%, 1 60%)");
    if (!expect(near(ease(first_late.easing, 0.0f), -0.5f), "extrapolate below first stop") ||
        !expect(near(ease(first_late.easing, 0.8f), 1.5f), "extrapolate above last stop")) {
        return 1;
    }

    // Inputs outside 0..1 extrapolate along the end segments.
    if (!expect(near(ease(bounce.easing, 1.5f), 0.7917f, 0.001f), "input above range") ||
        !expect(near(ease(bounce.easing, -0.2f), -0.625f, 0.001f), "input below range") ||
        !expect(near(ease(parse_easing("linear(0, 1)").easing, 0.5f), 0.5f), "two points")) {
        return 1;
    }

    // Mixed-case and whitespace are accepted.
    if (!expect(parse_easing(" LINEAR( 0 ,  1 100% ) ").ok, "case and whitespace")) {
        return 1;
    }

    // Invalid lists fail like the web: fewer than two stops, junk, bad percentages.
    if (!expect(bad("linear(0)"), "one stop") || !expect(bad("linear()"), "empty") ||
        !expect(bad("linear(0,)"), "trailing comma") ||
        !expect(bad("linear(0, 1 50% 60% 70%)"), "three percentages") ||
        !expect(bad("linear(50%, 1)"), "percentage first") ||
        !expect(bad("linear(0, 1 50)"), "unitless position") ||
        !expect(bad("linear(0, a)"), "identifier") ||
        !expect(bad("linear(0 1, 1)"), "two numbers") ||
        !expect(bad("linear(0, 1"), "missing paren")) {
        return 1;
    }

    // The animation and transition parsers accept linear() with commas inside the parentheses.
    const auto animation =
        tessera::ui::animation::parse_animation_list("pulse 1s linear(0, 0.25 50%, 1) infinite");
    const auto transitions = tessera::ui::animation::parse_transition_list(
        "opacity 200ms linear(0, 0.5, 1), color 1s ease");
    if (!expect(animation.ok && animation.animations.size() == 1, "animation parses") ||
        !expect(animation.animations[0].easing.kind == EasingKind::LinearStops,
                "animation easing") ||
        !expect(transitions.ok && transitions.transitions.size() == 2, "transition parses") ||
        !expect(transitions.transitions[0].easing.kind == EasingKind::LinearStops,
                "transition easing")) {
        return 1;
    }

    return 0;
}
