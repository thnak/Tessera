// SPDX-License-Identifier: MIT
//
// ADR-103: an object literal (or an array of them) as a prop of a component reference. The callee
// declares the prop with a record type (`options?: ChartOptions`, `series: Series[]`); the caller
// writes `<Chart options={{ ... }} series={[{ ... }]} />`, and lowering reads the type from the
// project-wide table of declared props, so the callee may be in another file.
//
// What it pins:
//   * an object literal lowers to a `record` of the callee's type, in member order, with nested
//     records and arrays of literals;
//   * an array of object literals lowers to an `array` of records of the element record;
//   * a field may be dynamic (`{ max: props.max }`) and reads the caller's name;
//   * `-5` in a field or a list is one negative literal;
//   * a record value is validated against the callee's prop type (a wrong record, a missing
//     required field, an unknown key, a scalar prop given an object, an array given to a record);
//   * the lowered module passes the IR validator, and lowering is byte-deterministic.

#include "lowering_module_test_util.hpp"
#include "tessera/compiler/ids/assign_identity.hpp"
#include "tessera/compiler/ir/ir_json.hpp"
#include "tessera/compiler/ir/validate.hpp"
#include "tessera/testing/err_stream.hpp"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <variant>

namespace {

namespace ir = tessera::compiler::ir;
namespace lowering = tessera::compiler::lowering;
using lowering_module_test::find_component;
using lowering_module_test::parse_file;
using lowering_module_test::Project;

int g_failures = 0;

void expect(bool condition, std::string_view message) {
    if (!condition) {
        tessera::testing::err() << "lowering_record_prop: " << message << "\n";
        ++g_failures;
    }
}

struct Lowered {
    std::optional<ir::IrModule> module;
    std::string code;
    std::string message;
    [[nodiscard]] bool ok() const {
        return module.has_value();
    }
};

const ir::Component* find_component(const ir::IrModule& module, std::string_view name) {
    for (const ir::Component& component : module.components) {
        if (component.name == name) {
            return &component;
        }
    }
    return nullptr;
}

std::string validation_codes(const ir::IrModule& module) {
    std::string out;
    for (const ir::IrDiagnostic& diagnostic : ir::validate(module)) {
        out += diagnostic.code + ": " + diagnostic.message + "; ";
    }
    return out;
}

// The callee lives in its own file, as a library component does.
constexpr const char* kChart =
    "export type Series = { name: string; data: float[]; hidden?: boolean };\n"
    "export type Axis = { min?: float; max?: float; title: string };\n"
    "export type Options = { axis: Axis; colors: string[]; ticks: int; log: boolean };\n"
    "export type ChartProps = { label: string; options?: Options; series: Series[] };\n"
    "export function Chart({ label, options, series }: ChartProps) {\n"
    "  return <View aria-label={label} className=\"chart\"/>;\n"
    "}\n";

// The first Component node of `Page`'s root.
const ir::Node* chart_node(const ir::Component& page) {
    for (const ir::Node& child : page.root.children) {
        if (child.kind == ir::NodeKind::Component) {
            return &child;
        }
    }
    return page.root.kind == ir::NodeKind::Component ? &page.root : nullptr;
}

Lowered lower_page(Project& project, std::string_view page_source) {
    project.add(parse_file("ui/Chart.tsx", kChart));
    project.add(parse_file("ui/Page.tsx", std::string(page_source)));
    auto result = project.lower("demo");
    Lowered out;
    if (!result) {
        if (!result.error().empty()) {
            out.code = std::string(result.error().front().code);
            out.message = std::string(result.error().front().message);
        }
        return out;
    }
    ir::IrModule module;
    module.name = result->name;
    module.components = std::move(result->components);
    module.bindings = std::move(result->bindings);
    module.stylesheets = std::move(result->stylesheets);
    module.types = std::move(result->types);
    if (!tessera::compiler::ids::assign_identity(module, "demo").has_value()) {
        out.code = "identity";
        return out;
    }
    out.module = std::move(module);
    return out;
}

void test_object_literal_and_array_of_records() {
    Project project;
    const auto lowered = lower_page(
        project, "import { Chart } from \"./Chart\";\n"
                 "export function Page() {\n"
                 "  return <View><Chart label=\"Sales\" options={{ ticks: 5, log: false,\n"
                 "      colors: [\"#fff\", \"#000\"], axis: { title: \"Q\", max: 20 } }}\n"
                 "    series={[{ name: \"A\", data: [10, -5, 20.5] }, { name: \"B\", data: [] }]} "
                 "/></View>;\n"
                 "}\n");
    expect(lowered.ok(), "an object literal prop lowers: " + lowered.code + " " + lowered.message);
    if (!lowered.ok()) {
        return;
    }
    const ir::Component* page = find_component(*lowered.module, "Page");
    const ir::Node* node = page != nullptr ? chart_node(*page) : nullptr;
    expect(node != nullptr, "the page has a Chart node");
    if (node == nullptr) {
        return;
    }
    const auto options = node->props.find("options");
    expect(options != node->props.end() && options->second &&
               options->second->kind == ir::ExprKind::Record && options->second->type == "Options",
           "options is a record value of the callee's type");
    if (options != node->props.end() && options->second) {
        const ir::Expr& record = *options->second;
        expect(record.fields.size() == 4, "all four members are present");
        // Member order, not source order: axis, colors, ticks, log (the declaration order).
        expect(record.fields.size() == 4 && record.fields[0].name == "axis" &&
                   record.fields[1].name == "colors" && record.fields[2].name == "ticks" &&
                   record.fields[3].name == "log",
               "fields follow the declared member order");
        const ir::Expr* axis = record.fields.empty() ? nullptr : record.fields[0].value.get();
        expect(axis != nullptr && axis->kind == ir::ExprKind::Record && axis->type == "Axis" &&
                   axis->fields.size() == 2,
               "the nested record keeps its type, and the omitted optional member is empty");
    }
    const auto series = node->props.find("series");
    expect(series != node->props.end() && series->second &&
               series->second->kind == ir::ExprKind::Array && series->second->operands.size() == 2,
           "series is an array of two records");
    if (series != node->props.end() && series->second && series->second->operands.size() == 2) {
        const ir::Expr& first = *series->second->operands[0];
        expect(first.kind == ir::ExprKind::Record && first.type == "Series",
               "each element is a Series record");
        const ir::Expr* data = first.fields.size() == 2 ? first.fields[1].value.get() : nullptr;
        expect(data != nullptr && data->kind == ir::ExprKind::Array && data->operands.size() == 3,
               "the data member is a three-element array");
        if (data != nullptr && data->operands.size() == 3 && data->operands[1]) {
            const ir::Expr& negative = *data->operands[1];
            expect(negative.kind == ir::ExprKind::Literal &&
                       std::holds_alternative<std::int64_t>(negative.literal) &&
                       std::get<std::int64_t>(negative.literal) == -5,
                   "-5 is one negative int literal");
        }
    }
    const std::string codes = validation_codes(*lowered.module);
    expect(codes.empty(), "the lowered module validates: " + codes);
}

void test_dynamic_field_reads_the_caller() {
    Project project;
    const auto lowered = lower_page(
        project,
        "import { Chart } from \"./Chart\";\n"
        "type PageProps = { top: int };\n"
        "export function Page({ top }: PageProps) {\n"
        "  const [on, setOn] = useState<bool>(true);\n"
        "  return <View><Chart label=\"x\" series={[]}\n"
        "    options={{ ticks: top, log: on, colors: [], axis: { title: \"t\" } }} /></View>;\n"
        "}\n");
    expect(lowered.ok(), "a dynamic field lowers: " + lowered.code + " " + lowered.message);
    if (!lowered.ok()) {
        return;
    }
    const ir::Component* page = find_component(*lowered.module, "Page");
    const ir::Node* node = page != nullptr ? chart_node(*page) : nullptr;
    if (node == nullptr || node->props.count("options") == 0 || !node->props.at("options")) {
        expect(false, "the options record exists");
        return;
    }
    const ir::Expr& record = *node->props.at("options");
    expect(record.fields.size() == 4 && record.fields[2].value &&
               record.fields[2].value->kind == ir::ExprKind::Ref &&
               record.fields[2].value->id == "prop::top",
           "ticks reads the caller's prop");
    expect(record.fields.size() == 4 && record.fields[3].value &&
               record.fields[3].value->kind == ir::ExprKind::Ref &&
               record.fields[3].value->id == "state::on",
           "log reads the caller's state");
    const std::string codes = validation_codes(*lowered.module);
    expect(codes.empty(), "the module with dynamic fields validates: " + codes);
}

std::string lower_error(std::string_view attributes) {
    Project project;
    const auto lowered = lower_page(project, "import { Chart } from \"./Chart\";\n"
                                             "export function Page() {\n"
                                             "  return <View><Chart label=\"x\" " +
                                                 std::string(attributes) +
                                                 " /></View>;\n"
                                                 "}\n");
    return lowered.ok() ? std::string("ok") : lowered.code;
}

void test_rejections() {
    const std::string base = "series={[]} ";
    expect(lower_error(base + "options={{ ticks: 1, log: true, colors: [], axis: { title: \"t\" }, "
                              "extra: 1 }}") == "TESSERA_IR_RECORD_VALUE",
           "an unknown key is TESSERA_IR_RECORD_VALUE");
    expect(lower_error(base + "options={{ log: true, colors: [], axis: { title: \"t\" } }}") ==
               "TESSERA_IR_RECORD_VALUE",
           "a missing required member is TESSERA_IR_RECORD_VALUE");
    expect(lower_error(base + "options={{ ticks: 1, log: true, colors: [], axis: { } }}") ==
               "TESSERA_IR_RECORD_VALUE",
           "a missing required nested member is TESSERA_IR_RECORD_VALUE");
    expect(lower_error("series={[]} label2={{ a: 1 }}") == "TESSERA_IR_UNKNOWN_PROP",
           "an object literal on an undeclared prop is TESSERA_IR_UNKNOWN_PROP");
    expect(lower_error("series={{ name: \"a\", data: [] }}") == "TESSERA_IR_UNSUPPORTED",
           "an object literal where a list is declared is TESSERA_IR_UNSUPPORTED");
    expect(lower_error("options={[{ ticks: 1 }]} series={[]}") == "TESSERA_IR_UNSUPPORTED",
           "an array of literals where a record is declared is TESSERA_IR_UNSUPPORTED");
    expect(lower_error("series={[{ name: \"a\", data: [] }, 3]}") == "TESSERA_IR_RECORD_VALUE",
           "a scalar element among records is TESSERA_IR_RECORD_VALUE");
}

void test_scalar_prop_rejects_an_object() {
    Project project;
    const auto lowered =
        lower_page(project, "import { Chart } from \"./Chart\";\n"
                            "export function Page() {\n"
                            "  return <View><Chart label={{ a: 1 }} series={[]} /></View>;\n"
                            "}\n");
    expect(!lowered.ok() && lowered.code == "TESSERA_IR_UNSUPPORTED",
           "an object literal for a string prop is TESSERA_IR_UNSUPPORTED");
}

void test_deterministic() {
    const auto run = [] {
        Project project;
        const auto lowered = lower_page(
            project,
            "import { Chart } from \"./Chart\";\n"
            "export function Page() {\n"
            "  return <View><Chart label=\"s\" options={{ ticks: 3, log: true, colors: [\"a\"],\n"
            "    axis: { title: \"t\" } }} series={[{ name: \"n\", data: [1, 2] }]} /></View>;\n"
            "}\n");
        return lowered.ok() ? ir::write_ir_json(*lowered.module) : std::string();
    };
    const std::string first = run();
    expect(!first.empty() && first == run(), "lowering an object literal prop is deterministic");
}

// A record value of the wrong record for the callee's prop is rejected by the IR validator, so a
// hand-built or hand-edited module cannot bypass the lowering's check.
void test_validator_rejects_wrong_record() {
    Project project;
    Lowered lowered = lower_page(
        project, "import { Chart } from \"./Chart\";\n"
                 "export function Page() {\n"
                 "  return <View><Chart label=\"s\" options={{ ticks: 3, log: true, colors: [],\n"
                 "    axis: { title: \"t\" } }} series={[]} /></View>;\n"
                 "}\n");
    if (!lowered.ok()) {
        expect(false, "the baseline lowers");
        return;
    }
    ir::IrModule& module = *lowered.module;
    for (ir::Component& component : module.components) {
        if (component.name != "Page") {
            continue;
        }
        for (ir::Node& child : component.root.children) {
            const auto options = child.props.find("options");
            if (options != child.props.end() && options->second) {
                options->second->type = "Axis"; // the callee's prop is `Options`
            }
        }
    }
    const std::string codes = validation_codes(module);
    expect(codes.find("TESSERA_IR_RECORD_VALUE") != std::string::npos,
           "the validator rejects a record of the wrong type: " + codes);
}

// ADR-066 item 3 / ADR-134: a `list<Record>` prop argument may hold a spread record update
// (`{ ...row, name: "B" }`). Lowering already emits the `recordUpdate` for the element; the
// validator accepts it in the list's record-value position like a plain record value.
void test_record_list_prop_accepts_record_update() {
    Project project;
    const auto lowered = lower_page(
        project, "import { Chart } from \"./Chart\";\n"
                 "import { useState } from \"tessera\";\n"
                 "export function Page() {\n"
                 "  const [row, setRow] = useState<Series>({ name: \"A\", data: [1] });\n"
                 "  return <View><Chart label=\"x\" series={[{ ...row, name: \"B\" }]} /></View>;\n"
                 "}\n");
    expect(lowered.ok(),
           "a spread record in a list prop lowers: " + lowered.code + " " + lowered.message);
    if (!lowered.ok()) {
        return;
    }
    const ir::Component* page = find_component(*lowered.module, "Page");
    const ir::Node* node = page != nullptr ? chart_node(*page) : nullptr;
    const auto series = node != nullptr ? node->props.find("series") : node->props.end();
    expect(series != node->props.end() && series->second &&
               series->second->kind == ir::ExprKind::Array &&
               series->second->operands.size() == 1 && series->second->operands[0] &&
               series->second->operands[0]->kind == ir::ExprKind::RecordUpdate,
           "the element is a record update");
    const std::string codes = validation_codes(*lowered.module);
    expect(codes.empty(), "the record update in a record list prop validates: " + codes);
}

} // namespace

int main() {
    test_object_literal_and_array_of_records();
    test_dynamic_field_reads_the_caller();
    test_rejections();
    test_scalar_prop_rejects_an_object();
    test_deterministic();
    test_validator_rejects_wrong_record();
    test_record_list_prop_accepts_record_update();
    if (g_failures != 0) {
        tessera::testing::err() << "lowering_record_prop: " << g_failures << " failure(s)\n";
        return 1;
    }
    return 0;
}
