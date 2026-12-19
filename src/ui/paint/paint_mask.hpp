// SPDX-License-Identifier: MIT

#pragma once

#include "paint_box.hpp"
#include "tessera/foundation/value/background_layers.hpp"
#include "tessera/rendering/rhi/geometry.hpp"
#include "tessera/ui/paint/paint_sink.hpp"

namespace tessera::ui::paint::detail {

// Emits a background layer list (no mask geometry), shared by `paint_gradient`.
void emit_background_layers(const style::BackgroundLayerList& list, const rhi::Rect& rect,
                            const RoundedClip& clip, float opacity, PaintSink& sink,
                            PaintStats& stats);

} // namespace tessera::ui::paint::detail
