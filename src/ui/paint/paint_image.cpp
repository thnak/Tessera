// SPDX-License-Identifier: MIT
//
// PaintData raster-image payload emission. Placement, content box and tint resolution are shared
// with the vector payload (paint_content.hpp), so text/vector/image cannot drift: the image paints
// after the node's background/borders, inside the active overflow/scroll clip, before its children.
// All decode/upload work belongs to the sink.

#include "paint_content.hpp"
#include "paint_image.hpp"
#include "tessera/ui/paint/image_source.hpp"
#include "tessera/ui/scene/node.hpp"

namespace tessera::ui::paint::detail {

void paint_image_content(const Node& node, const style::ComputedStyle& style,
                         const rhi::Rect& border_box, float opacity, float device_scale,
                         const ImageSourceCandidate* resolved, std::size_t resolved_count,
                         float layout_px, PaintSink& sink, PaintStats& stats) {
    const auto& data = node.paint_data();
    if (!data.has_value() || data->kind != PaintKind::Image) {
        return;
    }
    const PaintImageStyle& payload = data->image;
    const bool responsive = resolved != nullptr && resolved_count > 0;
    // A single-source node needs a non-empty, bounded asset name; a responsive node validates each
    // candidate in the selector below (an empty `src` is skipped).
    if (!responsive &&
        (payload.asset.empty() || payload.asset.size() > PaintData::kMaxAssetBytes)) {
        return;
    }
    const std::optional<rhi::Rect> rect = content_box(style, border_box);
    if (!rect.has_value()) {
        return;
    }
    const std::optional<rhi::Color> tint = content_tint(payload.tint, payload.opacity, opacity);
    if (!tint.has_value()) {
        return;
    }

    ImageDraw draw;
    draw.rect = *rect;
    draw.raster_width = payload.raster_width;
    draw.raster_height = payload.raster_height;
    draw.scale = payload.scale;
    draw.decode_original = payload.decode_original;
    draw.tint = *tint;
    if (responsive) {
        // `w` descriptors are measured against `sizes` when the resolver supplied it, else the
        // content box (the HTML default). A zero `layout_px` means "no `sizes`": use the box.
        const float width = layout_px > 0.0f ? layout_px : rect->width;
        const ImageSourceCandidate* chosen =
            select_image_source(resolved, resolved_count, width, device_scale);
        draw.asset = chosen != nullptr ? chosen->src : std::string_view{};
        // The chain the sink walks on a failed load: only the candidates this snapshot matches, so
        // a source behind a false `media` is never a fallback.
        draw.sources = std::span<const ImageSourceCandidate>(resolved, resolved_count);
    } else {
        draw.asset = payload.asset;
    }
    sink.draw_image(draw);
    ++stats.images;
}

} // namespace tessera::ui::paint::detail
