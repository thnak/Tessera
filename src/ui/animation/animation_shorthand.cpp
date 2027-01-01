// SPDX-License-Identifier: MIT

#include "tessera/detail/text_util.hpp"
#include "tessera/foundation/value/parse_counters.hpp"
#include "tessera/ui/animation/animation_shorthand.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <limits>
#include <string>
#include <utility>

namespace tessera::ui::animation {

using tessera::detail::lower;
namespace {

std::string trim(std::string_view value) {
    return std::string(tessera::detail::trim(value));
}

std::vector<std::string> split_top_level(std::string_view text) {
    std::vector<std::string> out;
    for (const std::string_view part : tessera::detail::split_commas(text)) {
        out.emplace_back(part);
    }
    return out;
}

bool tokenize_spec(std::string_view text, std::vector<std::string>& tokens) {
    std::size_t start = 0;
    int depth = 0;
    for (std::size_t i = 0; i <= text.size(); ++i) {
        const char c = i < text.size() ? text[i] : '\0';
        if (c == '(') {
            ++depth;
        } else if (c == ')') {
            --depth;
            if (depth < 0) {
                return false;
            }
        }
        if (i == text.size() || (std::isspace(static_cast<unsigned char>(c)) != 0 && depth == 0)) {
            std::string token = trim(text.substr(start, i - start));
            if (!token.empty()) {
                tokens.push_back(std::move(token));
            }
            start = i + 1;
        }
    }
    return depth == 0;
}

bool parse_time(std::string_view text, float& seconds) {
    tessera::ui::style::count_parse(tessera::ui::style::ParseKind::Time);
    std::string value = lower(text);
    float scale = 1.0f;
    if (value.size() > 2 && value.substr(value.size() - 2) == "ms") {
        value.resize(value.size() - 2);
        scale = 0.001f;
    } else if (!value.empty() && value.back() == 's') {
        value.pop_back();
    } else {
        return false;
    }
    if (value.empty()) {
        return false;
    }
    char* end = nullptr;
    const double parsed = std::strtod(value.c_str(), &end);
    if (end == nullptr || *end != '\0' || !std::isfinite(parsed)) {
        return false;
    }
    seconds = static_cast<float>(parsed) * scale;
    return std::isfinite(seconds);
}

bool parse_iterations(std::string_view text, double& iterations) {
    const std::string value = lower(text);
    if (value == "infinite") {
        iterations = std::numeric_limits<double>::infinity();
        return true;
    }
    char* end = nullptr;
    const double parsed = std::strtod(value.c_str(), &end);
    if (end == nullptr || *end != '\0' || !std::isfinite(parsed) || parsed < 0.0) {
        return false;
    }
    iterations = parsed;
    return true;
}

bool is_identifier(std::string_view value) {
    if (value.empty() || value == "-" || value == "--") {
        return false;
    }
    const auto is_start = [](unsigned char c) {
        return std::isalpha(c) != 0 || c == '-' || c == '_';
    };
    const auto is_part = [](unsigned char c) {
        return std::isalnum(c) != 0 || c == '-' || c == '_';
    };
    return is_start(static_cast<unsigned char>(value.front())) &&
           std::all_of(value.begin() + 1, value.end(),
                       [&](char c) { return is_part(static_cast<unsigned char>(c)); });
}

bool collect_list(std::string_view text, std::vector<std::string>& values) {
    const std::string trimmed = trim(text);
    if (trimmed.empty()) {
        return true;
    }
    for (std::string& part : split_top_level(trimmed)) {
        if (part.empty()) {
            return false;
        }
        values.push_back(std::move(part));
    }
    return true;
}

// One `animation-timeline` item (issue #1721 slices 2-3): `none`, `scroll()`/`scroll(x)`/
// `scroll(y)`, `view()`/`view(x)`/`view(y)` and the logical `view(block)`/`view(inline)`,
// case-insensitive, whitespace tolerated around the argument. `scroll(block|inline)` keeps
// rejecting (slice 2 grammar, unchanged here); for `view()` the engine is writing-mode-free, so
// block/inline map to the physical Y/X axes the producer reads — documented in
// docs/design/animation-runtime/ section 18. Every other form (a named timeline, malformed
// arguments) fails: the caller invalidates the whole animation list, mirroring every other bad
// longhand value.
bool parse_timeline_item(std::string_view text, ScrollAxis& axis, bool& bound, TimelineKind& kind) {
    const std::string value = lower(trim(text));
    if (value == "none") {
        bound = false;
        kind = TimelineKind::None;
        return true;
    }
    TimelineKind family = TimelineKind::None;
    std::string_view prefix;
    if (value.starts_with("scroll(")) {
        family = TimelineKind::Scroll;
        prefix = "scroll(";
    } else if (value.starts_with("view(")) {
        family = TimelineKind::View;
        prefix = "view(";
    } else {
        return false;
    }
    if (!value.ends_with(")")) {
        return false;
    }
    const std::string inner = lower(
        trim(std::string_view(value).substr(prefix.size(), value.size() - prefix.size() - 1)));
    if (inner.empty()) {
        axis = ScrollAxis::Y;
    } else if (inner == "x" || (family == TimelineKind::View && inner == "inline")) {
        axis = ScrollAxis::X;
    } else if (inner == "y" || (family == TimelineKind::View && inner == "block")) {
        axis = ScrollAxis::Y;
    } else {
        return false;
    }
    bound = true;
    kind = family;
    return true;
}

bool parse_spec(std::string_view text, AnimationSpec& spec) {
    std::vector<std::string> tokens;
    if (!tokenize_spec(text, tokens) || tokens.empty()) {
        return false;
    }

    bool name_seen = false;
    bool duration_seen = false;
    bool delay_seen = false;
    bool easing_seen = false;
    bool iterations_seen = false;
    bool direction_seen = false;
    bool fill_seen = false;
    bool play_seen = false;
    for (const std::string& token : tokens) {
        const std::string keyword = lower(token);

        float time = 0.0f;
        if (parse_time(token, time)) {
            if (!duration_seen) {
                if (time < 0.0f) {
                    return false;
                }
                spec.duration = time;
                duration_seen = true;
            } else if (!delay_seen) {
                spec.delay = time;
                delay_seen = true;
            } else {
                return false;
            }
            continue;
        }

        if (keyword == "infinite") {
            if (iterations_seen) {
                return false;
            }
            spec.iterations = std::numeric_limits<double>::infinity();
            iterations_seen = true;
            continue;
        }
        const char first = keyword.front();
        const bool numeric_start =
            std::isdigit(static_cast<unsigned char>(first)) != 0 || first == '.' ||
            ((first == '+' || first == '-') && keyword.size() > 1 &&
             (std::isdigit(static_cast<unsigned char>(keyword[1])) != 0 || keyword[1] == '.'));
        if (numeric_start) {
            double iterations = 0.0;
            if (!parse_iterations(keyword, iterations) || iterations_seen) {
                return false;
            }
            spec.iterations = iterations;
            iterations_seen = true;
            continue;
        }

        if (keyword == "normal" || keyword == "reverse" || keyword == "alternate" ||
            keyword == "alternate-reverse") {
            if (direction_seen) {
                return false;
            }
            if (keyword == "reverse") {
                spec.direction = Direction::Reverse;
            } else if (keyword == "alternate") {
                spec.direction = Direction::Alternate;
            } else if (keyword == "alternate-reverse") {
                spec.direction = Direction::AlternateReverse;
            } else {
                spec.direction = Direction::Normal;
            }
            direction_seen = true;
            continue;
        }

        if (keyword == "none" || keyword == "forwards" || keyword == "backwards" ||
            keyword == "both") {
            if (fill_seen) {
                return false;
            }
            if (keyword == "forwards") {
                spec.fill = FillMode::Forwards;
            } else if (keyword == "backwards") {
                spec.fill = FillMode::Backwards;
            } else if (keyword == "both") {
                spec.fill = FillMode::Both;
            } else {
                spec.fill = FillMode::None;
            }
            fill_seen = true;
            continue;
        }

        if (keyword == "running" || keyword == "paused") {
            if (play_seen) {
                return false;
            }
            spec.play_state = keyword == "paused" ? PlayState::Paused : PlayState::Running;
            play_seen = true;
            continue;
        }

        const EasingParseResult easing = parse_easing(token);
        if (easing.ok) {
            if (easing_seen) {
                return false;
            }
            spec.easing = easing.easing;
            easing_seen = true;
            continue;
        }

        if (name_seen || !is_identifier(token)) {
            return false;
        }
        spec.name = token;
        name_seen = true;
    }
    return true;
}

} // namespace

AnimationParseResult parse_animation_list(std::string_view text) {
    AnimationParseResult result;
    const std::string trimmed = trim(text);
    if (trimmed.empty()) {
        return result;
    }

    for (const std::string& part : split_top_level(trimmed)) {
        if (part.empty()) {
            result.ok = false;
            continue;
        }
        AnimationSpec spec;
        if (!parse_spec(part, spec)) {
            result.ok = false;
            continue;
        }
        result.animations.push_back(std::move(spec));
    }
    return result;
}

bool parse_animation_timeline(std::string_view text, ScrollAxis& axis, bool& bound,
                              TimelineKind& kind) {
    return parse_timeline_item(text, axis, bound, kind);
}

AnimationParseResult
parse_animation_longhands(std::string_view names, std::string_view durations,
                          std::string_view timing_functions, std::string_view delays,
                          std::string_view iteration_counts, std::string_view directions,
                          std::string_view fill_modes, std::string_view play_states,
                          std::string_view timelines, std::string_view ranges) {
    const auto fail = [] { return AnimationParseResult{{}, false}; };

    std::vector<std::string> name_values;
    if (!collect_list(names, name_values)) {
        return fail();
    }
    if (name_values.empty()) {
        return AnimationParseResult{};
    }
    if (name_values.size() == 1 && lower(name_values.front()) == "none") {
        return AnimationParseResult{};
    }
    for (const std::string& name : name_values) {
        if (lower(name) != "none" && !is_identifier(name)) {
            return fail();
        }
    }

    std::vector<std::string> duration_values;
    std::vector<std::string> timing_values;
    std::vector<std::string> delay_values;
    std::vector<std::string> iteration_values;
    std::vector<std::string> direction_values;
    std::vector<std::string> fill_values;
    std::vector<std::string> play_values;
    if (!collect_list(durations, duration_values) ||
        !collect_list(timing_functions, timing_values) || !collect_list(delays, delay_values) ||
        !collect_list(iteration_counts, iteration_values) ||
        !collect_list(directions, direction_values) || !collect_list(fill_modes, fill_values) ||
        !collect_list(play_states, play_values)) {
        return fail();
    }

    std::vector<AnimationSpec> specs;
    specs.reserve(name_values.size());
    for (std::size_t i = 0; i < name_values.size(); ++i) {
        AnimationSpec spec;
        spec.name = lower(name_values[i]) == "none" ? "none" : name_values[i];

        if (!duration_values.empty()) {
            float duration = 0.0f;
            if (!parse_time(duration_values[i % duration_values.size()], duration) ||
                duration < 0.0f) {
                return fail();
            }
            spec.duration = duration;
        }
        if (!delay_values.empty()) {
            float delay = 0.0f;
            if (!parse_time(delay_values[i % delay_values.size()], delay)) {
                return fail();
            }
            spec.delay = delay;
        }
        if (!timing_values.empty()) {
            const EasingParseResult easing = parse_easing(timing_values[i % timing_values.size()]);
            if (!easing.ok) {
                return fail();
            }
            spec.easing = easing.easing;
        }
        if (!iteration_values.empty()) {
            double iterations = 0.0;
            if (!parse_iterations(iteration_values[i % iteration_values.size()], iterations)) {
                return fail();
            }
            spec.iterations = iterations;
        }
        if (!direction_values.empty()) {
            const std::string direction = lower(direction_values[i % direction_values.size()]);
            if (direction == "normal") {
                spec.direction = Direction::Normal;
            } else if (direction == "reverse") {
                spec.direction = Direction::Reverse;
            } else if (direction == "alternate") {
                spec.direction = Direction::Alternate;
            } else if (direction == "alternate-reverse") {
                spec.direction = Direction::AlternateReverse;
            } else {
                return fail();
            }
        }
        if (!fill_values.empty()) {
            const std::string fill = lower(fill_values[i % fill_values.size()]);
            if (fill == "none") {
                spec.fill = FillMode::None;
            } else if (fill == "forwards") {
                spec.fill = FillMode::Forwards;
            } else if (fill == "backwards") {
                spec.fill = FillMode::Backwards;
            } else if (fill == "both") {
                spec.fill = FillMode::Both;
            } else {
                return fail();
            }
        }
        if (!play_values.empty()) {
            const std::string play = lower(play_values[i % play_values.size()]);
            if (play == "running") {
                spec.play_state = PlayState::Running;
            } else if (play == "paused") {
                spec.play_state = PlayState::Paused;
            } else {
                return fail();
            }
        }
        specs.push_back(std::move(spec));
    }

    if (!apply_animation_timelines(specs, timelines, ranges)) {
        return fail();
    }
    return AnimationParseResult{std::move(specs), true};
}

bool apply_animation_timelines(std::vector<AnimationSpec>& animations, std::string_view timelines,
                               std::string_view ranges) {
    std::vector<std::string> timeline_values;
    std::vector<std::string> range_values;
    if (!collect_list(timelines, timeline_values) || !collect_list(ranges, range_values)) {
        return false;
    }
    // Both lists cycle over the names like every other longhand list (issue #1721).
    for (std::size_t i = 0; i < animations.size(); ++i) {
        AnimationSpec& spec = animations[i];
        if (!timeline_values.empty() &&
            !parse_timeline_item(timeline_values[i % timeline_values.size()], spec.timeline_axis,
                                 spec.timeline_bound, spec.timeline_kind)) {
            return false;
        }
        if (!range_values.empty() &&
            !parse_animation_range(range_values[i % range_values.size()], spec.range)) {
            return false;
        }
    }
    return true;
}

} // namespace tessera::ui::animation
