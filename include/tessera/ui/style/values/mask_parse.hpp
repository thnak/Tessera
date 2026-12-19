// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/foundation/value/mask_layers.hpp"
#include "tessera/ui/style/values/layer_geometry_parse.hpp"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace tessera::ui::style {

[[nodiscard]] inline std::optional<MaskSize> parse_mask_size(std::string_view text) {
    return parse_layer_size(text);
}
[[nodiscard]] inline std::optional<MaskPosition> parse_mask_position(std::string_view text) {
    return parse_layer_position(text);
}
[[nodiscard]] inline std::optional<MaskRepeat> parse_mask_repeat(std::string_view text) {
    return parse_layer_repeat(text);
}

// The mask-only value grammars.
[[nodiscard]] std::optional<MaskMode> parse_mask_mode(std::string_view text);
[[nodiscard]] std::optional<MaskComposite> parse_mask_composite(std::string_view text);
[[nodiscard]] std::optional<MaskBox> parse_mask_origin(std::string_view text);
[[nodiscard]] std::optional<MaskBox> parse_mask_clip(std::string_view text);

// The comma-separated lists. nullopt when any entry is outside the grammar, the list is empty, or
// it has more than `kMaxBackgroundLayers` entries.
[[nodiscard]] inline std::optional<MaskValueList<MaskSize>>
parse_mask_size_list(std::string_view text) {
    return parse_layer_size_list(text);
}
[[nodiscard]] inline std::optional<MaskValueList<MaskPosition>>
parse_mask_position_list(std::string_view text) {
    return parse_layer_position_list(text);
}
[[nodiscard]] inline std::optional<MaskValueList<MaskRepeat>>
parse_mask_repeat_list(std::string_view text) {
    return parse_layer_repeat_list(text);
}
[[nodiscard]] std::optional<MaskValueList<MaskMode>> parse_mask_mode_list(std::string_view text);
[[nodiscard]] std::optional<MaskValueList<MaskComposite>>
parse_mask_composite_list(std::string_view text);
[[nodiscard]] std::optional<MaskValueList<MaskBox>> parse_mask_origin_list(std::string_view text);
[[nodiscard]] std::optional<MaskValueList<MaskBox>> parse_mask_clip_list(std::string_view text);

} // namespace tessera::ui::style
