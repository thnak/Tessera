// SPDX-License-Identifier: MIT

#include "tessera/detail/text_util.hpp"
#include "tessera/foundation/value/blend_mode.hpp"

#include <array>
#include <string_view>

namespace tessera::ui::style {
namespace {

using tessera::detail::lower;
using tessera::detail::trim;

// One row per `BlendMode` enumerator, in declaration order: the keyword the enumerator parses from
// and prints back to. A test pins the table's size to the enum, so adding a mode in one place only
// is a compile error in the other.
struct BlendModeRow {
    BlendMode mode;
    std::string_view keyword;
};

constexpr std::array<BlendModeRow, 17> kRows = {{
    {BlendMode::Normal, "normal"},
    {BlendMode::Multiply, "multiply"},
    {BlendMode::Screen, "screen"},
    {BlendMode::Overlay, "overlay"},
    {BlendMode::Darken, "darken"},
    {BlendMode::Lighten, "lighten"},
    {BlendMode::ColorDodge, "color-dodge"},
    {BlendMode::ColorBurn, "color-burn"},
    {BlendMode::HardLight, "hard-light"},
    {BlendMode::SoftLight, "soft-light"},
    {BlendMode::Difference, "difference"},
    {BlendMode::Exclusion, "exclusion"},
    {BlendMode::Plus, "plus"},
    {BlendMode::Hue, "hue"},
    {BlendMode::Saturation, "saturation"},
    {BlendMode::Color, "color"},
    {BlendMode::Luminosity, "luminosity"},
}};

static_assert(static_cast<unsigned>(BlendMode::Luminosity) + 1u == kRows.size(),
              "one keyword row per blend mode");

} // namespace

const char* blend_mode_keyword(BlendMode mode) noexcept {
    for (const BlendModeRow& row : kRows) {
        if (row.mode == mode) {
            return row.keyword.data();
        }
    }
    return "normal";
}

BlendMode parse_blend_mode(std::string_view value) noexcept {
    const std::string lowered = lower(trim(value));
    for (const BlendModeRow& row : kRows) {
        if (lowered == row.keyword) {
            return row.mode;
        }
    }
    return BlendMode::Normal;
}

bool is_supported_blend_mode(std::string_view value) noexcept {
    const std::string_view token = trim(value);
    if (token.empty() || token.find_first_of(" \t\r\n\f") != std::string_view::npos) {
        return false;
    }
    const std::string lowered = lower(token);
    for (const BlendModeRow& row : kRows) {
        if (lowered == row.keyword) {
            return true;
        }
    }
    return false;
}

} // namespace tessera::ui::style
