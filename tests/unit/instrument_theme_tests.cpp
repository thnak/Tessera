// SPDX-License-Identifier: MIT

// The Instrument theme asset (ADR-047 items 4 and 5, issue #237): `packages/tessera-ui/themes/
// instrument.theme.json` parses cleanly, defines the same tokens in light, dark and both
// high-contrast themes,
// carries its theme version, and meets WCAG 2.2 AA contrast for every text/background and
// indicator/background token pair of each theme (high-contrast text meets 7:1).
//
// It also checks the separate material asset (#1885): the same ids and every core token value
// unchanged, plus the mock's `--mat-*` recipes appended in one order to all four themes.

#include "tessera/foundation/value/color_value.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/style/color/color.hpp"
#include "tessera/ui/style/theme/theme_asset.hpp"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <fstream>
#include <sstream>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {

namespace style = tessera::ui::style;

int failures = 0;

void check(bool condition, const std::string& message) {
    if (!condition) {
        tessera::testing::err() << "instrument_theme: " << message << "\n";
        ++failures;
    }
}

double channel(float value) {
    const double v = value;
    return v <= 0.03928 ? v / 12.92 : std::pow((v + 0.055) / 1.055, 2.4);
}

double luminance(const style::ColorRgba& c) {
    return 0.2126 * channel(c.r) + 0.7152 * channel(c.g) + 0.0722 * channel(c.b);
}

double contrast(const style::ColorRgba& a, const style::ColorRgba& b) {
    const double la = luminance(a);
    const double lb = luminance(b);
    return (std::max(la, lb) + 0.05) / (std::min(la, lb) + 0.05);
}

bool color_of(const style::Theme& theme, std::string_view token, style::ColorRgba& out) {
    const style::ThemeToken* found = theme.find(token);
    if (found == nullptr) {
        return false;
    }
    const style::ColorParseResult parsed = style::parse_color(found->value);
    out = parsed.color;
    return parsed.ok;
}

using Pairs = std::vector<std::pair<std::string_view, std::string_view>>;

// Text on its background: normal text needs 4.5:1 (WCAG 1.4.3), 7:1 in the high-contrast themes.
const Pairs kTextPairs{
    {"--on-surface", "--surface"},
    {"--on-surface", "--surface-raised"},
    {"--on-surface", "--surface-sunken"},
    {"--on-surface-muted", "--surface"},
    {"--on-surface-muted", "--surface-raised"},
    {"--on-surface-muted", "--surface-sunken"},
    {"--on-accent", "--accent"},
    {"--on-danger", "--danger"},
    {"--on-success", "--success"},
    {"--on-warning", "--warning"},
};

// Fills and indicators against the surface they sit on need 3:1 (WCAG 1.4.11).
const Pairs kIndicatorPairs{
    {"--accent", "--surface"},
    {"--focus-ring", "--surface"},
    {"--focus-ring", "--surface-raised"},
    {"--border-strong", "--surface"},
    {"--danger", "--surface"},
    {"--success", "--surface"},
    {"--warning", "--surface"},
};

void check_pairs(const style::Theme& theme, const Pairs& pairs, double minimum,
                 std::string_view what) {
    for (const auto& [foreground, background] : pairs) {
        style::ColorRgba fg;
        style::ColorRgba bg;
        const std::string label =
            theme.id + ": " + std::string(foreground) + " on " + std::string(background);
        if (!color_of(theme, foreground, fg) || !color_of(theme, background, bg)) {
            check(false, label + " must be two parseable colors");
            continue;
        }
        const double ratio = contrast(fg, bg);
        check(ratio >= minimum, label + " is " + std::to_string(ratio) + ":1, below " +
                                    std::to_string(minimum) + ":1 for " + std::string(what));
    }
}

std::string read_file(const char* path) {
    std::ifstream in(path, std::ios::binary);
    tessera::testing::TextBuilder text;
    text << in.rdbuf();
    return text.str();
}

int pixels_of(const style::Theme* theme, std::string_view name) {
    const style::ThemeToken* token = theme != nullptr ? theme->find(name) : nullptr;
    return token != nullptr ? std::atoi(token->value.c_str()) : -1;
}

// The #1885 material layer is a separate asset so Instrument core stays flat (#1152): the same
// four ids and every core token byte-identical, with the mock's proposed `--mat-*` recipes
// appended in the same order to all four themes.
void check_material_asset(const style::ThemeAsset& core) {
    const auto material = style::parse_theme_asset(read_file(TESSERA_INSTRUMENT_MATERIAL_THEME));
    check(material.has_value(), "the material theme asset parses");
    if (!material) {
        return;
    }
    check(material->warnings.empty(), "the material themes define the same token set");
    check(material->start == "instrument-light", "the material start theme is instrument-light");
    const style::Theme* first = nullptr;
    for (const std::string id : {"instrument-light", "instrument-dark", "instrument-high-contrast",
                                 "instrument-dark-high-contrast"}) {
        const style::Theme* base = core.find(id);
        const style::Theme* theme = material->find(id);
        check(base != nullptr && theme != nullptr, id + " exists in both assets");
        if (base == nullptr || theme == nullptr) {
            continue;
        }
        check(theme->version == "1.1.0", id + " material asset is version 1.1.0");
        bool core_intact = true;
        for (const style::ThemeToken& token : base->tokens) {
            const style::ThemeToken* found = theme->find(token.name);
            if (found == nullptr || found->value != token.value) {
                check(false, id + " keeps core token " + token.name);
                core_intact = false;
            }
        }
        check(core_intact, id + " keeps every core token value");
        for (const std::string_view name :
             {"--mat-raised-a", "--mat-raised-shadow", "--mat-pressed-shadow", "--mat-plate-shadow",
              "--mat-well-shadow", "--mat-inverse-shadow", "--mat-signal", "--mat-focus-ring",
              "--mat-edge-width", "--mat-radius-key", "--mat-font-display", "--mat-fill",
              "--mat-fill-warn"}) {
            check(theme->find(name) != nullptr, id + " defines " + std::string(name));
        }
        check(pixels_of(theme, "--mat-radius-key") == 9, id + " key radius is 9px");
        check(pixels_of(theme, "--mat-radius-plate") == 14, id + " plate radius is 14px");
        if (first == nullptr) {
            first = theme;
        } else if (theme->tokens.size() == first->tokens.size()) {
            for (std::size_t i = 0; i < theme->tokens.size(); ++i) {
                check(theme->tokens[i].name == first->tokens[i].name,
                      id + " token order matches at " + first->tokens[i].name);
            }
        } else {
            check(false, id + " has the same token count as instrument-light");
        }
    }
    for (const std::string id : {"instrument-high-contrast", "instrument-dark-high-contrast"}) {
        if (const style::Theme* high = material->find(id); high != nullptr) {
            const style::ThemeToken* shadow = high->find("--mat-raised-shadow");
            check(shadow != nullptr && shadow->value == "none",
                  id + " turns the raised recipe off");
            check(pixels_of(high, "--mat-edge-width") == 2, id + " carries a 2px edge");
        }
    }
}

} // namespace

int main() {
    const std::string text = read_file(TESSERA_INSTRUMENT_THEME);
    check(!text.empty(), "the theme file is readable");
    const auto parsed = style::parse_theme_asset(text);
    check(parsed.has_value(), "the theme file parses");
    if (!parsed) {
        return 1;
    }
    check(parsed->warnings.empty(),
          "every theme defines the same tokens (no TESSERA_THEME_TOKEN_MISSING)");
    check(parsed->start == "instrument-light", "the start theme is instrument-light");

    const std::vector<std::string> ids{"instrument-light", "instrument-dark",
                                       "instrument-high-contrast", "instrument-dark-high-contrast"};
    const style::Theme* light = parsed->find("instrument-light");
    for (const std::string& id : ids) {
        const style::Theme* theme = parsed->find(id);
        check(theme != nullptr, id + " exists");
        if (theme == nullptr) {
            continue;
        }
        check(theme->version == "1.1.0", id + " is version 1.1.0");
        check(style::theme_version_satisfies_pin(theme->version, "1"), id + " satisfies pin 1");
        const bool high_contrast = id.ends_with("-high-contrast");
        check_pairs(*theme, kTextPairs, high_contrast ? 7.0 : 4.5,
                    high_contrast ? "high-contrast text" : "AA text");
        check_pairs(*theme, kIndicatorPairs, 3.0, "AA indicators");
        check(theme->find("--window-background") != nullptr &&
                  theme->find("--window-foreground") != nullptr,
              id + " defines the reserved chrome pair");

        // The themes carry an identical token name set in the same order.
        if (light != nullptr && theme->tokens.size() == light->tokens.size()) {
            for (std::size_t i = 0; i < theme->tokens.size(); ++i) {
                check(theme->tokens[i].name == light->tokens[i].name,
                      id + " token order matches at " + light->tokens[i].name);
            }
        } else {
            check(false, id + " has the same token count as instrument-light");
        }

        // The roles added by issue #618 exist, and a state is visibly different from its fill.
        for (const std::string_view name : {"--accent-hover",
                                            "--accent-pressed",
                                            "--danger-hover",
                                            "--danger-pressed",
                                            "--surface-hover",
                                            "--surface-pressed",
                                            "--surface-selected",
                                            "--accent-subtle",
                                            "--on-accent-subtle",
                                            "--data-1",
                                            "--data-8",
                                            "--space-0-5",
                                            "--space-5",
                                            "--space-10",
                                            "--space-12",
                                            "--font-weight-semibold",
                                            "--font-size-display",
                                            "--motion-easing-standard",
                                            "--opacity-disabled",
                                            "--focus-ring-offset",
                                            "--size-checkbox",
                                            "--size-app-bar",
                                            "--backdrop-color"}) {
            check(theme->find(name) != nullptr, id + " defines " + std::string(name));
        }
        {
            style::ColorRgba fill;
            style::ColorRgba hover;
            style::ColorRgba pressed;
            if (color_of(*theme, "--accent", fill) && color_of(*theme, "--accent-hover", hover) &&
                color_of(*theme, "--accent-pressed", pressed)) {
                check(std::abs(luminance(hover) - luminance(fill)) > 0.01,
                      id + " --accent-hover differs from --accent");
                check(std::abs(luminance(pressed) - luminance(fill)) >
                          std::abs(luminance(hover) - luminance(fill)),
                      id + " --accent-pressed is further from --accent than hover");
            }
        }

        // Spacing stays on the 4 px grid and radii in the 2 to 8 px range (ADR-047 item 5).
        for (const std::string_view space :
             {"--space-1", "--space-2", "--space-3", "--space-4", "--space-6", "--space-8"}) {
            const int px = pixels_of(theme, space);
            check(px > 0 && px % 4 == 0, id + " " + std::string(space) + " is on the 4 px grid");
        }
        for (const std::string_view radius : {"--radius-sm", "--radius-md", "--radius-lg"}) {
            const int px = pixels_of(theme, radius);
            check(px >= 2 && px <= 8, id + " " + std::string(radius) + " is 2 to 8 px");
        }
    }

    check_material_asset(*parsed);

    if (failures != 0) {
        tessera::testing::err() << failures << " check(s) failed\n";
        return 1;
    }
    tessera::testing::out() << "instrument_theme: ok\n";
    return 0;
}
