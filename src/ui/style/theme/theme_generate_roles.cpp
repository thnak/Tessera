// SPDX-License-Identifier: MIT

// The roles Instrument derives from the roles it has already solved (issue #618): interaction
// states of a fill, neutral state surfaces, subtle status backgrounds and the data palette. Each is
// solved against the same contrast table as the primary roles (contrast.hpp), so a theme cannot
// carry a hover color its own ink cannot be read on.
//
// A fill state moves the fill's OKLCH lightness *away from its ink*: a white-ink fill gets darker,
// a black-ink fill gets lighter. That direction only ever raises the ink contrast and the contrast
// against the surfaces, so a state never has to trade one floor for another, and the change is
// visible on a primary or danger button where an opacity change is not.

#include "tessera/ui/style/color/color_oklch.hpp"
#include "tessera/ui/style/theme/contrast.hpp"
#include "theme_generate_internal.hpp"

#include <array>
#include <optional>
#include <string>
#include <utility>

namespace tessera::ui::style::detail {
namespace {

constexpr double kHoverStep = 0.040;
constexpr double kPressedStep = 0.080;
constexpr double kSubtleOffset = 0.050;   // surface lightness offset of a subtle background
constexpr double kSelectedOffset = 0.100; // and of the selected surface
constexpr double kSubtleChroma = 0.035;
constexpr double kSelectedChroma = 0.050;
constexpr double kDataChroma = 0.120;

constexpr std::array<double, 8> kDataHues{255.0, 55.0, 150.0, 330.0, 200.0, 100.0, 295.0, 20.0};

void add(Theme& theme, const std::string& name, const ColorRgba& color) {
    theme.tokens.push_back(ThemeToken{name, to_hex(color)});
}

std::string failure(const std::string& token, const std::string& theme_id) {
    return "no lightness reaches the contrast floor of `" + token + "` in theme `" + theme_id + "`";
}

} // namespace

std::span<const double> instrument_data_hues() {
    return kDataHues;
}

std::string append_derived_roles(Theme& theme, const DerivedRoleInput& in) {
    const ThemeVariantSpec& spec = in.spec;
    const SolveSurfaces& surfaces = in.surfaces;
    const double margin = instrument_tuning().contrast_margin;
    const bool ink_is_light = spec.ink_on_fill.r >= 0.5f;
    // Toward the ink of the page: darker on a light surface, lighter on a dark one.
    const double toward_text = spec.on_surface_lightness < spec.surface ? -1.0 : 1.0;

    // 1. Hover and pressed fills.
    const auto fill_ok = [&](const ColorRgba& c) {
        return contrast_ratio(spec.ink_on_fill, c) >= surfaces.text_floor &&
               clears_surfaces(c, surfaces, surfaces.indicator_floor);
    };
    const auto fill_states = [&](const std::string& role, const ColorRgba& fill) {
        const OklchColor base = to_oklch(fill);
        const double away = ink_is_light ? -1.0 : 1.0;
        for (const auto& [suffix, step] :
             {std::pair<const char*, double>{"-hover", kHoverStep},
              std::pair<const char*, double>{"-pressed", kPressedStep}}) {
            const std::optional<ColorRgba> state =
                solve_lightness(base.lightness + away * step, base.chroma, base.hue, fill_ok);
            if (!state) {
                return failure("--" + role + suffix, theme.id);
            }
            add(theme, "--" + role + suffix, *state);
        }
        return std::string();
    };
    if (std::string message = fill_states("accent", in.accent); !message.empty()) {
        return message;
    }
    for (std::size_t i = 0; i < in.semantic.size(); ++i) {
        if (std::string message =
                fill_states(std::string(in.semantic_hues[i].role), in.semantic[i]);
            !message.empty()) {
            return message;
        }
    }

    // 2. Neutral hover, pressed and selected surfaces: the page ink must stay readable on them.
    const auto text_on = [&](const ColorRgba& c) {
        return contrast_ratio(in.on_surface, c) >= surfaces.text_floor * margin;
    };
    const auto neutral = [&](const char* name, double offset, double chroma, double hue) {
        const std::optional<ColorRgba> c =
            solve_lightness(spec.surface + toward_text * offset, chroma, hue, text_on);
        if (!c) {
            return failure(name, theme.id);
        }
        add(theme, name, *c);
        return std::string();
    };
    if (std::string m = neutral("--surface-hover", kHoverStep + 0.010, spec.neutral_chroma, in.hue);
        !m.empty()) {
        return m;
    }
    if (std::string m =
            neutral("--surface-pressed", kPressedStep + 0.020, spec.neutral_chroma, in.hue);
        !m.empty()) {
        return m;
    }
    if (std::string m = neutral("--surface-selected", kSelectedOffset, kSelectedChroma, in.hue);
        !m.empty()) {
        return m;
    }

    // 3. Subtle backgrounds and the role-colored text on them.
    const auto subtle = [&](const std::string& role, double chroma, double hue) {
        const std::optional<ColorRgba> bg = solve_lightness(
            spec.surface + toward_text * kSubtleOffset, kSubtleChroma, hue, text_on);
        if (!bg) {
            return failure("--" + role + "-subtle", theme.id);
        }
        const std::optional<ColorRgba> ink =
            solve_lightness(spec.muted_lightness, chroma, hue, [&](const ColorRgba& c) {
                return contrast_ratio(c, *bg) >= surfaces.text_floor * margin;
            });
        if (!ink) {
            return failure("--on-" + role + "-subtle", theme.id);
        }
        add(theme, "--" + role + "-subtle", *bg);
        add(theme, "--on-" + role + "-subtle", *ink);
        return std::string();
    };
    if (std::string m = subtle("accent", in.accent_chroma, in.hue); !m.empty()) {
        return m;
    }
    for (const SemanticHue& entry : in.semantic_hues) {
        if (std::string m = subtle(std::string(entry.role), entry.chroma, entry.hue); !m.empty()) {
            return m;
        }
    }

    // 4. Data palette: a graphical object needs the non-text floor on every surface.
    for (std::size_t i = 0; i < kDataHues.size(); ++i) {
        const std::string name = "--data-" + std::to_string(i + 1);
        const std::optional<ColorRgba> c = solve_lightness(
            spec.semantic_lightness, kDataChroma, kDataHues[i], [&](const ColorRgba& color) {
                return clears_surfaces(color, surfaces, surfaces.indicator_floor);
            });
        if (!c) {
            return failure(name, theme.id);
        }
        add(theme, name, *c);
    }
    return {};
}

} // namespace tessera::ui::style::detail
