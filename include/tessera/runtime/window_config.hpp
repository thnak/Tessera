// SPDX-License-Identifier: MIT

#pragma once

// The chrome-relevant part of the `window` object of `tessera.json`
// (docs/specs/project-config-v1.md section `window`, validation rules 22 and 23;
// docs/specs/window-chrome-v1.md section 3.2): the title, `appearance` and `titleBar`. The other
// `window` keys (size, scale, resizable) belong to the window driver and are not read here, so an
// unrelated key is not an error in this reader.

#include <cstddef>
#include <cstdint>
#include <expected>
#include <string>
#include <string_view>

namespace tessera {

// `window.appearance`: which light/dark chrome. `Auto` derives it from `--window-background`.
enum class WindowAppearance : std::uint8_t { Auto, Light, Dark };

// `window.titleBar`: who draws the title bar. `Custom` is the framework `WindowChrome` (Windows
// V1).
enum class TitleBarMode : std::uint8_t { System, Custom };

struct WindowChromeConfig {
    // `window.title`; empty when absent (the caller falls back to the app name).
    std::string title;
    WindowAppearance appearance = WindowAppearance::Auto;
    TitleBarMode title_bar = TitleBarMode::System;

    [[nodiscard]] bool operator==(const WindowChromeConfig&) const = default;
};

struct WindowChromeConfigError {
    // `window.appearance` and `window.titleBar` unknown values are rule 22/23 errors; the others
    // are a malformed document or a wrongly typed member.
    std::string field;
    std::string message;
    std::size_t offset = 0;

    [[nodiscard]] bool operator==(const WindowChromeConfigError&) const = default;
};

[[nodiscard]] constexpr std::string_view window_appearance_name(WindowAppearance value) noexcept {
    switch (value) {
    case WindowAppearance::Auto:
        return "auto";
    case WindowAppearance::Light:
        return "light";
    case WindowAppearance::Dark:
        return "dark";
    }
    return "auto";
}

[[nodiscard]] constexpr std::string_view title_bar_mode_name(TitleBarMode value) noexcept {
    return value == TitleBarMode::Custom ? "custom" : "system";
}

// Parses a whole `tessera.json` document. A missing `window` object (or member) is the default:
// `auto` appearance and the system title bar. An unknown `appearance` or `titleBar` value, a
// wrongly typed member or malformed JSON is an error naming the member.
[[nodiscard]] std::expected<WindowChromeConfig, WindowChromeConfigError>
parse_window_chrome_config(std::string_view project_json);

} // namespace tessera
