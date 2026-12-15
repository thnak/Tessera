// SPDX-License-Identifier: MIT

// Alias attribute rewrites that carry a value to the scene (docs/specs/jsx-intrinsics-v1/
// html-aliases.md sections 3.5 and 3.7): `ol start`/`reversed`, `li value`, `a href`,
// `label htmlFor`, and the `a target`/`rel` values that are accepted and dropped. Split from
// node_attributes.cpp, which keeps the schema-driven props and events.

#include "node_lowering_internal.hpp"

#include <cmath>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

namespace tessera::compiler::lowering::internal {
namespace {

void put_prop(ir::Node& node, std::string_view name, ir::ExprPtr value) {
    node.props[std::string(name)] = std::move(value);
}

// A static integer: `3` or `-3`.
std::optional<std::int64_t> static_integer(const jsx::Expr& value) {
    const jsx::Expr* number = &value;
    bool negative = false;
    if (value.kind == jsx::ExprKind::Unary && value.text == "-" && value.operands.size() == 1 &&
        value.operands[0]) {
        number = value.operands[0].get();
        negative = true;
    }
    if (number->kind != jsx::ExprKind::Number || number->number != std::floor(number->number) ||
        std::fabs(number->number) > 2147483647.0) {
        return std::nullopt;
    }
    const auto integer = static_cast<std::int64_t>(number->number);
    return negative ? -integer : integer;
}

// A ValueMap attribute whose accepted values all map to nothing (`a target="_blank"`, `a rel`):
// the literal is checked and dropped, anything else is the alias row's rejection.
bool drop_alias_value(NodeState& state, const ElementInfo& element,
                      const schema::AliasAttr& rewrite, const jsx::JsxAttribute& attribute) {
    std::optional<std::string> text;
    if (attribute.kind == jsx::JsxAttrKind::String) {
        text = attribute.string_value;
    } else if (attribute.kind == jsx::JsxAttrKind::Expression && attribute.expr &&
               attribute.expr->kind == jsx::ExprKind::String) {
        text = attribute.expr->text;
    }
    if (text) {
        for (const schema::AliasValue& accepted : rewrite.values) {
            if (!accepted.rejected && accepted.value == *text && accepted.replacement.empty()) {
                return true;
            }
        }
    }
    fail_node(state, "TESSERA_JSX_SUBSET_HTML_ATTR",
              "`" + std::string(attribute.name) + "` on `<" + std::string(element.alias_tag) +
                  ">` has no V1 meaning for this value",
              attribute.span, std::string(rewrite.suggestion));
    return false;
}

// `a href` and `label htmlFor` (html-aliases.md section 3.5, issue #542): a static string carried
// as an `aria-*` pair the scene reads at activation (`htmlFor` may also be an expression). The pair
// table truncates at `kMaxAriaValueBytes`, and a silently shortened URL would go somewhere else, so
// a longer literal is refused here. A link is also a Tab stop unless the author already chose its
// tabIndex.
bool lower_link_reference(NodeState& state, const ElementInfo& element, std::string_view target,
                          const jsx::JsxAttribute& attribute, ir::Node& node) {
    std::optional<std::string> text;
    if (attribute.kind == jsx::JsxAttrKind::String) {
        text = attribute.string_value;
    } else if (attribute.kind == jsx::JsxAttrKind::Expression && attribute.expr &&
               attribute.expr->kind == jsx::ExprKind::String) {
        text = attribute.expr->text;
    }
    // `htmlFor={id}` and `href={url}` (issue #1151) may be expressions: the pair rides the node's
    // dynamic metadata table (the generated component owns the string and re-applies it on change).
    // `set_aria` keeps an `aria-href` value up to kMaxAriaHrefBytes, so a URL is never shortened; a
    // runtime value past that cap is the only truncation, as for any other metadata pair.
    if (!text && attribute.kind == jsx::JsxAttrKind::Expression && attribute.expr) {
        ir::ExprPtr lowered = lower_node_expression(state, *attribute.expr);
        if (!lowered) {
            return false;
        }
        put_prop(node, target, std::move(lowered));
        if (target == "aria-href" && state.span_depth == 0 &&
            node.props.find("tabIndex") == node.props.end()) {
            put_prop(node, "tabIndex", ir::make_literal(std::int64_t{0}));
        }
        return true;
    }
    // ui::kMaxAriaValueBytes for an id, ui::kMaxAriaHrefBytes (the shell URL cap) for a URL.
    const std::size_t max_bytes = target == "aria-href" ? 2048 : 128;
    if (!text || text->empty() || text->size() > max_bytes) {
        fail_node(state, "TESSERA_IR_UNSUPPORTED",
                  "`" + std::string(attribute.name) + "` on `<" + std::string(element.alias_tag) +
                      ">` takes a non-empty string literal of at most " +
                      std::to_string(max_bytes) + " bytes",
                  attribute.span,
                  target == "aria-href" ? "write an absolute route path (`/settings`) or a URL"
                                        : "write the id of the control");
        return false;
    }
    put_prop(node, target, ir::make_literal(std::move(*text)));
    // A span has no focus order (html-aliases.md section 3.6), so only a node is a Tab stop.
    if (target == "aria-href" && state.span_depth == 0 &&
        node.props.find("tabIndex") == node.props.end()) {
        put_prop(node, "tabIndex", ir::make_literal(std::int64_t{0}));
    }
    return true;
}

// `th scope` (html-aliases.md, issue #1049): the literal is looked up in the alias row's value map;
// `row` injects `role="rowheader"` unless the author wrote a role, the other accepted values change
// nothing.
bool lower_header_scope(NodeState& state, const ElementInfo& element,
                        const schema::AliasAttr& rewrite, const jsx::JsxAttribute& attribute,
                        ir::Node& node) {
    std::optional<std::string> text;
    if (attribute.kind == jsx::JsxAttrKind::String) {
        text = attribute.string_value;
    } else if (attribute.kind == jsx::JsxAttrKind::Expression && attribute.expr &&
               attribute.expr->kind == jsx::ExprKind::String) {
        text = attribute.expr->text;
    }
    if (text) {
        for (const schema::AliasValue& accepted : rewrite.values) {
            if (accepted.rejected || accepted.value != *text) {
                continue;
            }
            if (!accepted.replacement.empty() && node.props.find("role") == node.props.end()) {
                put_prop(node, "role", ir::make_literal(std::string(accepted.replacement)));
            }
            return true;
        }
    }
    fail_node(state, "TESSERA_JSX_SUBSET_HTML_ATTR",
              "`scope` on `<" + std::string(element.alias_tag) +
                  ">` has no V1 meaning for this value",
              attribute.span, std::string(rewrite.suggestion));
    return false;
}

// `button type` (html-aliases.md section 3.3, issue #1134): `"button"` is dropped; `"submit"` and
// `"reset"` bind the click to the enclosing `form`'s controller as the `form::submit` /
// `form::reset` action, which codegen resolves (a button outside a form is its error). A button
// that also writes `onClick` would have two meanings for one click, so it is refused.
bool lower_button_type(NodeState& state, const ElementInfo& element,
                       const schema::AliasAttr& rewrite, const jsx::JsxAttribute& attribute,
                       ir::Node& node) {
    std::optional<std::string> text;
    if (attribute.kind == jsx::JsxAttrKind::String) {
        text = attribute.string_value;
    } else if (attribute.kind == jsx::JsxAttrKind::Expression && attribute.expr &&
               attribute.expr->kind == jsx::ExprKind::String) {
        text = attribute.expr->text;
    }
    if (text) {
        for (const schema::AliasValue& accepted : rewrite.values) {
            if (accepted.rejected || accepted.value != *text) {
                continue;
            }
            if (!accepted.replacement.empty()) {
                node.events["onClick"] = std::string(accepted.replacement);
            }
            return true;
        }
    }
    fail_node(state, "TESSERA_JSX_SUBSET_HTML_ATTR",
              "`type` on `<" + std::string(element.alias_tag) +
                  ">` takes the literal \"button\", \"submit\" or \"reset\"",
              attribute.span, std::string(rewrite.suggestion));
    return false;
}

} // namespace

// `<video>` poster-only (html-aliases.md section 3.9, #1158): the element resolves to `Image` and
// this hook owns the attributes the `Image` table does not. `poster` becomes the `Image src`,
// the declared media `src` is kept verbatim for the future decoder, `width`/`height` become
// `style` lengths (a number or numeric string is dp, like `img`), and the playback attributes
// warn `TESSERA_JSX_VIDEO_POSTER_ONLY` once per element and drop. Returns nullopt when the
// attribute is not a video rewrite, true or false when it was handled.
namespace video_poster {

constexpr std::string_view kVideoPosterOnlyCode = "TESSERA_JSX_VIDEO_POSTER_ONLY";

void note_video_poster_only(NodeState& state, jsx::Span span) {
    for (const jsx::Diagnostic& seen : state.warnings) {
        if (seen.code == kVideoPosterOnlyCode && seen.span.span.offset == span.offset) {
            return; // one warning per `<video>` element, however many playback attributes it has
        }
    }
    state.warnings.push_back(jsx::Diagnostic{
        kVideoPosterOnlyCode, jsx::Severity::Warning,
        "`<video>` is poster-only in V1: the poster paints as an `Image`, nothing plays (#1158)",
        state.context.source_map.resolve(span),
        "keep `poster` for the still; playback waits for the media ADR", std::nullopt,
        std::string(state.context.file)});
}

bool lower_video_length(NodeState& state, const ElementInfo& element,
                        const jsx::JsxAttribute& attribute, std::string_view style_name,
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
                  "`" + attribute.name + "` on `<video>` takes a number or a string",
                  attribute.span, "write `width={320}` or `width=\"320\"`");
        return false;
    }
    // A `style` entry of the same key wins (html-aliases.md section 3.4 `TESSERA_JSX_PROP_CONFLICT`
    // rule); like `img`, the attribute form is the error, so an author moves it into `style`.
    if (const auto existing = node.style.find(std::string(style_name));
        existing != node.style.end()) {
        fail_node(state, "TESSERA_JSX_PROP_CONFLICT",
                  "`" + attribute.name + "` on `<video>` conflicts with `style." +
                      std::string(style_name) + "`",
                  attribute.span, "keep one: `style={{ " + std::string(style_name) + ": ... }}`");
        return false;
    }
    node.style[std::string(style_name)] = ir::make_literal(std::move(*text) + "px");
    static_cast<void>(element);
    return true;
}

std::optional<bool> lower_video_attribute(NodeState& state, const ElementInfo& element,
                                          const jsx::JsxAttribute& attribute, ir::Node& node,
                                          jsx::Span tag_span) {
    if (attribute.name == "poster") {
        if (attribute.kind != jsx::JsxAttrKind::String || attribute.string_value.empty()) {
            fail_node(state, "TESSERA_IR_UNSUPPORTED",
                      "`poster` on `<video>` takes a non-empty string literal", attribute.span,
                      "write `poster=\"thumbnails/hero.png\"` like an `Image src`");
            return false;
        }
        node.props["src"] = ir::make_literal(attribute.string_value);
        return true;
    }
    if (attribute.name == "src") {
        if (attribute.kind == jsx::JsxAttrKind::String) {
            node.props["src"] = ir::make_literal(attribute.string_value);
            return true;
        }
        if (attribute.kind == jsx::JsxAttrKind::Expression && attribute.expr) {
            ir::ExprPtr lowered = lower_node_expression(state, *attribute.expr);
            if (!lowered) {
                return false;
            }
            node.props["src"] = std::move(lowered);
            return true;
        }
        fail_node(state, "TESSERA_IR_UNSUPPORTED",
                  "`src` on `<video>` takes the declared media source", attribute.span,
                  "write `src=\"clips/hero.mp4\"`; it is kept for the future decoder");
        return false;
    }
    if (attribute.name == "width" || attribute.name == "height") {
        return lower_video_length(state, element, attribute, attribute.name, node);
    }
    if (attribute.name == "autoplay" || attribute.name == "controls" || attribute.name == "loop" ||
        attribute.name == "muted" || attribute.name == "playsInline") {
        note_video_poster_only(state, tag_span);
        return true;
    }
    if (attribute.name == "preload") {
        fail_node(state, "TESSERA_JSX_SUBSET_HTML_ATTR", "`preload` on `<video>` has no V1 meaning",
                  attribute.span, "drop it: nothing buffers before the decoder lands");
        return false;
    }
    return std::nullopt;
}

} // namespace video_poster

using video_poster::lower_video_attribute;

// `<video>` poster-only (html-aliases.md section 3.9, #1158): the `Image` target takes no
// children, so any child — `<source>`, `<track>`, anything — is rejected with the poster-only
// code and a hint to put the still on `poster`, never the generic no-children error (a
// `<source>` would otherwise read as a typo instead of a media-engine future). Multi-source
// selection waits for the `SourceSelectionPolicy` phase.
bool reject_video_children(NodeState& state, const ElementInfo& element,
                           const std::vector<ChildItem>& items) {
    if (element.alias_tag != "video" || items.empty()) {
        return false;
    }
    fail_node(state, "TESSERA_JSX_VIDEO_POSTER_ONLY",
              "`<video>` takes no children in V1: put the still on `poster`",
              items.front().node->span,
              "write `<video poster=\"thumbnails/hero.png\" ... />`; `<source>` selection waits "
              "for the media engine");
    return true;
}

// #1210: the browser popover attribute family (`popover`, `popovertarget`,
// `popovertargetaction`, `showPopover`, `hidePopover`, `togglePopover`) names top-layer behavior
// Tessera does not have; the library `Popover`/`Menu` components over `<Overlay>` are the mapping.
// Checked for every element, alias or intrinsic: the family is rejected with the one suggestion
// rather than the generic unknown-prop diagnostic.
constexpr std::string_view kPopoverFamilySuggestion =
    "use the library `Popover` (or `Menu`) component over `<Overlay>`";
constexpr std::string_view kPopoverFamily[] = {
    "popover",     "popovertarget", "popovertargetaction",
    "showPopover", "hidePopover",   "togglePopover"};

bool reject_popover_family_attribute(NodeState& state, const jsx::JsxAttribute& attribute) {
    for (const std::string_view name : kPopoverFamily) {
        if (attribute.name == name) {
            fail_node(state, "TESSERA_JSX_SUBSET_HTML_ATTR",
                      "`" + std::string(attribute.name) +
                          "` has no V1 meaning: Tessera has no `popover` attribute or top layer",
                      attribute.span, std::string(kPopoverFamilySuggestion));
            return true;
        }
    }
    return false;
}

// `ol start`, `ol reversed` and `li value` (html-aliases.md section 3.7): the alias row renames
// them to `aria-*` pairs the marker painter reads. Only a rename to an `aria-*` name is applied
// here (the other renames are still spec text); the value must be static, as the pair is emitted
// once. Returns nullopt when the attribute is not such a rewrite, true or false when it was
// handled.
std::optional<bool> lower_alias_attribute(NodeState& state, const ElementInfo& element,
                                          const jsx::JsxAttribute& attribute, ir::Node& node,
                                          jsx::Span tag_span) {
    if (reject_popover_family_attribute(state, attribute)) {
        return false;
    }
    if (!element.alias_tag.empty() && element.alias_tag == "video") {
        if (std::optional<bool> video =
                lower_video_attribute(state, element, attribute, node, tag_span);
            video) {
            return video;
        }
    }
    if (element.alias_tag.empty()) {
        return std::nullopt;
    }
    const schema::AliasRow* alias = schema::find_alias(element.alias_tag);
    if (alias == nullptr) {
        return std::nullopt;
    }
    for (const schema::AliasAttr& rewrite : alias->attrs) {
        if (rewrite.name == attribute.name && rewrite.kind == schema::AliasAttrKind::ValueMap &&
            element.alias_tag == "a") {
            return drop_alias_value(state, element, rewrite, attribute);
        }
        if (rewrite.name == attribute.name && rewrite.kind == schema::AliasAttrKind::ValueMap &&
            element.alias_tag == "button") {
            return lower_button_type(state, element, rewrite, attribute, node);
        }
        if (rewrite.name == attribute.name && rewrite.kind == schema::AliasAttrKind::ValueMap &&
            element.alias_tag == "th") {
            return lower_header_scope(state, element, rewrite, attribute, node);
        }
        if (rewrite.name != attribute.name || rewrite.kind != schema::AliasAttrKind::Rename ||
            rewrite.rename.rfind("aria-", 0) != 0) {
            continue;
        }
        if (rewrite.rename == "aria-href" || rewrite.rename == "aria-for") {
            return lower_link_reference(state, element, rewrite.rename, attribute, node);
        }
        std::optional<std::string> text;
        const bool boolean_target = rewrite.rename == "aria-reversed";
        if (attribute.kind == jsx::JsxAttrKind::Flag) {
            text = "true";
        } else if (attribute.kind == jsx::JsxAttrKind::String) {
            text = attribute.string_value;
        } else if (attribute.kind == jsx::JsxAttrKind::Expression && attribute.expr) {
            if (boolean_target && attribute.expr->kind == jsx::ExprKind::Boolean) {
                text = attribute.expr->boolean ? "true" : "false";
            } else if (const auto integer = static_integer(*attribute.expr); integer) {
                text = std::to_string(*integer);
            }
        }
        if (!text || (boolean_target && *text != "true" && *text != "false")) {
            fail_node(
                state, "TESSERA_IR_UNSUPPORTED",
                "`" + std::string(attribute.name) + "` on `<" + std::string(element.alias_tag) +
                    ">` takes " +
                    (boolean_target ? "a bare flag or a literal boolean" : "a literal integer"),
                attribute.span);
            return false;
        }
        put_prop(node, rewrite.rename, ir::make_literal(std::move(*text)));
        return true;
    }
    return std::nullopt;
}

} // namespace tessera::compiler::lowering::internal
