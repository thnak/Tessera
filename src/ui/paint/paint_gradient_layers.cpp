// SPDX-License-Identifier: MIT
//
// Which layer list a node's gradient background paints: its code-set payload gradient, or the
// parsed `background-image`. Split out of paint_gradient.cpp, which is at its size limit.

#include "paint_gradient.hpp"
#include "paint_properties.hpp"
#include "tessera/foundation/value/background_layers.hpp"
#include "tessera/foundation/value/gradient.hpp"
#include "tessera/foundation/value/sampled_paint_values.hpp"
#include "tessera/foundation/value/value_codec.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/scene/paint_data.hpp"

#include <algorithm>
#include <cstddef>
#include <optional>
#include <variant>

namespace tessera::ui::paint::detail {

using style::GradientValue;

// A payload gradient (set in code) wins; otherwise the stylesheet's `background-image` feeds the
// list. Reading it from the resolved style keeps themes, `var()` and state rules working without
// the scene holding a second copy. Empty when there is nothing to paint.
//
// Returns the list to paint, or null when there is none. A list is 1.6 KiB, so it is never copied
// or zero-filled on the way out: a cache hit returns the cache's own entry, and only a payload
// gradient or an uncached parse is built, into `storage` (empty on entry, owned by the caller).
const style::BackgroundLayerList*
resolve_layers(const Node& node, const style::ComputedStyle& style, const rhi::Rect& rect,
               BackgroundLayerCache* const cache,
               std::optional<style::BackgroundLayerList>& storage) {
    const auto& data = node.paint_data();
    if (data && data->gradient()) {
        style::BackgroundLayerList& list = storage.emplace();
        // A payload may carry more stops than the value grammar allows (a caller can set any
        // count); the layer list is fixed-size, so clamp here rather than write past its array.
        // Its offsets are clamped to 0..1 as the payload contract says; only a stylesheet value
        // may place a stop outside the line.
        const std::size_t stops = std::min(data->gradient()->stop_count, style::kMaxGradientStops);
        style::BackgroundLayer& layer = list.layers[0];
        const bool conic = data->gradient()->shape == GradientShape::Conic;
        layer.kind = conic                           ? style::BackgroundLayerKind::ConicGradient
                     : data->gradient()->is_radial() ? style::BackgroundLayerKind::RadialGradient
                                                     : style::BackgroundLayerKind::LinearGradient;
        layer.gradient.kind = conic                           ? GradientValue::Kind::Conic
                              : data->gradient()->is_radial() ? GradientValue::Kind::Radial
                                                              : GradientValue::Kind::Linear;
        layer.gradient.repeating = data->gradient()->repeating;
        // The three shapes share one union slot (issue #731), so each branch constructs the member
        // it writes: a union member's default member initializers do not run when it is not the one
        // the constructor activated.
        if (conic) {
            style::ConicGradientValue value{};
            value.from_angle_degrees = data->gradient()->from_angle_degrees;
            value.position.x = data->gradient()->radial.center_x;
            value.position.y = data->gradient()->radial.center_y;
            value.stop_count = stops;
            for (std::size_t index = 0; index < stops; ++index) {
                const LinearGradientStop& stop = data->gradient()->stops[index];
                value.stops[index].offset = std::clamp(stop.offset, 0.0f, 1.0f);
                value.stops[index].color =
                    style::ColorRgba{stop.color.r, stop.color.g, stop.color.b, stop.color.a};
            }
            layer.gradient.conic = value;
        } else if (data->gradient()->is_radial()) {
            style::RadialGradientValue radial{};
            radial.size = style::RadialSize::Explicit;
            radial.shape = style::RadialShape::Ellipse;
            // The payload's geometry is a fraction of the box, so it is resolved here; the
            // stylesheet's explicit radii are already px and are used as they are.
            radial.radius_x = data->gradient()->radial.radius_x * rect.width;
            radial.radius_y = data->gradient()->radial.radius_y * rect.height;
            radial.position.x = data->gradient()->radial.center_x;
            radial.position.y = data->gradient()->radial.center_y;
            radial.stop_count = stops;
            for (std::size_t index = 0; index < stops; ++index) {
                const LinearGradientStop& stop = data->gradient()->stops[index];
                radial.stops[index].offset = std::clamp(stop.offset, 0.0f, 1.0f);
                radial.stops[index].color =
                    style::ColorRgba{stop.color.r, stop.color.g, stop.color.b, stop.color.a};
            }
            layer.gradient.radial = radial;
        } else {
            style::LinearGradientValue linear{};
            linear.angle_degrees = data->gradient()->angle_degrees;
            linear.stop_count = stops;
            for (std::size_t index = 0; index < stops; ++index) {
                const LinearGradientStop& stop = data->gradient()->stops[index];
                linear.stops[index].offset = std::clamp(stop.offset, 0.0f, 1.0f);
                linear.stops[index].color =
                    style::ColorRgba{stop.color.r, stop.color.g, stop.color.b, stop.color.a};
            }
            layer.gradient.linear = linear;
        }
        list.count = 1;
        return &list;
    }
    if (!parsed_paint_style(style).has_background_image) {
        return nullptr;
    }
    if (const auto* overlay = style.paint_overlay();
        overlay != nullptr && overlay->background_image) {
        return overlay->background_image->empty() ? nullptr : &*overlay->background_image;
    }
    if (const auto* aggregate = style.aggregate(style::PropertyId::BackgroundImage)) {
        if (const auto* typed = std::get_if<style::BackgroundLayerList>(aggregate)) {
            return typed->empty() ? nullptr : typed;
        }
    }
    const auto image = style.keyword_or_raw(style::PropertyId::BackgroundImage);
    if (image == nullptr) {
        return nullptr;
    }
    // One parse per *style*, not per painted node per frame (issue #733 item 2). A null cache is
    // the uncached path and parses every call, byte-identical to before the cache existed.
    if (cache != nullptr) {
        const auto& parsed = cache->get(*image).parsed;
        return parsed ? &*parsed : nullptr;
    }
    if (const auto aggregate =
            style::aggregate_value_from_text(style::AggregateKind::BackgroundLayers, *image)) {
        if (const auto* layers = std::get_if<style::BackgroundLayerList>(&*aggregate)) {
            storage = *layers;
        }
    }
    return storage ? &*storage : nullptr;
}

} // namespace tessera::ui::paint::detail
