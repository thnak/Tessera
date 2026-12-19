// SPDX-License-Identifier: MIT

// Value equality of one background layer (the interpolator and the frame's change detection call
// it every frame); the parser and formatter are in the style `values` area.

#include "tessera/foundation/value/background_layers.hpp"

namespace tessera::ui::style {

bool BackgroundLayer::operator==(const BackgroundLayer& other) const {
    if (kind != other.kind) {
        return false;
    }
    if (kind == BackgroundLayerKind::None) {
        return true;
    }
    if (gradient.kind != other.gradient.kind || gradient.repeating != other.gradient.repeating) {
        return false;
    }
    switch (gradient.kind) {
    case GradientValue::Kind::Linear:
        return gradient.linear == other.gradient.linear;
    case GradientValue::Kind::Radial:
        return gradient.radial == other.gradient.radial;
    case GradientValue::Kind::Conic:
        return gradient.conic == other.gradient.conic;
    }
    return false;
}

} // namespace tessera::ui::style
