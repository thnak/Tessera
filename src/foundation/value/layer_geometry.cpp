// SPDX-License-Identifier: MIT

// The initial values of the layer geometry properties; the grammar is in the style values area.

#include "tessera/foundation/value/layer_geometry.hpp"

namespace tessera::ui::style {

bool is_initial_layer_size(const LayerSize& size) noexcept {
    return !size.cover && !size.contain && size.width.kind == LayerLength::Kind::Auto &&
           size.height.kind == LayerLength::Kind::Auto;
}

bool is_initial_layer_position(const LayerPosition& position) noexcept {
    return position.x.fraction == 0.0f && position.x.px == 0.0f && position.y.fraction == 0.0f &&
           position.y.px == 0.0f;
}

bool is_initial_layer_repeat(const LayerRepeat& repeat) noexcept {
    return repeat.x == LayerRepeatKind::Repeat && repeat.y == LayerRepeatKind::Repeat;
}

} // namespace tessera::ui::style
