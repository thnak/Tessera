// SPDX-License-Identifier: MIT

// The props of `Video` and `AudioPlayer` that are not one plain value
// (docs/specs/media-components-v1.md section 3; #1301): the literal `sources` list, and the checks
// and rewrites that need the whole attribute set. The HTML tags lower in node_media.cpp and share
// both.

#include "node_media_props.hpp"

#include <string>
#include <string_view>
#include <utility>
#include <variant>

namespace tessera::compiler::lowering::internal {
namespace {

constexpr std::string_view kSourcesHint =
    "write `sources={[{ src: \"clip.mp4\", type: \"video/mp4\" }]}`, or `src={url}` for one "
    "source that changes";

bool fail_sources(NodeState& state, std::string message, jsx::Span span) {
    fail_node(state, "TESSERA_IR_UNSUPPORTED", std::move(message), span, kSourcesHint);
    return false;
}

bool has_prop(const ir::Node& node, std::string_view name) {
    const auto at = node.props.find(std::string(name));
    return at != node.props.end() && at->second != nullptr;
}

void add_class(ir::Node& node, const std::string& name) {
    const auto existing = node.props.find("className");
    if (existing == node.props.end() || !existing->second) {
        node.props["className"] = ir::make_literal(name);
        return;
    }
    const std::string* text = existing->second->kind == ir::ExprKind::Literal
                                  ? std::get_if<std::string>(&existing->second->literal)
                                  : nullptr;
    if (text != nullptr) {
        existing->second = ir::make_literal(text->empty() ? name : name + " " + *text);
    } else {
        existing->second =
            ir::make_binary("+", ir::make_literal(name + " "), std::move(existing->second));
    }
}

} // namespace

bool lower_media_sources(NodeState& state, const jsx::JsxAttribute& attribute, ir::Node& node) {
    if (attribute.kind != jsx::JsxAttrKind::Expression || !attribute.expr ||
        attribute.expr->kind != jsx::ExprKind::Array || attribute.expr->operands.empty()) {
        return fail_sources(state, "`sources` takes a non-empty array literal", attribute.span);
    }
    if (!node.media_sources.empty()) {
        fail_node(state, "TESSERA_JSX_PROP_CONFLICT",
                  "`sources` conflicts with another media source on the same element",
                  attribute.span, "keep `src` or `sources`");
        return false;
    }
    for (const jsx::ExprPtr& entry : attribute.expr->operands) {
        if (!entry || entry->kind != jsx::ExprKind::Object || entry->spread_base != nullptr ||
            !entry->computed_keys.empty()) {
            return fail_sources(state, "a media source is an object literal `{ src, type }`",
                                entry ? entry->span : attribute.span);
        }
        ir::MediaSourceDecl source;
        for (const jsx::ObjectProperty& property : entry->properties) {
            const bool is_src = property.key == "src";
            if (!is_src && property.key != "type") {
                return fail_sources(
                    state, "a media source takes only `src` and `type`, not `" + property.key + "`",
                    property.key_span);
            }
            if (!property.value || property.value->kind != jsx::ExprKind::String) {
                return fail_sources(state,
                                    "`" + property.key + "` of a media source is a string literal",
                                    property.key_span);
            }
            (is_src ? source.src : source.type) = property.value->text;
        }
        if (source.src.empty()) {
            return fail_sources(state, "a media source needs a non-empty `src`", entry->span);
        }
        node.media_sources.push_back(std::move(source));
    }
    return true;
}

bool apply_media_node(NodeState& state, const jsx::JsxNode& element, const ElementInfo& info,
                      ir::Node& node) {
    if (info.kind != ir::NodeKind::Video && info.kind != ir::NodeKind::AudioPlayer) {
        return true;
    }
    if (has_prop(node, "src") && !node.media_sources.empty()) {
        fail_node(state, "TESSERA_JSX_PROP_CONFLICT",
                  "`src` conflicts with `sources` on the same element", element.tag_span,
                  "keep `src` or `sources`");
        return false;
    }
    constexpr std::pair<std::string_view, std::string_view> kPairs[] = {
        {"playing", "defaultPlaying"}, {"position", "defaultPosition"}};
    for (const auto& [controlled, uncontrolled] : kPairs) {
        if (has_prop(node, controlled) && has_prop(node, uncontrolled)) {
            fail_node(state, "TESSERA_JSX_PROP_CONFLICT",
                      "`" + std::string(controlled) + "` and `" + std::string(uncontrolled) +
                          "` conflict on `<" + element.tag + ">`",
                      element.tag_span, "keep the controlled prop or its default, never both");
            return false;
        }
    }
    if (info.alias_tag.empty()) {
        // The HTML tags name neither: their sources may be children, and HTML has no label rule.
        if (!has_prop(node, "src") && node.media_sources.empty()) {
            fail_node(state, "TESSERA_JSX_PROP_REQUIRED",
                      "`<" + element.tag + ">` needs a `src` or `sources` prop", element.tag_span,
                      kSourcesHint);
            return false;
        }
        if (!has_prop(node, "label") && !has_prop(node, "aria-label")) {
            fail_node(state, "TESSERA_JSX_PROP_REQUIRED",
                      "`<" + element.tag + ">` needs a `label`, its accessible name",
                      element.tag_span, "write `label=\"Product tour\"`");
            return false;
        }
    } else if (!has_prop(node, "controls")) {
        node.props["controls"] = ir::make_literal(false); // HTML draws none unless asked to
    }
    if (const auto label = node.props.find("label"); label != node.props.end()) {
        if (label->second && !has_prop(node, "aria-label")) {
            node.props["aria-label"] = std::move(label->second);
        }
        node.props.erase("label");
    }
    add_class(node, info.kind == ir::NodeKind::Video ? "tmed tmed-video" : "tmed tmed-audio");
    return true;
}

} // namespace tessera::compiler::lowering::internal
