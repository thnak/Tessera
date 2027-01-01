// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/ui/animation/scroll_timeline.hpp"
#include "tessera/ui/animation/view_timeline.hpp"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string_view>

// `animation-range` (issue #1721, CSS Scroll-Driven Animations 1): the part of a scroll or view
// timeline an animation spans. The parser is header-only so `@supports` (in the style library,
// which does not link the animation runtime) accepts exactly what the longhand parser accepts.

namespace tessera::ui::animation {

// One end of a range: `phase start + fraction * phase length + px`. With no named phase the
// fraction is of the whole timeline.
struct RangeEdge {
    std::optional<ViewPhase> phase;
    double fraction = 0.0;
    double px = 0.0;

    bool operator==(const RangeEdge&) const = default;
};

// `normal` (the default) spans the whole timeline.
struct AnimationRange {
    RangeEdge start{std::nullopt, 0.0, 0.0};
    RangeEdge end{std::nullopt, 1.0, 0.0};

    bool operator==(const AnimationRange&) const = default;
};

namespace range_detail {

inline bool equals_ci(std::string_view text, std::string_view lower) noexcept {
    if (text.size() != lower.size()) {
        return false;
    }
    for (std::size_t i = 0; i < text.size(); ++i) {
        const char c = text[i];
        const char folded = c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c;
        if (folded != lower[i]) {
            return false;
        }
    }
    return true;
}

inline bool phase_name(std::string_view token, ViewPhase& out) noexcept {
    constexpr struct {
        std::string_view name;
        ViewPhase phase;
    } kNames[] = {{"cover", ViewPhase::Cover},
                  {"contain", ViewPhase::Contain},
                  {"entry", ViewPhase::Entry},
                  {"exit", ViewPhase::Exit},
                  {"entry-crossing", ViewPhase::EntryCrossing},
                  {"exit-crossing", ViewPhase::ExitCrossing}};
    for (const auto& entry : kNames) {
        if (equals_ci(token, entry.name)) {
            out = entry.phase;
            return true;
        }
    }
    return false;
}

// `<number>%`, `<number>px` or a bare zero. Other units and `calc()` are not supported.
inline bool length_percentage(std::string_view token, RangeEdge& edge) noexcept {
    std::size_t i = 0;
    bool negative = false;
    if (i < token.size() && (token[i] == '+' || token[i] == '-')) {
        negative = token[i] == '-';
        ++i;
    }
    double number = 0.0;
    double scale = 1.0;
    bool digits = false;
    bool dot = false;
    for (; i < token.size(); ++i) {
        const char c = token[i];
        if (c >= '0' && c <= '9') {
            digits = true;
            if (dot) {
                scale /= 10.0;
                number += (c - '0') * scale;
            } else {
                number = number * 10.0 + (c - '0');
            }
        } else if (c == '.' && !dot) {
            dot = true;
        } else {
            break;
        }
    }
    if (!digits || number > 1.0e9) {
        return false;
    }
    number = negative ? -number : number;
    const std::string_view unit = token.substr(i);
    if (unit == "%") {
        edge.fraction = number / 100.0;
        edge.px = 0.0;
    } else if (equals_ci(unit, "px") || (unit.empty() && number == 0.0)) {
        edge.fraction = 0.0;
        edge.px = number;
    } else {
        return false;
    }
    return true;
}

inline std::string_view next_token(std::string_view& rest) noexcept {
    const auto space = [](char c) {
        return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\f';
    };
    std::size_t begin = 0;
    while (begin < rest.size() && space(rest[begin])) {
        ++begin;
    }
    std::size_t end = begin;
    while (end < rest.size() && !space(rest[end])) {
        ++end;
    }
    const std::string_view token = rest.substr(begin, end - begin);
    rest.remove_prefix(end);
    return token;
}

} // namespace range_detail

// Parses one list item: `normal`, or `<start> <end>?` where each is `normal`, a
// length-percentage, or a phase name with an optional length-percentage. An omitted end is the
// start's phase at 100%, or `normal`. `out` is written only on success.
inline bool parse_animation_range(std::string_view text, AnimationRange& out) noexcept {
    namespace d = range_detail;
    std::string_view tokens[4];
    std::size_t count = 0;
    for (std::string_view token = d::next_token(text); !token.empty();
         token = d::next_token(text)) {
        if (count == 4) {
            return false;
        }
        tokens[count++] = token;
    }
    std::size_t at = 0;
    // One edge; `fallback` is the fraction a bare phase name stands for.
    const auto edge = [&](RangeEdge& result, double fallback) {
        if (at >= count) {
            return false;
        }
        ViewPhase phase = ViewPhase::Cover;
        if (d::equals_ci(tokens[at], "normal")) {
            ++at;
            result = RangeEdge{std::nullopt, fallback, 0.0};
        } else if (d::phase_name(tokens[at], phase)) {
            ++at;
            result = RangeEdge{phase, fallback, 0.0};
            if (at < count && d::length_percentage(tokens[at], result)) {
                ++at;
            }
        } else if (d::length_percentage(tokens[at], result)) {
            result.phase.reset();
            ++at;
        } else {
            return false;
        }
        return true;
    };
    AnimationRange range;
    if (!edge(range.start, 0.0)) {
        return false;
    }
    if (at == count) {
        range.end = RangeEdge{range.start.phase, 1.0, 0.0};
    } else if (!edge(range.end, 1.0) || at != count) {
        return false;
    }
    out = range;
    return true;
}

// The progress of `range` on `timeline` in [0, 1], holding the ends outside it. `view` says the
// timeline is a `view()` one, whose stored metrics give the subject and scrollport extents; a
// `scroll()` timeline has no named phases, so they read as the whole timeline.
[[nodiscard]] double range_progress(const ScrollTimeline& timeline, bool view,
                                    const AnimationRange& range) noexcept;

} // namespace tessera::ui::animation
