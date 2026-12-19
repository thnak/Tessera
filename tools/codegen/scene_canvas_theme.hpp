// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/ui/style/stylesheet/prepared_stylesheet.hpp"

#include <optional>
#include <string>
#include <string_view>

// The canvas session's staged theme asset (issue #1182, compiler-wasm.md section 10.2): what the
// page hands over with `tessera_canvas_set_theme`, as the cascade applies it.
namespace tessera::compiler::codegen::cli {

// The theme sheet in force (`prepare_theme_stylesheet` of the active theme) and a key of its
// tokens, so a re-staging that changes no token is recognised and costs no restyle and no frame.
struct AppliedTheme {
    std::optional<tessera::ui::style::PreparedStyleSheet> sheet;
    std::string key;
};

// What staging a theme asset did.
struct ThemeStageResult {
    // The asset text was accepted: parsed and applied, or empty (the theme was cleared).
    bool accepted = true;
    // The running tree was restyled, so a frame is owed. False for an identical re-staging, a
    // refused asset, and a staging before any evaluation (the next `start()` picks it up).
    bool changed = false;
    // Why the asset was refused (the theme parser's message); the previous theme stays in force.
    std::string error;
};

// The hand-over's answer as one JSON object on one line: `{"themeVersion":1,"ok":true,
// "accepted":<bool>,"changed":<bool>,"error":"..."}`. `ok` is true when a session took the call
// (`session_present`), which is the field the page has always read; the rest is new in #1182.
[[nodiscard]] std::string theme_stage_report_json(const ThemeStageResult& result,
                                                  bool session_present);

} // namespace tessera::compiler::codegen::cli
