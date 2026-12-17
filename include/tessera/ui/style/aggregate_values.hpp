// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/ui/style/backdrop_filter.hpp"
#include "tessera/ui/style/background_layers.hpp"
#include "tessera/ui/style/color.hpp"
#include "tessera/ui/style/filter_value.hpp"
#include "tessera/ui/style/layer_geometry.hpp"
#include "tessera/ui/style/property_id.hpp"
#include "tessera/ui/style/transform.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string_view>
#include <variant>

// The prepared aggregate values (ADR-085 slice 5): the properties that are not scalars -
// background/mask layer lists, box/text shadows, filters and the transform family - are parsed
// once at prepare and stored in a shared `AggregateTable`; `ComputedValue::Ref` indexes it.
namespace tessera::ui::style {

inline constexpr std::size_t kMaxTypedBoxShadows = 4;
inline constexpr std::size_t kMaxTypedTextShadows = 4;

// `box-shadow` and `text-shadow` entries, with `current_color` left unresolved until paint has
// the element's colour.
struct BoxShadowValue {
    float offset_x = 0.0f;
    float offset_y = 0.0f;
    float blur = 0.0f;
    float spread = 0.0f;
    ColorRgba color{};
    bool current_color = false;
    bool inset = false;
};

struct BoxShadowListValue {
    std::array<BoxShadowValue, kMaxTypedBoxShadows> items{};
    std::size_t count = 0;
};

struct TextShadowValue {
    float offset_x = 0.0f;
    float offset_y = 0.0f;
    float blur = 0.0f;
    ColorRgba color{};
    bool current_color = false;
};

struct TextShadowListValue {
    std::array<TextShadowValue, kMaxTypedTextShadows> items{};
    std::size_t count = 0;
};

enum class AggregateKind : std::uint8_t {
    None,
    BackgroundLayers,
    BoxShadows,
    TextShadows,
    Filter,
    BackdropFilter,
    Transform,
    TransformOrigin,
    Translate,
    Rotate,
    Scale,
    // Per-layer `background-size`/`-position`/`-repeat` lists (issue #1883 slice 5), the same
    // shared geometry model the mask side parses (layer_geometry.hpp). Appended so the existing
    // kinds keep their serialized values.
    BackgroundSize,
    BackgroundPosition,
    BackgroundRepeat,
};

using AggregateValue =
    std::variant<std::monostate, BackgroundLayerList, BoxShadowListValue, TextShadowListValue,
                 Filter, BackdropFilter, TransformValue, TransformOriginValue, TranslateValue,
                 RotateValue, ScaleValue, LayerSizeList, LayerPositionList, LayerRepeatList>;

// The aggregate family of a registered longhand, or `None` when the property is scalar/string.
[[nodiscard]] AggregateKind aggregate_kind_for(PropertyId property) noexcept;

// Parses `text` as the value of `kind`; nullopt for `none`, invalid text and holes (`var()`,
// `calc()`, relative units) so those keep the text fallback.
[[nodiscard]] std::optional<AggregateValue>
parse_aggregate_value(AggregateKind kind, std::string_view text, bool count = true);

[[nodiscard]] std::optional<BoxShadowListValue> parse_box_shadow_list(std::string_view text);
[[nodiscard]] std::optional<TextShadowListValue> parse_text_shadow_list(std::string_view text);

} // namespace tessera::ui::style
