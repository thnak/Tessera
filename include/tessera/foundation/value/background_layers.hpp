// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/foundation/value/color_value.hpp"
#include "tessera/foundation/value/gradient.hpp"

#include <array>
#include <cstddef>
#include <optional>
#include <string>
#include <string_view>

// The `background-image` layer list (issue #614).
//
// CSS Backgrounds 3 section 2.1 makes `background-image` a comma-separated list of images, painted
// bottom to top: the **last** layer is painted first and the **first** layer ends up on top. V1
// implements the list of `linear-gradient()` layers plus `none`; a `url()` layer is not in scope
// (images are not a `background-image` value the engine paints yet), so it is rejected with a
// diagnostic rather than silently dropped.
//
// The list is deliberately a list of *layers*, not of gradients: `BackgroundLayer` carries a kind
// tag, so a radial/conic layer (#613, #617) or a `url()` layer drops in as a new enumerator and a
// new field without changing the parse, the paint order or the interpolation contract.
//
// The `background` shorthand's colour is **not** a layer here: CSS puts it on the final layer only
// and it lands in `background-color`, which paints underneath every layer. A colour on any other
// layer is rejected, as in CSS.
namespace tessera::ui::style {

// The number of layers a `background-image` value may carry. CSS has no limit; this bounds the
// fixed-size value so parsing stays allocation-free, and 8 is far past what a theme stacks.
inline constexpr std::size_t kMaxBackgroundLayers = 8;

enum class BackgroundLayerKind : unsigned char {
    // `none`: a transparent layer. It paints nothing, but it keeps its slot so a list can be padded
    // during interpolation (a `none` layer fades a gradient in or out).
    None,
    LinearGradient,
    // `radial-gradient()` (issue #613). The layer carries the whole `GradientValue`, so the shape
    // tag inside it is authoritative and this enumerator only says "a gradient is present".
    RadialGradient,
    // `conic-gradient()` (issue #617). Like `RadialGradient`, the value's own shape tag is
    // authoritative.
    ConicGradient,
};

struct BackgroundLayer {
    BackgroundLayerKind kind = BackgroundLayerKind::None;
    // Meaningful for `LinearGradient` and `RadialGradient`: the parsed value, whose own `kind` and
    // `repeating` flag carry the shape and the repeating form.
    GradientValue gradient;

    [[nodiscard]] bool operator==(const BackgroundLayer&) const;
};

// CSS order: `layers[0]` is the topmost layer and `layers[count - 1]` is painted first.
struct BackgroundLayerList {
    std::array<BackgroundLayer, kMaxBackgroundLayers> layers{};
    std::size_t count = 0;

    [[nodiscard]] bool operator==(const BackgroundLayerList&) const = default;
    [[nodiscard]] bool empty() const {
        return count == 0;
    }
};

} // namespace tessera::ui::style
