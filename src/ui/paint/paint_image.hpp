// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/ui/paint/paint_pass.hpp"

#include <cstddef>

namespace tessera::ui::paint::detail {

// Emits the node's PaintData raster-image payload (PaintKind::Image) after the node's
// background/borders and inside its active clip. Geometry/opacity resolution lives in
// paint_content.hpp; `opacity` is the node's effective opacity (its own x every ancestor's).
// `device_scale` and the per-group layout widths resolve a responsive `sources` list to one asset
// (`select_image_source`), which also becomes the draw's fallback chain. `resolved` is the list
// `resolve_image_sources` produced for this node (its `media` answers are the current snapshot's);
// it is null for a single-source node. `group_layout_px[g]` is the width group `g`'s `w`
// descriptors are measured against (`sizes` or the content box); a non-positive value falls back to
// the content-box width here, so a caller that omits it still selects by the box. All
// decode/upload work is the sink's job (draw_image). This is the image counterpart of
// paint_vector_content.
void paint_image_content(const Node& node, const style::ComputedStyle& style,
                         const rhi::Rect& border_box, float opacity, float device_scale,
                         const ImageSourceCandidate* resolved, std::size_t resolved_count,
                         const float* group_layout_px, PaintSink& sink, PaintStats& stats);

} // namespace tessera::ui::paint::detail
