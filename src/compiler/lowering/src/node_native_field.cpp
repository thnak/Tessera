// SPDX-License-Identifier: MIT

// The `label` + `<input name>` pair synthesis (issue #1140 item 1, forms-and-validation-v1.md
// section 5.3): a bare text input carrying `name`/`required`/`pattern` inside a `<form>`, paired
// with a `<label>`, lowers onto a synthesized library `Field` -- the same Component IR the explicit
// `<Field name=... required>` produces -- so the codegen form binding (seeds, rules, edit routing,
// submit) consumes it unchanged. The input itself stays the Field's slot widget.

#include "node_lowering_internal.hpp"

#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace tessera::compiler::lowering::internal {
namespace {

constexpr std::string_view kFieldSuggestion =
    "write a `<Field name=\"...\" label=\"...\">` around the input, or pair it with a `<label>` "
    "inside a `<form>`";

// The static string an attribute carries, when it is a literal one. A flag required/`pattern`/
// `name` has no such value and the pair check reports it.
std::optional<std::string> literal_string(const jsx::JsxAttribute& attribute) {
    if (attribute.kind == jsx::JsxAttrKind::String) {
        return attribute.string_value;
    }
    if (attribute.kind == jsx::JsxAttrKind::Expression && attribute.expr &&
        attribute.expr->kind == jsx::ExprKind::String) {
        return attribute.expr->text;
    }
    return std::nullopt;
}

const jsx::JsxAttribute* find_attribute(const jsx::JsxNode& input, std::string_view name) {
    for (const jsx::JsxAttribute& attribute : input.attributes) {
        if (attribute.name == name) {
            return &attribute;
        }
    }
    return nullptr;
}

// The HTML `pattern` is a regular expression anchored to the whole value; the Field rule is a glob
// (`*` any run, `?` one code point, every other byte literal: forms section 8.1). Only the regex
// subset the schema importer already converts (`detail::regex_to_glob`, schema_rules.cpp) maps
// exactly; anything else is rejected by name rather than approximated.
std::optional<std::string> pattern_to_glob(std::string_view body) {
    bool anchored_start = false;
    bool anchored_end = false;
    if (!body.empty() && body.front() == '^') {
        anchored_start = true;
        body.remove_prefix(1);
    }
    if (!body.empty() && body.back() == '$') {
        std::size_t slashes = 0;
        for (std::size_t i = body.size() - 1; i > 0 && body[i - 1] == '\\'; --i) {
            ++slashes;
        }
        if (slashes % 2 == 0) {
            anchored_end = true;
            body.remove_suffix(1);
        }
    }
    std::string glob;
    const auto push_star = [&glob]() {
        if (glob.empty() || glob.back() != '*') {
            glob.push_back('*');
        }
    };
    if (!anchored_start) {
        push_star();
    }
    for (std::size_t i = 0; i < body.size(); ++i) {
        const char c = body[i];
        if (c == '\\') {
            if (i + 1 >= body.size()) {
                return std::nullopt;
            }
            const char next = body[++i];
            if (std::string_view(".-/\\()[]{}|^$+").find(next) == std::string_view::npos) {
                return std::nullopt; // \d, \w, \s, \*, \? ...
            }
            glob.push_back(next);
        } else if (c == '.') {
            if (i + 1 < body.size() && body[i + 1] == '*') {
                push_star();
                ++i;
            } else if (i + 1 < body.size() && body[i + 1] == '+') {
                glob.push_back('?');
                push_star();
                ++i;
            } else if (i + 1 < body.size() && body[i + 1] == '?') {
                return std::nullopt;
            } else {
                glob.push_back('?');
            }
        } else if (std::string_view("*+?()[]{}|^$").find(c) != std::string_view::npos) {
            return std::nullopt;
        } else {
            glob.push_back(c);
        }
    }
    if (!anchored_end) {
        push_star();
    }
    if (glob.empty()) {
        return std::nullopt;
    }
    return glob;
}

void fail_field_attribute(NodeState& state, const jsx::JsxAttribute& attribute,
                          std::string_view message) {
    fail_node(state, "TESSERA_JSX_SUBSET_HTML_ATTR", std::string(message), attribute.span,
              std::string(kFieldSuggestion));
}

// The `label` text: the runs before the input, concatenated verbatim. An expression run means the
// label is dynamic, which a synthesized Field prop cannot carry, so the pair is refused.
std::optional<std::string> wrapped_label_text(NodeState& state, const jsx::JsxNode& label_node,
                                              const jsx::JsxNode& input) {
    std::string text;
    for (const jsx::JsxPtr& child : label_node.children) {
        if (!child) {
            continue;
        }
        if (child.get() == &input) {
            break;
        }
        if (child->kind != jsx::JsxKind::Text) {
            fail_node(state, "TESSERA_JSX_SUBSET_HTML_ATTR",
                      "the `<label>` of an `<input name>` pair holds static text only in V1",
                      child->span, "write the label text, or wrap the input in a library `Field`");
            return std::nullopt;
        }
        text += child->text;
    }
    return text;
}

} // namespace

bool is_library_form(const ElementInfo& info) {
    return info.library != nullptr && info.library->tag == "form";
}

// An unpaired form attribute of a bare input: `name` without its label pair (or outside a form),
// `required`/`pattern` without `name`, and `form` always. Each keeps the named rejection the
// schema rows carried, now with the pair as the way out.
bool native_field_attribute(NodeState& state, const jsx::JsxAttribute& attribute,
                            bool inside_form) {
    const std::string attr(attribute.name);
    if (attr == "name") {
        if (!inside_form) {
            fail_field_attribute(
                state, attribute,
                "`name` on `<input>` binds a Field of the enclosing `<form>`; outside a form it "
                "has no controller to register with");
            return false;
        }
        fail_field_attribute(
            state, attribute,
            "`name` on `<input>` needs its `<label>` pair to synthesize a Field; write the label "
            "with the input or wrap the input in a library `Field`");
        return false;
    }
    if (attr == "required" || attr == "pattern") {
        fail_field_attribute(
            state, attribute,
            "`" + attr +
                "` on `<input>` is a Field rule and needs a `name` with its `<label>` pair inside "
                "a `<form>`");
        return false;
    }
    if (attr == "form") {
        fail_field_attribute(state, attribute,
                             "`form` on `<input>` has no meaning; a Field binds the nearest "
                             "enclosing `<form>`");
        return false;
    }
    return false;
}

// Builds the synthesized Field node and lowers the input as its slot widget through the ordinary
// intrinsic path (make_node starts from the element), so type injection, events and props are the
// ones the explicit `<Field>` widget lowering produces. The form attributes are stripped first:
// they ride the Field props built here instead.
bool lower_native_field(NodeState& state, const jsx::JsxNode& label_node, const jsx::JsxNode& input,
                        bool inside_form, ir::Node& node) {
    const jsx::JsxAttribute* name_attribute = find_attribute(input, "name");
    const jsx::JsxAttribute* required_attribute = find_attribute(input, "required");
    const jsx::JsxAttribute* pattern_attribute = find_attribute(input, "pattern");
    if (name_attribute == nullptr) {
        if (required_attribute != nullptr) {
            fail_field_attribute(
                state, *required_attribute,
                "`required` on `<input>` needs a `name` so the synthesized Field can be "
                "registered by name");
            return false;
        }
        if (pattern_attribute != nullptr) {
            fail_field_attribute(
                state, *pattern_attribute,
                "`pattern` on `<input>` needs a `name` so the synthesized Field can be "
                "registered by name");
            return false;
        }
        return false; // not a pair: the caller lowers the input as an ordinary widget
    }
    if (!inside_form) {
        fail_field_attribute(
            state, *name_attribute,
            "`name` on `<input>` binds a Field of the enclosing `<form>`; outside a form it has "
            "no controller to register with");
        return false;
    }
    const std::optional<std::string> name = literal_string(*name_attribute);
    if (!name || name->empty()) {
        fail_field_attribute(state, *name_attribute,
                             "`name` on `<input>` takes a non-empty string literal");
        return false;
    }
    const std::optional<std::string> label = wrapped_label_text(state, label_node, input);
    if (!label) {
        return false;
    }
    if (label->empty()) {
        fail_field_attribute(
            state, *name_attribute,
            "`name` on `<input>` needs a `<label>` pair with label text to synthesize a Field; "
            "write the label with the input or wrap the input in a library `Field`");
        return false;
    }
    std::optional<std::string> glob;
    if (pattern_attribute != nullptr) {
        const std::optional<std::string> pattern = literal_string(*pattern_attribute);
        if (!pattern) {
            fail_field_attribute(state, *pattern_attribute,
                                 "`pattern` on `<input>` takes a string literal");
            return false;
        }
        glob = pattern_to_glob(*pattern);
        if (!glob) {
            fail_node(state, "TESSERA_JSX_SUBSET_HTML_ATTR",
                      "`pattern` on `<input>` is a regular expression the Field glob cannot say; "
                      "write the rule as a `pattern:` validator of an explicit `<Field>`",
                      pattern_attribute->span,
                      "write `validators={[\"pattern:GLOB\"]}` on a `<Field>`");
            return false;
        }
    }
    if (required_attribute != nullptr) {
        bool required = false;
        if (required_attribute->kind == jsx::JsxAttrKind::Flag) {
            required = true;
        } else if (const std::optional<std::string> value = literal_string(*required_attribute);
                   value && *value == "true") {
            required = true;
        } else if (required_attribute->kind == jsx::JsxAttrKind::Expression &&
                   required_attribute->expr &&
                   required_attribute->expr->kind == jsx::ExprKind::Boolean &&
                   required_attribute->expr->boolean) {
            required = true;
        } else if (!(required_attribute->kind == jsx::JsxAttrKind::Expression &&
                     required_attribute->expr &&
                     required_attribute->expr->kind == jsx::ExprKind::Boolean &&
                     !required_attribute->expr->boolean)) {
            fail_field_attribute(state, *required_attribute,
                                 "`required` on `<input>` takes a bare flag or a literal boolean");
            return false;
        }
        if (!required) {
            fail_field_attribute(state, *required_attribute,
                                 "`required={false}` on `<input>` binds nothing; drop the "
                                 "attribute");
            return false;
        }
    }
    node.kind = ir::NodeKind::Component;
    node.id = next_node_id(state);
    node.source = to_source_span(state.context.source_map, input.span, state.context.file);
    node.component = "comp::Field";
    node.props["name"] = ir::make_literal(*name);
    node.props["label"] = ir::make_literal(*label);
    if (required_attribute != nullptr) {
        node.props["required"] = ir::make_literal(true);
    }
    if (glob) {
        std::vector<ir::ExprPtr> validators;
        validators.push_back(ir::make_literal("pattern:" + *glob));
        node.props["validators"] = ir::make_array(std::move(validators));
    }
    // The widget itself, lowered through the ordinary intrinsic path with the form attributes
    // dropped on the way (they ride the Field props above): the same pre-order the explicit
    // `<Field>` slot lowering produces.
    const bool saved_widget = state.native_field_widget;
    state.native_field_widget = true;
    std::optional<ir::Node> lowered_widget = make_node(state, input);
    state.native_field_widget = saved_widget;
    if (!lowered_widget) {
        return false;
    }
    node.children.push_back(std::move(*lowered_widget));
    return true;
}

// The sibling pair (issue #1140 item 1): a `<label>` element immediately before a bare
// `<input>` in a form's slot content. The label contributes its static text and is consumed; the
// synthesized Field takes the input's place. Returns false with an error reported when the pair
// is malformed.
bool lower_sibling_native_field(NodeState& state, const jsx::JsxNode& label_node,
                                const jsx::JsxNode& input, ir::Node& parent) {
    std::string text;
    for (const jsx::JsxPtr& child : label_node.children) {
        if (!child) {
            continue;
        }
        if (child->kind != jsx::JsxKind::Text) {
            fail_node(state, "TESSERA_JSX_SUBSET_HTML_ATTR",
                      "the `<label>` of an `<input name>` pair holds static text only in V1",
                      child->span, "write the label text, or wrap the input in a library `Field`");
            return false;
        }
        text += child->text;
    }
    ir::Node field;
    if (!lower_native_field(state, label_node, input, state.form_depth > 0, field)) {
        return false;
    }
    parent.children.push_back(std::move(field));
    return true;
}

} // namespace tessera::compiler::lowering::internal
