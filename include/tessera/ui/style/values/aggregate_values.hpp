// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/ui/style/color/color.hpp"
#include "tessera/ui/style/core/property_id.hpp"
#include "tessera/ui/style/core/typed_value.hpp"
#include "tessera/ui/style/values/backdrop_filter.hpp"
#include "tessera/ui/style/values/background_layers.hpp"
#include "tessera/ui/style/values/clip_path_values.hpp"
#include "tessera/ui/style/values/filter_value.hpp"
#include "tessera/ui/style/values/layer_geometry.hpp"
#include "tessera/ui/style/values/mask_layers.hpp"
#include "tessera/ui/style/values/transform.hpp"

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

    [[nodiscard]] bool operator==(const BoxShadowValue&) const = default;
};

struct BoxShadowListValue {
    std::array<BoxShadowValue, kMaxTypedBoxShadows> items{};
    std::size_t count = 0;

    [[nodiscard]] bool operator==(const BoxShadowListValue&) const = default;
};

struct TextShadowValue {
    float offset_x = 0.0f;
    float offset_y = 0.0f;
    float blur = 0.0f;
    ColorRgba color{};
    bool current_color = false;

    [[nodiscard]] bool operator==(const TextShadowValue&) const = default;
};

struct TextShadowListValue {
    std::array<TextShadowValue, kMaxTypedTextShadows> items{};
    std::size_t count = 0;

    [[nodiscard]] bool operator==(const TextShadowListValue&) const = default;
};

// `border-spacing`: one length for both axes or horizontal then vertical (ADR-085 slice 7f). The
// components keep their length units until layout resolves them against the element font size and
// viewport, so the layout table model reads a typed value with no text parse.
struct BorderSpacingValue {
    ComputedValue horizontal{};
    ComputedValue vertical{};
};

// `scrollbar-color`: the thumb then track colours (ADR-085 slice 7f). `auto` stays the keyword.
struct ScrollbarColorValue {
    ColorRgba thumb{};
    ColorRgba track{};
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
    // `border-spacing` and `scrollbar-color` (ADR-085 slice 7f), appended for the same reason.
    BorderSpacing,
    ScrollbarColor,
    // `clip-path` and the mask-only layer lists (ADR-085 slice 7 remainder), appended for the
    // same reason. Mask size/position/repeat share the background kinds (same value model).
    ClipPath,
    MaskMode,
    MaskOrigin,
    MaskClip,
    MaskComposite,
    // `object-position` (ADR-085 slice 7 remainder): one `<position>`, stored as the shared
    // layer-position model (fraction + px per axis).
    ObjectPosition,
};

// A class rather than an alias so a header that only names a pointer to one (`ComputedStyle`)
// forward-declares `struct AggregateValue;` and does not include every aggregate type.
struct AggregateValue
    : std::variant<std::monostate, BackgroundLayerList, BoxShadowListValue, TextShadowListValue,
                   Filter, BackdropFilter, TransformValue, TransformOriginValue, TranslateValue,
                   RotateValue, ScaleValue, LayerSizeList, LayerPositionList, LayerRepeatList,
                   BorderSpacingValue, ScrollbarColorValue, ClipPathValue, LayerValueList<MaskMode>,
                   LayerValueList<MaskBox>, LayerValueList<MaskComposite>> {
    using variant::variant;
    using variant::operator=;
};

// The aggregate family of a registered longhand, or `None` when the property is scalar/string.
[[nodiscard]] AggregateKind aggregate_kind_for(PropertyId property) noexcept;

// Parses `text` as the value of `kind`; nullopt for `none`, invalid text and holes (`var()`,
// `calc()`, relative units) so those keep the text fallback.
[[nodiscard]] std::optional<AggregateValue>
parse_aggregate_value(AggregateKind kind, std::string_view text, bool count = true);

[[nodiscard]] std::optional<BoxShadowListValue> parse_box_shadow_list(std::string_view text);
[[nodiscard]] std::optional<TextShadowListValue> parse_text_shadow_list(std::string_view text);

} // namespace tessera::ui::style
