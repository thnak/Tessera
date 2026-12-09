// SPDX-License-Identifier: MIT

#include "sx_names.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <utility>

namespace tessera::port_check {
namespace {

struct Alias {
    std::string_view key;
    std::string_view first;
    std::string_view second; // empty unless the key sets two properties
};

constexpr std::array kAliases{
    Alias{"m", "margin", {}},
    Alias{"mt", "margin-top", {}},
    Alias{"mr", "margin-right", {}},
    Alias{"mb", "margin-bottom", {}},
    Alias{"ml", "margin-left", {}},
    Alias{"mx", "margin-left", "margin-right"},
    Alias{"my", "margin-top", "margin-bottom"},
    Alias{"marginX", "margin-left", "margin-right"},
    Alias{"marginY", "margin-top", "margin-bottom"},
    Alias{"p", "padding", {}},
    Alias{"pt", "padding-top", {}},
    Alias{"pr", "padding-right", {}},
    Alias{"pb", "padding-bottom", {}},
    Alias{"pl", "padding-left", {}},
    Alias{"px", "padding-left", "padding-right"},
    Alias{"py", "padding-top", "padding-bottom"},
    Alias{"paddingX", "padding-left", "padding-right"},
    Alias{"paddingY", "padding-top", "padding-bottom"},
    Alias{"bgcolor", "background-color", {}},
};

constexpr std::array<std::pair<std::string_view, std::string_view>, 18> kBuiltinTokens{{
    {"primary.main", "--accent"},
    {"primary.dark", "--accent-pressed"},
    {"primary.light", "--accent-hover"},
    {"primary.contrastText", "--on-accent"},
    {"error.main", "--danger"},
    {"error.dark", "--danger-pressed"},
    {"error.contrastText", "--on-danger"},
    {"warning.main", "--warning"},
    {"warning.contrastText", "--on-warning"},
    {"success.main", "--success"},
    {"success.contrastText", "--on-success"},
    {"text.primary", "--on-surface"},
    {"text.secondary", "--on-surface-muted"},
    {"background.default", "--surface"},
    {"background.paper", "--surface-raised"},
    {"action.hover", "--surface-hover"},
    {"action.selected", "--accent-subtle"},
    {"divider", "--border"},
}};

bool starts_with(std::string_view text, std::string_view prefix) {
    return text.substr(0, prefix.size()) == prefix;
}

} // namespace

std::string kebab_case(std::string_view camel) {
    std::string out;
    for (std::size_t i = 0; i < camel.size(); ++i) {
        const auto c = static_cast<unsigned char>(camel[i]);
        if (std::isupper(c) != 0) {
            // `WebkitX` is the vendor prefix `-webkit-x`; `backgroundColor` is `background-color`.
            if (i == 0 || !out.empty()) {
                out += '-';
            }
            out += static_cast<char>(std::tolower(c));
        } else {
            out += static_cast<char>(c);
        }
    }
    return out;
}

std::vector<std::string> sx_properties(std::string_view key) {
    for (const Alias& alias : kAliases) {
        if (alias.key == key) {
            std::vector<std::string> out{std::string(alias.first)};
            if (!alias.second.empty()) {
                out.emplace_back(alias.second);
            }
            return out;
        }
    }
    return {kebab_case(key)};
}

bool is_spacing_property(std::string_view p) {
    return starts_with(p, "margin") || starts_with(p, "padding") || p == "gap" || p == "row-gap" ||
           p == "column-gap";
}

bool is_sizing_property(std::string_view p) {
    return p == "width" || p == "height" || p == "min-width" || p == "max-width" ||
           p == "min-height" || p == "max-height";
}

bool is_unitless_property(std::string_view p) {
    constexpr std::array kUnitless{"opacity",     "z-index",     "flex",
                                   "flex-grow",   "flex-shrink", "font-weight",
                                   "line-height", "order",       "aspect-ratio"};
    return std::find(kUnitless.begin(), kUnitless.end(), p) != kUnitless.end();
}

bool is_color_property(std::string_view p) {
    return p == "color" || p == "background-color" || p == "border-color" || p == "fill" ||
           p == "stroke" || p == "outline-color" || p == "text-decoration-color";
}

std::optional<std::string> palette_token(std::string_view path) {
    // The paths the bundled themes already define map to their own token (ADR-064 naming); every
    // other path keeps the mechanical `--color-<group>-<shade>` spelling, which the project theme
    // defines (`is_builtin_token` tells the two apart).
    for (const auto& [from, to] : kBuiltinTokens) {
        if (from == path) {
            return std::string(to);
        }
    }
    // `group.shade` or `group.shade.variant` over MUI's palette groups, or the bare `divider`.
    constexpr std::array kGroups{"primary", "secondary",  "error",  "warning", "info",  "success",
                                 "text",    "background", "action", "grey",    "common"};
    std::string out = "--color";
    std::size_t start = 0;
    bool first = true;
    if (path == "divider") {
        return std::string("--color-divider");
    }
    while (start <= path.size()) {
        std::size_t end = path.find('.', start);
        if (end == std::string_view::npos) {
            end = path.size();
        }
        const std::string_view part = path.substr(start, end - start);
        if (part.empty() || !std::all_of(part.begin(), part.end(), [](char c) {
                return std::isalnum(static_cast<unsigned char>(c)) != 0;
            })) {
            return std::nullopt;
        }
        if (first && std::find(kGroups.begin(), kGroups.end(), part) == kGroups.end()) {
            return std::nullopt;
        }
        first = false;
        out += '-' + kebab_case(part);
        start = end + 1;
    }
    return out.size() > std::string_view("--color").size() + 1 && std::ranges::count(path, '.') >= 1
               ? std::optional<std::string>(out)
               : std::nullopt;
}

bool is_builtin_token(std::string_view token) {
    if (token == "--radius-md") {
        return true;
    }
    for (const auto& [from, to] : kBuiltinTokens) {
        if (to == token) {
            return true;
        }
    }
    return false;
}

std::optional<int> breakpoint_min_width(std::string_view key) {
    constexpr std::array<std::pair<std::string_view, int>, 5> kPoints{
        {{"xs", 0}, {"sm", 600}, {"md", 900}, {"lg", 1200}, {"xl", 1536}}};
    for (const auto& [name, width] : kPoints) {
        if (name == key) {
            return width;
        }
    }
    return std::nullopt;
}

} // namespace tessera::port_check
