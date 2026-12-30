// SPDX-License-Identifier: MIT
//
// The Notes sample's file and theme helpers: reading the bundled stylesheets and font, loading the
// Instrument theme asset and formatting the saved-note timestamp. Split out of main.cpp so the
// entry point stays inside the source-size limit.
#pragma once

#include <string>
#include <vector>

namespace tessera::app {
class AppHost;
}

namespace notes {

std::string read_text(const std::string& path);
std::string resolve_font();
// The sheets the app attaches, project-relative and in cascade order; `load_css` joins them.
std::vector<std::string> stylesheet_paths();
std::string load_css();
bool configure_theme(tessera::app::AppHost& host, const std::string& theme);
// "2026-11-29 17:05", local time: the label a saved note shows.
std::string now_label();

} // namespace notes
