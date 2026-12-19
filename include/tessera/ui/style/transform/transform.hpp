// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/foundation/value/transform_types.hpp"
#include "tessera/rendering/rhi/geometry.hpp"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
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

// Evaluates parsed transform specs for a border box of `width`/`height` px, with the same
// composition order and origin handling as the text overloads above.
[[nodiscard]] rendering::rhi::Mat3
compute_transform(const TransformValue* transform, const TransformOriginValue* origin,
                  const TranslateValue* translate, const RotateValue* rotate,
                  const ScaleValue* scale, float width, float height);

} // namespace tessera::ui::style
