// SPDX-License-Identifier: MIT
//
// PaintData raster-image payload emission. Placement, content box and tint resolution are shared
// with the vector payload (paint_content.hpp), so text/vector/image cannot drift: the image paints
// after the node's background/borders, inside the active overflow/scroll clip, before its children.
// All decode/upload work belongs to the sink.

#include "paint_content.hpp"
#include "paint_image.hpp"
#include "paint_typed.hpp"
#include "tessera/detail/text_util.hpp"
#include "tessera/foundation/value/aggregate_values.hpp"
#include "tessera/foundation/value/layer_geometry.hpp"
#include "tessera/ui/paint/image_fit.hpp"
#include "tessera/ui/paint/image_source.hpp"
#include "tessera/ui/scene/node.hpp"

#include <variant>

namespace tessera::ui::paint::detail {

void paint_image_content(const Node& node, const style::ComputedStyle& style,
                         const rhi::Rect& border_box, float opacity, float device_scale,
                         const ImageSourceCandidate* resolved, std::size_t resolved_count,
                         const float* group_layout_px, PaintSink& sink, PaintStats& stats) {
    const auto& data = node.paint_data();
    if (!data.has_value() || data->kind != PaintKind::Image) {
        return;
    }
    const PaintImageStyle& payload = data->image();
    const bool responsive = resolved != nullptr && resolved_count > 0;
    // A single-source node needs a non-empty, bounded asset name; a responsive node validates each
    // candidate in the selector below (an empty `src` is skipped).
    if (!responsive && !PaintData::image_source_storable(payload.asset)) {
        return;
    }
    const std::optional<rhi::Rect> rect = content_box(node, style, border_box);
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
    // CSS `object-fit` (issue #1311) wins over the `Image fit=` prop only when the property is
    // actually *declared*: `find` returns the registry's initial (`fill`) for a node that never set
    // it, and treating that as a declaration would override every prop. `contains` tells the two
    // apart. The prop is then the fallback, so an `Image fit="cover"` with no stylesheet rule keeps
    // its cover. `parse_object_fit` maps the keyword; an unparsable declared value keeps the prop.
    draw.fit = payload.fit;
    if (declares_property(style, style::PropertyId::ObjectFit)) {
        if (const auto value = style.keyword_or_raw(style::PropertyId::ObjectFit);
            value != nullptr) {
            if (const std::optional<paint::ImageFit> parsed = image_fit_of(*value)) {
                draw.fit = *parsed;
            }
        }
    }
    // `object-position` (issue #1311) is read only when declared, like `object-fit`. The prepared
    // aggregate carries the typed position (fraction + px per axis, ADR-085 slice 7); a raw
    // fallback parses only hand-built/unsupported holes.
    if (declares_property(style, style::PropertyId::ObjectPosition)) {
        bool parsed = false;
        if (const auto* aggregate = style.aggregate(style::PropertyId::ObjectPosition)) {
            if (const auto* list = std::get_if<style::LayerPositionList>(aggregate)) {
                if (list->count != 0) {
                    const style::LayerPosition position = list->values[0];
                    draw.position.x = paint::ObjectPositionAxis{position.x.fraction, position.x.px};
                    draw.position.y = paint::ObjectPositionAxis{position.y.fraction, position.y.px};
                    parsed = true;
                }
            }
        }
        if (!parsed) {
            if (const auto value = style.keyword_or_raw(style::PropertyId::ObjectPosition);
                value != nullptr) {
                if (const std::optional<paint::ObjectPosition> raw =
                        image_position_of(tessera::detail::lower(tessera::detail::trim(*value)))) {
                    draw.position = *raw;
                }
            }
        }
    }
    draw.tint = *tint;
    if (payload.extras) {
        draw.load_observer = payload.extras->load_observer;
        // Network sources (#1300): the node's lease holder and its placeholder travel with the
        // draw.
        draw.remote = payload.extras->remote.get();
        draw.placeholder = payload.extras->placeholder_color;
        draw.placeholder_asset = payload.extras->placeholder_asset;
    }
    if (responsive) {
        // Each group's `w` descriptors are measured against that group's `sizes` when the resolver
        // supplied one, else the content box (the HTML default). A non-positive width means "no
        // `sizes` for this group": use the box. `group_layout_px` is indexed by `candidate.group`,
        // so a `<source sizes>` and an `<img sizes>` are each read by their own candidates.
        float widths[kMaxImageSourceGroups];
        for (std::size_t group = 0; group < kMaxImageSourceGroups; ++group) {
            const float width = group_layout_px != nullptr ? group_layout_px[group] : 0.0f;
            widths[group] = width > 0.0f ? width : rect->width;
        }
        const ImageSourceCandidate* chosen =
            select_image_source(resolved, resolved_count, widths, device_scale);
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
