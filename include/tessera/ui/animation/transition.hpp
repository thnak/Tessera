// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/ui/animation/easing.hpp"

#include <string>
#include <string_view>
#include <vector>

namespace tessera::ui::animation {

struct TransitionSpec {
    std::string property = "all";
    float duration = 0.0f;
    float delay = 0.0f;
    // `transition-behavior: allow-discrete`. Without it a property whose values cannot be
    // interpolated (a keyword to another keyword) changes at once instead of transitioning.
    bool allow_discrete = false;
    Easing easing = Easing{EasingKind::CubicBezier, 0.25f, 0.1f, 0.25f, 1.0f};
};

struct TransitionParseResult {
    std::vector<TransitionSpec> transitions;
    bool ok = true;
};

TransitionParseResult parse_transition_list(std::string_view text);

// Applies a `transition-behavior` list (`normal`, `allow-discrete`, cycled over the specs, as every
// transition longhand is). Returns false and leaves the specs untouched when the list is invalid.
bool apply_transition_behaviors(std::vector<TransitionSpec>& transitions, std::string_view text);

TransitionParseResult parse_transition_longhands(std::string_view properties,
                                                 std::string_view durations,
                                                 std::string_view delays,
                                                 std::string_view timing_functions);

} // namespace tessera::ui::animation
