// SPDX-License-Identifier: MIT

// Issue #1392: TESSERA_IR_LARGE_RECORD. A record over 256 estimated bytes or 24 flattened fields is
// a warning on the record's declaration; a small one is silent, and lowering still succeeds.

#include "lowering_module_test_util.hpp"

#include <iostream>
#include <string>
#include <string_view>

namespace {

using namespace lowering_module_test;
namespace ir = tessera::compiler::ir;

std::string warning_codes(const lowering::ModuleLoweringResult& result) {
    std::string codes;
    for (const lowering::LoweringWarning& warning : result->warnings) {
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
    check_eq(warning_codes(result), "TESSERA_IR_LARGE_RECORD;", "a wide record warns once");
    const lowering::LoweringWarning& warning = result->warnings.front();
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
        check_eq(warning_codes(result), "TESSERA_IR_LARGE_RECORD;", "a heavy record warns");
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

} // namespace

int main() {
    test_wide_record_warns();
    test_heavy_record_warns_by_bytes();
    test_small_and_nested_records();
    test_deterministic();
    if (failures == 0) {
        std::cout << "lowering large record tests passed\n";
    }
    return failures == 0 ? 0 : 1;
}
