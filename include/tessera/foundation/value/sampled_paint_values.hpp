// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/foundation/value/aggregate_values.hpp"
#include "tessera/foundation/value/backdrop_filter.hpp"
#include "tessera/foundation/value/background_layers.hpp"
#include "tessera/foundation/value/clip_path_values.hpp"
#include "tessera/foundation/value/filter_value.hpp"
#include "tessera/foundation/value/layer_geometry.hpp"
#include "tessera/foundation/value/path_data_value.hpp"

#include <optional>
#include <string>

// The typed paint-only values one animation tick hands the paint pass (ADR-085 slice 7). Each
// engaged optional means the property is sampled this tick; an empty aggregate (`box-shadow: none`
// or a zero-count list, `clip-path: none`) clears the authoritative value. Values are kept typed
// from the keyframe sampler through interpolation and the paint overlay, so a steady animated
// frame never parses CSS text.
namespace tessera::ui::style {

struct SampledPaintValues {
    std::optional<BoxShadowListValue> box_shadow;
    std::optional<TextShadowListValue> text_shadow;
    std::optional<ClipPathValue> clip_path;
    std::optional<BackgroundLayerList> background_image;
    std::optional<LayerSizeList> background_size;
    std::optional<LayerPositionList> background_position;
    std::optional<LayerRepeatList> background_repeat;
    std::optional<Filter> filter;
    std::optional<BackdropFilter> backdrop_filter;
    std::optional<BackgroundLayerList> mask_image;
    // The CSS `d` morph (issue #1322). Present on a steady animated frame so paint reads the
    // blended commands directly instead of re-parsing text.
    std::optional<PathDataValue> path_data;

    [[nodiscard]] bool empty() const noexcept {
        return !box_shadow && !text_shadow && !clip_path && !background_image && !background_size &&
               !background_position && !background_repeat && !filter && !backdrop_filter &&
               !mask_image && !path_data;
    }
};

// The raw-text fallback for an untyped hole (`var()`, a relative unit, `calc()`) that the typed
// aggregate grammar cannot hold. Only engaged when a genuinely untyped value was sampled; typed
// steady frames leave it empty.
struct SampledRawPaintValues {
    std::optional<std::string> box_shadow;
    std::optional<std::string> text_shadow;
    std::optional<std::string> clip_path;
    std::optional<std::string> background_image;
    std::optional<std::string> background_size;
    std::optional<std::string> background_position;
    std::optional<std::string> background_repeat;
    std::optional<std::string> filter;
    std::optional<std::string> backdrop_filter;
    std::optional<std::string> mask_image;
    // An untyped `d` (a `var()` hole or an unsupported form); paint parses it at draw time.
    std::optional<std::string> path_data;

    [[nodiscard]] bool empty() const noexcept {
        return !box_shadow && !text_shadow && !clip_path && !background_image && !background_size &&
               !background_position && !background_repeat && !filter && !backdrop_filter &&
               !mask_image && !path_data;
    }
};

} // namespace tessera::ui::style
