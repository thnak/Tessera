// SPDX-License-Identifier: MIT
//
// The platform-neutral half of window-chrome-v1.md, display-free and deterministic: the reserved
// token resolution and appearance switch (section 3), the startup manifest record and its stable
// serialization (section 3.3), the `window` config reader (project-config rules 22 and 23), the
// platform decision and the TESSERA_CHROME_UNSUPPORTED line (section 9), and the caption geometry
// and hit table of the framework bar (section 8.1).

#include "tessera/app/window_chrome.hpp"
#include "tessera/hal/caption.hpp"
#include "tessera/hal/chrome.hpp"
#include "tessera/runtime/window_config.hpp"
#include "tessera/ui/style/theme_asset.hpp"

#include <cstdint>
#include <iostream>
#include <optional>
#include <string>
#include <string_view>

namespace {

using namespace tessera;
using tessera::app::ChromeRecord;
using tessera::hal::ChromeColor;
using tessera::hal::ChromeScheme;

int failures = 0;

void expect(bool condition, const std::string& message) {
    if (!condition) {
        std::cerr << "window_chrome: " << message << "\n";
        ++failures;
    }
}

bool has_code(const app::ChromeResolution& resolution, std::string_view code) {
    for (const app::ChromeDiagnostic& diagnostic : resolution.diagnostics) {
        if (diagnostic.code == code) {
            return true;
        }
    }
    return false;
}

void tokens() {
    // The built-in pair: no theme means the documented white/near-black light chrome.
    {
        const auto built_in = app::resolve_chrome_record(nullptr, WindowAppearance::Auto);
        expect(built_in.record.background == ChromeColor(255, 255, 255), "built-in background");
        expect(built_in.record.foreground == ChromeColor(17, 17, 17), "built-in foreground");
        expect(built_in.record.scheme == ChromeScheme::Light, "built-in scheme is light");
        expect(built_in.diagnostics.empty(), "no theme is not a diagnostic");
    }
    // A theme pair, hex and function forms, and the auto switch following the background.
    {
        const auto dark = app::resolve_chrome_record(std::optional<std::string_view>("#101418"),
                                                     std::optional<std::string_view>("rgb(230, 230, 230)"),
                                                     WindowAppearance::Auto);
        expect(dark.record.background == ChromeColor(0x10, 0x14, 0x18), "hex background parses");
        expect(dark.record.foreground == ChromeColor(230, 230, 230), "rgb() foreground parses");
        expect(dark.record.scheme == ChromeScheme::Dark, "auto: a dark background is dark chrome");
        expect(dark.diagnostics.empty(), "a valid pair has no diagnostics");

        const auto light = app::resolve_chrome_record(std::optional<std::string_view>("hsl(210, 20%, 96%)"),
                                                      std::optional<std::string_view>("black"),
                                                      WindowAppearance::Auto);
        expect(light.record.scheme == ChromeScheme::Light, "auto: a light hsl() background is light");
        expect(light.record.foreground == ChromeColor(0, 0, 0), "a named colour parses");
    }
    // The explicit values win over the luminance rule, both ways.
    {
        const auto forced_light = app::resolve_chrome_record(std::optional<std::string_view>("#000000"),
                                                             std::optional<std::string_view>("#ffffff"),
                                                             WindowAppearance::Light);
        expect(forced_light.record.scheme == ChromeScheme::Light, "light forces light chrome");
        const auto forced_dark = app::resolve_chrome_record(std::optional<std::string_view>("#ffffff"),
                                                            std::optional<std::string_view>("#000000"),
                                                            WindowAppearance::Dark);
        expect(forced_dark.record.scheme == ChromeScheme::Dark, "dark forces dark chrome");
    }
    // The luminance threshold: the boundary sits where black and white text tie in contrast.
    {
        expect(app::chrome_background_is_dark({0, 0, 0}), "black is dark");
        expect(app::chrome_background_is_dark({0x75, 0x75, 0x75}), "mid grey below the tie is dark");
        expect(!app::chrome_background_is_dark({0x77, 0x77, 0x77}), "mid grey above the tie is light");
        expect(!app::chrome_background_is_dark({255, 255, 255}), "white is light");
        expect(!app::chrome_background_is_dark({255, 255, 0}), "yellow is light despite a low blue");
        expect(app::chrome_background_is_dark({0, 0, 255}), "pure blue is dark");
    }
    // Rejections: only plain opaque literals are allowed (section 3.1).
    {
        for (const char* bad : {"var(--surface)", "calc(1px + 2px)", "rgba(0, 0, 0, 0.5)", "#00000080",
                                "transparent", "currentcolor", "12px", "50%", "", "light-dark(#fff, #000)",
                                "color-mix(in srgb, red, blue)", "notacolour"}) {
            expect(!app::parse_chrome_color(bad).has_value(),
                   std::string("rejected as a chrome token value: ") + bad);
        }
        const auto result = app::resolve_chrome_record(std::optional<std::string_view>("var(--bg)"),
                                                       std::optional<std::string_view>("#ffffff"),
                                                       WindowAppearance::Auto);
        expect(result.has_error() && has_code(result, app::kChromeThemeValueCode),
               "a var() token is TESSERA_CHROME_THEME_VALUE (build error)");
        expect(result.record.background == ChromeColor(255, 255, 255),
               "a rejected value falls back to the built-in colour");
    }
    // One token of the pair: warning and the built-in value for the other half.
    {
        const auto only_background = app::resolve_chrome_record(
            std::optional<std::string_view>("#202020"), std::nullopt, WindowAppearance::Auto);
        expect(has_code(only_background, app::kThemeTokenMissingCode) && !only_background.has_error(),
               "a single token is a TESSERA_THEME_TOKEN_MISSING warning");
        expect(only_background.record.foreground == ChromeColor(17, 17, 17),
               "the missing half uses the built-in value");
        const auto only_foreground = app::resolve_chrome_record(
            std::nullopt, std::optional<std::string_view>("#eeeeee"), WindowAppearance::Auto);
        expect(has_code(only_foreground, app::kThemeTokenMissingCode),
               "a lone foreground warns as well");
    }
    // Reading the tokens of a theme object.
    {
        ui::style::Theme theme;
        theme.id = "night";
        theme.tokens.push_back({std::string(ui::style::kChromeBackgroundToken), "#0b0f14"});
        theme.tokens.push_back({std::string(ui::style::kChromeForegroundToken), "#d8dee9"});
        const auto resolved = app::resolve_chrome_record(&theme, WindowAppearance::Auto);
        expect(resolved.record.scheme == ChromeScheme::Dark && resolved.diagnostics.empty(),
               "a theme object resolves through its tokens");
    }
}

void manifest() {
    ui::style::ThemeAsset asset = ui::style::default_theme_asset();
    WindowChromeConfig config;
    const auto plain = app::resolve_startup_chrome(config, asset, "notes");
    expect(plain.manifest.title == "notes", "the title falls back to the app name");
    expect(plain.manifest.title_bar == TitleBarMode::System, "the title bar defaults to system");
    expect(plain.manifest.chrome == ChromeRecord{}, "no configuration resolves the built-in record");
    expect(app::serialize_startup_chrome(plain.manifest) ==
               "{\"background\":\"#ffffff\",\"foreground\":\"#111111\",\"scheme\":\"light\","
               "\"titleBar\":\"system\",\"title\":\"notes\"}",
           "the canonical record is byte-stable");

    config.title = "A \"quoted\" title\n";
    config.title_bar = TitleBarMode::Custom;
    config.appearance = WindowAppearance::Dark;
    const auto custom = app::resolve_startup_chrome(config, asset, "notes");
    expect(custom.manifest.chrome.scheme == ChromeScheme::Dark, "window.appearance wins over auto");
    expect(app::serialize_startup_chrome(custom.manifest) ==
               "{\"background\":\"#ffffff\",\"foreground\":\"#111111\",\"scheme\":\"dark\","
               "\"titleBar\":\"custom\",\"title\":\"A \\\"quoted\\\" title\\n\"}",
           "the title is JSON-escaped");
    expect(app::serialize_startup_chrome(custom.manifest) ==
               app::serialize_startup_chrome(
                   app::resolve_startup_chrome(config, asset, "notes").manifest),
           "the same inputs serialize to the same bytes");

    const hal::ChromeRequest request = app::to_chrome_request(custom.manifest.chrome, true);
    expect(request.custom_title_bar && request.scheme == ChromeScheme::Dark &&
               request.background == ChromeColor(255, 255, 255),
           "the P1 platform request carries the record");
}

void config_reader() {
    const auto none = parse_window_chrome_config("{}");
    expect(none.has_value() && *none == WindowChromeConfig{}, "no window object is the default");
    const auto full = parse_window_chrome_config(
        R"({"window":{"title":"Notes","width":900,"appearance":"dark","titleBar":"custom"}})");
    expect(full.has_value() && full->title == "Notes" && full->appearance == WindowAppearance::Dark &&
               full->title_bar == TitleBarMode::Custom,
           "title, appearance and titleBar are read, unrelated window keys are ignored");
    const auto bad_appearance = parse_window_chrome_config(R"({"window":{"appearance":"blue"}})");
    expect(!bad_appearance.has_value() && bad_appearance.error().field == "window.appearance",
           "rule 22: an unknown appearance is an error naming the member");
    const auto bad_bar = parse_window_chrome_config(R"({"window":{"titleBar":"hidden"}})");
    expect(!bad_bar.has_value() && bad_bar.error().field == "window.titleBar",
           "rule 23: an unknown titleBar is an error naming the member");
    const auto bad_type = parse_window_chrome_config(R"({"window":{"titleBar":1}})");
    expect(!bad_type.has_value(), "a wrongly typed member is an error");
    const auto bad_json = parse_window_chrome_config("{");
    expect(!bad_json.has_value(), "malformed JSON is an error");
}

void decision() {
    const auto custom_windows = app::decide_title_bar(TitleBarMode::Custom, true);
    expect(custom_windows.effective == TitleBarMode::Custom && !custom_windows.unsupported,
           "custom is honoured where the platform supports it");
    const auto custom_linux = app::decide_title_bar(TitleBarMode::Custom, false);
    expect(custom_linux.effective == TitleBarMode::System && custom_linux.unsupported,
           "custom degrades to the system chrome and reports it elsewhere");
    const auto system_any = app::decide_title_bar(TitleBarMode::System, false);
    expect(system_any.effective == TitleBarMode::System && !system_any.unsupported,
           "the default never warns");
    const std::string line = app::chrome_unsupported_message("x11", "window.titleBar \"custom\"");
    expect(line.starts_with("TESSERA_CHROME_UNSUPPORTED: ") && line.find("x11") != std::string::npos &&
               line.find('\n') == std::string::npos,
           "one line naming the code and the platform");
}

void geometry() {
    using hal::CaptionRegionKind;
    const app::ChromeRegions wide = app::chrome_caption_regions(1000.0F);
    expect(wide.count == 5, "five regions: close, maximise, minimise, mark, drag");
    expect(wide.regions[0].kind == CaptionRegionKind::Close && wide.regions[0].bounds.x == 954.0F &&
               wide.regions[0].bounds.width == 46.0F && wide.regions[0].bounds.height == 32.0F,
           "close is the rightmost 46 x 32 button");
    expect(wide.regions[1].kind == CaptionRegionKind::Maximize && wide.regions[1].bounds.x == 908.0F,
           "maximise sits left of close");
    expect(wide.regions[2].kind == CaptionRegionKind::Minimize && wide.regions[2].bounds.x == 862.0F,
           "minimise sits left of maximise");
    expect(wide.regions[3].kind == CaptionRegionKind::SystemMenu && wide.regions[3].bounds.width == 32.0F,
           "the mark slot is the system-menu region");
    expect(wide.regions[4].kind == CaptionRegionKind::Drag && wide.regions[4].bounds.x == 32.0F &&
               wide.regions[4].bounds.width == 830.0F,
           "the drag strip fills the rest");

    // Hit table through the same resolver the HAL uses (first region wins a point).
    struct Row {
        float x;
        float y;
        CaptionRegionKind kind;
        bool hit;
    };
    const Row rows[] = {
        {980.0F, 16.0F, CaptionRegionKind::Close, true},
        {930.0F, 16.0F, CaptionRegionKind::Maximize, true},
        {880.0F, 16.0F, CaptionRegionKind::Minimize, true},
        {10.0F, 16.0F, CaptionRegionKind::SystemMenu, true},
        {500.0F, 16.0F, CaptionRegionKind::Drag, true},
        {500.0F, 32.0F, CaptionRegionKind::Drag, false}, // half-open bottom edge: client area
        {1000.0F, 16.0F, CaptionRegionKind::Close, false}, // half-open right edge
    };
    for (const Row& row : rows) {
        const hal::CaptionRegion* found = hal::caption_region_at(wide.view(), row.x, row.y);
        const bool as_expected = row.hit ? (found != nullptr && found->kind == row.kind) : found == nullptr;
        expect(as_expected, "hit table row at " + std::to_string(row.x) + "," + std::to_string(row.y));
    }

    // A narrow window shrinks the drag strip first and keeps the controls on screen.
    const app::ChromeRegions narrow = app::chrome_caption_regions(150.0F);
    expect(narrow.regions[0].bounds.x == 104.0F && narrow.regions[2].bounds.x == 12.0F,
           "at 150 px the three controls still fit at 46 px");
    expect(narrow.count == 4 && narrow.regions[3].kind == CaptionRegionKind::SystemMenu &&
               narrow.regions[3].bounds.width == 12.0F,
           "the mark shrinks to what is left and the drag strip disappears");
    const app::ChromeRegions tiny = app::chrome_caption_regions(60.0F);
    expect(tiny.regions[0].bounds.width == 20.0F && tiny.regions[2].bounds.x == 0.0F,
           "below 138 px the buttons shrink evenly and still cover the bar");
    expect(app::chrome_caption_regions(0.0F).count == 0 && app::chrome_caption_regions(-5.0F).count == 0,
           "no width, no regions");
}

} // namespace

int main() {
    tokens();
    manifest();
    config_reader();
    decision();
    geometry();
    if (failures != 0) {
        std::cerr << "window_chrome: " << failures << " failure(s)\n";
        return 1;
    }
    std::cout << "window_chrome: ok\n";
    return 0;
}
