// SPDX-License-Identifier: MIT

// Submit/reset buttons inside list item templates (issue #1140 item 5,
// docs/specs/forms-and-validation-v1.md section 5.3). The enclosing Form is the one
// controller: a template button binds the same `submit_form_N()`/`reset_form_N()`
// adapter as a button in the Form's direct slot content, realized per item row by
// `build_item_<n>()`. A `Form`/`Field` *component* inside a template is a per-item
// binding and stays deferred.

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

ir::Node form_button_node(const char* id, const char* action) {
    ir::Node button = node_of(ir::NodeKind::Button, id, "509", span(400, 40, 14, 5, 40));
    button.props.emplace("label", text("Go"));
    button.events.emplace("onClick", action);
    return button;
}

// Wraps `item` in a second VirtualList inside the Form's slot, repeating over the
// fixture's own `state::items`. Ordinals follow the fixture (Form 2, Fields 3..6,
// buttons 7/8, the fixture's list subtree 9..12, the multiline Field 13/14), so
// this list takes ordinal 15 next.
void add_virtual_list_with(ir::IrModule& module, ir::Node item) {
    ir::Node list = node_of(ir::NodeKind::VirtualList, "node::15", "515", span(500, 60, 13, 5, 40));
    list.props.emplace("itemSize", ir::make_literal(std::int64_t{32}));
    item.key = ir::make_ref("item");
    item.loop = ir::Loop{"item", "", ir::make_ref("state::items")};
    list.item_template = std::make_unique<ir::Node>(std::move(item));
    form_page(module).children.push_back(std::move(list));
}

void test_template_submit_button_binds_the_enclosing_form() {
    // The fixture's own list already carries row submit/reset buttons (ordinals 11/12);
    // these cases add a second list/eager template with its own button. Pre-order:
    // Form(2) Fields(3..6) buttons(7,8) fixture list(9) row(10) buttons(11,12)
    // bio(13) area(14), then the added list(15) row(16) button(17) / eager item(15)
    // button(16).
    {
        ir::IrModule module = make_forms_module();
        ir::Node item = node_of(ir::NodeKind::View, "node::16", "516", span(510, 50, 14, 7, 40));
        item.children.push_back(form_button_node("node::17", "form::submit"));
        add_virtual_list_with(module, std::move(item));
        const std::string source = header_of(module);
        check(!source.empty(), "a submit button in a virtual item template generates");
        check(source.find("event_adapter_17_onClick") != std::string::npos,
              "the template submit button gets its click adapter");
        check(source.find("(void)component->submit_form_2();") != std::string::npos,
              "the template submit adapter runs the enclosing Form's submit");
        check(source.find("node_17->bind_event(tessera::ui::EventType::Click, "
                          "&Thunks<Self>::event_adapter_17_onClick, this);") != std::string::npos,
              "build_item_<n>() binds the realized template button");
    }
    // Reset in a virtual template.
    {
        ir::IrModule module = make_forms_module();
        ir::Node item = node_of(ir::NodeKind::View, "node::16", "516", span(510, 50, 14, 7, 40));
        item.children.push_back(form_button_node("node::17", "form::reset"));
        add_virtual_list_with(module, std::move(item));
        const std::string source = header_of(module);
        check(!source.empty(), "a reset button in a virtual item template generates");
        check(source.find("(void)component->reset_form_2();") != std::string::npos,
              "the template reset adapter runs the enclosing Form's reset");
    }
    // Eager (.map) template: same single controller, same binding.
    {
        ir::IrModule module = make_forms_module();
        ir::Node item = node_of(ir::NodeKind::View, "node::15", "515", span(500, 60, 13, 5, 40));
        item.key = ir::make_ref("item");
        item.loop = ir::Loop{"item", "", ir::make_ref("state::items")};
        item.children.push_back(form_button_node("node::16", "form::submit"));
        form_page(module).children.push_back(std::move(item));
        const std::string source = header_of(module);
        check(!source.empty(), "a submit button in an eager item template generates");
        check(source.find("event_adapter_16_onClick") != std::string::npos,
              "the eager template submit button gets its click adapter");
        check(source.find("&Thunks<Self>::event_adapter_16_onClick, this);") != std::string::npos,
              "build_item_<n>() binds the realized eager-template button");
    }
}

void test_a_template_button_outside_a_form_is_rejected() {
    ir::IrModule module = make_forms_module();
    ir::Component& page = module.components[component_index(module, "FormPage")];
    ir::Node list = node_of(ir::NodeKind::VirtualList, "node::15", "515", span(500, 60, 13, 5, 40));
    list.props.emplace("itemSize", ir::make_literal(std::int64_t{32}));
    ir::Node item = node_of(ir::NodeKind::View, "node::16", "516", span(510, 50, 14, 7, 40));
    item.key = ir::make_ref("item");
    item.loop = ir::Loop{"item", "", ir::make_ref("state::items")};
    item.children.push_back(form_button_node("node::17", "form::submit"));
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

} // namespace

int main() {
    test_template_submit_button_binds_the_enclosing_form();
    test_a_template_button_outside_a_form_is_rejected();
    test_a_form_or_field_in_a_template_is_rejected();
    if (failures != 0) {
        tessera::testing::err() << failures << " check(s) failed\n";
        return 1;
    }
    tessera::testing::out() << "forms template codegen tests passed\n";
    return 0;
}
