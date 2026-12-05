// SPDX-License-Identifier: MIT

// `Image` -> `PaintKind::Image` (docs/specs/jsx-intrinsics-v1/elements-other.md section 1,
// docs/design/resources.md section 2.2). The intrinsic carries a project-relative literal `src`;
// the embedded-asset name the sink looks up is that project path with backslashes normalized to
// '/', so codegen names the asset directly and emits no new file. The existing asset -> decode ->
// texture chain in `Painted2DSink::draw_image` paints it.

#include "emit_image.hpp"
#include "value_ops.hpp"

#include <optional>
#include <string>
#include <string_view>
#include <variant>

namespace tessera::compiler::codegen::internal {
namespace {

bool fail(std::string& error, std::string message) {
    error = "TESSERA_CODEGEN_UNSUPPORTED: " + std::move(message);
    return false;
}

const ir::Expr* prop_of(const ir::Node& node, std::string_view name) {
    const auto found = node.props.find(std::string(name));
    return found == node.props.end() ? nullptr : found->second.get();
}

std::optional<std::string_view> literal_text_of(const ir::Expr* expr) {
    if (expr == nullptr || expr->kind != ir::ExprKind::Literal) {
        return std::nullopt;
    }
    if (const auto* text = std::get_if<std::string>(&expr->literal)) {
        return std::string_view(*text);
    }
    return std::nullopt;
}

// The normalized-asset-name rule of include/tessera/ui/assets/asset_bundle.hpp (the normative
// source; codegen must not link the UI, so the ~15 lines are mirrored here exactly as
// emit_vector.cpp mirrors the equivalent charset for SVG names). '/' is the only separator, one
// optional leading '/' is stripped, no empty/"."/".." segments, no trailing '/', and only
// A-Z a-z 0-9 '.' '_' '-' '/'. Lookup is case-sensitive.
bool charset_ok(std::string_view name) {
    std::size_t segment_start = 0;
    for (std::size_t index = 0; index <= name.size(); ++index) {
        if (index == name.size() || name[index] == '/') {
            const std::string_view segment = name.substr(segment_start, index - segment_start);
            if (segment.empty() || segment == "." || segment == "..") {
                return false;
            }
            segment_start = index + 1;
            continue;
        }
        const char c = name[index];
        const bool allowed = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                             (c >= '0' && c <= '9') || c == '.' || c == '_' || c == '-';
        if (!allowed) {
            return false;
        }
    }
    return !name.empty();
}

// A literal `src` is a project-relative path. Windows style backslashes are normalized to the '/'
// the bundle name rule requires, the optional leading '/' is dropped, and the segment/charset rule
// is checked. A value with a scheme (or any ':' before the first '/') is a URL: network sources are
// issue #1300, so it is rejected here with a message that names the follow-up.
bool normalize_src(std::string_view src, std::string& out, std::string& error) {
    const std::size_t slash = src.find('/');
    const std::size_t colon = src.find(':');
    if (colon != std::string_view::npos && (slash == std::string_view::npos || colon < slash)) {
        return fail(error, "`Image` node `src` `" + std::string(src) +
                               "` is a URL; network image sources are issue #1300, so this build "
                               "accepts a project-relative path only");
    }
    std::string path(src);
    for (char& c : path) {
        if (c == '\\') {
            c = '/';
        }
    }
    if (!path.empty() && path.front() == '/') {
        path.erase(path.begin());
    }
    if (!charset_ok(path)) {
        return fail(error, "`Image` node `src` `" + std::string(src) +
                               "` is not a normalized project-relative asset path (an absolute "
                               "path, a `..` escape, an empty segment or a disallowed character)");
    }
    out = std::move(path);
    return true;
}

} // namespace

bool image_asset_name(const ir::Node& node, std::string& name, std::string& error) {
    const std::optional<std::string_view> src = literal_text_of(prop_of(node, "src"));
    if (!src) {
        return fail(error, "`Image` node `" + node.id +
                               "` needs a literal `src`; a dynamic source is deferred (write the "
                               "asset path as a string literal)");
    }
    return normalize_src(*src, name, error);
}

bool emit_image_paint(CppWriter& writer, const ir::Node& node, std::string_view variable,
                      std::string& error) {
    std::string asset;
    if (!image_asset_name(node, asset, error)) {
        return false;
    }
    // `fit="contain"` is the default and the only mode the ImageDraw contract expresses today: the
    // decoded raster is mapped inside the content box preserving aspect ratio. The other values
    // need a source-rectangle (cover/fill) or a natural-size anchor (none) the draw does not carry,
    // so they are rejected rather than silently painting `contain`.
    if (const std::optional<std::string_view> fit = literal_text_of(prop_of(node, "fit"));
        fit && *fit != "contain") {
        return fail(error, "`Image` node `" + node.id + "` has `fit=\"" + std::string(*fit) +
                               "\"`; only `contain` (the default) is implemented");
    }
    const bool decode_original =
        literal_text_of(prop_of(node, "decodeSize")).value_or("display") == "original";

    const std::string paint = "paint_" + std::string(variable);
    writer.line("tessera::ui::PaintData " + paint + ";");
    writer.line(paint + ".kind = tessera::ui::PaintKind::Image;");
    writer.line(paint + ".image.asset = " + escape_string(asset) + ";");
    if (decode_original) {
        writer.line(paint + ".image.decode_original = true;");
    }
    writer.line(std::string(variable) + "->set_paint_data(std::move(" + paint + "));");
    return true;
}

void emit_image_alt(CppWriter& writer, const ir::Node& node, std::string_view variable) {
    const ir::Expr* alt = prop_of(node, "alt");
    if (alt == nullptr) {
        return; // the schema's TESSERA_JSX_IMAGE_ALT case; nothing to map
    }
    // An explicit aria-label or aria-labelledby wins the name precedence, so `alt` must not
    // overwrite it (accessibility-v1 section 2).
    if (prop_of(node, "aria-label") != nullptr || prop_of(node, "aria-labelledby") != nullptr) {
        return;
    }
    const std::optional<std::string_view> text = literal_text_of(alt);
    if (!text) {
        return; // a dynamic alt is applied by the dynamic-metadata path when it exists
    }
    if (text->empty()) {
        // `alt=""`: decorative. `role="presentation"` drops the node and its subtree from the
        // accessibility tree (a11y_tree.cpp), the documented meaning of an empty alt.
        writer.line(std::string(variable) + "->set_role(\"presentation\");");
        return;
    }
    writer.line(std::string(variable) + "->set_aria(\"aria-label\", " + escape_string(*text) +
                ");");
}

} // namespace tessera::compiler::codegen::internal
