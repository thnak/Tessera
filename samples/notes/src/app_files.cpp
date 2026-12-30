// SPDX-License-Identifier: MIT

#include "app_files.hpp"

#include "tessera/app/host.hpp"
#include "tessera/ui/style/theme/theme_asset.hpp"

#include <chrono>
#include <ctime>
#include <fstream>
#include <iostream>
#include <iterator>

namespace notes {
namespace {

constexpr const char* kFontCandidates[] = {
    "assets/fonts/Inter-Regular.ttf",
    "assets/fonts/NotoSans-Regular.ttf",
};
constexpr const char* kLibrarySheets[] = {
    "button.css",      "switch.css",    "radio.css",  "divider.css", "layout.css",
    "card.css",        "textfield.css", "banner.css", "chip.css",    "tabs.css",
    "alertdialog.css", "icon.css",      "sidebar.css"};

} // namespace

std::string read_text(const std::string& path) {
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        return {};
    }
    return std::string((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
}

std::string resolve_font() {
    for (const char* candidate : kFontCandidates) {
        if (!read_text(candidate).empty()) {
            return candidate;
        }
    }
    return kFontCandidates[0];
}

std::vector<std::string> stylesheet_paths() {
    std::vector<std::string> paths;
    for (const char* sheet : kLibrarySheets) {
        paths.push_back(std::string("packages/tessera-ui/") + sheet);
    }
    for (const char* sheet : {"ui/app.css", "ui/detail.css", "ui/narrow.css"}) {
        paths.emplace_back(sheet);
    }
    return paths;
}

std::string load_css() {
    std::string css;
    for (const std::string& sheet : stylesheet_paths()) {
        const std::string part = read_text(sheet);
        if (part.empty() && sheet.starts_with("ui/")) {
            return {};
        }
        css += part + "\n";
    }
    return css;
}

bool configure_theme(tessera::app::AppHost& host, const std::string& theme) {
    const auto asset = tessera::ui::style::parse_theme_asset(
        read_text("packages/tessera-ui/themes/instrument.theme.json"));
    if (!asset) {
        std::cerr << "notes: theme asset: " << asset.error().message << "\n";
        return false;
    }
    host.register_embedded_theme(tessera::ui::style::serialize_theme_asset(*asset));
    return host.set_theme(theme);
}

std::string now_label() {
    const std::time_t t = std::chrono::system_clock::to_time_t(std::chrono::system_clock::now());
    std::tm tm{};
#if defined(_WIN32)
    localtime_s(&tm, &t);
#else
    localtime_r(&t, &tm);
#endif
    char text[32];
    std::strftime(text, sizeof text, "%Y-%m-%d %H:%M", &tm);
    return text;
}

} // namespace notes
