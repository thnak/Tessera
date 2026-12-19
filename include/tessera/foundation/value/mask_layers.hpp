// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/foundation/value/background_layers.hpp"
#include "tessera/foundation/value/layer_geometry.hpp"

#include <cstddef>
#include <optional>
#include <string_view>

// The non-geometry per-layer values of a `mask-image` layer list (issue #617): `mask-mode`,
// `mask-origin`, `mask-clip` and `mask-composite`. The size/position/repeat model and parsers live
// in `layer_geometry.hpp`, shared with `background-size`/`-position`/`-repeat` (issue #1883 slice
// 5); the aliases below keep the mask names the mask code and tests already use.
namespace tessera::ui::style {

enum class MaskMode : unsigned char {
    // `match-source`: a gradient is an image, so it behaves as `alpha`.
    MatchSource,
    Alpha,
    // The mask value is the luminance of the image times its alpha (sRGB coefficients).
    Luminance,
};

// A box of the node: the positioning area (`mask-origin`) or the painting area (`mask-clip`).
// `NoClip` is only a `mask-clip` value: the layer is not cut to any box. `fill-box` is the content
// box and `stroke-box` and `view-box` are the border box for an element with a CSS layout box (CSS
// Masking 1 section 6.2); `margin-box` is refused because the paint pass has no margins.
enum class MaskBox : unsigned char { Border, Padding, Content, NoClip };

// How a layer combines with the layers below it (CSS Masking 1 section 6.9). `Add` is source-over,
// `Subtract` keeps the layer where the layers below are empty (source-out), `Intersect` keeps it
// where they are not (source-in) and `Exclude` is xor. The bottom layer has nothing below it, and
// its value is ignored.
enum class MaskComposite : unsigned char { Add, Subtract, Intersect, Exclude };

// The shared geometry model under the mask spelling (issue #617; issue #1883 moved the definitions
// to `layer_geometry.hpp`).
using MaskRepeatKind = LayerRepeatKind;
using MaskLength = LayerLength;
using MaskSize = LayerSize;
using MaskPositionAxis = LayerPositionAxis;
using MaskPosition = LayerPosition;
using MaskRepeat = LayerRepeat;
template<typename T> using MaskValueList = LayerValueList<T>;

} // namespace tessera::ui::style
