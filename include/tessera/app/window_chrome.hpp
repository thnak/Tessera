// SPDX-License-Identifier: MIT

#pragma once

// The framework-owned window shell of docs/specs/window-chrome-v1.md: the resolved chrome record,
// the title-bar geometry and caption regions, the platform decision for `window.titleBar`, and the
// `WindowChrome` title bar itself (title, mark slot, minimise/maximise/close). Everything here is
// platform-neutral: the OS half (non-client hit test, DWM) stays in the HAL (ADR-020), and this
// layer only hands it `hal::CaptionRegion` values and `hal::ChromeRequest`.

#include "tessera/hal/caption.hpp"
#include "tessera/hal/chrome.hpp"
#include "tessera/hal/window.hpp"
#include "tessera/runtime/window_config.hpp"
#include "tessera/ui/style/theme/theme_asset.hpp"

#include <array>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace tessera::ui {
class Node;
} // namespace tessera::ui

namespace tessera::app {

inline constexpr std::string_view kChromeThemeValueCode = "TESSERA_CHROME_THEME_VALUE";
inline constexpr std::string_view kThemeTokenMissingCode = "TESSERA_THEME_TOKEN_MISSING";
inline constexpr std::string_view kChromeUnsupportedCode = "TESSERA_CHROME_UNSUPPORTED";

// Logical pixels at 100% scale (section 8.1); the engine scales them with the window's DPI scale,
// which is already folded into the logical coordinate space, so these are the layout numbers.
inline constexpr float kChromeHeight = 32.0F;
inline constexpr float kChromeButtonWidth = 46.0F;
// The mark / system-menu slot at the start of the bar (a square the height of the bar).
inline constexpr float kChromeMarkWidth = 32.0F;

// ---- 1. The resolved record ------------------------------------------------------------------

// `{background, foreground, scheme}` of section 3.3: the one value the P0 artifact, the P1 platform
// call, the P2 loading screen and the custom title bar all read.
struct ChromeRecord {
    hal::ChromeColor background{255, 255, 255};
    hal::ChromeColor foreground{17, 17, 17};
    hal::ChromeScheme scheme = hal::ChromeScheme::Light;

    friend bool operator==(const ChromeRecord&, const ChromeRecord&) = default;
};

struct ChromeDiagnostic {
    std::string code;
    std::string message;
    // True for a build error (`TESSERA_CHROME_THEME_VALUE`); false for a warning.
    bool error = false;

    friend bool operator==(const ChromeDiagnostic&, const ChromeDiagnostic&) = default;
};

struct ChromeResolution {
    ChromeRecord record;
    std::vector<ChromeDiagnostic> diagnostics;

    [[nodiscard]] bool has_error() const noexcept;
};

// Parses a reserved token value: a plain opaque colour literal (named, #hex, rgb(), rgba() with
// alpha 255, hsl()). `var()`, `calc()`, a translucent colour, `light-dark()`, `color-mix()`, a
// length or a percentage is nullopt (`TESSERA_CHROME_THEME_VALUE`, section 3.1).
[[nodiscard]] std::optional<hal::ChromeColor> parse_chrome_color(std::string_view text);

// Whether a dark background asks for dark chrome: WCAG relative luminance below 0.179, the point
// where black and white text have equal contrast, so `auto` never picks glyphs that vanish.
[[nodiscard]] bool chrome_background_is_dark(hal::ChromeColor background) noexcept;

// Resolves the pair from the two token values (nullopt = not defined) and `window.appearance`.
// A bad value is an error diagnostic and the built-in value is used for that token; a pair with
// exactly one token defined warns `TESSERA_THEME_TOKEN_MISSING` and uses the built-in other half.
[[nodiscard]] ChromeResolution resolve_chrome_record(std::optional<std::string_view> background,
                                                     std::optional<std::string_view> foreground,
                                                     WindowAppearance appearance);

// The same, reading the two tokens of `theme` (null = the built-in pair).
[[nodiscard]] ChromeResolution resolve_chrome_record(const ui::style::Theme* theme,
                                                     WindowAppearance appearance);

// ---- 2. The startup manifest record ---------------------------------------------------------

// What `tessera_codegen` writes into the startup manifest for the window (section 3.3).
struct StartupChromeManifest {
    ChromeRecord chrome;
    TitleBarMode title_bar = TitleBarMode::System;
    std::string title;

    friend bool operator==(const StartupChromeManifest&, const StartupChromeManifest&) = default;
};

struct StartupChromeResult {
    StartupChromeManifest manifest;
    std::vector<ChromeDiagnostic> diagnostics;
};

// Resolves the manifest record from the parsed `window` config and the START theme of `assets`
// (`window.title` falls back to `app_name`).
[[nodiscard]] StartupChromeResult resolve_startup_chrome(const WindowChromeConfig& config,
                                                         const ui::style::ThemeAsset& assets,
                                                         std::string_view app_name);

// Canonical, byte-stable JSON of the record, so `tessera_codegen --check` can compare a generated
// artifact with the manifest instead of trusting a hand edit.
[[nodiscard]] std::string serialize_startup_chrome(const StartupChromeManifest& manifest);

// `hal::ChromeRequest` of a record: the P1 platform call (section 5).
[[nodiscard]] hal::ChromeRequest to_chrome_request(const ChromeRecord& record,
                                                   bool custom_title_bar) noexcept;

// ---- 3. Platform decision and diagnostics ---------------------------------------------------

struct TitleBarDecision {
    TitleBarMode effective = TitleBarMode::System;
    // Set when `custom` was requested and degraded: print once (one line, section 9).
    bool unsupported = false;
};

// `custom` only where `platform_supports_custom_title_bar`; elsewhere the system chrome stays.
[[nodiscard]] TitleBarDecision decide_title_bar(TitleBarMode requested,
                                                bool platform_supports_custom) noexcept;

// The one-line warning, without a trailing newline, naming the code, the platform and the cause.
[[nodiscard]] std::string chrome_unsupported_message(std::string_view platform,
                                                     std::string_view attribute);

// ---- 4. Geometry ----------------------------------------------------------------------------

struct ChromeRegions {
    std::array<hal::CaptionRegion, hal::kMaxCaptionRegions> regions{};
    std::uint8_t count = 0;

    [[nodiscard]] std::span<const hal::CaptionRegion> view() const noexcept {
        return std::span<const hal::CaptionRegion>(regions.data(), count);
    }
};

// The caption regions of a bar `width` logical pixels wide, in hit order: close, maximise,
// minimise, the system-menu mark, then the drag strip (section 8.1). A width too narrow for the
// controls shrinks the drag strip first and keeps the controls on screen.
[[nodiscard]] ChromeRegions chrome_caption_regions(float width) noexcept;

// What a bar of a given state shows. Pure, so the tests assert it without a window.
struct ChromeVisualState {
    bool maximized = false;
    bool focused = true;
    // 0 = none, else `CaptionRegionKind` + 1 of the hot control.
    std::uint8_t hot = 0;

    friend bool operator==(const ChromeVisualState&, const ChromeVisualState&) = default;
};

[[nodiscard]] ChromeVisualState chrome_visual_state(const hal::WindowMetrics& metrics) noexcept;

// ---- 5. The WindowChrome title bar ----------------------------------------------------------

// A window-control action raised by the bar's accessibility/click path; the host forwards it to the
// platform, which performs it. Mouse presses on the OS-owned buttons never reach this: the HAL
// performs those from the non-client message.
using ChromeCommandHandler = void (*)(void* context, hal::CaptionRegionKind kind);

struct WindowChromeOptions {
    std::string title;
    ChromeRecord record;
    // False while the UI font is still loading (P2): the bar draws the mark and controls and leaves
    // the title blank until `set_title_ready(true)` at P4. No system font is ever loaded for it.
    bool title_ready = true;
    ChromeCommandHandler on_command = nullptr;
    void* command_context = nullptr;
};

// Reserved scene ids of the bar's nodes. They sit at the top of the id space, away from generated
// ids, and are never part of the app component tree's identity.
inline constexpr std::uint64_t kChromeNodeIdBase = 0xFFFF'FFFF'0000'0000ULL;

class WindowChrome {
public:
    // Builds the bar and inserts it as the FIRST child of `root`, so the app content area starts
    // below it (the root is the host's column flex container).
    static std::unique_ptr<WindowChrome> mount(ui::Node& root, WindowChromeOptions options);
    ~WindowChrome();

    WindowChrome(const WindowChrome&) = delete;
    WindowChrome& operator=(const WindowChrome&) = delete;

    // Re-applies the visual state (maximize/restore glyph and label, hot control, focus dimming);
    // a no-op when nothing changed.
    void apply(const ChromeVisualState& state);
    void set_title(std::string_view title);
    void set_title_ready(bool ready);

    [[nodiscard]] const ChromeVisualState& state() const noexcept;
    [[nodiscard]] std::string_view title_shown() const noexcept;
    // The node of one control (Minimize/Maximize/Close), for tests and the accessibility check.
    [[nodiscard]] ui::Node* control(hal::CaptionRegionKind kind) const noexcept;
    [[nodiscard]] ui::Node& bar() const noexcept;

private:
    struct Impl;
    explicit WindowChrome(std::unique_ptr<Impl> impl);
    std::unique_ptr<Impl> impl_;
};

} // namespace tessera::app
