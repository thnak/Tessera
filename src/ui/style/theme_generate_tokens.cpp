// SPDX-License-Identifier: MIT

// The Instrument design data: the tuning constants of the derivation, the status hues, the accent
// tonal scale, and the static (non-color) token table. They are split from the color derivation
// because they are design decisions rather than algorithm: they carry no contrast obligation of
// their own and change only with the design language, not with the seed.

#include "theme_generate_internal.hpp"

#include <array>
#include <string>
#include <string_view>

namespace tessera::ui::style::detail {
namespace {

struct StaticToken {
    std::string_view name;
    std::string_view light;
    std::string_view dark;
    std::string_view high_contrast;
};

// `--border-width` and `--focus-ring-width` grow in high contrast, the disabled opacity rises so a
// disabled control stays legible there, and the shadows and the backdrop are heavier on a dark
// surface so they stay visible; every other value is identical in all three variants.
constexpr std::array<StaticToken, 68> kStaticTokens{{
    {"--space-0-5", "2px", "2px", "2px"},
    {"--space-1", "4px", "4px", "4px"},
    {"--space-2", "8px", "8px", "8px"},
    {"--space-3", "12px", "12px", "12px"},
    {"--space-4", "16px", "16px", "16px"},
    {"--space-5", "20px", "20px", "20px"},
    {"--space-6", "24px", "24px", "24px"},
    {"--space-8", "32px", "32px", "32px"},
    {"--space-10", "40px", "40px", "40px"},
    {"--space-12", "48px", "48px", "48px"},
    {"--radius-sm", "2px", "2px", "2px"},
    {"--radius-md", "4px", "4px", "4px"},
    {"--radius-lg", "8px", "8px", "8px"},
    {"--radius-xl", "12px", "12px", "12px"},
    {"--border-width", "1px", "1px", "2px"},
    {"--focus-ring-width", "2px", "2px", "3px"},
    {"--focus-ring-offset", "2px", "2px", "2px"},
    {"--opacity-disabled", "0.4", "0.4", "0.5"},
    {"--font-sans", "\"IBM Plex Sans\", sans-serif", "\"IBM Plex Sans\", sans-serif",
     "\"IBM Plex Sans\", sans-serif"},
    {"--font-mono", "\"IBM Plex Mono\", monospace", "\"IBM Plex Mono\", monospace",
     "\"IBM Plex Mono\", monospace"},
    {"--font-weight-regular", "400", "400", "400"},
    {"--font-weight-semibold", "600", "600", "600"},
    {"--font-weight-bold", "700", "700", "700"},
    {"--font-size-label", "11px", "11px", "11px"},
    {"--font-size-body", "14px", "14px", "14px"},
    {"--font-size-title", "18px", "18px", "18px"},
    {"--font-size-kpi", "24px", "24px", "24px"},
    {"--font-size-display", "32px", "32px", "32px"},
    {"--line-height-label", "16px", "16px", "16px"},
    {"--line-height-body", "20px", "20px", "20px"},
    {"--line-height-title", "24px", "24px", "24px"},
    {"--line-height-kpi", "32px", "32px", "32px"},
    {"--line-height-display", "40px", "40px", "40px"},
    {"--motion-fast", "120ms", "120ms", "120ms"},
    {"--motion-normal", "200ms", "200ms", "200ms"},
    {"--motion-slow", "320ms", "320ms", "320ms"},
    {"--motion-easing-standard", "cubic-bezier(0.2, 0, 0, 1)", "cubic-bezier(0.2, 0, 0, 1)",
     "cubic-bezier(0.2, 0, 0, 1)"},
    {"--motion-easing-decelerate", "cubic-bezier(0, 0, 0.2, 1)", "cubic-bezier(0, 0, 0.2, 1)",
     "cubic-bezier(0, 0, 0.2, 1)"},
    {"--motion-easing-accelerate", "cubic-bezier(0.4, 0, 1, 1)", "cubic-bezier(0.4, 0, 1, 1)",
     "cubic-bezier(0.4, 0, 1, 1)"},
    {"--breakpoint-sm", "480px", "480px", "480px"},
    {"--breakpoint-md", "768px", "768px", "768px"},
    {"--breakpoint-lg", "1200px", "1200px", "1200px"},
    {"--shadow-floating-y", "4px", "4px", "4px"},
    {"--shadow-floating-blur", "12px", "12px", "12px"},
    {"--shadow-raised-y", "1px", "1px", "1px"},
    {"--shadow-raised-blur", "3px", "3px", "3px"},
    {"--shadow-raised-color", "rgba(0, 0, 0, 0.12)", "rgba(0, 0, 0, 0.35)", "rgba(0, 0, 0, 0.18)"},
    {"--backdrop-color", "rgba(0, 0, 0, 0.4)", "rgba(0, 0, 0, 0.6)", "rgba(0, 0, 0, 0.6)"},
    {"--z-dropdown", "100", "100", "100"},
    {"--z-overlay", "200", "200", "200"},
    {"--z-modal", "300", "300", "300"},
    {"--z-toast", "400", "400", "400"},
    {"--control-height", "32px", "32px", "32px"},
    {"--control-height-compact", "24px", "24px", "24px"},
    {"--control-padding-x", "12px", "12px", "12px"},
    {"--control-padding-x-compact", "8px", "8px", "8px"},
    {"--size-icon-sm", "16px", "16px", "16px"},
    {"--size-icon-md", "20px", "20px", "20px"},
    {"--size-icon-lg", "24px", "24px", "24px"},
    {"--size-checkbox", "18px", "18px", "18px"},
    {"--size-switch-width", "36px", "36px", "36px"},
    {"--size-switch-height", "20px", "20px", "20px"},
    {"--size-switch-thumb", "16px", "16px", "16px"},
    {"--size-slider-track", "4px", "4px", "4px"},
    {"--size-slider-thumb", "16px", "16px", "16px"},
    {"--size-app-bar", "48px", "48px", "48px"},
    {"--size-sidebar", "240px", "240px", "240px"},
    {"--size-status-bar", "24px", "24px", "24px"},
}};

std::string_view variant_value(const StaticToken& token, const ThemeVariantSpec& spec) {
    if (spec.high_contrast) {
        return token.high_contrast;
    }
    return spec.ink_on_fill.r < 0.5f ? token.dark : token.light;
}

// The accent tonal scale: eleven even lightness steps. Each step's chroma comes from the tuning
// profile, so the pale and dark ends do not flatten to grey against the sRGB boundary.
constexpr std::array<AccentScaleStep, 11> kAccentScale{{
    {50, 0.970},
    {100, 0.930},
    {200, 0.880},
    {300, 0.820},
    {400, 0.750},
    {500, 0.670},
    {600, 0.580},
    {700, 0.500},
    {800, 0.420},
    {900, 0.340},
    {950, 0.260},
}};

constexpr std::array<SemanticHue, 3> kSemanticHues{{
    {"danger", 25.0, 0.160},
    {"success", 148.0, 0.130},
    {"warning", 85.0, 0.140},
}};

} // namespace

const InstrumentTuning& instrument_tuning() {
    static constexpr InstrumentTuning tuning{};
    return tuning;
}

std::span<const SemanticHue> instrument_semantic_hues() {
    return kSemanticHues;
}

std::span<const AccentScaleStep> instrument_scale_steps() {
    return kAccentScale;
}

void append_static_tokens(Theme& theme, const ThemeVariantSpec& spec) {
    for (const StaticToken& token : kStaticTokens) {
        theme.tokens.push_back(
            ThemeToken{std::string(token.name), std::string(variant_value(token, spec))});
    }
    theme.tokens.push_back(ThemeToken{
        "--shadow-floating-color",
        spec.high_contrast
            ? "rgba(0, 0, 0, 0.18)"
            : (spec.ink_on_fill.r < 0.5f ? "rgba(0, 0, 0, 0.45)" : "rgba(0, 0, 0, 0.18)")});
}

} // namespace tessera::ui::style::detail
