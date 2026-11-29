// SPDX-License-Identifier: MIT

// The canvas session's theme hand-over (issue #1182). The preview used to hold the theme asset's
// bytes only to measure a `token` commit's offsets in; it now also applies the asset through the
// cascade as `Origin::Theme`, the way `AppHost` does, so a Theme panel edit repaints the canvas
// without a restart (and `reload_theme_asset` has a preview-side twin).

#include "scene_canvas_session.hpp"
#include "tessera/ui/style/theme_asset.hpp"

#include <optional>
#include <string>
#include <utility>

namespace tessera::compiler::codegen::cli {
namespace {

namespace style = tessera::ui::style;

// The tokens of `theme` in asset order. Two assets that differ only in whitespace or in another
// theme's tokens have the same key, because only the active theme is injected.
std::string key_of(const style::Theme& theme) {
    std::string key = theme.id;
    for (const style::ThemeToken& token : theme.tokens) {
        key += '\n';
        key += token.name;
        key += ':';
        key += token.value;
    }
    return key;
}

void append_json_string(std::string& out, std::string_view text) {
    out += '"';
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
            if (static_cast<unsigned char>(c) < 0x20U) {
                out += ' ';
            } else {
                out += c;
            }
        }
    }
    out += '"';
}

} // namespace

std::string theme_stage_report_json(const ThemeStageResult& result, bool session_present) {
    std::string out = "{\"themeVersion\":1,\"ok\":";
    out += session_present ? "true" : "false";
    out += ",\"accepted\":";
    out += result.accepted ? "true" : "false";
    out += ",\"changed\":";
    out += result.changed ? "true" : "false";
    out += ",\"error\":";
    append_json_string(out, result.error);
    out += "}\n";
    return out;
}

ThemeStageResult CanvasSceneSession::set_theme_asset(std::string file, std::string text,
                                                     std::string theme_id) {
    ThemeStageResult result;
    // The bytes are staged whatever follows: a `token` commit measures its offsets in them, and an
    // asset that does not parse yet (mid-edit) is exactly when the patch's own reason is wanted.
    theme_file_ = std::move(file);
    theme_text_ = std::move(text);
    theme_id_ = std::move(theme_id);

    std::optional<style::PreparedStyleSheet> sheet;
    std::string key;
    if (!theme_text_.empty()) {
        const auto parsed = style::parse_theme_asset(theme_text_);
        if (!parsed) {
            // Refused text keeps the last good theme: a half-typed token never blanks the canvas.
            result.accepted = false;
            result.error = parsed.error().message;
            return result;
        }
        const style::Theme* theme = parsed->find(theme_id_);
        if (theme == nullptr) {
            theme = parsed->find(parsed->start);
        }
        if (theme != nullptr) {
            key = key_of(*theme);
            sheet = style::prepare_theme_stylesheet(*parsed, theme->id);
        }
    }
    if (key == applied_theme_.key && sheet.has_value() == applied_theme_.sheet.has_value()) {
        return result;
    }
    applied_theme_.key = std::move(key);
    applied_theme_.sheet = sheet;
    if (session_ != nullptr) {
        result.changed = session_->set_theme(std::move(sheet));
    }
    return result;
}

} // namespace tessera::compiler::codegen::cli
