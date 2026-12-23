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

// `input type="..."` (html-aliases.md section 3.2): the literal is removed and injects the row's
// props
// (`secure`, `inputMode`). A prop the author wrote wins. `checkbox`, `radio` and `range` never
// reach here: they lower onto library components.
bool lower_input_type(NodeState& state, const schema::AliasRow& alias,
                      const jsx::JsxAttribute& attribute, ir::Node& node) {
    std::optional<std::string> text;
    if (attribute.kind == jsx::JsxAttrKind::String) {
        text = attribute.string_value;
    } else if (attribute.kind == jsx::JsxAttrKind::Expression && attribute.expr &&
               attribute.expr->kind == jsx::ExprKind::String) {
        text = attribute.expr->text;
    }
    if (!text) {
        fail_node(state, "TESSERA_JSX_PROP_NOT_LITERAL",
                  "`type` of `<input>` must be a string literal", attribute.span,
                  "write `type=\"password\"`, or render two inputs");
        return false;
    }
    if (*text == "text") {
        return true;
    }
    for (const schema::AliasTypeMap& row : alias.type_map) {
        if (row.type != *text) {
            continue;
        }
        for (const schema::AliasInject& inject : row.inject) {
            const std::string name(inject.name);
            if (node.props.find(name) == node.props.end()) {
                put_prop(node, name,
                         inject.name == "secure" ? ir::make_literal(true)
                                                 : ir::make_literal(std::string(inject.value)));
            }
        }
        return true;
    }
    fail_node(state, "TESSERA_JSX_SUBSET_HTML_INPUT_TYPE",
              "`<input type=\"" + *text + "\">` is not supported", attribute.span,
              *text == "submit" || *text == "button"
                  ? "use `<button>`"
                  : "use a supported type or a library component");
    return false;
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

// `width`/`height` of `img`, `video` and `audio` (html-aliases.md sections 3.4 and 3.9) become the
// inline style: a number or a numeric string is dp, a string with a unit keeps it.
bool lower_length_attribute(NodeState& state, const ElementInfo& element,
                            const jsx::JsxAttribute& attribute, std::string_view name,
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
                  "`" + std::string(name) + "` on `<" + std::string(element.alias_tag) +
                      ">` takes a number or a string",
                  attribute.span, "write `width={320}` or `width=\"320\"`");
        return false;
    }
    if (node.style.find(std::string(name)) != node.style.end()) {
        fail_node(state, "TESSERA_JSX_PROP_CONFLICT",
                  "`" + std::string(name) + "` conflicts with `style." + std::string(name) + "`",
                  attribute.span, "keep one: the attribute or `style={{ ... }}`");
        return false;
    }
    if (!text->empty() && text->find_first_not_of("0123456789.") == std::string::npos) {
        *text += "px";
    }
    node.style[std::string(name)] = ir::make_literal(std::move(*text));
    return true;
}

bool is_length_attribute(const ElementInfo& element, const jsx::JsxAttribute& attribute) {
    const schema::AliasRow* alias = schema::find_alias(element.alias_tag);
    if (alias == nullptr) {
        return false;
    }
    for (const schema::AliasAttr& rewrite : alias->attrs) {
        if (rewrite.name == attribute.name && rewrite.kind == schema::AliasAttrKind::ToStyle) {
            return true;
        }
    }
    return false;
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
                                          const jsx::JsxAttribute& attribute, ir::Node& node) {
    if (reject_popover_family_attribute(state, attribute)) {
        return false;
    }
    if (std::optional<bool> media = lower_media_attribute(state, element, attribute, node); media) {
        return media;
    }
    if (element.alias_tag.empty()) {
        return std::nullopt;
    }
    const schema::AliasRow* alias = schema::find_alias(element.alias_tag);
    if (alias == nullptr) {
        return std::nullopt;
    }
    if (element.alias_tag == "input" && attribute.name == "type") {
        return lower_input_type(state, *alias, attribute, node);
    }
    for (const schema::AliasAttr& rewrite : alias->attrs) {
        if (rewrite.name == attribute.name && rewrite.kind == schema::AliasAttrKind::ToStyle) {
            return lower_length_attribute(state, element, attribute, rewrite.rename, node);
        }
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
