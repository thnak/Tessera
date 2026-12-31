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

void test_decimal_rules_are_encoded_as_data() {
    ir::IrModule module = make_forms_module();
    field_node(module, 0).props["validators"] =
        forms_codegen_fixture::string_array({"decGt:0.5", "decMax:10"});
    const std::string source = header_of(module);
    check(source.find("RuleKind::DecimalRange") != std::string::npos &&
              source.find("rule.low = 0.5;") != std::string::npos &&
              source.find("rule.low_open = true;") != std::string::npos &&
              source.find("rule.high = 10") != std::string::npos &&
              source.find("rule.high_open") == std::string::npos,
          "decimal bounds are DecimalRange data");
    field_node(module, 0).props["validators"] =
        forms_codegen_fixture::string_array({"decMin:x"});
    check_rejected(module, "needs a decimal bound", "a malformed decimal bound is rejected");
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

// Issue #1140 item 2: a form-bound widget that binds its own `onSubmit` inside a Form keeps
// both behaviors (the field handler runs first, then the form submits), so it must generate --
// and the widget's handler must not be dropped. Before this slice the field had no editor at
// all natively, so its `onSubmit` never fired on Enter.
void test_a_form_widget_on_submit_keeps_both_paths() {
    ir::IrModule module = make_forms_module();
    ir::Node& email_widget = field_node(module, 0).children.front();
    email_widget.events.emplace("onSubmit", "handler::field_submit");
    ir::Component& page = module.components[component_index(module, "FormPage")];
    ir::Handler handler;
    handler.id = "handler::field_submit";
    handler.params = {{"e", "TextSubmitEvent"}};
    handler.source = span(90, 12, 8, 60, 72);
    ir::Action stop;
    stop.kind = ir::ActionKind::StopPropagation;
    handler.actions.push_back(std::move(stop));
    page.handlers.push_back(std::move(handler));
    const auto result = codegen::generate(module);
    check(result.has_value(),
          "a form-bound widget with its own onSubmit generates (both paths kept)" +
              (result ? std::string()
                      : ": " + (result.error().empty() ? std::string() : result.error().front())));
    if (!result) {
        return;
    }
    for (const codegen::GeneratedFile& file : *result) {
        if (file.path != "FormPage.g.hpp") {
            continue;
        }
        check(file.text.find("event_adapter_4_onSubmit") != std::string::npos,
              "the widget's own onSubmit adapter is generated");
        check(file.text.find("form_2_field_email_changed_submit_action") != std::string::npos,
              "the form submit action is generated beside it");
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
    test_decimal_rules_are_encoded_as_data();
    test_the_new_rules_are_validated();
    test_form_and_callback_shape();
    test_form_submit_prevent_default_shape();
    test_form_buttons_need_a_form();
    test_a_form_widget_on_submit_keeps_both_paths();
    if (failures != 0) {
        tessera::testing::err() << failures << " check(s) failed\n";
        return 1;
    }
    tessera::testing::out() << "forms form codegen tests passed\n";
    return 0;
}
