// SPDX-License-Identifier: MIT
//
// Issue #1618: the runtime-built record list additions used by PowerSearch and TransferList:
// - a `list<Record>` `useState` initial built with `.map(v => ({ ... }))` on a prop,
// - a `list<Record>` setter value of spread slices and record literals,
// - a conditional list initial (`new Set(controlled ? value : defaultValue)`), and
// - the IR validator accepting record values in list concat parts and map values.

#include "lowering_module_test_util.hpp"
#include "tessera/compiler/codegen/codegen.hpp"
#include "tessera/compiler/ids/assign_identity.hpp"
#include "tessera/compiler/ir/validate.hpp"

#include <string>
#include <string_view>
#include <utility>

namespace {

using namespace lowering_module_test;
namespace ids = tessera::compiler::ids;

const ir::Expr* find_kind(const ir::Expr* expr, ir::ExprKind kind) {
    if (expr == nullptr) {
        return nullptr;
    }
    if (expr->kind == kind) {
        return expr;
    }
    for (const ir::ExprPtr& operand : expr->operands) {
        if (const ir::Expr* found = find_kind(operand.get(), kind)) {
            return found;
        }
    }
    return nullptr;
}

const ir::Expr* find_in_node(const ir::Node& node, ir::ExprKind kind) {
    for (const auto& [name, value] : node.props) {
        (void)name;
        if (const ir::Expr* found = find_kind(value.get(), kind)) {
            return found;
        }
    }
    for (const ir::Node& child : node.children) {
        if (const ir::Expr* found = find_in_node(child, kind)) {
            return found;
        }
    }
    return nullptr;
}

bool validate_and_generate(lowering::LoweredModule& lowered, std::string& error) {
    ir::IrModule module;
    module.name = lowered.name;
    module.types = std::move(lowered.types);
    module.components = std::move(lowered.components);
    module.bindings = std::move(lowered.bindings);
    if (!ids::assign_identity(module, "record-list").has_value()) {
        error = "identity assignment failed";
        return false;
    }
    const auto diagnostics = ir::validate(module);
    if (!diagnostics.empty()) {
        error = diagnostics.front().code + " " + diagnostics.front().message;
        return false;
    }
    const auto generated = tessera::compiler::codegen::generate(module, {}, std::nullopt);
    if (!generated) {
        error = generated.error().empty() ? "codegen failed" : generated.error().front();
        if (error.empty()) {
            error = "codegen failed without a message";
        }
        return false;
    }
    return true;
}

void test_record_list_map_initial_and_setter() {
    Project project;
    project.add(parse_file("ui/Tokens.tsx", R"(
export type Token = { label: string; field: string; op: string; value: string };
function Tokens({ defaultValue = [] }: { defaultValue?: string[] }) {
  const [tokens, setTokens] = useState<Token[]>(
    defaultValue.map((v) => ({ label: v, field: "", op: "", value: v }))
  );
  const replace = () => {
    setTokens([
      ...tokens.slice(0, 1),
      { label: "status:open", field: "status", op: "is", value: "open" },
      ...tokens.slice(2),
    ]);
  };
  return (
    <View onClick={replace}>
      <View>{tokens.map((t, i) => <Text key={i}>{t.label}</Text>)}</View>
    </View>
  );
}
)"));
    auto result = project.lower("record_list");
    check(result.has_value(), "record token list lowers: " + first_message(result));
    if (!result) {
        return;
    }
    const ir::Component* component = find_component(*result, "Tokens");
    check(component != nullptr && !component->state.empty(), "the Tokens state exists");
    if (component == nullptr || component->state.empty()) {
        return;
    }
    const ir::Expr* initial = component->state[0].initial.get();
    check(initial != nullptr && initial->kind == ir::ExprKind::ListMap,
          "the initial is a list map over defaultValue");
    if (initial != nullptr && initial->kind == ir::ExprKind::ListMap &&
        initial->operands.size() == 2 && initial->operands[1]) {
        const ir::Expr& value = *initial->operands[1];
        check(value.kind == ir::ExprKind::Record && value.type == "Token" &&
                  value.fields.size() == 4 && value.fields[0].name == "label" &&
                  value.fields[0].value->kind == ir::ExprKind::Ref &&
                  value.fields[0].value->id == "v",
              "the map body is a Token record reading the map item v");
    }
    const ir::Expr* set_value = nullptr;
    for (const ir::Handler& handler : component->handlers) {
        for (const ir::Action& action : handler.actions) {
            if (action.kind == ir::ActionKind::Set && action.target == "state::tokens") {
                set_value = action.value.get();
            }
        }
    }
    check(set_value != nullptr && set_value->kind == ir::ExprKind::ListConcat &&
              set_value->operands.size() == 3,
          "the record-list setter is one list concat of slice, array, slice");
    if (set_value != nullptr && set_value->kind == ir::ExprKind::ListConcat &&
        set_value->operands.size() == 3 && set_value->operands[1] &&
        set_value->operands[1]->kind == ir::ExprKind::Array) {
        const ir::Expr& row = *set_value->operands[1]->operands[0];
        check(row.kind == ir::ExprKind::Record && row.type == "Token" && row.fields.size() == 4 &&
                  row.fields[1].value->kind == ir::ExprKind::Literal,
              "the concat's middle part holds a Token record literal");
    }
    std::string error;
    check(validate_and_generate(*result, error),
          "the record list module validates and generates: " + error);
}

void test_conditional_list_initial() {
    Project project;
    project.add(parse_file("ui/Controlled.tsx", R"(
function Controlled({ value = [], defaultValue = [], controlled = false }: { value?: string[]; defaultValue?: string[]; controlled?: bool }) {
  const [chosen, setChosen] = useState<string[]>(new Set(controlled ? value : defaultValue));
  return <View onClick={() => setChosen([...chosen, "x"])} />;
}
)"));
    auto result = project.lower("record_list");
    check(result.has_value(), "the conditional list initial lowers: " + first_message(result));
    if (!result) {
        return;
    }
    const ir::Component* component = find_component(*result, "Controlled");
    check(component != nullptr && !component->state.empty(), "the Controlled state exists");
    if (component != nullptr && !component->state.empty()) {
        const ir::Expr* initial = component->state[0].initial.get();
        check(initial != nullptr && initial->kind == ir::ExprKind::Call &&
                  initial->id == "unique" && !initial->operands.empty() &&
                  initial->operands[0]->kind == ir::ExprKind::Conditional,
              "the initial is unique(controlled ? value : defaultValue)");
    }
    std::string error;
    check(validate_and_generate(*result, error),
          "the conditional list initial validates and generates: " + error);
}

// A bare record expression in text is still refused by the front end, so the list allowance
// stayed scoped to list positions.
void test_record_expression_still_scoped() {
    Project project;
    project.add(parse_file("ui/Bad.tsx", R"(
export type Pair = { a: int; b: int };
function Bad() {
  return <Text>{({ a: 1, b: 2 })}</Text>;
}
)"));
    const auto result = project.lower("record_list");
    check(!result.has_value(), "a bare record expression in text is rejected");
    if (!result && !result.error().empty()) {
        const std::string code(result.error().front().code);
        check(code == "TESSERA_IR_UNSUPPORTED",
              "the rejection keeps the unsupported code: " + code);
    }
}

} // namespace

int main() {
    test_record_list_map_initial_and_setter();
    test_conditional_list_initial();
    test_record_expression_still_scoped();
    return jsx_test::finish("lowering record list tests");
}
