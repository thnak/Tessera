// SPDX-License-Identifier: MIT

#pragma once

// The platform-neutral chrome request of docs/specs/window-chrome-v1.md sections 3 and 5: the
// resolved `{background, foreground, scheme}` record plus the title-bar mode, applied once in P1
// before `show()`. The HAL decides what the OS does with it (DWM attributes on Windows); no
// `DWMWA_*`, HWND or X11 call crosses this boundary (ADR-020). A platform that cannot do any of it
// answers `Skipped`, which is also what a headless or null window answers.

#include <cstdint>
#include <string_view>

namespace tessera::hal {

enum class ChromeScheme : std::uint8_t { Light, Dark };

// An opaque colour: chrome tokens are plain opaque literals (window-chrome-v1.md section 3.1).
struct ChromeColor {
    std::uint8_t r = 0;
    std::uint8_t g = 0;
    std::uint8_t b = 0;

    friend bool operator==(const ChromeColor&, const ChromeColor&) = default;
};

struct ChromeRequest {
    ChromeScheme scheme = ChromeScheme::Light;
    ChromeColor background{255, 255, 255};
    ChromeColor foreground{17, 17, 17};
    // True for `window.titleBar: "custom"`; the platform keeps its own frame otherwise.
    bool custom_title_bar = false;

    friend bool operator==(const ChromeRequest&, const ChromeRequest&) = default;
};

// `chrome.result` of the `chrome.apply` span (window-chrome-v1.md section 10).
enum class ChromeResult : std::uint8_t {
    Skipped, // nothing applied (headless/null window, or a platform without chrome control)
    Applied, // every requested attribute took effect
    Partial, // at least one attribute was ignored (an older OS build)
};

[[nodiscard]] constexpr std::string_view chrome_result_name(ChromeResult result) noexcept {
    switch (result) {
    case ChromeResult::Skipped:
        return "skipped";
    case ChromeResult::Applied:
        return "applied";
    case ChromeResult::Partial:
        return "partial";
    }
    return "skipped";
}

[[nodiscard]] constexpr std::string_view chrome_scheme_name(ChromeScheme scheme) noexcept {
    return scheme == ChromeScheme::Dark ? "dark" : "light";
}

// True on a platform whose backend implements the client-side title bar (Windows in V1). A free
// function so the app layer can decide before any window exists: the decoration mode must be set on
// the hidden window, so the answer is needed at creation (window-chrome-v1.md section 8.1).
[[nodiscard]] constexpr bool platform_supports_custom_title_bar() noexcept {
#if defined(_WIN32)
    return true;
#else
    return false;
#endif
}

// The `chrome.platform` label of the diagnostics span.
[[nodiscard]] constexpr std::string_view chrome_platform_name() noexcept {
#if defined(_WIN32)
    return "win32";
#elif defined(__ANDROID__)
    return "android";
#elif defined(__APPLE__)
    return "macos";
#elif defined(__linux__)
    return "x11";
#else
    return "null";
#endif
}

} // namespace tessera::hal
