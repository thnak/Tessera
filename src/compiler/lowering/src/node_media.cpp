// SPDX-License-Identifier: MIT

// `<video>` / `<audio>` lowering (docs/specs/media-components-v1.md section 3.2; #1301, #1793):
// the HTML attributes map onto the `Video` / `AudioPlayer` components, `src` and `<source>`
// children fill `Node::media_sources`, ignored attributes get one diagnostic each and `<track>`
// is deferred with a warning. Split from node_alias_attributes.cpp and node_children.cpp so both
// stay inside the size limit.

#include "node_lowering_internal.hpp"
#include "node_media_props.hpp"

#include <charconv>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

namespace tessera::compiler::lowering::internal {
namespace {

constexpr std::string_view kIgnoredCode = "TESSERA_JSX_MEDIA_ATTR_IGNORED";
constexpr std::string_view kTrackDeferredCode = "TESSERA_JSX_MEDIA_TRACK_DEFERRED";
constexpr std::string_view kAutoplayUnmutedCode = "TESSERA_JSX_MEDIA_AUTOPLAY_UNMUTED";

bool is_media_tag(std::string_view tag) {
    return tag == "video" || tag == "audio";
}

bool is_media_kind(ir::NodeKind kind) {
    return kind == ir::NodeKind::Video || kind == ir::NodeKind::AudioPlayer;
}

bool is_ignored_media_attribute(std::string_view name) {
    return name == "playsInline" || name == "crossorigin" || name == "crossOrigin" ||
           name == "controlslist" || name == "controlsList" || name == "disablePictureInPicture" ||
           name == "disableRemotePlayback";
}

void put_prop(ir::Node& node, std::string_view name, ir::ExprPtr value) {
    node.props[std::string(name)] = std::move(value);
}

void note_media_warning(NodeState& state, std::string_view code, std::string message,
                        jsx::Span span, std::string_view suggestion) {
    state.warnings.push_back(jsx::Diagnostic{
        code, jsx::Severity::Warning, std::move(message), state.context.source_map.resolve(span),
        std::string(suggestion), std::nullopt, std::string(state.context.file)});
}

bool has_attribute(const jsx::JsxNode& element, std::string_view name) {
    for (const jsx::JsxAttribute& attribute : element.attributes) {
        if (attribute.name == name) {
            return true;
        }
    }
    return false;
}

// A boolean HTML attribute: a bare flag, a string literal (HTML boolean attributes are true when
// present), a boolean expression, or a dynamic expression kept as a prop.
bool lower_boolean_attribute(NodeState& state, const jsx::JsxAttribute& attribute,
                             std::string_view name, ir::Node& node) {
    if (attribute.kind == jsx::JsxAttrKind::Flag) {
        put_prop(node, name, ir::make_literal(true));
        return true;
    }
    if (attribute.kind == jsx::JsxAttrKind::String) {
        put_prop(node, name, ir::make_literal(true));
        return true;
    }
    if (attribute.kind == jsx::JsxAttrKind::Expression && attribute.expr) {
        if (attribute.expr->kind == jsx::ExprKind::Boolean) {
            put_prop(node, name, ir::make_literal(attribute.expr->boolean));
            return true;
        }
        ir::ExprPtr lowered = lower_node_expression(state, *attribute.expr);
        if (!lowered) {
            return false;
        }
        put_prop(node, name, std::move(lowered));
        return true;
    }
    fail_node(state, "TESSERA_IR_UNSUPPORTED",
              "`" + std::string(name) + "` on `<video>`/`<audio>` takes a boolean", attribute.span,
              "write the bare attribute or an expression");
    return false;
}

bool lower_media_length(NodeState& state, const jsx::JsxAttribute& attribute, std::string_view name,
                        ir::Node& node) {
    std::optional<std::string> text;
    if (attribute.kind == jsx::JsxAttrKind::String) {
        text = attribute.string_value;
    } else if (attribute.kind == jsx::JsxAttrKind::Expression && attribute.expr &&
               attribute.expr->kind == jsx::ExprKind::Number) {
        text = px_text(attribute.expr->number);
        if (!text) {
            fail_node(state, "TESSERA_IR_LITERAL", "the style number is not finite",
                      attribute.span);
            return false;
        }
    } else if (attribute.kind == jsx::JsxAttrKind::Expression && attribute.expr &&
               attribute.expr->kind == jsx::ExprKind::String) {
        text = attribute.expr->text;
    }
    if (!text) {
        fail_node(state, "TESSERA_IR_UNSUPPORTED",
                  "`" + std::string(name) + "` on `<video>`/`<audio>` takes a number or a string",
                  attribute.span, "write `width={320}` or `width=\"320\"`");
        return false;
    }
    if (node.style.find(std::string(name)) != node.style.end()) {
        fail_node(state, "TESSERA_JSX_PROP_CONFLICT",
                  "`" + std::string(name) + "` conflicts with `style." + std::string(name) + "`",
                  attribute.span, "keep one: the attribute or `style={{ ... }}`");
        return false;
    }
    node.style[std::string(name)] = ir::make_literal(std::move(*text) + "px");
    return true;
}

bool lower_current_time(NodeState& state, const jsx::JsxAttribute& attribute, ir::Node& node) {
    if (attribute.kind == jsx::JsxAttrKind::Expression && attribute.expr) {
        if (attribute.expr->kind == jsx::ExprKind::Number) {
            put_prop(node, "position", ir::make_literal(attribute.expr->number));
            return true;
        }
        ir::ExprPtr lowered = lower_node_expression(state, *attribute.expr);
        if (!lowered) {
            return false;
        }
        put_prop(node, "position", std::move(lowered));
        return true;
    }
    std::string text;
    if (attribute.kind == jsx::JsxAttrKind::String) {
        text = attribute.string_value;
    } else {
        fail_node(state, "TESSERA_IR_UNSUPPORTED",
                  "`currentTime` on `<video>`/`<audio>` takes a number of seconds", attribute.span,
                  "write `currentTime={12.5}` or `currentTime=\"12.5\"`");
        return false;
    }
    double value = 0.0;
    const char* begin = text.data();
    const char* end = begin + text.size();
    const auto parsed = std::from_chars(begin, end, value);
    if (parsed.ec != std::errc{} || parsed.ptr != end || !std::isfinite(value)) {
        fail_node(state, "TESSERA_IR_UNSUPPORTED",
                  "`currentTime` on `<video>`/`<audio>` takes a number of seconds", attribute.span,
                  "write a plain number such as `12.5`");
        return false;
    }
    put_prop(node, "position", ir::make_literal(value));
    return true;
}

bool lower_preload_value(NodeState& state, const jsx::JsxAttribute& attribute, ir::Node& node) {
    std::optional<std::string> text;
    if (attribute.kind == jsx::JsxAttrKind::String) {
        text = attribute.string_value;
    } else if (attribute.kind == jsx::JsxAttrKind::Expression && attribute.expr &&
               attribute.expr->kind == jsx::ExprKind::String) {
        text = attribute.expr->text;
    }
    if (!text || (*text != "none" && *text != "metadata" && *text != "auto")) {
        fail_node(state, "TESSERA_JSX_SUBSET_HTML_ATTR",
                  "`preload` on `<video>`/`<audio>` is \"none\", \"metadata\" or \"auto\"",
                  attribute.span, "write `preload=\"metadata\"` (the default) or omit it");
        return false;
    }
    put_prop(node, "preload", ir::make_literal(std::move(*text)));
    return true;
}

bool lower_media_src(NodeState& state, const jsx::JsxAttribute& attribute, ir::Node& node) {
    std::optional<std::string> text;
    if (attribute.kind == jsx::JsxAttrKind::String) {
        text = attribute.string_value;
    } else if (attribute.kind == jsx::JsxAttrKind::Expression && attribute.expr &&
               attribute.expr->kind == jsx::ExprKind::String) {
        text = attribute.expr->text;
    }
    if (!text || text->empty()) {
        fail_node(state, "TESSERA_IR_UNSUPPORTED",
                  "`src` on `<video>`/`<audio>` takes a non-empty string literal or a `sources` "
                  "prop",
                  attribute.span, "write `src=\"clips/hero.mp4\"` or pass `sources` to `Video`");
        return false;
    }
    if (!node.media_sources.empty()) {
        fail_node(state, "TESSERA_JSX_PROP_CONFLICT",
                  "`src` conflicts with another media source on the same element", attribute.span,
                  "keep one `src` or a list of `<source>` children");
        return false;
    }
    node.media_sources.push_back(ir::MediaSourceDecl{std::move(*text), {}});
    return true;
}

} // namespace

std::optional<bool> lower_media_attribute(NodeState& state, const ElementInfo& element,
                                          const jsx::JsxAttribute& attribute, ir::Node& node) {
    const std::string_view name = attribute.name;
    if (is_media_kind(element.kind) && name == "sources") {
        return lower_media_sources(state, attribute, node);
    }
    if (!is_media_tag(element.alias_tag)) {
        return std::nullopt;
    }
    if (name == "src") {
        return lower_media_src(state, attribute, node);
    }
    if (name == "poster") {
        if (attribute.kind == jsx::JsxAttrKind::String && !attribute.string_value.empty()) {
            put_prop(node, "poster", ir::make_literal(attribute.string_value));
            return true;
        }
        if (attribute.kind == jsx::JsxAttrKind::Expression && attribute.expr) {
            ir::ExprPtr lowered = lower_node_expression(state, *attribute.expr);
            if (!lowered) {
                return false;
            }
            put_prop(node, "poster", std::move(lowered));
            return true;
        }
        fail_node(state, "TESSERA_IR_UNSUPPORTED",
                  "`poster` on `<video>`/`<audio>` takes a non-empty string or expression",
                  attribute.span, "write `poster=\"thumbnails/hero.png\"`");
        return false;
    }
    if (name == "width" || name == "height") {
        return lower_media_length(state, attribute, name, node);
    }
    if (name == "controls" || name == "loop" || name == "muted") {
        return lower_boolean_attribute(state, attribute, name, node);
    }
    if (name == "defaultMuted") {
        return lower_boolean_attribute(state, attribute, "muted", node);
    }
    if (name == "currentTime") {
        return lower_current_time(state, attribute, node);
    }
    if (name == "preload") {
        return lower_preload_value(state, attribute, node);
    }
    if (name == "autoplay") {
        return lower_boolean_attribute(state, attribute, "playing", node);
    }
    if (is_ignored_media_attribute(name)) {
        note_media_warning(state, kIgnoredCode,
                           "`" + std::string(name) + "` on `<" + std::string(element.alias_tag) +
                               ">` has no native meaning: ignored",
                           attribute.span, "delete the attribute; it has no effect");
        return true;
    }
    return std::nullopt;
}

bool check_media_attributes(NodeState& state, const jsx::JsxNode& element,
                            const ElementInfo& info) {
    if (!is_media_tag(info.alias_tag)) {
        return true;
    }
    const bool muted = has_attribute(element, "muted");
    const bool default_muted = has_attribute(element, "defaultMuted");
    const bool autoplay = has_attribute(element, "autoplay");
    if (muted && default_muted) {
        fail_node(state, "TESSERA_JSX_PROP_CONFLICT",
                  "`muted` and `defaultMuted` conflict on `<" + std::string(info.alias_tag) + ">`",
                  element.tag_span, "keep one: `muted` or the uncontrolled `defaultMuted`");
        return false;
    }
    if (autoplay && !muted && !default_muted) {
        fail_node(state, kAutoplayUnmutedCode,
                  "`autoplay` on `<" + std::string(info.alias_tag) +
                      ">` needs `muted` or `defaultMuted`: a screen never makes sound without "
                      "user intent",
                  element.tag_span, "add `muted` or use `playing` with user intent");
        return false;
    }
    return true;
}

bool lower_media_children(NodeState& state, const jsx::JsxNode& element, const ElementInfo& info,
                          const std::vector<ChildItem>& items, ir::Node& node) {
    if (!is_media_kind(info.kind)) {
        return false;
    }
    const bool has_src_attribute = has_attribute(element, "src");
    for (const ChildItem& item : items) {
        if (item.kind != ChildItem::Kind::Element || item.node == nullptr) {
            fail_node(state, "TESSERA_IR_UNSUPPORTED",
                      "`<" + std::string(element.tag) +
                          ">` accepts only `<source>` and `<track>` element children",
                      item.node != nullptr ? item.node->span : element.span);
            return false;
        }
        const jsx::JsxNode& child = *item.node;
        if (child.tag == "track") {
            note_media_warning(state, kTrackDeferredCode,
                               "`<track>` is deferred (docs/specs/media-components-v1.md "
                               "decision 3): draw captions as `Text` over the surface",
                               child.span, "remove the `<track>`; text tracks come later");
            continue;
        }
        if (child.tag != "source") {
            fail_node(state, "TESSERA_IR_UNSUPPORTED",
                      "`<" + std::string(element.tag) +
                          ">` accepts only `<source>` and `<track>` "
                          "children, not `<" +
                          child.tag + ">`",
                      child.span, "use `<source src type>` or remove the child");
            return false;
        }
        if (!child.children.empty()) {
            fail_node(state, "TESSERA_IR_UNSUPPORTED",
                      "`<source>` is a void element and takes no children",
                      child.children.front() ? child.children.front()->span : child.span);
            return false;
        }
        if (has_src_attribute) {
            fail_node(state, "TESSERA_JSX_PROP_CONFLICT",
                      "`src` conflicts with a `<source>` child on `<" + std::string(element.tag) +
                          ">`",
                      child.span, "keep one `src` shorthand or the `<source>` list");
            return false;
        }
        std::string src;
        std::string type;
        for (const jsx::JsxAttribute& attribute : child.attributes) {
            if (attribute.kind == jsx::JsxAttrKind::Spread) {
                fail_node(state, "TESSERA_IR_UNSUPPORTED",
                          "a `<source>` child takes literal `src` and `type` attributes",
                          attribute.span);
                return false;
            }
            std::optional<std::string> text;
            if (attribute.kind == jsx::JsxAttrKind::String) {
                text = attribute.string_value;
            } else if (attribute.kind == jsx::JsxAttrKind::Expression && attribute.expr &&
                       attribute.expr->kind == jsx::ExprKind::String) {
                text = attribute.expr->text;
            }
            if (!text) {
                fail_node(state, "TESSERA_IR_UNSUPPORTED",
                          "`" + std::string(attribute.name) +
                              "` on `<source>` takes a string literal",
                          attribute.span);
                return false;
            }
            if (attribute.name == "src") {
                src = std::move(*text);
            } else if (attribute.name == "type") {
                type = std::move(*text);
            } else {
                fail_node(state, "TESSERA_JSX_SUBSET_HTML_ATTR",
                          "`" + std::string(attribute.name) + "` on `<source>` has no V1 meaning",
                          attribute.span, "write `src` and optionally `type`");
                return false;
            }
        }
        if (src.empty()) {
            fail_node(state, "TESSERA_IR_MALFORMED", "a `<source>` child needs a non-empty `src`",
                      child.span);
            return false;
        }
        node.media_sources.push_back(ir::MediaSourceDecl{std::move(src), std::move(type)});
    }
    return true;
}

} // namespace tessera::compiler::lowering::internal
