// SPDX-License-Identifier: MIT

#include "tessera/foundation/value/sampled_paint_values.hpp"
#include "tessera/foundation/value/typed_print.hpp"
#include "tessera/ui/frame_interpolation.hpp"

#include <string>

namespace tessera::ui::frame {
std::optional<rendering::rhi::Mat3> InterpolationPaintView::local_transform(NodeId node) const {
    if (view_ == nullptr) {
        return std::nullopt;
    }
    const auto found = view_->find(node);
    if (found == view_->end()) {
        return std::nullopt;
    }
    return found->second.transform;
}

void InterpolationPaintView::overlay_style(NodeId node, style::ComputedStyle& style) const {
    if (view_ == nullptr) {
        return;
    }
    const auto found = view_->find(node);
    if (found == view_->end()) {
        return;
    }
    const PaintSample& sample = found->second;
    if (sample.opacity) {
        style.set_typed(style::PropertyId::Opacity, style::ComputedValue::number(*sample.opacity));
    }
    if (sample.color) {
        style.set_typed(style::PropertyId::Color, style::inline_color_value(*sample.color));
    }
    if (sample.background_color) {
        style.set_typed(style::PropertyId::BackgroundColor,
                        style::inline_color_value(*sample.background_color));
    }
    static constexpr style::PropertyId kBorderColorIds[4] = {
        style::PropertyId::BorderTopColor, style::PropertyId::BorderRightColor,
        style::PropertyId::BorderBottomColor, style::PropertyId::BorderLeftColor};
    for (std::size_t index = 0; index < sample.border_colors.size(); ++index) {
        if (sample.border_colors[index]) {
            style.set_typed(kBorderColorIds[index],
                            style::inline_color_value(*sample.border_colors[index]));
        }
    }
    // The SVG presentation properties (issue #1322) are applied as text; paint reads each one from
    // the same computed-style lookup it uses for a static declaration.
    if (sample.svg) {
        const SvgPaintSample& svg = *sample.svg;
        if (svg.fill) {
            style.set("fill", *svg.fill);
        }
        if (svg.stroke) {
            style.set("stroke", *svg.stroke);
        }
        if (svg.stroke_dashoffset) {
            style.set("stroke-dashoffset", *svg.stroke_dashoffset);
        }
        if (svg.stroke_dasharray) {
            style.set("stroke-dasharray", *svg.stroke_dasharray);
        }
        if (svg.d) {
            style.set("d", *svg.d);
        }
    }
    if (sample.raw_paint) {
        const style::SampledRawPaintValues& raw = *sample.raw_paint;
        // Raw fallback values (relative-unit/calc() holes) still parse from text; the typed
        // values below ride the overlay and never parse on steady frames.
        if (raw.box_shadow) {
            style.set("box-shadow", *raw.box_shadow);
        }
        if (raw.text_shadow) {
            style.set("text-shadow", *raw.text_shadow);
        }
        if (raw.clip_path) {
            style.set("clip-path", *raw.clip_path);
        }
        if (raw.background_image) {
            style.set("background-image", *raw.background_image);
        }
        if (raw.background_size) {
            style.set("background-size", *raw.background_size);
        }
        if (raw.background_position) {
            style.set("background-position", *raw.background_position);
        }
        if (raw.background_repeat) {
            style.set("background-repeat", *raw.background_repeat);
        }
        if (raw.filter) {
            style.set("filter", *raw.filter);
        }
        if (raw.backdrop_filter) {
            style.set("backdrop-filter", *raw.backdrop_filter);
        }
        if (raw.mask_image) {
            style.set("mask-image", *raw.mask_image);
        }
        if (raw.path_data) {
            style.set("d", *raw.path_data);
        }
    }
    // Paint-only typed values are applied as one derived overlay last: any `set`/`set_typed`
    // mutation drops the derived block, so the overlay must be attached after every scalar write.
    if (sample.paint) {
        style.apply_paint_overlay(sample.paint);
    }
}

} // namespace tessera::ui::frame
