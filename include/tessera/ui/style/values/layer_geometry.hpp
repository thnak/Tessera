// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/ui/style/values/background_layers.hpp"

#include <array>
#include <cstddef>
#include <optional>
#include <string_view>

// The per-layer geometry shared by `background-size`/`-position`/`-repeat` and
// `mask-size`/`-position`/`-repeat` (issue #617, issue #1883 slice 5). CSS Backgrounds 3 sections
// 3.3 to 3.9 define the grammar and the mask spec reuses it, so both properties parse and tile
// through this one model.
//
// A value is a comma-separated list that lines up with the image layers; a shorter list repeats
// cyclically (index modulo list length), and an absent list means the initial value on every
// layer. Lengths are px and percentages only (no em/rem/calc), because paint resolves them against
// a box with no font size. Gradients have no intrinsic size, so `auto`, `cover` and `contain` all
// resolve to the positioning area per CSS Images 3 section 5.
namespace tessera::ui::style {

enum class LayerRepeatKind : unsigned char { Repeat, Space, Round, NoRepeat };

// One axis of a layer size: `auto`, a px length or a percentage of the positioning area.
struct LayerLength {
    enum class Kind : unsigned char { Auto, Px, Percent };
    Kind kind = Kind::Auto;
    float value = 0.0f;

    [[nodiscard]] bool operator==(const LayerLength&) const = default;
};

struct LayerSize {
    bool cover = false;
    bool contain = false;
    LayerLength width;
    LayerLength height;

    [[nodiscard]] bool operator==(const LayerSize&) const = default;
};

// An offset along one axis: `(area - tile) * fraction + px`. `right 10px` is fraction 1, px -10.
struct LayerPositionAxis {
    float fraction = 0.0f;
    float px = 0.0f;

    [[nodiscard]] bool operator==(const LayerPositionAxis&) const = default;
};

// The default is `0% 0%`, the CSS initial `background-position`/`mask-position`.
struct LayerPosition {
    LayerPositionAxis x;
    LayerPositionAxis y;

    [[nodiscard]] bool operator==(const LayerPosition&) const = default;
};

struct LayerRepeat {
    LayerRepeatKind x = LayerRepeatKind::Repeat;
    LayerRepeatKind y = LayerRepeatKind::Repeat;

    [[nodiscard]] bool operator==(const LayerRepeat&) const = default;
};

// A fixed-size list, so parsing stays allocation-free like the layer list.
template<typename T> struct LayerValueList {
    std::array<T, kMaxBackgroundLayers> values{};
    std::size_t count = 0;

    // CSS repeats a short list cyclically to match the image list; an empty list is the initial.
    [[nodiscard]] T at_layer(std::size_t layer) const {
        return count == 0 ? T{} : values[layer % count];
    }
    [[nodiscard]] bool operator==(const LayerValueList&) const = default;
};

using LayerSizeList = LayerValueList<LayerSize>;
using LayerPositionList = LayerValueList<LayerPosition>;
using LayerRepeatList = LayerValueList<LayerRepeat>;

// One layer's value. Each returns nullopt outside the grammar.
//   size:     auto | cover | contain | <len-pct> [<len-pct> | auto]
//   position: 1 to 4 values: keywords (left/right/top/bottom/center), lengths and percentages,
//             including the `right 10px bottom 20px` edge-offset form
//   repeat:   repeat-x | repeat-y | [repeat | space | round | no-repeat]{1,2}
[[nodiscard]] std::optional<LayerSize> parse_layer_size(std::string_view text);
[[nodiscard]] std::optional<LayerPosition> parse_layer_position(std::string_view text);
[[nodiscard]] std::optional<LayerRepeat> parse_layer_repeat(std::string_view text);

// The comma-separated lists. nullopt when any entry is outside the grammar, the list is empty, or
// it has more than `kMaxBackgroundLayers` entries.
[[nodiscard]] std::optional<LayerSizeList> parse_layer_size_list(std::string_view text);
[[nodiscard]] std::optional<LayerPositionList> parse_layer_position_list(std::string_view text);
[[nodiscard]] std::optional<LayerRepeatList> parse_layer_repeat_list(std::string_view text);

// The initial values: `auto`, `0% 0%`, `repeat`.
[[nodiscard]] bool is_initial_layer_size(const LayerSize& size) noexcept;
[[nodiscard]] bool is_initial_layer_position(const LayerPosition& position) noexcept;
[[nodiscard]] bool is_initial_layer_repeat(const LayerRepeat& repeat) noexcept;

} // namespace tessera::ui::style
