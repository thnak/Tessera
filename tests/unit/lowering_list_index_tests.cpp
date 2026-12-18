// SPDX-License-Identifier: MIT

// List indexing through the front end (issue #1610, ADR-134, jsx-subset-v1.md section 8.2): `a[i]`,
// a member path over it, `?.` and `?? d` lower to one total `listIndex` whose fallback is the zero
// value of the result type unless the source wrote one; the receiver's declared type picks a list
// read over the map read of ADR-111; `panels.length` is an indexed slot's entry count; a
// `useState<Row[]>` of object literals is a record list. Every rejected form names its code.

#include "list_index_fixture.hpp"
#include "lowering_module_test_util.hpp"
#include "tessera/compiler/ids/assign_identity.hpp"
#include "tessera/compiler/ir/validate.hpp"

#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <variant>

namespace {

using namespace lowering_module_test;
namespace ids = tessera::compiler::ids;

// The first expression of `kind` in `expr`, pre-order.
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
    for (const ir::TemplatePart& part : expr->parts) {
        if (const ir::Expr* found = find_kind(part.expr.get(), kind)) {
            return found;
        }
    }
    return nullptr;
}

// The first expression of `kind` anywhere in the node tree (text, props, conditions).
const ir::Expr* find_in_node(const ir::Node& node, ir::ExprKind kind) {
    if (const ir::Expr* found = find_kind(node.text.get(), kind)) {
        return found;
    }
    if (const ir::Expr* found = find_kind(node.condition.get(), kind)) {
        return found;
    }
    if (const ir::Expr* found = find_kind(node.slot_index.get(), kind)) {
        return found;
    }
    for (const auto& [name, value] : node.props) {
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

std::optional<lowering::LoweredModule> lower_one(std::string_view source) {
    const auto fixture = parse_file("ui/App.tsx", std::string(source));
    auto result = lowering::lower_module(fixture->module_source(), "m");
    if (!result) {
        check(false, "lowers: " + first_message(result));
        return std::nullopt;
    }
    return std::move(*result);
}

// The first `listIndex` (or `kind`) in component `name` of a one-file module.
const ir::Expr* first_read(const lowering::LoweredModule& module, std::string_view name,
                           ir::ExprKind kind = ir::ExprKind::ListIndex) {
    const ir::Component* component = find_component(module, name);
    return component == nullptr ? nullptr : find_in_node(component->root, kind);
}

std::string literal_text(const ir::Expr* expr) {
    if (expr == nullptr || expr->kind != ir::ExprKind::Literal) {
        return "<not a literal>";
    }
    if (const auto* text = std::get_if<std::string>(&expr->literal)) {
        return "\"" + *text + "\"";
    }
    if (const auto* whole = std::get_if<std::int64_t>(&expr->literal)) {
        return std::to_string(*whole);
    }
    if (const auto* real = std::get_if<double>(&expr->literal)) {
        return *real == 0.0 ? "0.0" : "float";
    }
    if (const auto* flag = std::get_if<bool>(&expr->literal)) {
        return *flag ? "true" : "false";
    }
    return "null";
}

void test_forms() {
    const auto module =
        lower_one("type Row = { label: string; n: int };\n"
                  "function A({ rows = [], names = [], at = 0 }: { rows?: Row[]; names?: string[]; "
                  "at?: int }) {\n"
                  "  return <View><Text>{names[at]}</Text><Text>{rows[at].label}</Text>"
                  "<Text>{`${rows[0]?.n}`}</Text><Text>{names[at] ?? \"-\"}</Text></View>;\n"
                  "}\n");
    if (!module) {
        return;
    }
    const ir::Component* a = find_component(*module, "A");
    check(a != nullptr, "the component lowers");
    if (a == nullptr) {
        return;
    }
    const ir::Node& root = a->root;
    check(root.children.size() == 4, "four texts");
    if (root.children.size() != 4) {
        return;
    }
    const ir::Expr* plain = find_kind(root.children[0].text.get(), ir::ExprKind::ListIndex);
    check(plain != nullptr && plain->id.empty() && plain->operands.size() == 3,
          "names[at] is a listIndex with no path");
    check(plain && plain->operands[0]->id == "prop::names" && plain->operands[1]->id == "prop::at",
          "the list and the index are the refs");
    check(plain && literal_text(plain->operands[2].get()) == "\"\"",
          "a string list's zero value is the empty string");
    const ir::Expr* member = find_kind(root.children[1].text.get(), ir::ExprKind::ListIndex);
    check(member && member->id == "label" && literal_text(member->operands[2].get()) == "\"\"",
          "rows[at].label is one read with the path and the member's zero value");
    const ir::Expr* optional = find_kind(root.children[2].text.get(), ir::ExprKind::ListIndex);
    check(optional && optional->id == "n" && literal_text(optional->operands[2].get()) == "0" &&
              literal_text(optional->operands[1].get()) == "0",
          "rows[0]?.n reads the int member; a literal index is an int");
    const ir::Expr* fallback = find_kind(root.children[3].text.get(), ir::ExprKind::ListIndex);
    check(fallback && literal_text(fallback->operands[2].get()) == "\"-\"",
          "names[at] ?? \"-\" folds the coalesce into the fallback");
    check(find_kind(root.children[3].text.get(), ir::ExprKind::Coalesce) == nullptr,
          "no coalesce is left over an index read");
}

void test_zero_values() {
    const auto module =
        lower_one("type Inner = { on: bool; tags: string[] };\n"
                  "type Row = { x: float; inner: Inner; note?: string };\n"
                  "function A({ rows = [], at = 0 }: { rows?: Row[]; at?: int }) {\n"
                  "  return <View><Text>{`${rows[at].x}`}</Text>"
                  "<View style={{ display: rows[at].inner.on ? \"flex\" : \"none\" }} /></View>;\n"
                  "}\n"
                  "function B({ rows = [], at = 0 }: { rows?: Row[]; at?: int }) {\n"
                  "  return <A rows={[rows[at]]} at={0} />;\n"
                  "}\n");
    if (!module) {
        return;
    }
    const ir::Expr* real = first_read(*module, "A");
    check(real && real->id == "x" && literal_text(real->operands[2].get()) == "0.0",
          "a float member's zero is 0.0");
    const ir::Expr* record = first_read(*module, "B");
    check(record && record->id.empty() && record->operands[2]->kind == ir::ExprKind::Record &&
              record->operands[2]->type == "Row",
          "a record element's zero value is a record value");
    if (record && record->operands[2]->kind == ir::ExprKind::Record) {
        const ir::Expr& zero = *record->operands[2];
        check(zero.fields.size() == 2 && zero.fields[0].name == "x" &&
                  zero.fields[1].name == "inner" &&
                  zero.fields[1].value->kind == ir::ExprKind::Record,
              "the zero record writes every required member, nests records, omits optionals");
    }
}

void test_dispatch() {
    const auto map = lower_one("function A({ k }: { k: string }) {\n"
                               "  const [m, setM] = useState<Record<string, string>>({});\n"
                               "  return <Text>{m[k]}</Text>;\n"
                               "}\n");
    if (map) {
        const ir::Expr* call = first_read(*map, "A", ir::ExprKind::Call);
        check(call && call->id == "mapGet", "a map state keeps the map read");
        check(first_read(*map, "A") == nullptr, "and is not a list read");
    }
    const auto derived = lower_one("function A({ names = [] }: { names?: string[] }) {\n"
                                   "  return <Text>{names.filter((n) => n !== \"\")[0]}</Text>;\n"
                                   "}\n");
    if (derived) {
        const ir::Expr* read = first_read(*derived, "A");
        check(read && read->operands[0]->kind == ir::ExprKind::ListFilter,
              "a filtered list is read by index");
    }
    const auto state = lower_one(
        "type Row = { label: string };\n"
        "function A() {\n"
        "  const [rows, setRows] = useState<Row[]>([{ label: \"a\" }, { label: \"b\" }]);\n"
        "  const [at, setAt] = useState<int>(0);\n"
        "  return <Text>{rows[at].label}</Text>;\n"
        "}\n");
    if (state) {
        const ir::Component* a = find_component(*state, "A");
        check(a && !a->state.empty() && a->state[0].initial &&
                  a->state[0].initial->kind == ir::ExprKind::Array &&
                  a->state[0].initial->operands.size() == 2 &&
                  a->state[0].initial->operands[0]->kind == ir::ExprKind::Record,
              "a useState<Row[]> of object literals is an array of record values");
        const ir::Expr* read = first_read(*state, "A");
        check(read && read->operands[0]->id == "state::rows" && read->id == "label",
              "a state list is typed from its declaration");
    }
}

void test_slot_length() {
    const auto module = lower_one("import type { ReactNode } from \"react\";\n"
                                  "function S({ at, panels }: { at: int; panels: ReactNode[] }) {\n"
                                  "  return <View>{panels[at >= panels.length ? 0 : at]}</View>;\n"
                                  "}\n");
    if (!module) {
        return;
    }
    const ir::Expr* length = first_read(*module, "S", ir::ExprKind::Call);
    check(length && length->id == "length" && length->operands.size() == 1 &&
              length->operands[0]->id == "prop::panels",
          "panels.length is length(prop::panels) in the slot index");
}

void test_rejections() {
    const auto reject = [](std::string_view what, std::string_view code, std::string_view source) {
        const auto fixture = parse_file_raw("ui/App.tsx", std::string(source));
        const auto result = lowering::lower_module(fixture->module_source(), "m");
        check(!result.has_value(), std::string(what) + " is rejected");
        const std::string first = fixture->parsed.ok() && !fixture->analyzed.has_errors()
                                      ? first_code(result)
                                      : std::string(codes(fixture->parsed));
        check(first.find(code) != std::string::npos, std::string(what) + " code: " + first);
    };
    reject("an element list read as a value", "TESSERA_IR_SLOT",
           "import type { ReactNode } from \"react\";\n"
           "function S({ panels }: { panels: ReactNode[] }) {\n"
           "  return <View style={{ display: panels[0] ? \"flex\" : \"none\" }} />;\n"
           "}\n");
    reject("an index read of an untyped list with a path", "TESSERA_IR_UNSUPPORTED",
           "type Row = { tags: string[] };\n"
           "function A({ rows = [] }: { rows?: Row[] }) {\n"
           "  return <View>{rows.map((r, i) => <Text key={i}>{r.tags[0]}</Text>)}</View>;\n"
           "}\n");
    reject("a fractional literal index", "TESSERA_JSX_SUBSET_MEMBER",
           "function A({ names = [] }: { names?: string[] }) {\n"
           "  return <Text>{names[1.5]}</Text>;\n"
           "}\n");
}

void test_fixture_validates() {
    Project project;
    project.add(parse_file("ui/Rows.tsx", list_index_fixture::kRows));
    project.add(parse_file("ui/Picker.tsx", list_index_fixture::kPicker));
    project.add(parse_file("ui/Board.tsx", list_index_fixture::kBoard));
    auto result = project.lower("list_index");
    check(result.has_value(), "the fixture lowers: " + first_message(result));
    if (!result) {
        return;
    }
    ir::IrModule module;
    module.name = result->name;
    module.types = result->types;
    module.components = std::move(result->components);
    module.bindings = std::move(result->bindings);
    check(ids::assign_identity(module, "list-index").has_value(), "identity assigns");
    const auto diagnostics = ir::validate(module);
    check(diagnostics.empty(), "the fixture validates: " +
                                   (diagnostics.empty() ? std::string() : diagnostics[0].message));
}

void test_record_list_initial_spread() {
    auto module =
        lower_one("type Row = { label: string; hint: string };\n"
                  "function A() {\n"
                  "  const [row, setRow] = useState<Row>({ label: \"a\", hint: \"h\" });\n"
                  "  const [rows, setRows] = useState<Row[]>([{ ...row, label: \"b\" }]);\n"
                  "  return <Text>{rows[0].label}</Text>;\n"
                  "}\n");
    if (!module) {
        return;
    }
    {
        const ir::Component* a = find_component(*module, "A");
        check(a != nullptr && a->state.size() >= 2, "both states lower");
        if (a == nullptr || a->state.size() < 2) {
            return;
        }
        const ir::Expr* initial = a->state[1].initial.get();
        check(initial != nullptr && initial->kind == ir::ExprKind::Array &&
                  initial->operands.size() == 1 && initial->operands[0] &&
                  initial->operands[0]->kind == ir::ExprKind::RecordUpdate &&
                  initial->operands[0]->type == "Row" && initial->operands[0]->id == "state::row",
              "a record list state initial accepts a spread record update");
    }
    ir::IrModule validated;
    validated.name = module->name;
    validated.types = module->types;
    validated.components = std::move(module->components);
    validated.bindings = std::move(module->bindings);
    check(ids::assign_identity(validated, "list-index-spread").has_value(), "identity assigns");
    const auto diagnostics = ir::validate(validated);
    check(diagnostics.empty(),
          "the record list state initial validates: " +
              (diagnostics.empty() ? std::string() : diagnostics.front().message));
}

} // namespace

int main() {
    test_forms();
    test_zero_values();
    test_dispatch();
    test_slot_length();
    test_rejections();
    test_fixture_validates();
    test_record_list_initial_spread();
    return finish("lowering list index tests");
}
