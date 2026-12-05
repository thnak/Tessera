// SPDX-License-Identifier: MIT

#pragma once

#include <cstdint>
#include <memory>
#include <string_view>
#include <vector>

namespace tessera::ui::animation {

enum class EasingKind : std::uint8_t {
    Linear,
    CubicBezier,
    Steps,
    LinearStops,
};

enum class StepPosition : std::uint8_t {
    JumpStart,
    JumpEnd,
    JumpNone,
    JumpBoth,
};

// One resolved point of a CSS linear() easing function (CSS Easing 2).
struct LinearStop {
    float input = 0.0f;
    float output = 0.0f;
};

struct Easing {
    EasingKind kind = EasingKind::Linear;
    float x1 = 0.0f;
    float y1 = 0.0f;
    float x2 = 1.0f;
    float y2 = 1.0f;
    int steps = 1;
    StepPosition step_position = StepPosition::JumpEnd;
    // LinearStops only: at least two points with non-decreasing inputs, shared so copies stay
    // cheap.
    std::shared_ptr<const std::vector<LinearStop>> stops = nullptr;
};

struct EasingParseResult {
    Easing easing;
    bool ok = true;
};

EasingParseResult parse_easing(std::string_view text);
// Parses the argument list of linear(...) (text between the parentheses); false when invalid.
bool parse_linear_stops(std::string_view arguments, Easing& out);
// Evaluates resolved linear() points; input outside the stop range extrapolates.
float ease_linear_stops(const std::vector<LinearStop>& stops, float t);
float ease(const Easing& easing, float t);

} // namespace tessera::ui::animation
