// SPDX-License-Identifier: MIT

// Dynamic per-item element metadata in a list template (issue #1240): `className`, `id`, `role`,
// `aria-*` and inline `style` values that read the loop item/index are collected into the item
// record and re-applied to a realized row by the per-item content pass. Split from
// `codegen_dynamic_tests` when that file reached the 500-line limit; the `Dynamic` fixture (with a
// dynamic `className`) is shared from `codegen_dynamic_module.hpp`.

#include "codegen_dynamic_module.hpp"
#include "codegen_dynamic_virtual_module.hpp"
#include "tessera/compiler/codegen/codegen.hpp"
#include "tessera/compiler/ir/validate.hpp"
#include "tessera/testing/err_stream.hpp"

#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {

namespace ir = tessera::compiler::ir;
namespace codegen = tessera::compiler::codegen;

int failures = 0;

void check(bool condition, std::string_view message) {
    if (!condition) {
        tessera::testing::err() << "FAIL: " << message << "\n";
        ++failures;
    }
}

using tessera::test::codegen_dynamic::make_dynamic_module;
using tessera::test::codegen_dynamic_virtual::make_dynamic_virtual_module;

codegen::CodegenResult generate_base(const ir::IrModule& module) {
    return codegen::generate(module, {}, std::nullopt);
}

std::string first_error(const codegen::CodegenResult& result) {
    if (result) {
        return {};
    }
    return result.error().empty() ? std::string("<empty>") : result.error().front();
}

// The fixture row carries a dynamic `className` (`count > 1 ? "row on" : "row"`), so the item
// record must keep the metadata node pointer and its current value, and the content pass must
// re-apply a changed class to the realized row.
void test_generated_shape() {
    const auto result = generate_base(make_dynamic_module());
    check(result.has_value(), "the metadata fixture generates");
    if (!result) {
        tessera::testing::err() << "  error: " << first_error(result) << "\n";
        return;
    }
    const std::string& text = (*result)[0].text;
    check(text.find("std::array<tessera::ui::Node*, 1> meta_nodes{};") != std::string::npos,
          "the item struct records its dynamic metadata node");
    check(text.find("std::array<std::string, 1> meta_values{};") != std::string::npos,
          "the item struct owns the current metadata string");
    check(text.find("tessera_out.meta_nodes[0] = node_5.get();") != std::string::npos,
          "the item builder records the metadata node pointer");
    check(text.find("if (list_5_items_[tessera_slot].meta_values[0] != tessera_meta_next_0)") !=
              std::string::npos,
          "an unchanged per-item metadata value touches no node");
    check(text.find(".meta_nodes[0]->set_class_name(") != std::string::npos,
          "a changed per-item class re-applies to the row");
    check(text.find(".meta_nodes[0]->mark_dirty(tessera::ui::Dirty::Style);") != std::string::npos,
          "a class change marks the selector domain");
}

// A dynamic `aria-label` and a dynamic inline style value are accepted (both were rejected before
// issue #1240).
void test_aria_and_style_generate() {
    {
        ir::IrModule module = make_dynamic_module();
        std::vector<ir::TemplatePart> parts;
        parts.push_back(ir::expr_part(ir::make_ref("item")));
        module.components[0].root.children[3].props.insert_or_assign(
            "aria-label", ir::make_template(std::move(parts)));
        check(generate_base(module).has_value(),
              "dynamic aria-label inside a list template generates");
    }
    {
        ir::IrModule module = make_dynamic_module();
        module.components[0].root.children[3].style.emplace("width", ir::make_ref("state::count"));
        check(generate_base(module).has_value(),
              "a dynamic inline style inside a list template generates");
    }
}

// Every metadata kind re-applies through its own node setter.
void test_every_metadata_kind() {
    ir::IrModule module = make_dynamic_module();
    ir::Node& row = module.components[0].root.children[3];
    row.props.insert_or_assign("id", ir::make_ref("item"));
    row.props.insert_or_assign("role", ir::make_literal(std::string("listitem")));
    row.props.insert_or_assign("focusGroup",
                               ir::make_conditional(ir::make_literal(true),
                                                    ir::make_literal(std::string("vertical")),
                                                    ir::make_literal(std::string("horizontal"))));
    row.props.insert_or_assign("aria-label",
                               ir::make_conditional(ir::make_literal(true),
                                                    ir::make_literal(std::string("Row")),
                                                    ir::make_ref("item")));
    row.style.insert_or_assign("width", ir::make_ref("item"));
    const auto result = generate_base(module);
    check(result.has_value(), "dynamic id/role/aria/style in a list template generate");
    if (!result) {
        tessera::testing::err() << "  error: " << first_error(result) << "\n";
        return;
    }
    const std::string& text = (*result)[0].text;
    check(text.find("->set_element_id(") != std::string::npos,
          "a per-item id re-applies through set_element_id");
    check(text.find("->set_role(tessera::ui::AriaRole::ListItem)") != std::string::npos ||
              text.find("->set_role(") != std::string::npos,
          "a per-item role re-applies through set_role");
    check(text.find("->set_aria(tessera::ui::AriaKey::Label, ") != std::string::npos,
          "a per-item aria value re-applies through set_aria");
    check(text.find("->set_focus_group(") != std::string::npos,
          "a per-item focusGroup re-applies through set_focus_group");
    check(text.find("->set_inline_style_text(\"width\", ") != std::string::npos,
          "a per-item inline style re-applies through set_inline_style_text");
}

// A dynamic per-item metadata value with no printable C++ type is still rejected loudly.
void test_unprintable_value_rejected() {
    ir::IrModule module = make_dynamic_module();
    module.components[0].root.children[3].props.insert_or_assign(
        "className", ir::make_array(std::vector<ir::ExprPtr>{}));
    const auto result = generate_base(module);
    check(!result.has_value() &&
              first_error(result).find("has no printable C++ type") != std::string::npos,
          "a dynamic per-item metadata value with no printable type is rejected");
}

// Two runs emit identical bytes (the item record's metadata arrays are deterministic).
void test_determinism() {
    const auto first = generate_base(make_dynamic_module());
    const auto second = generate_base(make_dynamic_module());
    check(first.has_value() && second.has_value(), "the metadata fixture generates twice");
    if (first && second) {
        check((*first)[0].text == (*second)[0].text, "two runs are byte-identical");
    }
}

// A virtual item template's dynamic element metadata re-applies through the same shared
// `apply_item_<n>()` content pass, out of the realized item record (issue #1240).
// `root.children[1]` is the VirtualList in the virtual fixture.
void test_virtual_item_metadata_is_per_item() {
    ir::IrModule module = make_dynamic_virtual_module();
    ir::Node& list_item = *module.components[0].root.children[1].item_template;
    std::vector<ir::TemplatePart> parts;
    parts.push_back(ir::expr_part(ir::make_ref("item")));
    list_item.props.emplace("aria-label", ir::make_template(std::move(parts)));
    const auto result = generate_base(module);
    check(result.has_value(), "dynamic per-item aria-label on a virtual template generates");
    if (!result) {
        tessera::testing::err() << "  error: " << first_error(result) << "\n";
        return;
    }
    const std::string& text = (*result)[0].text;
    check(text.find("std::array<tessera::ui::Node*, 1> meta_nodes{};") != std::string::npos,
          "the virtual item record keeps the metadata node pointer");
    check(text.find(".meta_nodes[0]->set_aria(tessera::ui::AriaKey::Label, ") != std::string::npos,
          "the content pass re-applies the aria label to the realized row");
}

} // namespace

int main() {
    test_generated_shape();
    test_aria_and_style_generate();
    test_every_metadata_kind();
    test_unprintable_value_rejected();
    test_determinism();
    test_virtual_item_metadata_is_per_item();
    if (failures != 0) {
        tessera::testing::err() << failures << " check(s) failed\n";
        return 1;
    }
    tessera::testing::out() << "codegen list item metadata tests passed\n";
    return 0;
}
