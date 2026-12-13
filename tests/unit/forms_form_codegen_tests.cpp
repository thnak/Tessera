// SPDX-License-Identifier: MIT

// Rejection matrix of the generated form-state binding (docs/specs/forms-and-validation-v1.md
// section 5.2, task-103). The binding rejects what it cannot bind statically: a Field prop the
// controller owns, a missing/duplicate `name`, a seed that is not `name=value`, a dynamic or
// unsupported rule, a nested Form, and a callback whose handler has the wrong shape. Every
// diagnostic carries TESSERA_CODEGEN_UNSUPPORTED and names the Field/Form.

#include "forms_codegen_fixture.hpp"
#include "tessera/compiler/codegen/codegen.hpp"
#include "tessera/testing/err_stream.hpp"

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace {

namespace codegen = tessera::compiler::codegen;
namespace ir = tessera::compiler::ir;
using forms_codegen_fixture::make_forms_module;
using forms_codegen_fixture::node_of;
using forms_codegen_fixture::span;
using forms_codegen_fixture::text;

int failures = 0;

void check(bool condition, std::string_view message) {
    if (!condition) {
        tessera::testing::err() << "FAIL: " << message << "\n";
        ++failures;
    }
}

void check_rejected(const ir::IrModule& module, std::string_view expected, std::string_view what) {
    const auto result = codegen::generate(module);
    check(!result.has_value(), what);
    if (result) {
        return;
    }
    const std::string error = result.error().empty() ? std::string() : result.error().front();
    if (error.find(expected) == std::string::npos) {
        tessera::testing::err() << "FAIL: " << what << "\n  expected substring: " << expected
                                << "\n  actual: " << error << "\n";
        ++failures;
    }
}

std::size_t component_index(const ir::IrModule& module, std::string_view name) {
    for (std::size_t i = 0; i < module.components.size(); ++i) {
        if (module.components[i].name == name) {
            return i;
        }
    }
    return module.components.size();
}

ir::Node& form_page(ir::IrModule& module) {
    return module.components[component_index(module, "FormPage")].root.children[0];
}

ir::Node& field_node(ir::IrModule& module, std::size_t index) {
    return module.components[component_index(module, "FormPage")].root.children[0].children[index];
}

void test_the_fixture_generates() {
    const auto result = codegen::generate(make_forms_module());
    check(result.has_value(), "the unmodified fixture generates (rejection control)");
}

void test_field_props_the_controller_owns_are_rejected() {
    {
        ir::IrModule module = make_forms_module();
        field_node(module, 0).props.emplace("value", text("explicit"));
        check_rejected(module, "the Form controller resolves that prop",
                       "an explicit Field value inside a Form is rejected");
    }
    {
        ir::IrModule module = make_forms_module();
        field_node(module, 0).props.emplace("error", text("bad"));
        check_rejected(module, "the Form controller resolves that prop",
                       "an explicit Field error inside a Form is rejected");
    }
    {
        ir::IrModule module = make_forms_module();
        field_node(module, 0).children[0].props.emplace("value", text("x"));
        check_rejected(module, "the Form controller owns the field value",
                       "the widget cannot own the form value");
    }
    {
        ir::IrModule module = make_forms_module();
        field_node(module, 0).children[0].events.emplace("onChange", "handler::1");
        check_rejected(module, "binds `onChange`", "the widget cannot bind its own change event");
    }
}

void test_field_identity_is_checked() {
    {
        ir::IrModule module = make_forms_module();
        field_node(module, 0).props.erase("name");
        check_rejected(module, "needs a string-literal `name`",
                       "a Field without a name is rejected");
    }
    {
        ir::IrModule module = make_forms_module();
        field_node(module, 0).props["name"] = text("");
        check_rejected(module, "needs a string-literal `name`", "an empty Field name is rejected");
    }
    {
        ir::IrModule module = make_forms_module();
        field_node(module, 1).props["name"] = text("email");
        check_rejected(module, "must be unique", "duplicate Field names are rejected");
    }
    {
        // #1508: the name is emitted into a C++ string literal, so a quote, a backslash or a
        // control byte would end the literal and inject code. Rejected at collection instead.
        ir::IrModule module = make_forms_module();
        field_node(module, 0).props["name"] = text("x\"; int injected = 0; //\n");
        check_rejected(module, "cannot be emitted as a C++ string literal",
                       "a quote and a newline in a Field name are rejected");
    }
    {
        ir::IrModule module = make_forms_module();
        field_node(module, 0).props["name"] = text("back\\slash");
        check_rejected(module, "cannot be emitted as a C++ string literal",
                       "a backslash in a Field name is rejected");
    }
    {
        ir::IrModule module = make_forms_module();
        field_node(module, 0).props["name"] = text("tab\there");
        check_rejected(module, "cannot be emitted as a C++ string literal",
                       "a control character in a Field name is rejected");
    }
}

void test_seeds_are_validated() {
    {
        ir::IrModule module = make_forms_module();
        form_page(module).props["initial"] = ir::make_ref("state::initial");
        check_rejected(module, "must be a literal `name=value` string array",
                       "a dynamic initial is rejected");
    }
    {
        ir::IrModule module = make_forms_module();
        form_page(module).props["initial"] = forms_codegen_fixture::string_array({"email"});
        check_rejected(module, "is not `name=value`", "a seed without `=` is rejected");
    }
    {
        ir::IrModule module = make_forms_module();
        form_page(module).props["initial"] = forms_codegen_fixture::string_array({"="});
        check_rejected(module, "is not `name=value`", "a seed without a name is rejected");
    }
    {
        ir::IrModule module = make_forms_module();
        form_page(module).props["initial"] =
            forms_codegen_fixture::string_array({"email=", "email=x"});
        check_rejected(module, "seeds `email` more than once", "a duplicate seed is rejected");
    }
    {
        ir::IrModule module = make_forms_module();
        form_page(module).props["initial"] = ir::make_array([] {
            std::vector<ir::ExprPtr> items;
            items.push_back(ir::make_literal(true));
            return items;
        }());
        check_rejected(module, "expects `list<string>`", "a non-string seed is rejected");
    }
}

void test_rules_must_be_static_data() {
    {
        ir::IrModule module = make_forms_module();
        field_node(module, 0).props["required"] = ir::make_ref("state::email");
        check_rejected(module, "must be a literal bool",
                       "a dynamic required flag is deferred and rejected");
    }
    {
        ir::IrModule module = make_forms_module();
        field_node(module, 0).props["validators"] = ir::make_ref("state::email");
        check_rejected(module, "must be a literal string array",
                       "dynamic validators are deferred and rejected");
    }
    {
        ir::IrModule module = make_forms_module();
        field_node(module, 0).props["validators"] =
            forms_codegen_fixture::string_array({"maxDigits:2"});
        check_rejected(module, "is not a supported rule", "an unknown validator is rejected");
    }
    {
        ir::IrModule module = make_forms_module();
        field_node(module, 0).props["validators"] =
            forms_codegen_fixture::string_array({"minLength:many"});
        check_rejected(module, "needs a non-negative integer bound",
                       "a malformed validator bound is rejected");
    }
}

// ADR-107 follow-up: the extended rule vocabulary and the Form state props.
std::string header_of(const ir::IrModule& module) {
    const auto result = codegen::generate(module);
    if (!result) {
        return {};
    }
    std::string all;
    for (const codegen::GeneratedFile& file : *result) {
        all += file.text;
    }
    return all;
}

void test_the_extended_rules_are_encoded_as_data() {
    ir::IrModule module = make_forms_module();
    field_node(module, 0).props["validators"] =
        forms_codegen_fixture::string_array({"numMin:18", "message:Adults only", "numMax:120",
                                             "oneOf:a|b", "code:enum", "equalTo:age", "optional"});
    const std::string source = header_of(module);
    check(!source.empty(), "the extended rules generate");
    check(source.find("RuleKind::NumericRange") != std::string::npos &&
              source.find("rule.minimum = 18LL;") != std::string::npos &&
              source.find("rule.maximum = INT64_MAX;") != std::string::npos,
          "numMin is a one-sided NumericRange");
    check(source.find("rule.maximum = 120LL;") != std::string::npos &&
              source.find("rule.minimum = INT64_MIN;") != std::string::npos,
          "numMax is the other side");
    check(source.find("rule.message = \"Adults only\";") != std::string::npos,
          "message: modifies the rule before it");
    check(source.find("rule.options.push_back(\"a\");") != std::string::npos &&
              source.find("rule.code = \"enum\";") != std::string::npos,
          "oneOf carries its members and code: its code");
    check(source.find("RuleKind::EqualTo") != std::string::npos &&
              source.find("rule.equal_to = ") != std::string::npos,
          "equalTo resolves the other field's id");
    check(source.find("rule.skip_empty = true;") != std::string::npos,
          "optional makes the rules skip an empty value");
    check(source.find("#include <cstdint>") != std::string::npos,
          "the one-sided bounds include <cstdint>");
}

void test_the_new_rules_are_validated() {
    {
        ir::IrModule module = make_forms_module();
        field_node(module, 0).props["validators"] =
            forms_codegen_fixture::string_array({"equalTo:nobody"});
        check_rejected(module, "no Field of that name", "equalTo needs a field of the Form");
    }
    {
        ir::IrModule module = make_forms_module();
        field_node(module, 0).props.erase("required");
        field_node(module, 0).props["validators"] =
            forms_codegen_fixture::string_array({"message:orphan"});
        check_rejected(module, "no rule before it", "a modifier without a rule is rejected");
    }
    {
        ir::IrModule module = make_forms_module();
        field_node(module, 0).props["validators"] =
            forms_codegen_fixture::string_array({"numMin:x"});
        check_rejected(module, "needs an integer bound", "a malformed numeric bound is rejected");
    }
    {
        ir::IrModule module = make_forms_module();
        field_node(module, 0).props["validators"] = forms_codegen_fixture::string_array({"oneOf:"});
        check_rejected(module, "1 to 32 values", "an empty set is rejected");
    }
}

void test_form_and_callback_shape() {
    {
        ir::IrModule module = make_forms_module();
        ir::Node& form = form_page(module);
        ir::Node nested =
            node_of(ir::NodeKind::Component, "node::7", "507", span(200, 20, 10, 5, 20));
        nested.component = "comp::Form";
        form.children.push_back(std::move(nested));
        check_rejected(module, "inside another Form", "a nested Form is rejected");
    }
    {
        ir::IrModule module = make_forms_module();
        form_page(module).props.emplace("onSubmit", text("x"));
        check_rejected(module, "bound through the node's events",
                       "a callback prop passed as a value is rejected");
    }
    {
        ir::IrModule module = make_forms_module();
        ir::Binding payload;
        payload.id = "bind::on_submit_payload";
        payload.component = "comp::FormPage";
        payload.kind = ir::BindingKind::Event;
        payload.region = "on_submit_payload";
        payload.params = {{"e", "TextChangeEvent"}};
        payload.source = span(80, 12, 7, 60, 72);
        module.bindings.push_back(std::move(payload));
        form_page(module).events["onSubmit"] = "bind::on_submit_payload";
        check_rejected(module, "needs a handler taking no parameter",
                       "a payload callback on a payload-free prop is rejected");
    }
    {
        ir::IrModule module = make_forms_module();
        form_page(module).events["validate"] = "bind::on_validate";
        check_rejected(module, "names unknown binding",
                       "a callback naming another component's binding is rejected");
    }
}

// #1140 item 3: the lowered shape of `<form onSubmit={(e) => { e.preventDefault(); ... }}>` is
// a payload-free inline handler, exactly like `() => ...` (preventDefault is a no-op: a form
// never navigates). Codegen accepts that shape, and the parameterized form stays rejected.
void test_form_submit_prevent_default_shape() {
    {
        ir::IrModule module = make_forms_module();
        ir::Component& page = module.components[component_index(module, "FormPage")];
        ir::Handler handler;
        handler.id = "handler::1";
        handler.source = span(500, 40, 15, 7, 40);
        ir::Action prevent;
        prevent.kind = ir::ActionKind::PreventDefault;
        handler.actions.push_back(std::move(prevent));
        page.handlers.push_back(std::move(handler));
        form_page(module).events["onSubmit"] = "handler::1";
        const auto result = codegen::generate(module);
        check(result.has_value(),
              "a payload-free form onSubmit handler carrying a preventDefault request generates");
    }
    {
        ir::IrModule module = make_forms_module();
        ir::Component& page = module.components[component_index(module, "FormPage")];
        ir::Handler handler;
        handler.id = "handler::1";
        handler.source = span(500, 40, 15, 7, 40);
        handler.params = {{"e", "TextChangeEvent"}};
        page.handlers.push_back(std::move(handler));
        form_page(module).events["onSubmit"] = "handler::1";
        check_rejected(module, "needs a handler taking no parameter",
                       "a parameterized form onSubmit handler is rejected");
    }
}

// --- Issue #1140 item 5: submit/reset buttons inside a list item template ---
//
// The enclosing Form is the one controller: a template button binds the same
// `submit_form_N()`/`reset_form_N()` adapter as a button in the Form's direct slot
// content, realized per item row by `build_item_<n>()`. A `Form`/`Field` *component*
// inside a template is a per-item binding and stays deferred.

ir::Node form_button_node(const char* id, const char* action) {
    ir::Node button =
        node_of(ir::NodeKind::Button, id, "509", span(400, 40, 14, 5, 40));
    button.props.emplace("label", text("Go"));
    button.events.emplace("onClick", action);
    return button;
}

// Wraps `item` in a second VirtualList inside the Form's slot, repeating over the
// fixture's own `state::items`. Ordinals follow the fixture (Form 2, Fields/buttons
// 3..8, the fixture's list subtree 9..12), so this list takes ordinal 13 next.
void add_virtual_list_with(ir::IrModule& module, ir::Node item) {
    ir::Node list =
        node_of(ir::NodeKind::VirtualList, "node::13", "513", span(500, 60, 13, 5, 40));
    list.props.emplace("itemSize", ir::make_literal(std::int64_t{32}));
    item.key = ir::make_ref("item");
    item.loop = ir::Loop{"item", "", ir::make_ref("state::items")};
    list.item_template = std::make_unique<ir::Node>(std::move(item));
    form_page(module).children.push_back(std::move(list));
}

void test_template_submit_button_binds_the_enclosing_form() {
    // The fixture's own list already carries row submit/reset buttons (ordinals 11/12);
    // these cases add a second list/eager template with its own button. Pre-order:
    // Form(2) Fields(3..6) buttons(7,8) fixture list(9) row(10) buttons(11,12), then the
    // added list(13) row(14) button(15) / eager item(13) button(14).
    {
        ir::IrModule module = make_forms_module();
        ir::Node item = node_of(ir::NodeKind::View, "node::14", "514", span(510, 50, 14, 7, 40));
        item.children.push_back(form_button_node("node::15", "form::submit"));
        add_virtual_list_with(module, std::move(item));
        const std::string source = header_of(module);
        check(!source.empty(), "a submit button in a virtual item template generates");
        check(source.find("event_adapter_15_onClick") != std::string::npos,
              "the template submit button gets its click adapter");
        check(source.find("(void)component->submit_form_2();") != std::string::npos,
              "the template submit adapter runs the enclosing Form's submit");
        check(source.find("node_15->bind_event(tessera::ui::EventType::Click, "
                          "&Thunks<Self>::event_adapter_15_onClick, this);") != std::string::npos,
              "build_item_<n>() binds the realized template button");
    }
    // Reset in a virtual template.
    {
        ir::IrModule module = make_forms_module();
        ir::Node item = node_of(ir::NodeKind::View, "node::14", "514", span(510, 50, 14, 7, 40));
        item.children.push_back(form_button_node("node::15", "form::reset"));
        add_virtual_list_with(module, std::move(item));
        const std::string source = header_of(module);
        check(!source.empty(), "a reset button in a virtual item template generates");
        check(source.find("(void)component->reset_form_2();") != std::string::npos,
              "the template reset adapter runs the enclosing Form's reset");
    }
    // Eager (.map) template: same single controller, same binding.
    {
        ir::IrModule module = make_forms_module();
        ir::Node item = node_of(ir::NodeKind::View, "node::13", "513", span(500, 60, 13, 5, 40));
        item.key = ir::make_ref("item");
        item.loop = ir::Loop{"item", "", ir::make_ref("state::items")};
        item.children.push_back(form_button_node("node::14", "form::submit"));
        form_page(module).children.push_back(std::move(item));
        const std::string source = header_of(module);
        check(!source.empty(), "a submit button in an eager item template generates");
        check(source.find("event_adapter_14_onClick") != std::string::npos,
              "the eager template submit button gets its click adapter");
        check(source.find("&Thunks<Self>::event_adapter_14_onClick, this);") != std::string::npos,
              "build_item_<n>() binds the realized eager-template button");
    }
}

void test_a_template_button_outside_a_form_is_rejected() {
    ir::IrModule module = make_forms_module();
    ir::Component& page = module.components[component_index(module, "FormPage")];
    ir::Node list =
        node_of(ir::NodeKind::VirtualList, "node::13", "513", span(500, 60, 13, 5, 40));
    list.props.emplace("itemSize", ir::make_literal(std::int64_t{32}));
    ir::Node item = node_of(ir::NodeKind::View, "node::14", "514", span(510, 50, 14, 7, 40));
    item.key = ir::make_ref("item");
    item.loop = ir::Loop{"item", "", ir::make_ref("state::items")};
    item.children.push_back(form_button_node("node::15", "form::submit"));
    list.item_template = std::make_unique<ir::Node>(std::move(item));
    page.root.children.push_back(std::move(list));
    check_rejected(module, "is outside a `<form>`",
                   "a template submit button with no enclosing Form is rejected like any other");
}

void test_a_form_or_field_in_a_template_is_rejected() {
    // A per-row Form needs per-item controller storage (already deferred by the
    // composition collector); pin the diagnostic so a later slice cannot silently
    // start binding it to the template row.
    {
        ir::IrModule module = make_forms_module();
        ir::Node item = node_of(ir::NodeKind::View, "node::14", "514", span(510, 50, 14, 7, 40));
        ir::Node row_form =
            node_of(ir::NodeKind::Component, "node::15", "515", span(515, 45, 15, 7, 40));
        row_form.component = "comp::Form";
        item.children.push_back(std::move(row_form));
        add_virtual_list_with(module, std::move(item));
        check_rejected(module, "inside a list template is deferred",
                       "a Form inside a virtual item template is rejected by name");
    }
    {
        ir::IrModule module = make_forms_module();
        ir::Node item = node_of(ir::NodeKind::View, "node::14", "514", span(510, 50, 14, 7, 40));
        ir::Node row_field =
            node_of(ir::NodeKind::Component, "node::15", "515", span(515, 45, 15, 7, 40));
        row_field.component = "comp::Field";
        row_field.props.emplace("name", text("rowmail"));
        item.children.push_back(std::move(row_field));
        add_virtual_list_with(module, std::move(item));
        check_rejected(module, "inside a list template is deferred",
                       "a Field inside a virtual item template is rejected by name");
    }
}

// #1134: a submit/reset button needs the controller of an enclosing Form.
void test_form_buttons_need_a_form() {
    {
        ir::IrModule module = make_forms_module();
        ir::Node stray = node_of(ir::NodeKind::Button, "node::9", "509", span(400, 40, 14, 5, 40));
        stray.props.emplace("label", text("Save"));
        stray.events.emplace("onClick", "form::submit");
        module.components[component_index(module, "FormPage")].root.children.push_back(
            std::move(stray));
        check_rejected(module, "is outside a `<form>`",
                       "a submit button outside a Form is rejected");
    }
    {
        ir::IrModule module = make_forms_module();
        ir::Node stray = node_of(ir::NodeKind::Button, "node::9", "509", span(400, 40, 14, 5, 40));
        stray.events.emplace("onClick", "form::reset");
        module.components[component_index(module, "FieldPage")].root.children.push_back(
            std::move(stray));
        check_rejected(module, "is outside a `<form>`",
                       "a reset button outside a Form is rejected");
    }
}

} // namespace

int main() {
    test_the_fixture_generates();
    test_field_props_the_controller_owns_are_rejected();
    test_field_identity_is_checked();
    test_seeds_are_validated();
    test_rules_must_be_static_data();
    test_the_extended_rules_are_encoded_as_data();
    test_the_new_rules_are_validated();
    test_form_and_callback_shape();
    test_form_submit_prevent_default_shape();
    test_form_buttons_need_a_form();
    test_template_submit_button_binds_the_enclosing_form();
    test_a_template_button_outside_a_form_is_rejected();
    test_a_form_or_field_in_a_template_is_rejected();
    if (failures != 0) {
        tessera::testing::err() << failures << " check(s) failed\n";
        return 1;
    }
    tessera::testing::out() << "forms form codegen tests passed\n";
    return 0;
}
