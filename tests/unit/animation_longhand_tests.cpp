// SPDX-License-Identifier: MIT

#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/animation/animation_shorthand.hpp"

#include <cmath>
#include <string>

namespace {

using tessera::ui::animation::AnimationParseResult;
using tessera::ui::animation::Direction;
using tessera::ui::animation::EasingKind;
using tessera::ui::animation::FillMode;
using tessera::ui::animation::parse_animation_longhands;
using tessera::ui::animation::PlayState;
using tessera::ui::animation::ScrollAxis;
using tessera::ui::animation::TimelineKind;

bool expect(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "animation_longhand: " << message << "\n";
    }
    return condition;
}

bool near(float lhs, float rhs) {
    return std::abs(lhs - rhs) <= 0.001f;
}

AnimationParseResult parse(const char* names, const char* durations = "", const char* timing = "",
                           const char* delays = "", const char* iterations = "",
                           const char* directions = "", const char* fills = "",
                           const char* plays = "", const char* timelines = "") {
    return parse_animation_longhands(names, durations, timing, delays, iterations, directions,
                                     fills, plays, timelines);
}

bool invalid(const char* names, const char* durations = "", const char* timing = "",
             const char* delays = "", const char* iterations = "", const char* directions = "",
             const char* fills = "", const char* plays = "", const char* timelines = "") {
    const AnimationParseResult result =
        parse(names, durations, timing, delays, iterations, directions, fills, plays, timelines);
    return !result.ok && result.animations.empty();
}

} // namespace

int main() {
    const auto mixed = parse("fade, spin", "1s, 2s, 3s", "linear, ease-in", "100ms", "2",
                             "alternate", "forwards, both", "paused, running");
    if (!expect(mixed.ok && mixed.animations.size() == 2, "mixed count")) {
        return 1;
    }
    const auto& fade = mixed.animations[0];
    if (!expect(fade.name == "fade", "fade name") ||
        !expect(near(fade.duration, 1.0f), "fade duration") ||
        !expect(near(fade.delay, 0.1f), "fade delay") ||
        !expect(fade.easing.kind == EasingKind::Linear, "fade easing") ||
        !expect(fade.iterations == 2.0, "fade iterations") ||
        !expect(fade.direction == Direction::Alternate, "fade direction") ||
        !expect(fade.fill == FillMode::Forwards, "fade fill") ||
        !expect(fade.play_state == PlayState::Paused, "fade paused")) {
        return 2;
    }
    const auto& spin = mixed.animations[1];
    if (!expect(spin.name == "spin", "spin name") ||
        !expect(near(spin.duration, 2.0f), "spin duration") ||
        !expect(near(spin.delay, 0.1f), "spin delay") ||
        !expect(spin.easing.kind == EasingKind::CubicBezier, "spin easing") ||
        !expect(spin.iterations == 2.0, "spin iterations") ||
        !expect(spin.direction == Direction::Alternate, "spin direction") ||
        !expect(spin.fill == FillMode::Both, "spin fill") ||
        !expect(spin.play_state == PlayState::Running, "spin running")) {
        return 3;
    }

    const auto defaults = parse("only");
    if (!expect(defaults.ok && defaults.animations.size() == 1, "defaults count")) {
        return 4;
    }
    const auto& plain = defaults.animations[0];
    if (!expect(plain.name == "only", "default name") ||
        !expect(plain.duration == 0.0f, "default duration") ||
        !expect(plain.delay == 0.0f, "default delay") ||
        !expect(plain.easing.kind == EasingKind::CubicBezier, "default easing") ||
        !expect(plain.iterations == 1.0, "default iterations") ||
        !expect(plain.direction == Direction::Normal, "default direction") ||
        !expect(plain.fill == FillMode::None, "default fill") ||
        !expect(plain.play_state == PlayState::Running, "default play")) {
        return 5;
    }

    const auto timed =
        parse("a, b", "1.5s, 500ms", "cubic-bezier(0.1, 0.2, 0.3, 1), steps(4, end)", "-250ms");
    if (!expect(timed.ok && timed.animations.size() == 2, "timed count") ||
        !expect(near(timed.animations[0].duration, 1.5f), "seconds") ||
        !expect(near(timed.animations[1].duration, 0.5f), "milliseconds") ||
        !expect(near(timed.animations[0].delay, -0.25f), "negative delay cycle") ||
        !expect(near(timed.animations[1].delay, -0.25f), "negative delay reused") ||
        !expect(timed.animations[0].easing.kind == EasingKind::CubicBezier, "bezier") ||
        !expect(timed.animations[1].easing.kind == EasingKind::Steps, "steps") ||
        !expect(timed.animations[1].easing.steps == 4, "steps count")) {
        return 6;
    }

    const auto repeated = parse("a, b", "", "", "", "infinite, 0");
    if (!expect(repeated.ok && repeated.animations.size() == 2, "iteration count") ||
        !expect(std::isinf(repeated.animations[0].iterations), "infinite") ||
        !expect(repeated.animations[1].iterations == 0.0, "zero iterations")) {
        return 7;
    }

    const auto directions = parse("a, b, c", "", "", "", "", "reverse, alternate-reverse, normal");
    if (!expect(directions.ok && directions.animations.size() == 3, "directions count") ||
        !expect(directions.animations[0].direction == Direction::Reverse, "reverse") ||
        !expect(directions.animations[1].direction == Direction::AlternateReverse,
                "alternate reverse") ||
        !expect(directions.animations[2].direction == Direction::Normal, "normal")) {
        return 8;
    }

    const auto fills = parse("a, b, c", "", "", "", "", "", "backwards, both, none");
    if (!expect(fills.ok && fills.animations.size() == 3, "fills count") ||
        !expect(fills.animations[0].fill == FillMode::Backwards, "backwards") ||
        !expect(fills.animations[1].fill == FillMode::Both, "both") ||
        !expect(fills.animations[2].fill == FillMode::None, "fill none")) {
        return 9;
    }

    if (!expect(parse("").ok && parse("").animations.empty(), "empty names") ||
        !expect(parse("none").ok && parse("none").animations.empty(), "none names") ||
        !expect(parse("None").ok && parse("None").animations.empty(), "none case")) {
        return 10;
    }
    const auto mixed_none = parse("none, spin");
    if (!expect(mixed_none.ok && mixed_none.animations.size() == 2, "none item count") ||
        !expect(mixed_none.animations[0].name == "none", "none item") ||
        !expect(mixed_none.animations[1].name == "spin", "named item")) {
        return 11;
    }

    if (!expect(invalid("a", "-1s"), "negative duration") ||
        !expect(invalid("a", "1"), "unitless duration") ||
        !expect(invalid("a", "1s,"), "trailing duration comma") ||
        !expect(invalid("a,,b"), "empty name slot") ||
        !expect(invalid("a,"), "trailing name comma") ||
        !expect(invalid("1bad"), "bad identifier") ||
        !expect(invalid("a, b", "", "linear, bogus"), "bad easing") ||
        !expect(invalid("a", "", "linear,"), "empty easing slot") ||
        !expect(invalid("a", "", "", "", "-2"), "negative iterations") ||
        !expect(invalid("a", "", "", "", "many"), "bad iterations") ||
        !expect(invalid("a", "", "", "", "", "sideways"), "bad direction") ||
        !expect(invalid("a", "", "", "", "", "", "always"), "bad fill") ||
        !expect(invalid("a", "", "", "", "", "", "", "slow"), "bad play state") ||
        !expect(invalid("a, b", "1s, nope"), "partial duration failure")) {
        return 12;
    }

    // Issue #1721 slice 2: `animation-timeline` — `none` (default), `scroll()` (Y), `scroll(x)`,
    // `scroll(y)`, case-insensitive with whitespace tolerated; the one-item list cycles over two
    // names like every other longhand list, and a mixed list binds per position.
    const auto timelines =
        parse("a, b, c", "", "", "", "", "", "", "", "none, scroll(), scroll(x)");
    if (!expect(timelines.ok && timelines.animations.size() == 3, "timeline list count") ||
        !expect(!timelines.animations[0].timeline_bound, "timeline none unbound") ||
        !expect(timelines.animations[1].timeline_bound &&
                    timelines.animations[1].timeline_axis == ScrollAxis::Y,
                "scroll() binds Y") ||
        !expect(timelines.animations[2].timeline_bound &&
                    timelines.animations[2].timeline_axis == ScrollAxis::X,
                "scroll(x) binds X")) {
        return 13;
    }
    const auto repeated_timeline = parse("a, b", "", "", "", "", "", "", "", "scroll( y )");
    if (!expect(repeated_timeline.ok && repeated_timeline.animations.size() == 2,
                "timeline repeats") ||
        !expect(repeated_timeline.animations[0].timeline_bound &&
                    repeated_timeline.animations[0].timeline_axis == ScrollAxis::Y &&
                    repeated_timeline.animations[1].timeline_bound &&
                    repeated_timeline.animations[1].timeline_axis == ScrollAxis::Y,
                "one scroll(y) binds both (whitespace tolerated)")) {
        return 14;
    }
    const auto cased = parse("a", "", "", "", "", "", "", "", "SCROLL(X)");
    if (!expect(cased.ok && cased.animations.size() == 1 && cased.animations[0].timeline_bound &&
                    cased.animations[0].timeline_axis == ScrollAxis::X,
                "timeline keywords are case-insensitive")) {
        return 15;
    }
    const auto unbound = parse("a");
    if (!expect(unbound.ok && !unbound.animations[0].timeline_bound,
                "absent timeline stays unbound")) {
        return 16;
    }
    // Issue #1721 slice 3: `view()` binds the subject's own cover timeline; the logical
    // spellings map block->Y / inline->X (writing-mode-free engine), list cycles like scroll().
    const auto views = parse("a, b, c, d", "", "", "", "", "", "", "",
                             "view(), view(x), view(block), view(inline)");
    if (!expect(views.ok && views.animations.size() == 4, "view list count") ||
        !expect(views.animations[0].timeline_kind == TimelineKind::View &&
                    views.animations[0].timeline_axis == ScrollAxis::Y,
                "view() binds Y view") ||
        !expect(views.animations[1].timeline_kind == TimelineKind::View &&
                    views.animations[1].timeline_axis == ScrollAxis::X,
                "view(x) binds X view") ||
        !expect(views.animations[2].timeline_axis == ScrollAxis::Y, "view(block) is Y") ||
        !expect(views.animations[3].timeline_axis == ScrollAxis::X, "view(inline) is X")) {
        return 17;
    }
    // Unsupported forms reject the whole declaration, like every other bad longhand value:
    // a named timeline, `scroll(block|inline)` (grammar unchanged), and malformed arguments.
    if (!expect(invalid("a", "", "", "", "", "", "", "", "--hero"), "named timeline rejected") ||
        !expect(invalid("a", "", "", "", "", "", "", "", "view(z)"), "bad view axis rejected") ||
        !expect(invalid("a", "", "", "", "", "", "", "", "view"), "bare view rejected") ||
        !expect(invalid("a", "", "", "", "", "", "", "", "scroll(block)"),
                "scroll(block) rejected") ||
        !expect(invalid("a", "", "", "", "", "", "", "", "scroll(inline)"),
                "scroll(inline) rejected") ||
        !expect(invalid("a", "", "", "", "", "", "", "", "scroll(z)"), "bad axis rejected") ||
        !expect(invalid("a", "", "", "", "", "", "", "", "scroll"), "bare scroll rejected") ||
        !expect(invalid("a, b", "", "", "", "", "", "", "", "scroll(y), --hero"),
                "one bad timeline rejects the list")) {
        return 18;
    }

    tessera::testing::out() << "animation_longhand: ok\n";
    return 0;
}
