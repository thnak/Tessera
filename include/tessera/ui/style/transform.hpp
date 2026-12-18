// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/rendering/rhi/types.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string_view>

namespace tessera::ui::style {

// Resolves the CSS `transform` and `transform-origin` values into the matrix a Node applies around
// its own box origin (Node::set_transform): translate(origin) * M * translate(-origin), with M the
// functions multiplied left to right as CSS does. `width`/`height` are the node's border box in px
// and resolve percentages (translate and the origin).
//
// Supported functions: translate/translateX/translateY (px, %), scale/scaleX/scaleY (numbers),
// rotate (deg, rad, grad, turn), skew/skewX/skewY (angles) and matrix(a, b, c, d, e, f).
// `none` yields the identity. Any unknown function or malformed argument makes the whole value
// invalid (nullopt), which callers treat as "no transform", like an invalid CSS declaration.
// `origin` accepts one or two of left/center/right/top/bottom/px/% (default `50% 50%`).
[[nodiscard]] std::optional<rendering::rhi::Mat3>
compute_transform(std::string_view transform, std::string_view origin, float width, float height);

// The individual `translate`, `rotate` and `scale` properties (CSS Transforms 2). Empty or `none`
// is absent. They compose as translate * rotate * scale * the `transform` list inside the same
// origin, so `translate: 10px; transform: scale(2)` moves by 10 px unscaled. 3D forms (a z length
// or factor, `rotate: x|y <angle>`, an axis vector) are invalid.
struct IndividualTransforms {
    std::string_view translate;
    std::string_view rotate;
    std::string_view scale;
};

[[nodiscard]] std::optional<rendering::rhi::Mat3>
compute_transform(std::string_view transform, std::string_view origin,
                  const IndividualTransforms& individual, float width, float height);

// True when `value` is a valid value of `property` (`translate`, `rotate` or `scale`); false for
// any other property name. Shared by the declaration validator and `@supports`.
[[nodiscard]] bool valid_individual_transform(std::string_view property, std::string_view value);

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

[[nodiscard]] std::optional<TransformValue> parse_transform_value(std::string_view transform,
                                                                  bool count = true);
[[nodiscard]] std::optional<TransformOriginValue>
parse_transform_origin_value(std::string_view origin, bool count = true);
[[nodiscard]] std::optional<TranslateValue> parse_translate_value(std::string_view value,
                                                                  bool count = true);
[[nodiscard]] std::optional<RotateValue> parse_rotate_value(std::string_view value);
[[nodiscard]] std::optional<ScaleValue> parse_scale_value(std::string_view value);

// Evaluates parsed transform specs for a border box of `width`/`height` px, with the same
// composition order and origin handling as the text overloads above.
[[nodiscard]] rendering::rhi::Mat3
compute_transform(const TransformValue* transform, const TransformOriginValue* origin,
                  const TranslateValue* translate, const RotateValue* rotate,
                  const ScaleValue* scale, float width, float height);

} // namespace tessera::ui::style
