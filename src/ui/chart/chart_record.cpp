// SPDX-License-Identifier: MIT
//
// The non-template half of chart_record.hpp: the name tables and the colour parser of the
// `Chart.tsx` options record (ADR-103). Pure and locale-free (ASCII only), so the same text maps to
// the same enum on every host.

#include "tessera/ui/chart/chart_record.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <utility>

namespace tessera::ui::chart {
namespace {

template<class Enum, std::size_t N>
std::optional<Enum> lookup(const std::array<std::pair<std::string_view, Enum>, N>& table,
                           std::string_view name) noexcept {
    for (const auto& [text, value] : table) {
        if (text == name) {
            return value;
        }
    }
    return std::nullopt;
}

int hex_digit(char c) noexcept {
    if (c >= '0' && c <= '9') {
        return c - '0';
    }
    if (c >= 'a' && c <= 'f') {
        return c - 'a' + 10;
    }
    if (c >= 'A' && c <= 'F') {
        return c - 'A' + 10;
    }
    return -1;
}

} // namespace

std::optional<rendering::path::Rgba8> chart_color_from_text(std::string_view text) noexcept {
    if (text.size() < 2 || text.front() != '#') {
        return std::nullopt;
    }
    text.remove_prefix(1);
    const std::size_t digits = text.size();
    if (digits != 3 && digits != 6 && digits != 8) {
        return std::nullopt;
    }
    std::array<int, 8> value{};
    for (std::size_t i = 0; i < digits; ++i) {
        value[i] = hex_digit(text[i]);
        if (value[i] < 0) {
            return std::nullopt;
        }
    }
    const auto byte = [&](std::size_t at) {
        return static_cast<std::uint8_t>(value[at] * 16 + value[at + 1]);
    };
    rendering::path::Rgba8 color;
    if (digits == 3) {
        color.r = static_cast<std::uint8_t>(value[0] * 17);
        color.g = static_cast<std::uint8_t>(value[1] * 17);
        color.b = static_cast<std::uint8_t>(value[2] * 17);
        color.a = 255;
        return color;
    }
    color.r = byte(0);
    color.g = byte(2);
    color.b = byte(4);
    color.a = digits == 8 ? byte(6) : static_cast<std::uint8_t>(255);
    return color;
}

std::optional<ChartStackType> chart_stack_type_from_name(std::string_view name) noexcept {
    static constexpr std::array<std::pair<std::string_view, ChartStackType>, 2> kNames{{
        {"normal", ChartStackType::Normal},
        {"100", ChartStackType::Full},
    }};
    return lookup(kNames, name);
}

std::optional<ChartCurve> chart_curve_from_name(std::string_view name) noexcept {
    static constexpr std::array<std::pair<std::string_view, ChartCurve>, 4> kNames{{
        {"straight", ChartCurve::Straight},
        {"smooth", ChartCurve::Smooth},
        {"monotoneCubic", ChartCurve::Monotone},
        {"stepline", ChartCurve::Stepline},
    }};
    return lookup(kNames, name);
}

std::optional<ChartMarkerShape> chart_marker_shape_from_name(std::string_view name) noexcept {
    static constexpr std::array<std::pair<std::string_view, ChartMarkerShape>, 5> kNames{{
        {"circle", ChartMarkerShape::Circle},
        {"square", ChartMarkerShape::Square},
        {"diamond", ChartMarkerShape::Diamond},
        {"triangle", ChartMarkerShape::Triangle},
        {"cross", ChartMarkerShape::Cross},
    }};
    return lookup(kNames, name);
}

std::optional<ChartLegendPosition> chart_legend_position_from_name(std::string_view name) noexcept {
    static constexpr std::array<std::pair<std::string_view, ChartLegendPosition>, 4> kNames{{
        {"top", ChartLegendPosition::Top},
        {"bottom", ChartLegendPosition::Bottom},
        {"left", ChartLegendPosition::Left},
        {"right", ChartLegendPosition::Right},
    }};
    return lookup(kNames, name);
}

std::optional<ChartFillType> chart_fill_type_from_name(std::string_view name) noexcept {
    static constexpr std::array<std::pair<std::string_view, ChartFillType>, 3> kNames{{
        {"solid", ChartFillType::Solid},
        {"gradient", ChartFillType::Gradient},
        {"pattern", ChartFillType::Pattern},
    }};
    return lookup(kNames, name);
}

std::optional<ChartThemeMode> chart_theme_mode_from_name(std::string_view name) noexcept {
    static constexpr std::array<std::pair<std::string_view, ChartThemeMode>, 2> kNames{{
        {"light", ChartThemeMode::Light},
        {"dark", ChartThemeMode::Dark},
    }};
    return lookup(kNames, name);
}

std::optional<ChartTextAlign> chart_text_align_from_name(std::string_view name) noexcept {
    static constexpr std::array<std::pair<std::string_view, ChartTextAlign>, 3> kNames{{
        {"left", ChartTextAlign::Left},
        {"center", ChartTextAlign::Center},
        {"right", ChartTextAlign::Right},
    }};
    return lookup(kNames, name);
}

} // namespace tessera::ui::chart
