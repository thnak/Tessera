// SPDX-License-Identifier: MIT

// The IR rules of `listIndex` (issue #1610, ADR-134, ir-v1-expr.md section 9.1): each mutation of
// the lowered `list_index_fixture.hpp` module breaks one rule and must report exactly the listed
// diagnostics. The unmutated module is valid.

#include "list_index_fixture.hpp"
#include "lowering_module_test_util.hpp"
#include "tessera/compiler/ids/assign_identity.hpp"
#include "tessera/compiler/ir/validate.hpp"

#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

namespace {

using namespace lowering_module_test;
namespace ids = tessera::compiler::ids;

std::optional<ir::IrModule> fresh() {
    Project project;
    project.add(parse_file("ui/Rows.tsx", list_index_fixture::kRows));
    project.add(parse_file("ui/Picker.tsx", list_index_fixture::kPicker));
    project.add(parse_file("ui/Board.tsx", list_index_fixture::kBoard));
    auto result = project.lower("list_index");
    if (!result) {
        check(false, "the fixture lowers: " + first_message(result));
        return std::nullopt;
    }
    ir::IrModule module;
    module.name = result->name;
    module.types = result->types;
    module.components = std::move(result->components);
    module.bindings = std::move(result->bindings);
    check(ids::assign_identity(module, "list-index-ir").has_value(), "identity assigns");
    return module;
}

ir::Component& component(ir::IrModule& module, std::string_view name) {
    for (ir::Component& entry : module.components) {
        if (entry.name == name) {
            return entry;
        }
    }
    return module.components.front();
}

ir::Expr* find_index(ir::Expr* expr) {
    if (expr == nullptr) {
        return nullptr;
    }
    if (expr->kind == ir::ExprKind::ListIndex) {
        return expr;
    }
    for (ir::ExprPtr& operand : expr->operands) {
        if (ir::Expr* found = find_index(operand.get())) {
            return found;
        }
    }
    for (ir::TemplatePart& part : expr->parts) {
        if (ir::Expr* found = find_index(part.expr.get())) {
            return found;
        }
    }
    return nullptr;
}

// `rows[at].label`, the first text of `Rows`.
ir::Expr& label_read(ir::IrModule& module) {
    static ir::Expr none;
    ir::Expr* found = find_index(component(module, "Rows").root.children[0].text.get());
    return found != nullptr ? *found : none;
}

// `names[at]`, the first text of `Board`.
ir::Expr& name_read(ir::IrModule& module) {
    static ir::Expr none;
    ir::Expr* found = find_index(component(module, "Board").root.children[0].text.get());
    return found != nullptr ? *found : none;
}

std::string codes_of(const ir::IrModule& module) {
    std::string out;
    for (const auto& diagnostic : ir::validate(module)) {
        out += diagnostic.code + ";";
    }
    return out;
}

void expect(const std::string& what, const std::function<void(ir::IrModule&)>& change,
            const std::string& expected) {
    std::optional<ir::IrModule> module = fresh();
    if (!module) {
        return;
    }
    change(*module);
    const std::string got = codes_of(*module);
    check(got == expected, what + ": expected `" + expected + "`, got `" + got + "`");
}

} // namespace

int main() {
    expect("the fixture", [](ir::IrModule&) {}, "");
    expect(
        "a missing fallback", [](ir::IrModule& m) { label_read(m).operands.pop_back(); },
        "TESSERA_IR_MALFORMED;");
    expect(
        "a text literal index",
        [](ir::IrModule& m) { label_read(m).operands[1] = ir::make_literal(std::string("0")); },
        "TESSERA_IR_MALFORMED;");
    expect(
        "an int literal index",
        [](ir::IrModule& m) { label_read(m).operands[1] = ir::make_literal(std::int64_t{2}); }, "");
    expect(
        "a path segment that is not a name", [](ir::IrModule& m) { label_read(m).id = "label..x"; },
        "TESSERA_IR_MALFORMED;");
    expect(
        "a path member the record lacks", [](ir::IrModule& m) { label_read(m).id = "nope"; },
        "TESSERA_IR_UNRESOLVED;");
    expect(
        "a path into a primitive element", [](ir::IrModule& m) { name_read(m).id = "size"; },
        "TESSERA_IR_UNRESOLVED;");
    expect(
        "a non-list receiver",
        [](ir::IrModule& m) { label_read(m).operands[0] = ir::make_ref("prop::at"); },
        "TESSERA_IR_UNSUPPORTED;");
    expect(
        "an unknown receiver",
        [](ir::IrModule& m) { label_read(m).operands[0] = ir::make_ref("prop::gone"); },
        "TESSERA_IR_UNRESOLVED;");
    expect(
        "an element list read as a value",
        [](ir::IrModule& m) {
            ir::Node& text = component(m, "Picker").root.children[0];
            text.text =
                ir::make_list_index(ir::make_ref("prop::panels"), ir::make_literal(std::int64_t{0}),
                                    ir::make_literal(std::string()));
        },
        "TESSERA_IR_SLOT;");
    return finish("ir validate list index tests");
}
