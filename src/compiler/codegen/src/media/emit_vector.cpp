// SPDX-License-Identifier: MIT

// `Path` -> `PaintKind::Vector` (docs/design/compiler.md section 11). `PaintVectorStyle::asset` is
// an embedded-asset name, while the intrinsic carries inline `d` + `viewBox`. Codegen therefore
// synthesizes one SVG document per `Path` node from the literal props, embeds the exact bytes as a
// generated asset bundle, and names that asset in the emitted `PaintData`. The existing
// asset -> SVG decode -> path rasterizer chain paints it: no new paint payload and no new RHI path.
//
// Determinism: every byte is a function of the IR (fixed attribute order, shortest round-trip
// numbers, no timestamps, no map iteration order, no locale). Regenerating the same source is
// byte-identical, and the asset name is derived from the stable identity (`uiId`, the salt-derived
// node identity) so inserting an unrelated node does not rename it.

#include "emit_vector.hpp"
#include "emit_vector_gradient.hpp"
#include "emit_vector_hint.hpp"
#include "emit_vector_stroke.hpp"
#include "plan/media_sites.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <variant>
#include <vector>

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

// The four characters that would end an attribute value or start markup. `d` is path data (no
// markup characters in well-formed input) and the colours are CSS tokens, so escaping keeps a
// malformed literal from producing a document the decoder must reject.
std::string xml_attribute(std::string_view text) {
    std::string out;
    out.reserve(text.size());
    for (const char c : text) {
        switch (c) {
        case '&':
            out += "&amp;";
            break;
        case '<':
            out += "&lt;";
            break;
        case '>':
            out += "&gt;";
            break;
        case '"':
            out += "&quot;";
            break;
        default:
            out += c;
            break;
        }
    }
    return out;
}

// Shortest round-trip text, the same rule the expression emitter uses for doubles. `to_chars` is
// locale-independent, so a `strokeWidth` never depends on the host locale.
std::string number_text(double value) {
    char buffer[64];
    const std::to_chars_result result = std::to_chars(buffer, buffer + sizeof buffer, value);
    return std::string(buffer, result.ptr);
}

bool is_separator(char c) {
    return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == ',';
}

// The spec's `viewBox` rule (jsx-subset-v1 section 11.1): four numbers, width and height greater
// than zero. A malformed value is rejected here instead of producing a document the runtime
// decoder silently drops.
bool valid_view_box(std::string_view text) {
    std::array<double, 4> values{};
    std::size_t count = 0;
    std::size_t index = 0;
    while (index < text.size()) {
        while (index < text.size() && is_separator(text[index])) {
            ++index;
        }
        if (index >= text.size()) {
            break;
        }
        if (count == values.size()) {
            return false;
        }
        const char* begin = text.data() + index;
        const char* end = text.data() + text.size();
        double value = 0.0;
        const std::from_chars_result parsed = std::from_chars(begin, end, value);
        if (parsed.ec != std::errc{}) {
            return false;
        }
        values[count++] = value;
        index = static_cast<std::size_t>(parsed.ptr - text.data());
        if (index < text.size() && !is_separator(text[index])) {
            return false;
        }
    }
    if (count != values.size()) {
        return false;
    }
    return values[2] > 0.0 && values[3] > 0.0;
}

bool safe_identity(std::string_view text) {
    if (text.empty()) {
        return false;
    }
    for (const char c : text) {
        const bool allowed = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                             (c >= '0' && c <= '9') || c == '.' || c == '_' || c == '-';
        if (!allowed) {
            return false;
        }
    }
    return true;
}

// The embedded-asset name of one `Path` node: `vector/<Component>/<identity>.svg`. `identity` is
// the node's stable `uiId` (the salt-derived identity from src/compiler/ids) so an unrelated node
// insertion does not rename the asset; without an identity salt the pre-order ordinal is the
// deterministic placeholder, exactly like the generated `NodeId`.
std::string asset_name_of(std::string_view component_name, const ir::Node& node, unsigned ordinal) {
    const std::string identity =
        safe_identity(node.ui_id) ? node.ui_id : "node" + std::to_string(ordinal);
    return "vector/" + std::string(component_name) + "/" + identity + ".svg";
}

bool is_current_color(std::string_view value) {
    constexpr std::string_view kName = "currentcolor";
    if (value.size() != kName.size()) {
        return false;
    }
    for (std::size_t i = 0; i < kName.size(); ++i) {
        const char c = value[i];
        const char lower = (c >= 'A' && c <= 'Z') ? static_cast<char>(c - 'A' + 'a') : c;
        if (lower != kName[i]) {
            return false;
        }
    }
    return true;
}

bool build_svg(std::string_view view_box, std::string_view d, std::string_view fill,
               std::string_view stroke, std::string_view stroke_width, const PathExtras& extras,
               const std::optional<svg_gradient::Gradient>& fill_gradient,
               const std::optional<svg_gradient::Gradient>& stroke_gradient, std::string& svg) {
    // Fixed attribute order and no optional attributes: the bytes are a pure function of the IR.
    svg.clear();
    svg += "<svg xmlns=\"http://www.w3.org/2000/svg\" viewBox=\"";
    svg += xml_attribute(view_box);
    svg += "\">";
    if (fill_gradient || stroke_gradient) {
        svg += "<defs>";
        if (fill_gradient) {
            svg += gradient_markup("fg", *fill_gradient);
        }
        if (stroke_gradient) {
            svg += gradient_markup("sg", *stroke_gradient);
        }
        svg += "</defs>";
    }
    svg += "<path d=\"";
    svg += xml_attribute(d);
    svg += "\" fill=\"";
    if (fill_gradient) {
        svg += "url(#fg)";
    } else {
        svg += xml_attribute(fill);
    }
    svg += "\" stroke=\"";
    if (stroke_gradient) {
        svg += "url(#sg)";
    } else {
        svg += xml_attribute(stroke);
    }
    svg += "\" stroke-width=\"";
    svg += stroke_width; // already formatted number text, never user text
    svg += "\"";
    append_path_extras(extras, svg);
    svg += "/></svg>";
    return true;
}

} // namespace

bool build_vector_payload(std::string_view component_name, const ir::Node& node, unsigned ordinal,
                          VectorPayload& payload, std::string& error) {
    std::optional<std::string_view> d = literal_text_of(prop_of(node, "d"));
    if (!d) {
        if (prop_of(node, "d") == nullptr) {
            return fail(error, "`Path` node `" + node.id + "` has no `d`");
        }
        // A dynamic `d` (applied at run time): the document only supplies the paint, so it draws a
        // unit square the run-time geometry replaces.
        d = "M0 0H1V1H0Z";
        payload.dynamic_path = true;
    }
    if (d->empty()) {
        return fail(error, "`Path` node `" + node.id + "` has an empty `d`");
    }
    const std::optional<std::string_view> view_box = literal_text_of(prop_of(node, "viewBox"));
    if (!view_box) {
        return fail(error, "`Path` node `" + node.id +
                               "` has no literal `viewBox`; only a string literal is supported");
    }
    if (!valid_view_box(*view_box)) {
        return fail(error, "`Path` node `" + node.id + "` has `viewBox` `" +
                               std::string(*view_box) +
                               "`; expected four numbers with width and height greater than zero");
    }

    std::string fill = "none";
    if (const ir::Expr* value = prop_of(node, "fill")) {
        const std::optional<std::string_view> text = literal_text_of(value);
        if (!text) {
            return fail(error, "`Path` node `" + node.id +
                                   "` has a non-literal `fill`; only a literal is supported");
        }
        if (!check_var_paint(node, "fill", *text, error)) {
            return false;
        }
        fill = std::string(*text);
    }
    std::string stroke = "none";
    if (const ir::Expr* value = prop_of(node, "stroke")) {
        const std::optional<std::string_view> text = literal_text_of(value);
        if (!text) {
            return fail(error, "`Path` node `" + node.id +
                                   "` has a non-literal `stroke`; only a literal is supported");
        }
        if (!check_var_paint(node, "stroke", *text, error)) {
            return false;
        }
        stroke = std::string(*text);
    }
    std::string stroke_width = "1";
    if (const ir::Expr* value = prop_of(node, "strokeWidth")) {
        if (value->kind != ir::ExprKind::Literal) {
            return fail(error, "`Path` node `" + node.id +
                                   "` has a non-literal `strokeWidth`; only a number literal is "
                                   "supported");
        }
        if (const auto* whole = std::get_if<std::int64_t>(&value->literal)) {
            stroke_width = std::to_string(*whole);
        } else if (const auto* number = std::get_if<double>(&value->literal)) {
            stroke_width = number_text(*number);
        } else {
            return fail(error, "`Path` node `" + node.id +
                                   "` has a `strokeWidth` that is not a number literal");
        }
    }

    PathExtras extras;
    if (!read_path_extras(node, extras, error)) {
        return false;
    }

    std::optional<svg_gradient::Gradient> fill_gradient;
    if (!read_gradient_prop(node, "fillGradient", fill_gradient, error)) {
        return false;
    }
    std::optional<svg_gradient::Gradient> stroke_gradient;
    if (!read_gradient_prop(node, "strokeGradient", stroke_gradient, error)) {
        return false;
    }
    if (fill_gradient && prop_of(node, "fill") != nullptr) {
        return fail(error, "`Path` node `" + node.id +
                               "` has both `fill` and `fillGradient`; the `<svg>` rewrite resolves "
                               "a paint server to exactly one of them");
    }
    if (stroke_gradient && prop_of(node, "stroke") != nullptr) {
        return fail(error, "`Path` node `" + node.id +
                               "` has both `stroke` and `strokeGradient`; the `<svg>` rewrite "
                               "resolves a paint server to exactly one of them");
    }

    std::string fill_css;
    std::string stroke_css;
    lift_var_paint(fill, "#000000", extras.opacity, extras.fill_opacity, fill_css);
    lift_var_paint(stroke, "transparent", extras.opacity, extras.stroke_opacity, stroke_css);
    std::string dash_css;
    if (!read_path_dasharray(node, dash_css, error)) {
        return false;
    }

    // `currentColor` is a tint, not a document color: the document paints it white and the paint
    // pass multiplies by the node's `color`. A tint colors the whole document, so it cannot be
    // mixed with a literal color on the same node.
    const bool fill_current = is_current_color(fill);
    const bool stroke_current = is_current_color(stroke);
    const bool literal_paint = (!fill_current && fill != "none" && fill_css.empty()) ||
                               (!stroke_current && stroke != "none" && stroke_css.empty()) ||
                               fill_gradient || stroke_gradient;
    if ((fill_current || stroke_current) && literal_paint) {
        return fail(error, "`Path` node `" + node.id +
                               "` mixes `currentColor` with a literal color; split it into two "
                               "`Path` nodes (the tint colors a whole document)");
    }
    if (fill_current) {
        fill = "#ffffff";
    }
    if (stroke_current) {
        stroke = "#ffffff";
    }

    payload = VectorPayload{};
    payload.tint_current_color = fill_current || stroke_current;
    payload.fill_css = std::move(fill_css);
    payload.stroke_css = std::move(stroke_css);
    payload.dash_css = std::move(dash_css);
    payload.asset_name = asset_name_of(component_name, node, ordinal);
    build_svg(*view_box, *d, fill, stroke, stroke_width, extras, fill_gradient, stroke_gradient,
              payload.svg);
    if (const ir::Expr* label = prop_of(node, "label")) {
        const std::optional<std::string_view> text = literal_text_of(label);
        if (!text) {
            return fail(error, "`Path` node `" + node.id +
                                   "` has a non-literal `label`; only a string literal is "
                                   "supported as the accessible name");
        }
        payload.label = std::string(*text);
        payload.has_label = !payload.label.empty();
    }
    return true;
}

namespace {

// Pre-order walk matching emit_node's ordinal numbering: every node, then the item template of a
// virtual collection. `in_template` only affects nothing here (a `Path` in a list template still
// has one static document shared by every item), so the walk is a plain pre-order.
bool collect_walk(const ir::Component& component, const ir::Node& node, unsigned& ordinal,
                  std::vector<VectorAsset>& assets, std::string& error) {
    const unsigned self = ++ordinal;
    if (node.kind == ir::NodeKind::Path) {
        VectorPayload payload;
        if (!build_vector_payload(component.name, node, self, payload, error)) {
            return false;
        }
        assets.push_back(VectorAsset{std::move(payload.asset_name), std::move(payload.svg)});
    }
    for (const ir::Node& child : node.children) {
        if (!collect_walk(component, child, ordinal, assets, error)) {
            return false;
        }
    }
    if (node.item_template &&
        !collect_walk(component, *node.item_template, ordinal, assets, error)) {
        return false;
    }
    return true;
}

// The icons of the `Video`/`AudioPlayer` chrome (src/ui/media/view/media_chrome.cpp names them).
// They join the bundle of a module that plays something and are painted in the button's `color`.
constexpr std::pair<std::string_view, std::string_view> kMediaIcons[] = {
    {"fullscreen", "M4 9V4h5v2H6v3zM15 4h5v5h-2V6h-3zM4 15h2v3h3v2H4zM18 15h2v5h-5v-2h3z"},
    {"muted", "M4 9v6h4l5 5V4L8 9zM15.9 8.5L14.5 9.9 16.6 12l-2.1 2.1 1.4 1.4 2.1-2.1 2.1 2.1 "
              "1.4-1.4-2.1-2.1 2.1-2.1-1.4-1.4-2.1 2.1z"},
    {"pause", "M6 5h4v14H6zM14 5h4v14h-4z"},
    {"play", "M8 5v14l11-7z"},
    {"volume", "M4 9v6h4l5 5V4L8 9zM15 8.5c1.2.7 2 2 2 3.5s-.8 2.8-2 3.5z"},
};

void add_media_icons(const ir::IrModule& module, std::vector<VectorAsset>& assets) {
    const bool plays = std::any_of(
        module.components.begin(), module.components.end(), [](const ir::Component& component) {
            const std::vector<MediaSite> sites = collect_media_sites(component.root);
            return std::any_of(sites.begin(), sites.end(),
                               [](const MediaSite& site) { return is_media_node(*site.node); });
        });
    if (!plays) {
        return;
    }
    for (const auto& [name, path] : kMediaIcons) {
        assets.push_back(VectorAsset{"vector/tmed/" + std::string(name) + ".svg",
                                     "<svg xmlns=\"http://www.w3.org/2000/svg\" viewBox=\"0 0 24 "
                                     "24\"><path fill=\"#ffffff\" "
                                     "d=\"" +
                                         std::string(path) + "\"/></svg>"});
    }
}

} // namespace

bool collect_vector_assets(const ir::IrModule& module, std::vector<VectorAsset>& assets,
                           std::string& error) {
    std::vector<const ir::Component*> components;
    components.reserve(module.components.size());
    for (const ir::Component& component : module.components) {
        components.push_back(&component);
    }
    std::sort(components.begin(), components.end(),
              [](const ir::Component* left, const ir::Component* right) {
                  return left->name < right->name;
              });
    for (const ir::Component* component : components) {
        unsigned ordinal = 0;
        if (!collect_walk(*component, component->root, ordinal, assets, error)) {
            return false;
        }
    }
    add_media_icons(module, assets);
    // The bundle's lookup invariant is a table sorted by normalized name, so this order is part of
    // the emitted bytes. A duplicate name would mean two documents claim one asset; reject it
    // instead of silently dropping one.
    std::sort(assets.begin(), assets.end(), [](const VectorAsset& left, const VectorAsset& right) {
        return left.name < right.name;
    });
    for (std::size_t i = 1; i < assets.size(); ++i) {
        if (assets[i - 1].name == assets[i].name) {
            return fail(error, "two `Path` nodes synthesize the same asset name `" +
                                   assets[i].name + "`; the node identity is not unique");
        }
    }
    return true;
}

bool emit_vector_paint(CppWriter& writer, const ir::Node& node, std::string_view component_name,
                       unsigned ordinal, std::string_view variable, std::string& error) {
    VectorPayload payload;
    if (!build_vector_payload(component_name, node, ordinal, payload, error)) {
        return false;
    }
    const std::string paint = "paint_" + std::string(variable);
    writer.line("tessera::ui::PaintData " + paint + ";");
    writer.line(paint + ".kind = tessera::ui::PaintKind::Vector;");
    writer.line(paint + ".vector_mut().asset = \"" + payload.asset_name + "\";");
    if (payload.tint_current_color) {
        writer.line(paint + ".vector_mut().tint_current_color = true;");
    }
    writer.line(std::string(variable) + "->set_paint_data(std::move(" + paint + "));");
    const std::pair<std::string_view, const std::string&> hints[] = {
        {"-attr-fill", payload.fill_css},
        {"-attr-stroke", payload.stroke_css},
        {"-attr-stroke-dasharray", payload.dash_css},
    };
    for (const auto& [name, css] : hints) {
        if (!css.empty()) {
            writer.line(std::string(variable) + "->set_inline_style_text(\"" + std::string(name) +
                        "\", " + literal_text(ir::LiteralValue{css}) + ");");
        }
    }
    return true;
}

bool emit_vector_label(CppWriter& writer, const ir::Node& node, std::string_view variable,
                       std::string& error) {
    const ir::Expr* label = prop_of(node, "label");
    if (label == nullptr) {
        return true;
    }
    if (prop_of(node, "aria-label") != nullptr) {
        return true; // an explicit aria-label already wins the name precedence
    }
    const std::optional<std::string_view> text = literal_text_of(label);
    if (!text) {
        return fail(error, "`Path` node `" + node.id +
                               "` has a non-literal `label`; only a string literal is supported "
                               "as the accessible name");
    }
    if (!text->empty()) {
        writer.line(std::string(variable) + "->set_aria(tessera::ui::AriaKey::Label, " +
                    literal_text(ir::LiteralValue{std::string(*text)}) + ");");
    }
    return true;
}

} // namespace tessera::compiler::codegen::internal
