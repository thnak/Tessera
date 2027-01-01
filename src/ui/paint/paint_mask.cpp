// SPDX-License-Identifier: MIT
//
// The `mask-image` paint path and the shared gradient/background layer emitter. Split out of
// paint_gradient.cpp for the source-size budget (ADR-085 slice 7).

#include "paint_background_clip.hpp"
#include "paint_background_geometry.hpp"
#include "paint_content.hpp"
#include "paint_gradient.hpp"
#include "paint_mask.hpp"
#include "paint_mask_tiles.hpp"
#include "paint_properties.hpp"
#include "tessera/foundation/value/background_layers.hpp"
#include "tessera/foundation/value/gradient.hpp"
#include "tessera/foundation/value/mask_layers.hpp"
#include "tessera/foundation/value/sampled_paint_values.hpp"
#include "tessera/foundation/value/value_codec.hpp"
#include "tessera/rendering/gpu/mask_composite.hpp"
#include "tessera/ui/paint/background_layer_cache.hpp"
#include "tessera/ui/scene/node.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <type_traits>
#include <variant>

namespace tessera::ui::paint::detail {

namespace {
// The four geometry lists of a mask (mask_layers.hpp). An absent or unparsable list is the initial
// value on every layer, which is what an empty list answers.
struct MaskGeometry {
    style::MaskValueList<style::MaskSize> sizes;
    style::MaskValueList<style::MaskPosition> positions;
    style::MaskValueList<style::MaskRepeat> repeats;
    style::MaskValueList<style::MaskMode> modes;
    style::MaskValueList<style::MaskBox> origins;
    style::MaskValueList<style::MaskBox> clips;
    style::MaskValueList<style::MaskComposite> composites;
    // The three boxes of the node, indexed by MaskBox (NoClip uses the border box).
    std::array<rhi::Rect, 4> boxes{};
};

// The padding box is the border box inside the borders, the content box is the padding box inside
// the padding (CSS Box 3); an inset that eats a whole axis leaves an empty box.
void resolve_mask_boxes(const Node& node, const style::ComputedStyle& style,
                        const rhi::Rect& border, MaskGeometry& geometry) {
    const auto inset = [](const rhi::Rect& box, float left, float top, float right, float bottom) {
        return rhi::Rect{box.x + left, box.y + top, std::max(0.0f, box.width - left - right),
                         std::max(0.0f, box.height - top - bottom)};
    };
    const BorderWidths widths = border_widths(style, border);
    const rhi::Rect padding = inset(border, widths.left, widths.top, widths.right, widths.bottom);
    const ParsedPaintStyle& parsed = parsed_paint_style(style);
    const Padding used = used_padding(node, parsed);
    const rhi::Rect content = inset(padding, used.left, used.top, used.right, used.bottom);
    geometry.boxes = {border, padding, content, border};
}

rendering::gpu::MaskCompositeOp composite_op(style::MaskComposite value) {
    switch (value) {
    case style::MaskComposite::Subtract:
        return rendering::gpu::MaskCompositeOp::Subtract;
    case style::MaskComposite::Intersect:
        return rendering::gpu::MaskCompositeOp::Intersect;
    case style::MaskComposite::Exclude:
        return rendering::gpu::MaskCompositeOp::Exclude;
    case style::MaskComposite::Add:
    default:
        return rendering::gpu::MaskCompositeOp::Add;
    }
}

// One mask layer's tiles, inside the `mask-origin` box and cut to the `mask-clip` box.
void emit_mask_layer(const style::BackgroundLayer& layer, std::size_t index,
                     const RoundedClip& clip, float opacity, PaintSink& sink, PaintStats& stats,
                     const MaskGeometry& geometry) {
    const bool luminance = geometry.modes.at_layer(index) == style::MaskMode::Luminance;
    const style::MaskBox origin = geometry.origins.at_layer(index);
    const MaskTiling tiling = compute_mask_tiles(
        geometry.boxes[static_cast<std::size_t>(origin)], geometry.sizes.at_layer(index),
        geometry.positions.at_layer(index), geometry.repeats.at_layer(index));
    // A zero-size tile or area paints nothing for this layer.
    if (tiling.count == 0) {
        return;
    }
    if (tiling.truncated) {
        ++stats.mask_layers_truncated;
    }
    // `mask-clip` is the painting area: a tile outside it is cut away, and `no-clip` keeps it.
    const style::MaskBox clip_box = geometry.clips.at_layer(index);
    const rhi::Rect& clip_rect = geometry.boxes[static_cast<std::size_t>(clip_box)];
    const bool clipped = clip_box != style::MaskBox::NoClip;
    if (clipped && (clip_rect.width <= 0.0f || clip_rect.height <= 0.0f)) {
        return;
    }
    const bool cut = clipped && !tiles_within(tiling, clip_rect);
    if (cut) {
        sink.push_clip(RoundedClip{clip_rect, 0.0f, 0.0f, 0.0f, 0.0f});
    }
    for (std::size_t tile = 0; tile < tiling.count; ++tile) {
        emit_gradient_layer(layer, tiling.tiles[tile], clip, opacity, luminance, sink, stats);
    }
    if (cut) {
        sink.pop_clip();
    }
}

// Walks a resolved layer list bottom to top and emits each gradient. Shared by the
// `background-image` paint and the `mask-image` paint (issue #617): the same grammar and the same
// draws, only the property read and the destination (the node's background, or a layer's mask
// target) differ. `geometry` is the mask's per-layer size/position/repeat/mode, null for a
// background.
void emit_layers(const style::BackgroundLayerList& list, const rhi::Rect& rect,
                 const RoundedClip& clip, float opacity, PaintSink& sink, PaintStats& stats,
                 const MaskGeometry* geometry = nullptr) {
    // CSS paints the LAST layer first and the FIRST layer on top (Backgrounds 3 section 2.1), so
    // the list is walked backwards. Each layer is a full-box fill, so a later (lower) layer is only
    // visible where the layers above it are translucent.
    for (std::size_t index = list.count; index-- > 0;) {
        const style::BackgroundLayer& layer = list.layers[index];
        const bool transparent = layer.kind == style::BackgroundLayerKind::None;
        if (geometry == nullptr) {
            if (!transparent) {
                emit_gradient_layer(layer, rect, clip, opacity, false, sink, stats);
            }
            continue;
        }
        // The bottom layer has nothing below it, so its operator is ignored (Chromium does the
        // same). A sink that cannot combine this layer drops it, so the mask only ever loses what
        // it could not express; a transparent layer still counts, because intersecting or
        // subtracting nothing empties what is below.
        const rendering::gpu::MaskCompositeOp op =
            index + 1 == list.count ? rendering::gpu::MaskCompositeOp::Add
                                    : composite_op(geometry->composites.at_layer(index));
        const bool adds = op == rendering::gpu::MaskCompositeOp::Add;
        if (transparent && (adds || op == rendering::gpu::MaskCompositeOp::Exclude)) {
            continue; // nothing is added and nothing is removed
        }
        if (!adds && !sink.begin_mask_layer(op)) {
            continue;
        }
        if (!transparent) {
            emit_mask_layer(layer, index, clip, opacity, sink, stats, *geometry);
        }
        if (!adds) {
            sink.end_mask_layer();
        }
    }
}

// A `url()` mask: the image's alpha, placed in the `mask-origin` box by the same size, position and
// repeat rules as a `url()` background, and cut to the `mask-clip` box. `mask-mode: luminance` is
// not applied to an image.
void emit_mask_url(std::string_view asset, PaintSink& sink, PaintStats& stats,
                   const MaskGeometry& geometry) {
    const rhi::Rect& area = geometry.boxes[static_cast<std::size_t>(geometry.origins.at_layer(0))];
    const style::MaskBox clip_box = geometry.clips.at_layer(0);
    const rhi::Rect& clip_rect = geometry.boxes[static_cast<std::size_t>(clip_box)];
    const bool clipped = clip_box != style::MaskBox::NoClip;
    if (area.width <= 0.0f || area.height <= 0.0f ||
        (clipped && (clip_rect.width <= 0.0f || clip_rect.height <= 0.0f))) {
        return;
    }
    if (clipped) {
        sink.push_clip(RoundedClip{clip_rect, 0.0f, 0.0f, 0.0f, 0.0f});
    }
    if (emit_url_image(asset, area, geometry.sizes.at_layer(0), geometry.positions.at_layer(0),
                       geometry.repeats.at_layer(0), 1.0f, sink, stats)) {
        ++stats.mask_layers_truncated;
    }
    if (clipped) {
        sink.pop_clip();
    }
}

} // namespace

void emit_background_layers(const style::BackgroundLayerList& list, const rhi::Rect& rect,
                            const RoundedClip& clip, float opacity, PaintSink& sink,
                            PaintStats& stats) {
    emit_layers(list, rect, clip, opacity, sink, stats);
}
bool has_mask_image(const style::ComputedStyle& style, BackgroundLayerCache* const cache) {
    const ParsedPaintStyle& parsed = parsed_paint_style(style);
    const auto paints_list = [](const style::BackgroundLayerList& typed) {
        return !typed.empty() &&
               std::any_of(typed.layers.begin(), typed.layers.begin() + typed.count,
                           [](const style::BackgroundLayer& layer) {
                               return layer.kind != style::BackgroundLayerKind::None;
                           });
    };
    if (const auto* overlay = style.paint_overlay(); overlay != nullptr && overlay->mask_image) {
        const bool result = paints_list(*overlay->mask_image);
        if (result) {
            mutable_parsed_paint_style(style).has_mask_image = true;
        }
        return result;
    }
    if (const auto* aggregate = style.aggregate(style::PropertyId::MaskImage)) {
        if (const auto* typed = std::get_if<style::BackgroundLayerList>(aggregate)) {
            const bool result = paints_list(*typed);
            if (result) {
                mutable_parsed_paint_style(style).has_mask_image = true;
            }
            return result;
        }
    }
    if (!parsed.mask_url.empty()) {
        return true;
    }
    if (!parsed.mask_image.has_value()) {
        return false; // undeclared (or empty): no `mask-image` participates at all
    }
    if (parsed.has_mask_image) {
        return true; // resolved by an earlier ask (this style is interned/shared)
    }
    // First ask for this style: resolve through the same text-keyed cache the
    // `background-image` path uses, so the parse is paid once per distinct value, then
    // store the verdict back - nodes sharing this style never re-ask, and a later
    // style change drops the derived block entirely. A null cache parses directly and
    // still stores the verdict, byte-identical to the pre-cache behaviour.
    const auto paints = [](const std::optional<style::BackgroundLayerList>& list) {
        return list.has_value() && !list->empty() &&
               std::any_of(list->layers.begin(), list->layers.begin() + list->count,
                           [](const style::BackgroundLayer& layer) {
                               return layer.kind != style::BackgroundLayerKind::None;
                           });
    };
    std::optional<style::BackgroundLayerList> direct;
    if (cache == nullptr) {
        if (const auto aggregate = style::aggregate_value_from_text(
                style::AggregateKind::BackgroundLayers, *parsed.mask_image)) {
            if (const auto* layers = std::get_if<style::BackgroundLayerList>(&*aggregate)) {
                direct = *layers;
            }
        }
    }
    const bool result =
        cache != nullptr ? paints(cache->get(*parsed.mask_image).parsed) : paints(direct);
    if (result) {
        mutable_parsed_paint_style(style).has_mask_image = true;
    }
    return result;
}

// The mask layer list for a paint with no cache in hand (a retained-layer miss on the
// null-cache path): one parse per call into the caller's storage, exactly the pre-cache
// behaviour. With a cache, this returns the cache's own entry and `storage` stays empty.
const style::BackgroundLayerList* mask_layers(const style::ComputedStyle& style,
                                              BackgroundLayerCache* const cache,
                                              std::optional<style::BackgroundLayerList>& storage) {
    if (const auto* overlay = style.paint_overlay(); overlay != nullptr && overlay->mask_image) {
        return overlay->mask_image->empty() ? nullptr : &*overlay->mask_image;
    }
    if (const auto* aggregate = style.aggregate(style::PropertyId::MaskImage)) {
        if (const auto* typed = std::get_if<style::BackgroundLayerList>(aggregate)) {
            return typed->empty() ? nullptr : typed;
        }
    }
    const ParsedPaintStyle& parsed = parsed_paint_style(style);
    if (!parsed.mask_image.has_value()) {
        return nullptr;
    }
    if (cache != nullptr) {
        const auto& value = cache->get(*parsed.mask_image);
        return value.parsed.has_value() && !value.parsed->empty() ? &*value.parsed : nullptr;
    }
    if (const auto aggregate = style::aggregate_value_from_text(
            style::AggregateKind::BackgroundLayers, *parsed.mask_image)) {
        if (const auto* layers = std::get_if<style::BackgroundLayerList>(&*aggregate)) {
            storage = *layers;
        }
    }
    return storage.has_value() && !storage->empty() ? &*storage : nullptr;
}

void paint_mask_image(const Node& node, const style::ComputedStyle& style, const rhi::Rect& rect,
                      PaintSink& sink, PaintStats& stats, BackgroundLayerCache* const cache) {
    if (rect.width <= 0.0f || rect.height <= 0.0f) {
        return;
    }
    // Same text-keyed cache as `background-image` (audit P8-O2): one parse per distinct
    // value, not one per masked node per frame. The pointer is consumed synchronously by
    // `emit_layers` below, before any other cache lookup - the same discipline
    // `resolve_layers` relies on.
    std::optional<style::BackgroundLayerList> storage;
    const style::SampledPaintValues* const overlay = style.paint_overlay();
    // A sampled (animated) gradient mask wins over the declared `url()`.
    const std::string_view url = overlay != nullptr && overlay->mask_image
                                     ? std::string_view{}
                                     : std::string_view{parsed_paint_style(style).mask_url};
    const style::BackgroundLayerList* const list =
        url.empty() ? mask_layers(style, cache, storage) : nullptr;
    if (list == nullptr && url.empty()) {
        return;
    }
    MaskGeometry geometry;
    const auto read = [&style, overlay](style::PropertyId id, style::AggregateKind kind,
                                        auto& out) {
        using List = std::decay_t<decltype(out)>;
        const List* typed_override = nullptr;
        if (overlay != nullptr) {
            if constexpr (std::is_same_v<List, style::LayerSizeList>) {
                if (id == style::PropertyId::MaskSize && overlay->background_size) {
                    typed_override = &*overlay->background_size;
                }
            } else if constexpr (std::is_same_v<List, style::LayerPositionList>) {
                if (id == style::PropertyId::MaskPosition && overlay->background_position) {
                    typed_override = &*overlay->background_position;
                }
            } else if constexpr (std::is_same_v<List, style::LayerRepeatList>) {
                if (id == style::PropertyId::MaskRepeat && overlay->background_repeat) {
                    typed_override = &*overlay->background_repeat;
                }
            }
        }
        if (typed_override != nullptr) {
            out = *typed_override;
            return;
        }
        if (const auto* aggregate = style.aggregate(id)) {
            if (const auto* typed = std::get_if<List>(aggregate)) {
                out = *typed;
                return;
            }
        }
        // Raw/hole fallback (`var()`, relative units, `calc()`): read the stored text without
        // deriving a typed view.
        const style::StyleValue text = style.keyword_or_raw(id);
        if (text != nullptr) {
            if (const auto parsed = style::aggregate_value_from_text(kind, *text)) {
                if (const auto* typed = std::get_if<List>(&*parsed)) {
                    out = *typed;
                }
            }
        }
    };
    read(style::PropertyId::MaskSize, style::AggregateKind::BackgroundSize, geometry.sizes);
    read(style::PropertyId::MaskPosition, style::AggregateKind::BackgroundPosition,
         geometry.positions);
    read(style::PropertyId::MaskRepeat, style::AggregateKind::BackgroundRepeat, geometry.repeats);
    read(style::PropertyId::MaskMode, style::AggregateKind::MaskMode, geometry.modes);
    read(style::PropertyId::MaskOrigin, style::AggregateKind::MaskOrigin, geometry.origins);
    read(style::PropertyId::MaskClip, style::AggregateKind::MaskClip, geometry.clips);
    read(style::PropertyId::MaskComposite, style::AggregateKind::MaskComposite,
         geometry.composites);
    resolve_mask_boxes(node, style, rect, geometry);
    // The mask areas are never rounded by border-radius, and the mask's own alpha is the whole
    // value, so there is no node opacity to fold in.
    if (list == nullptr) {
        emit_mask_url(url, sink, stats, geometry);
        return;
    }
    emit_layers(*list, rect, RoundedClip{rect, 0.0f, 0.0f, 0.0f, 0.0f}, 1.0f, sink, stats,
                &geometry);
}

} // namespace tessera::ui::paint::detail
