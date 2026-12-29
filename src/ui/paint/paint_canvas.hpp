// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/ui/paint/paint_pass.hpp"

namespace tessera::ui::paint::detail {

// The canvas outside the first child's box, filled with repeats of that child's background image,
// the way a browser paints a `body` background over the whole page. Nothing when the root has a
// background of its own or the child has no image.
void paint_canvas_image(const Node& root, StyleProvider& styles, PaintSink& sink, PaintStats& stats,
                        BackgroundLayerCache* cache);

} // namespace tessera::ui::paint::detail
