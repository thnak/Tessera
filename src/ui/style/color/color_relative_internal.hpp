// SPDX-License-Identifier: MIT

#pragma once

#include "color_space_convert.hpp"

#include <optional>
#include <string>
#include <string_view>

// Channel binding + calc()-body substitution shared by the relative-colour evaluator.
// Internal to the style library.
namespace tessera::ui::style::detail {

struct ChannelBinding {
    std::string_view name;
    std::size_t index; // 3 is alpha, which every function shares
};

[[nodiscard]] std::optional<ChannelBinding> binding_for(std::string_view function,
                                                        std::string_view token);
[[nodiscard]] bool is_channel_word(std::string_view token);
[[nodiscard]] std::string plain_number(double value);
[[nodiscard]] std::string angle_text(double degrees);
[[nodiscard]] std::string substitute_keywords(std::string_view body, std::string_view function,
                                              const SpaceChannels& origin, bool hue_slot,
                                              double full_percent);

} // namespace tessera::ui::style::detail
