// SPDX-License-Identifier: MIT

#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string_view>

namespace tessera::ui::style {

// The parsed form of the transform family (ADR-085 slice 5): a transform list is stored as a
// small fixed array of typed operations, so a consumer resolves the matrix against the box size
// without re-parsing the declaration text. Percentages stay percentages until `width`/`height`
// are known; relative lengths and `var()` are holes and stay on the text path.
struct TransformOp {
    enum class Kind : std::uint8_t { Translate, Scale, Rotate, Skew, Matrix };
    Kind kind = Kind::Translate;
    // Translate: x, y (px or percent per `percent_mask`); Scale: sx, sy; Rotate: radians;
    // Skew: x and y radians; Matrix: a, b, c, d, e, f.
    std::array<float, 6> args{};
    // Bit 0 = first argument is a percentage, bit 1 = second (Translate only).
    std::uint8_t percent_mask = 0;
    // Which function spelling the op came from (default combined, X-only, Y-only), and the
    // authored argument count; typed interpolation pairs lists by these like the text grammar.
    enum class Form : std::uint8_t { Default, X, Y };
    Form form = Form::Default;
    std::uint8_t argc = 0;
};

inline constexpr std::size_t kMaxTransformOps = 16;
inline constexpr std::size_t kMaxTransformFunctions = 16;

struct TransformValue {
    std::array<TransformOp, kMaxTransformOps> ops{};
    std::size_t count = 0;
};

// A transform-origin component: a length (`percent` distinguishes % from px) or a box keyword.
struct TransformOriginComponent {
    enum class Kind : std::uint8_t { Value, Start, Center, End };
    Kind kind = Kind::Center;
    float value = 50.0f;
    bool percent = true;
};

struct TransformOriginValue {
    TransformOriginComponent x;
    TransformOriginComponent y;
};

// Individual `translate`, `rotate` and `scale` property values, parsed without a box.
struct TranslateValue {
    float x = 0.0f;
    float y = 0.0f;
    bool x_percent = false;
    bool y_percent = false;
};

struct RotateValue {
    float radians = 0.0f;
};

struct ScaleValue {
    float x = 1.0f;
    float y = 1.0f;
};

// The longhands one animation sample moves; an empty member is one it leaves alone.
struct IndividualTransformValues {
    std::optional<TranslateValue> translate;
    std::optional<RotateValue> rotate;
    std::optional<ScaleValue> scale;
};

// The transform-family values of one element, parsed: what composes into its matrix.
struct TransformBasis {
    std::optional<TransformValue> transform;
    std::optional<TransformOriginValue> origin;
    std::optional<TranslateValue> translate;
    std::optional<RotateValue> rotate;
    std::optional<ScaleValue> scale;
};

} // namespace tessera::ui::style
