// SPDX-License-Identifier: MIT

#include "paint_image.hpp"
#include "paint_payloads.hpp"
#include "paint_vector.hpp"

namespace tessera::ui::paint::detail {

void paint_node_payloads(const Node& node, const style::ComputedStyle& style,
                         const rhi::Rect& border_box, float opacity, const PaintContext& context,
                         const ResolvedImageSources& images, PaintSink& sink, PaintStats& stats) {
    paint_vector_content(node, style, border_box, opacity, sink, stats);
    paint_image_content(node, style, border_box, opacity, context.device_scale, images.candidates,
                        images.count, images.group_layout_px, sink, stats);
    if (context.node_hook != nullptr && border_box.width > 0.0f && border_box.height > 0.0f) {
        context.node_hook->paint_node_content(node, border_box, opacity, sink);
    }
}

} // namespace tessera::ui::paint::detail
