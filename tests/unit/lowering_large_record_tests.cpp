// SPDX-License-Identifier: MIT

// Issue #1392: TESSERA_IR_LARGE_RECORD. A record over 256 estimated bytes or 24 flattened fields is
// a warning on the record's declaration; a small one is silent, and lowering still succeeds.

#include "tessera/testing/err_stream.hpp"
#include "lowering_module_test_util.hpp"
#include "tessera/compiler/lowering/cost_warnings.hpp"

#include <string>
#include <string_view>

namespace {

using namespace lowering_module_test;
namespace ir = tessera::compiler::ir;

// The cost warnings are a pass of their own, run with the project's limits (the driver reads them
// from tessera.json); lowering itself reports none.
std::vector<lowering::LoweringWarning> costs(const lowering::ModuleLoweringResult& result,
                                             const lowering::CostLimits& limits = {}) {
    return lowering::cost_warnings(*result, limits);
}

std::string warning_codes(const lowering::ModuleLoweringResult& result,
                          const lowering::CostLimits& limits = {}) {
    std::string codes;
    for (const lowering::LoweringWarning& warning : costs(result, limits)) {
        codes += std::string(warning.diagnostic.code) + ";";
    }
    return codes;
}

std::string wide_record() {
    std::string text = "type Wide = {\n";
    for (int index = 0; index < 30; ++index) {
        text += "  f" + std::to_string(index) + ": float;\n";
    }
    return text + "};\n";
}

std::string component_using(std::string_view record, std::string_view field) {
    return "export function Row({ item }: { item: " + std::string(record) +
           " }) {\n  return <Text>{item." + std::string(field) + "}</Text>;\n}\n";
}

void test_wide_record_warns() {
    // 30 floats: 30 fields, 240 bytes; the field count is what crosses the limit.
    const std::string text = wide_record() + component_using("Wide", "f0");
    Project project;
    project.add(parse_file("ui/wide.tsx", text));
    const lowering::ModuleLoweringResult result = project.lower("wide");
    check(result.has_value(), first_message(result));
    if (!result) {
        return;
    }
    check_eq(warning_codes(result), "TESSERA_IR_LARGE_RECORD;TESSERA_IR_LARGE_PROP_BY_VALUE;",
             "a wide record warns once, and its by-value prop warns too");
    const std::vector<lowering::LoweringWarning> warnings = costs(result);
    const lowering::LoweringWarning& warning = warnings.front();
    check(warning.diagnostic.severity == jsx::Severity::Warning, "it is a warning");
    check_eq(warning.file, "ui/wide.tsx", "the warning names the declaring file");
    check(warning.diagnostic.message.find("`Wide`") != std::string::npos, "names the record");
    check(warning.diagnostic.message.find("30 fields") != std::string::npos,
          "names the field count");
    check(warning.diagnostic.span.start.line == 1, "it points at the declaration");
}

void test_heavy_record_warns_by_bytes() {
    // Nine strings are 9 fields but 288 bytes (eight are exactly the 256 limit, which is allowed),
    // so the byte limit alone triggers.
    const std::string text =
        "type Heavy = { a: string; b: string; c: string; d: string; e: string; f: string; "
        "g: string; h: string; i: string; };\n" +
        component_using("Heavy", "a");
    Project project;
    project.add(parse_file("ui/heavy.tsx", text));
    const lowering::ModuleLoweringResult result = project.lower("heavy");
    check(result.has_value(), first_message(result));
    if (result) {
        check_eq(warning_codes(result), "TESSERA_IR_LARGE_RECORD;TESSERA_IR_LARGE_PROP_BY_VALUE;",
                 "a heavy record warns, and so does the prop that holds it");
    }
}

void test_small_and_nested_records() {
    // A list is 24 bytes however long it is, so a record holding lists stays small; a nested record
    // is flattened into its parent's field count.
    const std::string text = "type Inner = { a: string; b: string; };\n"
                             "type Outer = { inner: Inner; tags: string[]; n: float; };\n" +
                             component_using("Outer", "n");
    Project project;
    project.add(parse_file("ui/small.tsx", text));
    const lowering::ModuleLoweringResult result = project.lower("small");
    check(result.has_value(), first_message(result));
    if (result) {
        check_eq(warning_codes(result), "", "a small record is silent");
    }
}

void test_deterministic() {
    const std::string text = wide_record() + component_using("Wide", "f0");
    Project first;
    first.add(parse_file("ui/wide.tsx", text));
    Project second;
    second.add(parse_file("ui/wide.tsx", text));
    const auto a = first.lower("wide");
    const auto b = second.lower("wide");
    check(a.has_value() && b.has_value(), "both lower");
    if (a && b) {
        check_eq(warning_codes(a), warning_codes(b), "the same warnings every run");
    }
}

std::string heavy_record() {
    return "type Heavy = { a: string; b: string; c: string; d: string; e: string; f: string; "
           "g: string; h: string; i: string; };\n";
}

void test_by_value_prop_message() {
    Project project;
    project.add(parse_file("ui/heavy.tsx", heavy_record() + component_using("Heavy", "a")));
    const lowering::ModuleLoweringResult result = project.lower("heavy");
    check(result.has_value(), first_message(result));
    const std::vector<lowering::LoweringWarning> warnings =
        result ? costs(result) : std::vector<lowering::LoweringWarning>{};
    if (warnings.size() != 2) {
        check(false, "two warnings: the record and the prop");
        return;
    }
    const lowering::LoweringWarning& warning = warnings[1];
    check(warning.diagnostic.severity == jsx::Severity::Warning, "it is a warning");
    check(warning.diagnostic.message.find("prop `item` of component `Row`") != std::string::npos,
          "names the prop and the component: " + warning.diagnostic.message);
    check(warning.diagnostic.message.find("record `Heavy`") != std::string::npos,
          "names the record");
    check_eq(warning.file, "ui/heavy.tsx", "the warning names the component's file");
}

void test_list_and_small_props_are_silent() {
    // list<Heavy> is a vector header (24 bytes) in the prop; only the record itself warns. A small
    // record held by value is silent.
    const std::string text =
        heavy_record() + "type Tiny = { a: string; };\n" +
        "export function Rows({ items, tiny }: { items: Heavy[]; tiny: Tiny }) {\n"
        "  return <Text>{tiny.a}</Text>;\n}\n";
    Project project;
    project.add(parse_file("ui/rows.tsx", text));
    const lowering::ModuleLoweringResult result = project.lower("rows");
    check(result.has_value(), first_message(result));
    if (result) {
        check_eq(warning_codes(result), "TESSERA_IR_LARGE_RECORD;",
                 "only the record warns: a list prop and a small by-value prop are silent");
    }
}

void test_optional_prop_and_state_slot() {
    const std::string text = heavy_record() +
                             "export function Panel({ item }: { item?: Heavy }) {\n"
                             "  const [draft, setDraft] = useState<Heavy>({ a: \"\", b: \"\", c: "
                             "\"\", d: \"\", e: \"\", f: \"\", "
                             "g: \"\", h: \"\", i: \"\" });\n"
                             "  return <Text>{draft.a}</Text>;\n}\n";
    Project project;
    project.add(parse_file("ui/panel.tsx", text));
    const lowering::ModuleLoweringResult result = project.lower("panel");
    check(result.has_value(), first_message(result));
    if (result) {
        check_eq(warning_codes(result),
                 "TESSERA_IR_LARGE_RECORD;TESSERA_IR_LARGE_PROP_BY_VALUE;"
                 "TESSERA_IR_LARGE_PROP_BY_VALUE;",
                 "the record, the optional prop and the state slot");
        bool state_named = false;
        for (const lowering::LoweringWarning& warning : costs(result)) {
            state_named = state_named || warning.diagnostic.message.find("state slot `draft`") !=
                                             std::string::npos;
        }
        check(state_named, "one warning names the state slot");
    }
}

void test_lowering_itself_reports_no_cost_warning() {
    Project project;
    project.add(parse_file("ui/heavy.tsx", heavy_record() + component_using("Heavy", "a")));
    const lowering::ModuleLoweringResult result = project.lower("heavy");
    check(result.has_value(), first_message(result));
    if (result) {
        check(result->warnings.empty(), "lowering reports no cost warning of its own");
    }
}

void test_limits_move_and_switch_off() {
    // Heavy is 9 fields and 288 bytes; Wide is 30 fields and 240 bytes.
    Project heavy;
    heavy.add(parse_file("ui/heavy.tsx", heavy_record() + component_using("Heavy", "a")));
    const lowering::ModuleLoweringResult heavy_result = heavy.lower("heavy");
    check(heavy_result.has_value(), first_message(heavy_result));
    Project wide;
    wide.add(parse_file("ui/wide.tsx", wide_record() + component_using("Wide", "f0")));
    const lowering::ModuleLoweringResult wide_result = wide.lower("wide");
    check(wide_result.has_value(), first_message(wide_result));
    if (!heavy_result || !wide_result) {
        return;
    }
    const std::string both = "TESSERA_IR_LARGE_RECORD;TESSERA_IR_LARGE_PROP_BY_VALUE;";
    check_eq(warning_codes(heavy_result, {512, 24}), "", "a raised byte limit silences Heavy");
    check_eq(warning_codes(heavy_result, {128, 24}), both, "a lowered byte limit keeps Heavy");
    check_eq(warning_codes(wide_result, {256, 64}), "", "a raised field limit silences Wide");
    check_eq(warning_codes(wide_result, {256, 8}), both, "a lowered field limit keeps Wide");
    check_eq(warning_codes(heavy_result, {0, 24}), "",
             "a byte limit of 0 turns the byte check off");
    check_eq(warning_codes(wide_result, {256, 0}), "",
             "a field limit of 0 turns the field check off");
    check_eq(warning_codes(wide_result, {0, 0}), "", "both off: no cost warning");
    // The message names the limit in force, and says `off` for a check that is off.
    const std::vector<lowering::LoweringWarning> shown = costs(heavy_result, {128, 0});
    check(!shown.empty() &&
              shown.front().diagnostic.message.find("128 bytes, off fields") != std::string::npos,
          "the message names the limits in force");
}

} // namespace

int main() {
    test_wide_record_warns();
    test_heavy_record_warns_by_bytes();
    test_small_and_nested_records();
    test_deterministic();
    test_by_value_prop_message();
    test_list_and_small_props_are_silent();
    test_optional_prop_and_state_slot();
    test_lowering_itself_reports_no_cost_warning();
    test_limits_move_and_switch_off();
    if (failures == 0) {
        tessera::testing::out() << "lowering large record tests passed\n";
    }
    return failures == 0 ? 0 : 1;
}
