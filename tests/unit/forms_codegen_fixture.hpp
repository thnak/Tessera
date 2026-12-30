// SPDX-License-Identifier: MIT

// Shared hand-built IR fixtures for the `Field`/`Form` codegen tests
// (docs/specs/forms-and-validation-v1.md sections 5.1 and 5.2). The module carries the real library
// declarations (`lowering::make_library_component`) plus two project pages:
//
// - `FieldPage`: one standalone `Field` with an explicit controlled value and an `onValidate`
//   callback, the pre-`Form` usage (task-90 coverage).
// - `FormPage`: the library `Form` with `initial`/`validate`/`onSubmit`, two Fields inside its
//   slot and their TextInputs, a submit and a reset Button, the generated form-state binding
//   (task-103, #1134).
// - `NativeFieldPage`: the same binding reached through the synthesized Field of issue #1140
//   item 1 -- the IR the label + `<input name required pattern>` pair lowering emits, with the
//   input as the slot widget.
//
// The goldens are generated from this IR by `forms_codegen_tests --write`.

#pragma once

#include "tessera/compiler/ir/ir_json.hpp"
#include "tessera/compiler/lowering/library_components.hpp"

#include <algorithm>
#include <cstdint>
#include <initializer_list>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace forms_codegen_fixture {

namespace ir = tessera::compiler::ir;
namespace lowering = tessera::compiler::lowering;

inline ir::SourceSpan span(std::uint32_t offset, std::uint32_t length, std::uint32_t line,
                           std::uint32_t column, std::uint32_t end_column) {
    ir::SourceSpan value;
    value.file = "ui/FormPage.tsx";
    value.offset = offset;
    value.length = length;
    value.line = line;
    value.column = column;
    value.end_line = line;
    value.end_column = end_column;
    return value;
}

inline ir::ExprPtr text(std::string value) {
    return ir::make_literal(std::move(value));
}

// A string-array literal expression (an initializer_list of unique_ptr cannot be copied).
inline ir::ExprPtr string_array(std::initializer_list<std::string_view> values) {
    std::vector<ir::ExprPtr> items;
    items.reserve(values.size());
    for (const std::string_view value : values) {
        items.push_back(ir::make_literal(std::string(value)));
    }
    return ir::make_array(std::move(items));
}

inline ir::Node node_of(ir::NodeKind kind, std::string id, std::string ui_id,
                        ir::SourceSpan source) {
    ir::Node node;
    node.kind = kind;
    node.id = std::move(id);
    node.ui_id = std::move(ui_id);
    node.source = std::move(source);
    return node;
}

// The settings any text field takes, which a form-bound one must keep.
inline ir::Node text_input(std::string id, std::string ui_id, ir::SourceSpan source) {
    ir::Node node = node_of(ir::NodeKind::TextInput, std::move(id), std::move(ui_id), source);
    return node;
}

inline ir::Binding event_binding(std::string id, std::string component, std::string region,
                                 ir::SourceSpan source) {
    ir::Binding binding;
    binding.id = std::move(id);
    binding.component = std::move(component);
    binding.kind = ir::BindingKind::Event;
    binding.region = std::move(region);
    binding.params = {};
    binding.source = std::move(source);
    return binding;
}

// One standalone `Field` with an explicit value expression and an `onValidate` callback.
inline ir::Component make_field_page() {
    ir::Component page;
    page.id = "comp::FieldPage";
    page.component_id = "70";
    page.name = "FieldPage";
    page.source = span(0, 420, 1, 1, 24);
    page.state.push_back({"state::email", "email", "string", text("")});
    // A list-typed prop value from state: the generated apply_props() hashes it element-wise.
    std::vector<ir::ExprPtr> rules;
    rules.push_back(text("required"));
    rules.push_back(text("minLength:3"));
    page.state.push_back(
        {"state::rules", "rules", "list<string>", ir::make_array(std::move(rules))});

    page.root = node_of(ir::NodeKind::View, "node::1", "401", span(10, 380, 3, 3, 30));
    page.root.props.emplace("className", text("field-page"));

    ir::Node button = node_of(ir::NodeKind::Button, "node::2", "402", span(20, 20, 4, 5, 20));
    button.props.emplace("label", text("Set"));
    button.events.emplace("onClick", "handler::1");

    ir::Node field = node_of(ir::NodeKind::Component, "node::3", "403", span(30, 80, 5, 5, 80));
    field.component = "comp::Field";
    field.props.emplace("name", text("email"));
    field.props.emplace("label", text("Email"));
    field.props.emplace("value", ir::make_ref("state::email"));
    field.props.emplace("required", ir::make_literal(true));
    field.props.emplace("validators", ir::make_ref("state::rules"));
    field.props.emplace("error", text(""));
    field.events.emplace("onValidate", "bind::on_validate");
    field.children.push_back(text_input("node::4", "404", span(40, 20, 6, 7, 20)));

    page.root.children.push_back(std::move(button));
    page.root.children.push_back(std::move(field));

    ir::Handler set_email;
    set_email.id = "handler::1";
    set_email.source = span(15, 18, 3, 8, 26);
    ir::Action set;
    set.kind = ir::ActionKind::Set;
    set.target = "state::email";
    set.value = text("ada@example.com");
    set_email.actions.push_back(std::move(set));
    page.handlers.push_back(std::move(set_email));
    return page;
}

// The form page: `<Form initial={["email=", "age=0"]} validate={...} onSubmit={...}>` with two
// Fields in its slot, a submit/reset Button per row of the virtual list in its slot, and the
// generated form-state binding. The generated binding owns the controller in this component.
inline ir::Component make_form_page() {
    ir::Component page;
    page.id = "comp::FormPage";
    page.component_id = "71";
    page.name = "FormPage";
    page.source = span(0, 520, 1, 1, 24);

    // #1140 item 5: the virtual rows below repeat over this list state.
    page.state.push_back({"state::items", "items", "list<string>", ir::make_array([] {
                              std::vector<ir::ExprPtr> items;
                              items.push_back(text("a"));
                              items.push_back(text("b"));
                              return items;
                          }())});
    page.state.push_back({"state::hint", "hint", "string", text("you@example.com")});

    page.root = node_of(ir::NodeKind::View, "node::1", "501", span(10, 500, 3, 3, 30));
    page.root.props.emplace("className", text("form-page"));

    ir::Node form = node_of(ir::NodeKind::Component, "node::2", "502", span(20, 460, 4, 5, 20));
    form.component = "comp::Form";
    std::vector<ir::ExprPtr> initial;
    initial.push_back(text("email="));
    initial.push_back(text("age=0"));
    form.props.emplace("initial", ir::make_array(std::move(initial)));
    form.events.emplace("validate", "bind::on_validate_form");
    form.events.emplace("onSubmit", "bind::on_submit");

    ir::Node email = node_of(ir::NodeKind::Component, "node::3", "503", span(30, 120, 5, 5, 80));
    email.component = "comp::Field";
    email.props.emplace("name", text("email"));
    email.props.emplace("label", text("Email"));
    email.props.emplace("required", ir::make_literal(true));
    std::vector<ir::ExprPtr> validators;
    validators.push_back(text("required"));
    validators.push_back(text("minLength:3"));
    email.props.emplace("validators", ir::make_array(std::move(validators)));
    email.children.push_back(text_input("node::4", "504", span(40, 20, 6, 7, 20)));
    email.children.front().props.emplace("placeholder", ir::make_ref("state::hint"));

    ir::Node age = node_of(ir::NodeKind::Component, "node::5", "505", span(160, 120, 8, 5, 80));
    age.component = "comp::Field";
    age.props.emplace("name", text("age"));
    age.props.emplace("label", text("Age"));
    age.children.push_back(text_input("node::6", "506", span(170, 20, 9, 7, 20)));

    // Issue #1140 item 2: a multiline Field. Its `TextArea` gets the generated editor but no
    // submit action, so Enter stays the line break. Last Field, so the indexes above stay put;
    // the runtime tests locate it by walking, not by a fixed slot count. Ordinals 13/14: the
    // item-5 virtual list below took 9..12 when it landed first.
    ir::Node bio = node_of(ir::NodeKind::Component, "node::13", "513", span(430, 120, 13, 5, 80));
    bio.component = "comp::Field";
    bio.props.emplace("name", text("bio"));
    bio.props.emplace("label", text("Bio"));
    {
        ir::Node area =
            node_of(ir::NodeKind::TextArea, "node::14", "514", span(440, 20, 14, 7, 20));
        area.props.emplace("placeholder", text("About you"));
        area.props.emplace("rows", ir::make_literal(std::int64_t{3}));
        bio.children.push_back(std::move(area));
    }

    // #1134: `<button type="submit">` / `type="reset"` in the Form's slot, after the Fields so the
    // Field child indexes of the older tests stay put.
    ir::Node submit = node_of(ir::NodeKind::Button, "node::7", "507", span(300, 40, 11, 7, 40));
    submit.props.emplace("label", text("Save"));
    submit.events.emplace("onClick", "form::submit");
    ir::Node reset = node_of(ir::NodeKind::Button, "node::8", "508", span(350, 40, 12, 7, 40));
    reset.props.emplace("label", text("Reset"));
    reset.events.emplace("onClick", "form::reset");

    // #1140 item 5: a virtual list in the Form's slot whose item template carries a
    // submit/reset button per row. There is one enclosing Form, so every row's button
    // runs that Form's `submit_form_2()`/`reset_form_2()`; a per-row Form would need
    // per-item controller storage and stays deferred (emit_composition.cpp).
    ir::Node list = node_of(ir::NodeKind::VirtualList, "node::9", "509", span(400, 160, 13, 5, 40));
    list.props.emplace("itemSize", ir::make_literal(std::int64_t{32}));
    ir::Node row = node_of(ir::NodeKind::View, "node::10", "510", span(410, 140, 14, 7, 40));
    row.key = ir::make_ref("item");
    row.loop = ir::Loop{"item", "", ir::make_ref("state::items")};
    ir::Node row_submit =
        node_of(ir::NodeKind::Button, "node::11", "511", span(420, 40, 15, 9, 40));
    row_submit.props.emplace("label", text("RowSave"));
    row_submit.events.emplace("onClick", "form::submit");
    ir::Node row_reset = node_of(ir::NodeKind::Button, "node::12", "512", span(460, 40, 16, 9, 40));
    row_reset.props.emplace("label", text("RowReset"));
    row_reset.events.emplace("onClick", "form::reset");
    row.children.push_back(std::move(row_submit));
    row.children.push_back(std::move(row_reset));
    list.item_template = std::make_unique<ir::Node>(std::move(row));

    form.children.push_back(std::move(email));
    form.children.push_back(std::move(age));
    form.children.push_back(std::move(bio));
    form.children.push_back(std::move(submit));
    form.children.push_back(std::move(reset));
    form.children.push_back(std::move(list));
    page.root.children.push_back(std::move(form));
    return page;
}

// The native-field page: `<form onSubmit={...}><label>Email<input type="password" name="email"
// required pattern=".*@.+"/></label><button type="submit">Go</button></form>` after lowering -- the
// synthesized library `Field` carrying `name`/`label`/`required` and the `pattern:` glob validator,
// the input itself in its slot, and the submit button. This is the IR `lower_native_field` emits;
// the lowering tests pin that it produces exactly this shape.
inline ir::Component make_native_field_page() {
    ir::Component page;
    page.id = "comp::NativeFieldPage";
    page.component_id = "72";
    page.name = "NativeFieldPage";
    page.source = span(0, 320, 1, 1, 24);

    page.root = node_of(ir::NodeKind::Component, "node::1", "601", span(10, 300, 3, 3, 20));
    page.root.component = "comp::Form";
    page.root.events.emplace("onSubmit", "bind::on_submit_native");

    ir::Node field = node_of(ir::NodeKind::Component, "node::2", "602", span(30, 120, 4, 5, 80));
    field.component = "comp::Field";
    field.props.emplace("name", text("email"));
    field.props.emplace("label", text("Email"));
    field.props.emplace("required", ir::make_literal(true));
    std::vector<ir::ExprPtr> validators;
    validators.push_back(text("pattern:*@?*"));
    field.props.emplace("validators", ir::make_array(std::move(validators)));
    field.children.push_back(text_input("node::3", "603", span(40, 20, 5, 7, 20)));
    field.children.front().props.emplace("secure", ir::make_literal(true));

    ir::Node submit = node_of(ir::NodeKind::Button, "node::4", "604", span(200, 40, 6, 5, 40));
    submit.props.emplace("label", text("Go"));
    submit.events.emplace("onClick", "form::submit");

    page.root.children.push_back(std::move(field));
    page.root.children.push_back(std::move(submit));
    return page;
}

inline ir::IrModule make_forms_module() {
    ir::IrModule module;
    module.name = "demo";

    // The real library declarations: the same IR the compiler injects for a `"tessera"` import.
    const lowering::LibraryComponent* field = lowering::find_library_component("Field");
    const lowering::LibraryComponent* form = lowering::find_library_component("Form");
    if (field != nullptr) {
        module.components.push_back(lowering::make_library_component(*field));
    }
    // ADR-133: Field composes the multi-root FieldLabel and FieldStatus (issue #1386).
    for (const char* part : {"FieldLabel", "FieldStatus"}) {
        if (const lowering::LibraryComponent* library = lowering::find_library_component(part)) {
            module.components.push_back(lowering::make_library_component(*library));
        }
    }
    if (form != nullptr) {
        module.components.push_back(lowering::make_library_component(*form));
    }
    module.components.push_back(make_field_page());
    module.components.push_back(make_form_page());
    module.components.push_back(make_native_field_page());

    ir::Binding validate = event_binding("bind::on_validate", "comp::FieldPage", "on_validate",
                                         span(60, 12, 5, 60, 72));
    validate.params = {{"e", "TextChangeEvent"}};
    module.bindings.push_back(std::move(validate));
    module.bindings.push_back(event_binding("bind::on_validate_form", "comp::FormPage",
                                            "on_validate_form", span(60, 12, 5, 60, 72)));
    module.bindings.push_back(
        event_binding("bind::on_submit", "comp::FormPage", "on_submit", span(70, 12, 6, 60, 72)));
    module.bindings.push_back(event_binding("bind::on_submit_native", "comp::NativeFieldPage",
                                            "on_submit_native", span(80, 12, 7, 60, 72)));
    // IR order: bindings are sorted by id.
    std::sort(module.bindings.begin(), module.bindings.end(),
              [](const ir::Binding& left, const ir::Binding& right) { return left.id < right.id; });
    return module;
}

} // namespace forms_codegen_fixture
