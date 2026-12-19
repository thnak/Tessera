// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/foundation/value/layer_geometry.hpp"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace tessera::ui::style {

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

} // namespace tessera::ui::style
