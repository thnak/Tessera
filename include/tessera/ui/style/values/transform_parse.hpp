// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/foundation/value/transform_types.hpp"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace tessera::ui::style {

[[nodiscard]] std::optional<TransformValue> parse_transform_value(std::string_view transform,
                                                                  bool count = true);

[[nodiscard]] std::optional<TransformOriginValue>
parse_transform_origin_value(std::string_view origin, bool count = true);

[[nodiscard]] std::optional<TranslateValue> parse_translate_value(std::string_view value,
                                                                  bool count = true);

[[nodiscard]] std::optional<RotateValue> parse_rotate_value(std::string_view value);

[[nodiscard]] std::optional<ScaleValue> parse_scale_value(std::string_view value);

} // namespace tessera::ui::style
