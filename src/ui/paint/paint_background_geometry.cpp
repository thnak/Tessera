// SPDX-License-Identifier: MIT

#include "paint_background_geometry.hpp"
#include "paint_gradient.hpp"
#include "paint_mask_tiles.hpp"

#include <type_traits>
#include <variant>

namespace tessera::ui::paint::detail {
namespace {

template<typename T, typename IsInitial> bool all_initial(const T& list, IsInitial is_initial) {
    for (std::size_t index = 0; index < list.count; ++index) {
        if (!is_initial(list.values[index])) {
            return false;
        }
    }
    return true;
}

// Keeps `out` empty when every entry is the initial value: the common no-geometry node then pays
// only three comparisons and paint's fast path has nothing to copy or tile.
template<typename T, typename Parse, typename IsInitial>
void read_geometry(const style::ComputedStyle& style, style::PropertyId property, T& out,
                   Parse parse, IsInitial is_initial) {
    const auto keep = [&out, &is_initial](const T& list) {
        if (!all_initial(list, is_initial)) {
            out = list;
        }
    };
    if (const auto* overlay = style.paint_overlay()) {
        const T* over = nullptr;
        if constexpr (std::is_same_v<T, style::LayerSizeList>) {
            if (overlay->background_size) {
                over = &*overlay->background_size;
            }
        } else if constexpr (std::is_same_v<T, style::LayerPositionList>) {
            if (overlay->background_position) {
                over = &*overlay->background_position;
            }
        } else if constexpr (std::is_same_v<T, style::LayerRepeatList>) {
            if (overlay->background_repeat) {
                over = &*overlay->background_repeat;
            }
        }
        if (over != nullptr) {
            keep(*over);
            return;
        }
    }
    if (const auto* aggregate = style.aggregate(property)) {
        if (const auto* typed = std::get_if<T>(aggregate)) {
            keep(*typed);
            return;
        }
    }
    const auto text = style.keyword_or_raw(property);
    if (text == nullptr) {
        return;
    }
    if (const auto parsed = parse(*text)) {
        keep(*parsed);
    }
}

} // namespace

BackgroundGeometry resolve_background_geometry(const style::ComputedStyle& style) {
    BackgroundGeometry geometry;
    read_geometry(style, style::PropertyId::BackgroundSize, geometry.sizes,
                  style::parse_layer_size_list, style::is_initial_layer_size);
    read_geometry(style, style::PropertyId::BackgroundPosition, geometry.positions,
                  style::parse_layer_position_list, style::is_initial_layer_position);
    read_geometry(style, style::PropertyId::BackgroundRepeat, geometry.repeats,
                  style::parse_layer_repeat_list, style::is_initial_layer_repeat);
    return geometry;
}

bool is_initial_background_geometry(const BackgroundGeometry& geometry) noexcept {
    return geometry.sizes.count == 0 && geometry.positions.count == 0 &&
           geometry.repeats.count == 0;
}

void emit_background_layers_tiled(const style::BackgroundLayerList& list,
                                  const BackgroundGeometry& geometry, const rhi::Rect& rect,
                                  const RoundedClip& clip, float opacity, PaintSink& sink,
                                  PaintStats& stats) {
    for (std::size_t index = list.count; index-- > 0;) {
        const style::BackgroundLayer& layer = list.layers[index];
        if (layer.kind == style::BackgroundLayerKind::None) {
            continue;
        }
        const MaskTiling tiling = compute_mask_tiles(rect, geometry.sizes.at_layer(index),
                                                     geometry.positions.at_layer(index),
                                                     geometry.repeats.at_layer(index));
        if (tiling.count == 0) {
            continue;
        }
        if (tiling.truncated) {
            ++stats.background_layers_truncated;
        }
        const bool cut = !tiles_within(tiling, rect);
        if (cut) {
            sink.push_clip(RoundedClip{rect, 0.0f, 0.0f, 0.0f, 0.0f});
        }
        for (std::size_t tile = 0; tile < tiling.count; ++tile) {
            emit_gradient_layer(layer, tiling.tiles[tile], clip, opacity, false, sink, stats);
        }
        if (cut) {
            sink.pop_clip();
        }
    }
}

} // namespace tessera::ui::paint::detail
