// SPDX-License-Identifier: MIT

#pragma once

#include "paint_box.hpp"
#include "tessera/rendering/rhi/types.hpp"
#include "tessera/ui/paint/paint_sink.hpp"
#include "tessera/ui/style/values/background_layers.hpp"

namespace tessera::ui::paint::detail {

// Emits a background layer list (no mask geometry), shared by `paint_gradient`.
void emit_background_layers(const style::BackgroundLayerList& list, const rhi::Rect& rect,
                            const RoundedClip& clip, float opacity, PaintSink& sink,
                            PaintStats& stats);

} // namespace tessera::ui::paint::detail
