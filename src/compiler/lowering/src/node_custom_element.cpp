// SPDX-License-Identifier: MIT

// `<CustomElement>` lowering (issue #1432 slice 6, docs/specs/custom-elements-v1.md section 4):
// resolves the literal `element` id against the project's manifests, checks the `props` object
// literal against the manifest prop schema (unknown key, duplicate key, missing required key),
// lowers manifest events with their generated payload record and the generic input events the
// manifest's `input` list enables, and delegates common attributes (`className`, `style`, `ref`,
// `key`, `id`, `role`, `aria-*`, `automationId`, `onSizeChange`) to the ordinary element lowering.
// Children fall to the schema row's leaf rule.

#include "node_lowering_internal.hpp"
#include "tessera/compiler/lowering/custom_element.hpp"

#include <algorithm>
#include <cctype>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace tessera::compiler::lowering {
namespace {

std::string sanitize_identifier(std::string_view text) {
    std::string out;
    out.reserve(text.size());
    for (const char c : text) {
        const unsigned char byte = static_cast<unsigned char>(c);
        if (std::isalnum(byte) != 0 || c == '_') {
            out.push_back(c);
        } else {
            out.push_back('_');
        }
    }
    return out;
}

} // namespace

std::string custom_event_handler_name(std::string_view event_name) {
    std::string out = "on";
    if (!event_name.empty()) {
        out.push_back(static_cast<char>(std::toupper(static_cast<unsigned char>(event_name[0]))));
        out.append(event_name.substr(1));
    }
    return out;
}

std::string custom_event_record_name(std::string_view element_id, std::string_view event_name) {
    return "CustomElement_" + sanitize_identifier(element_id) + "_" + std::string(event_name);
}

std::string custom_payload_ir_type(std::string_view manifest_type) {
    const bool array = manifest_type.ends_with("[]");
    if (array) {
        manifest_type.remove_suffix(2);
    }
    std::string out(manifest_type);
    if (array) {
        out = "list<" + out + ">";
    }
    return out;
}

namespace internal {
namespace {

const CustomElementSpec* find_spec(const NodeState& state, std::string_view id) {
    for (const CustomElementSpec& spec : state.context.custom_elements) {
        if (spec.id == id) {
            return &spec;
        }
    }
    return nullptr;
}

const CustomElementPropSpec* find_prop(const CustomElementSpec& spec, std::string_view name) {
    for (const CustomElementPropSpec& prop : spec.props) {
        if (prop.name == name) {
            return &prop;
        }
    }
    return nullptr;
}

const CustomElementEventSpec* find_event_handler(const CustomElementSpec& spec,
                                                 std::string_view handler_name) {
    for (const CustomElementEventSpec& event : spec.events) {
        if (custom_event_handler_name(event.name) == handler_name) {
            return &event;
        }
    }
    return nullptr;
}

// The manifest `input` kind a generic input handler attribute names (`onPointer` -> `pointer`).
std::string_view generic_input_kind(std::string_view attribute_name) {
    if (attribute_name == "onPointer") {
        return "pointer";
    }
    if (attribute_name == "onKey") {
        return "key";
    }
    if (attribute_name == "onWheel") {
        return "wheel";
    }
    if (attribute_name == "onText") {
        return "text";
    }
    if (attribute_name == "onGamepad") {
        return "gamepad";
    }
    return {};
}

const schema::EventRow* find_schema_event(const ElementInfo& info, std::string_view name) {
    if (info.row == nullptr) {
        return nullptr;
    }
    for (const schema::EventRow& event : info.row->events) {
        if (event.name == name) {
            return &event;
        }
    }
    return nullptr;
}

// The static string of the `element` attribute: `element="X"` or `element={"X"}`.
std::optional<std::string_view> literal_string_attribute(const jsx::JsxAttribute& attribute) {
    if (attribute.kind == jsx::JsxAttrKind::String) {
        return attribute.string_value;
    }
    if (attribute.kind == jsx::JsxAttrKind::Expression && attribute.expr != nullptr &&
        attribute.expr->kind == jsx::ExprKind::String) {
        return attribute.expr->text;
    }
    return std::nullopt;
}

bool lower_props_object(NodeState& state, const CustomElementSpec& spec, const jsx::Expr& object,
                        ir::Node& node) {
    if (object.kind != jsx::ExprKind::Object) {
        fail_node(state, "TESSERA_IR_UNSUPPORTED",
                  "`props` of `<CustomElement>` must be an inline object literal", object.span,
                  "write `props={{ name: value }}`");
        return false;
    }
    if (object.spread_base != nullptr) {
        fail_node(state, "TESSERA_IR_UNSUPPORTED",
                  "a spread in `props` of `<CustomElement>` is not supported (spec section 4)",
                  object.span, "list the manifest props explicitly");
        return false;
    }
    if (std::any_of(object.computed_keys.begin(), object.computed_keys.end(),
                    [](const jsx::ExprPtr& key) { return key != nullptr; })) {
        fail_node(
            state, "TESSERA_IR_UNSUPPORTED",
            "a computed key in `props` of `<CustomElement>` is not supported (spec section 4)",
            object.span, "use the literal manifest prop name");
        return false;
    }
    std::vector<std::string> provided;
    for (const jsx::ObjectProperty& property : object.properties) {
        if (!property.value) {
            fail_node(state, "TESSERA_IR_MALFORMED", "a `props` property has no value",
                      property.key_span);
            return false;
        }
        if (find_prop(spec, property.key) == nullptr) {
            fail_node(state, "TESSERA_IR_UNKNOWN_PROP",
                      "`" + property.key + "` is not a prop of custom element `" + spec.id + "`",
                      property.key_span);
            return false;
        }
        if (std::find(provided.begin(), provided.end(), property.key) != provided.end()) {
            fail_node(state, "TESSERA_IR_MALFORMED",
                      "prop `" + property.key + "` of custom element `" + spec.id +
                          "` is written twice",
                      property.key_span);
            return false;
        }
        ir::ExprPtr lowered = lower_node_expression(state, *property.value);
        if (!lowered) {
            return false;
        }
        node.props[property.key] = std::move(lowered);
        provided.push_back(property.key);
    }
    return true;
}

} // namespace

bool lower_custom_element_node(NodeState& state, const jsx::JsxNode& element,
                               const ElementInfo& info, ir::Node& node) {
    const jsx::JsxAttribute* element_attribute = nullptr;
    for (const jsx::JsxAttribute& attribute : element.attributes) {
        if (attribute.kind == jsx::JsxAttrKind::Spread || attribute.name != "element") {
            continue;
        }
        if (element_attribute != nullptr) {
            fail_node(state, "TESSERA_IR_MALFORMED",
                      "`element` is written twice on a `<CustomElement>`", attribute.span);
            return false;
        }
        element_attribute = &attribute;
    }
    if (element_attribute == nullptr) {
        fail_node(state, "TESSERA_JSX_PROP_REQUIRED",
                  "`<CustomElement>` needs its required `element` attribute", element.span,
                  "write `element=\"<id>\"` with an id of `ui/elements.json`");
        return false;
    }
    const std::optional<std::string_view> id = literal_string_attribute(*element_attribute);
    if (!id) {
        fail_node(state, "TESSERA_IR_UNSUPPORTED",
                  "`element` of `<CustomElement>` must be a string literal",
                  element_attribute->span,
                  "write `element=\"<id>\"`; the id is resolved at compile time");
        return false;
    }
    const CustomElementSpec* spec = find_spec(state, *id);
    if (spec == nullptr) {
        fail_node(state, "TESSERA_JSX_CUSTOM_ELEMENT_UNKNOWN",
                  "`<CustomElement element=\"" + std::string(*id) +
                      "\">` names no element of the project manifest",
                  element_attribute->span,
                  "declare it in `ui/elements.json` and regenerate the registry");
        return false;
    }
    node.element = *id;

    bool props_seen = false;
    for (const jsx::JsxAttribute& attribute : element.attributes) {
        if (attribute.kind == jsx::JsxAttrKind::Spread) {
            fail_node(state, "TESSERA_IR_UNSUPPORTED",
                      "`{...}` spread is not supported on `<CustomElement>`", attribute.span,
                      "list the manifest props in `props={{ name: value }}`");
            return false;
        }
        if (attribute.name == "element") {
            continue;
        }
        if (attribute.name == "props") {
            if (props_seen) {
                fail_node(state, "TESSERA_IR_MALFORMED",
                          "`props` is written twice on a `<CustomElement>`", attribute.span);
                return false;
            }
            props_seen = true;
            if (attribute.kind != jsx::JsxAttrKind::Expression || attribute.expr == nullptr) {
                fail_node(state, "TESSERA_IR_UNSUPPORTED",
                          "`props` of `<CustomElement>` must be an inline object literal",
                          attribute.span, "write `props={{ name: value }}`");
                return false;
            }
            if (!lower_props_object(state, *spec, *attribute.expr, node)) {
                return false;
            }
            continue;
        }
        if (const CustomElementEventSpec* event = find_event_handler(*spec, attribute.name);
            event != nullptr) {
            if (attribute.kind != jsx::JsxAttrKind::Expression || attribute.expr == nullptr) {
                fail_node(state, "TESSERA_IR_UNSUPPORTED",
                          "an event value must be a handler (subset 9)", attribute.span);
                return false;
            }
            const std::string payload =
                event->payload.empty() ? std::string() : custom_event_record_name(*id, event->name);
            if (!lower_custom_event_value(state, attribute.name, payload, *attribute.expr,
                                          attribute.span, node)) {
                return false;
            }
            continue;
        }
        if (const std::string_view input_kind = generic_input_kind(attribute.name);
            !input_kind.empty()) {
            if (std::find(spec->input.begin(), spec->input.end(), input_kind) ==
                spec->input.end()) {
                fail_node(state, "TESSERA_IR_UNKNOWN_PROP",
                          "`" + attribute.name + "` is not available on custom element `" +
                              spec->id + "`: the manifest `input` does not declare `" +
                              std::string(input_kind) + "`",
                          attribute.span);
                return false;
            }
            const schema::EventRow* row = find_schema_event(info, attribute.name);
            if (row == nullptr) {
                fail_node(state, "TESSERA_IR_MALFORMED",
                          "the schema row of `<CustomElement>` has no event `" + attribute.name +
                              "`",
                          attribute.span);
                return false;
            }
            if (attribute.kind != jsx::JsxAttrKind::Expression || attribute.expr == nullptr) {
                fail_node(state, "TESSERA_IR_UNSUPPORTED",
                          "an event value must be a handler (subset 9)", attribute.span);
                return false;
            }
            if (!lower_event_value(state, info, *row, *attribute.expr, attribute.span, node)) {
                return false;
            }
            continue;
        }
        if (!lower_box_attribute(state, info, attribute, node)) {
            return false;
        }
    }
    for (const CustomElementPropSpec& prop : spec->props) {
        if (prop.required && !node.props.contains(prop.name)) {
            fail_node(state, "TESSERA_JSX_PROP_REQUIRED",
                      "custom element `" + spec->id + "` needs its required prop `" + prop.name +
                          "`",
                      element.span, "add `" + prop.name + "` to the `props` object");
            return false;
        }
    }
    if (!lower_children(state, element, info, node)) {
        return false;
    }
    return true;
}

} // namespace internal
} // namespace tessera::compiler::lowering
