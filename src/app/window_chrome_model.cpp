// SPDX-License-Identifier: MIT
//
// The platform-neutral half of docs/specs/window-chrome-v1.md: the reserved-token resolution
// (section 3), the startup manifest record (section 3.3), the platform decision for
// `window.titleBar` (section 9) and the caption geometry of the framework title bar (section 8.1).

#include "tessera/app/window_chrome.hpp"
#include "tessera/foundation/value/typed_print.hpp"
#include "tessera/foundation/value/typed_tables.hpp"
#include "tessera/ui/style/values/typed_parse.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <string>
#include <utility>

namespace tessera::app {
namespace {

constexpr ChromeRecord kBuiltinChrome{};

std::string_view trim(std::string_view text) {
    while (!text.empty() && std::isspace(static_cast<unsigned char>(text.front())) != 0) {
        text.remove_prefix(1);
    }
    while (!text.empty() && std::isspace(static_cast<unsigned char>(text.back())) != 0) {
        text.remove_suffix(1);
    }
    return text;
}

std::string lower(std::string_view text) {
    std::string out(text);
    for (char& c : out) {
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    }
    return out;
}

bool starts_with(const std::string& text, std::string_view prefix) {
    return text.starts_with(prefix);
}

std::uint8_t to_byte(float channel) noexcept {
    return static_cast<std::uint8_t>(std::lround(std::clamp(channel, 0.0F, 1.0F) * 255.0F));
}

float linear(std::uint8_t channel) noexcept {
    const float c = static_cast<float>(channel) / 255.0F;
    return c <= 0.04045F ? c / 12.92F : std::pow((c + 0.055F) / 1.055F, 2.4F);
}

std::string hex(hal::ChromeColor color) {
    char buffer[8];
    std::snprintf(buffer, sizeof(buffer), "#%02x%02x%02x", color.r, color.g, color.b);
    return buffer;
}

// A token that is present but not a plain colour is a build error; an absent one is not.
void resolve_token(std::optional<std::string_view> value, std::string_view name,
                   hal::ChromeColor builtin, hal::ChromeColor& out,
                   std::vector<ChromeDiagnostic>& diagnostics) {
    out = builtin;
    if (!value.has_value()) {
        return;
    }
    if (const auto parsed = parse_chrome_color(*value); parsed.has_value()) {
        out = *parsed;
        return;
    }
    diagnostics.push_back(
        {std::string(kChromeThemeValueCode),
         std::string(name) +
             " must be a plain opaque colour literal (named, #hex, rgb(), hsl()); `" +
             std::string(trim(*value)) + "` is not",
         true});
}

std::string json_escape(std::string_view text) {
    std::string out;
    for (const char c : text) {
        switch (c) {
        case '"':
            out += "\\\"";
            break;
        case '\\':
            out += "\\\\";
            break;
        case '\n':
            out += "\\n";
            break;
        case '\r':
            out += "\\r";
            break;
        case '\t':
            out += "\\t";
            break;
        default:
            if (static_cast<unsigned char>(c) < 0x20) {
                char buffer[8];
                std::snprintf(buffer, sizeof(buffer), "\\u%04x", static_cast<unsigned>(c));
                out += buffer;
            } else {
                out += c;
            }
        }
    }
    return out;
}

} // namespace

bool ChromeResolution::has_error() const noexcept {
    return std::ranges::any_of(diagnostics, [](const ChromeDiagnostic& d) { return d.error; });
}

std::optional<hal::ChromeColor> parse_chrome_color(std::string_view text) {
    const std::string value = lower(trim(text));
    if (value.empty() || value == "transparent" || value == "currentcolor") {
        return std::nullopt;
    }
    // The allowed forms are spelled out: anything that has to be resolved against a scope or a
    // theme (var, calc, light-dark, color-mix) cannot be read outside the render tree.
    const bool hex_form = value.front() == '#';
    const bool function_form = starts_with(value, "rgb(") || starts_with(value, "rgba(") ||
                               starts_with(value, "hsl(") || starts_with(value, "hsla(");
    const bool name_form = value.find('(') == std::string::npos &&
                           std::ranges::all_of(value, [](char c) { return std::isalpha(c) != 0; });
    if (!hex_form && !function_form && !name_form) {
        return std::nullopt;
    }
    if (value.find("var(") != std::string::npos || value.find("calc(") != std::string::npos) {
        return std::nullopt;
    }
    // Text input crosses into the typed model at this boundary once (ADR-085 slice 7f): the
    // inline colour parser validates and stores the value, then the opaque bytes are read back.
    const auto typed = ui::style::parse_inline_typed_value(ui::style::PropertyId::Color, value);
    if (!typed || typed->tag != ui::style::ValueTag::InlineColor) {
        return std::nullopt;
    }
    const ui::style::ColorRgba parsed = ui::style::inline_typed_tables().colors.at(typed->payload);
    if (parsed.a < 0.999F) {
        return std::nullopt;
    }
    return hal::ChromeColor{to_byte(parsed.r), to_byte(parsed.g), to_byte(parsed.b)};
}

bool chrome_background_is_dark(hal::ChromeColor background) noexcept {
    const float luminance = 0.2126F * linear(background.r) + 0.7152F * linear(background.g) +
                            0.0722F * linear(background.b);
    return luminance < 0.179F;
}

ChromeResolution resolve_chrome_record(std::optional<std::string_view> background,
                                       std::optional<std::string_view> foreground,
                                       WindowAppearance appearance) {
    ChromeResolution result;
    resolve_token(background, ui::style::kChromeBackgroundToken, kBuiltinChrome.background,
                  result.record.background, result.diagnostics);
    resolve_token(foreground, ui::style::kChromeForegroundToken, kBuiltinChrome.foreground,
                  result.record.foreground, result.diagnostics);
    if (background.has_value() != foreground.has_value()) {
        const std::string_view defined = background.has_value() ? ui::style::kChromeBackgroundToken
                                                                : ui::style::kChromeForegroundToken;
        const std::string_view missing = background.has_value() ? ui::style::kChromeForegroundToken
                                                                : ui::style::kChromeBackgroundToken;
        result.diagnostics.push_back({std::string(kThemeTokenMissingCode),
                                      "the theme defines " + std::string(defined) + " but not " +
                                          std::string(missing) +
                                          "; the built-in value is used for it",
                                      false});
    }
    switch (appearance) {
    case WindowAppearance::Light:
        result.record.scheme = hal::ChromeScheme::Light;
        break;
    case WindowAppearance::Dark:
        result.record.scheme = hal::ChromeScheme::Dark;
        break;
    case WindowAppearance::Auto:
        result.record.scheme = chrome_background_is_dark(result.record.background)
                                   ? hal::ChromeScheme::Dark
                                   : hal::ChromeScheme::Light;
        break;
    }
    return result;
}

ChromeResolution resolve_chrome_record(const ui::style::Theme* theme, WindowAppearance appearance) {
    std::optional<std::string_view> background;
    std::optional<std::string_view> foreground;
    if (theme != nullptr) {
        if (const auto* token = theme->find(ui::style::kChromeBackgroundToken); token != nullptr) {
            background = token->value;
        }
        if (const auto* token = theme->find(ui::style::kChromeForegroundToken); token != nullptr) {
            foreground = token->value;
        }
    }
    return resolve_chrome_record(background, foreground, appearance);
}

StartupChromeResult resolve_startup_chrome(const WindowChromeConfig& config,
                                           const ui::style::ThemeAsset& assets,
                                           std::string_view app_name) {
    StartupChromeResult result;
    ChromeResolution resolved = resolve_chrome_record(assets.find(assets.start), config.appearance);
    result.manifest.chrome = resolved.record;
    result.diagnostics = std::move(resolved.diagnostics);
    result.manifest.title_bar = config.title_bar;
    result.manifest.title = config.title.empty() ? std::string(app_name) : config.title;
    return result;
}

std::string serialize_startup_chrome(const StartupChromeManifest& manifest) {
    std::string out = "{\"background\":\"" + hex(manifest.chrome.background) +
                      "\",\"foreground\":\"" + hex(manifest.chrome.foreground) +
                      "\",\"scheme\":\"" +
                      std::string(hal::chrome_scheme_name(manifest.chrome.scheme)) +
                      "\",\"titleBar\":\"" + std::string(title_bar_mode_name(manifest.title_bar)) +
                      "\",\"title\":\"" + json_escape(manifest.title) + "\"}";
    return out;
}

hal::ChromeRequest to_chrome_request(const ChromeRecord& record, bool custom_title_bar) noexcept {
    hal::ChromeRequest request;
    request.scheme = record.scheme;
    request.background = record.background;
    request.foreground = record.foreground;
    request.custom_title_bar = custom_title_bar;
    return request;
}

TitleBarDecision decide_title_bar(TitleBarMode requested, bool platform_supports_custom) noexcept {
    TitleBarDecision decision;
    if (requested == TitleBarMode::Custom) {
        decision.effective = platform_supports_custom ? TitleBarMode::Custom : TitleBarMode::System;
        decision.unsupported = !platform_supports_custom;
    }
    return decision;
}

std::string chrome_unsupported_message(std::string_view platform, std::string_view attribute) {
    return std::string(kChromeUnsupportedCode) + ": " + std::string(attribute) +
           " is not supported on " + std::string(platform) + "; the system chrome stays";
}

ChromeRegions chrome_caption_regions(float width) noexcept {
    ChromeRegions out;
    if (!(width > 0.0F) || !std::isfinite(width)) {
        return out;
    }
    const float button = std::min(kChromeButtonWidth, width / 3.0F);
    const float controls_x = width - 3.0F * button;
    const auto add = [&out](float x, float w, hal::CaptionRegionKind kind) {
        if (w > 0.0F && out.count < out.regions.size()) {
            out.regions[out.count++] = hal::CaptionRegion{{x, 0.0F, w, kChromeHeight}, kind};
        }
    };
    add(width - button, button, hal::CaptionRegionKind::Close);
    add(width - 2.0F * button, button, hal::CaptionRegionKind::Maximize);
    add(controls_x, button, hal::CaptionRegionKind::Minimize);
    const float mark = std::min(kChromeMarkWidth, std::max(controls_x, 0.0F));
    add(0.0F, mark, hal::CaptionRegionKind::SystemMenu);
    add(mark, controls_x - mark, hal::CaptionRegionKind::Drag);
    return out;
}

ChromeVisualState chrome_visual_state(const hal::WindowMetrics& metrics) noexcept {
    return ChromeVisualState{metrics.maximized, metrics.focused, metrics.caption_hot};
}

} // namespace tessera::app
