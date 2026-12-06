// SPDX-License-Identifier: MIT

// Issue #1392: the byte estimate behind TESSERA_IR_LARGE_RECORD against the real `sizeof` of the
// generated aggregates. Lowering links no codegen, so the estimate is computed from the IR alone;
// this test is where it is held to the truth. Each record below is mirrored by a C++ struct whose
// members are spelled exactly as emit_types_header.cpp emits them, and the test checks both that
// the generated header declares those members and that estimate == sizeof(mirror).
//
// `sizeof(std::string)` and `sizeof(std::vector)` are library-specific, so the comparison only runs
// on libstdc++ (the Linux lane); elsewhere the emission check still runs.

#include "codegen_record_module.hpp"
#include "record_cost.hpp"
#include "tessera/compiler/codegen/codegen.hpp"

#include <iostream>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace {

namespace codegen = tessera::compiler::codegen;
namespace ir = tessera::compiler::ir;
namespace lowering = tessera::compiler::lowering;

int failures = 0;

void check(bool condition, std::string_view message) {
    if (!condition) {
        std::cerr << "  FAIL: " << message << "\n";
        ++failures;
    }
}

struct Scalars {
    bool on = {};
    int count = {};
    double ratio = {};
    double width = {};
};

struct Texts {
    std::string label = {};
    std::string tint = {};
    bool flag = {};
};

struct Lists {
    bool flag = {};
    std::vector<int> ids = {};
    std::vector<std::string> names = {};
};

struct Optionals {
    bool flag = {};
    std::optional<int> a = {};
    std::optional<double> b = {};
    std::optional<std::string> c = {};
};

struct Inner {
    int x = {};
    bool y = {};
};

struct Nested {
    bool head = {};
    Inner inner = {};
    std::string tail = {};
};

ir::RecordType record(std::string name, std::vector<ir::RecordMember> members) {
    ir::RecordType type;
    type.id = "type::" + name;
    type.name = std::move(name);
    type.members = std::move(members);
    type.source = tessera::test::codegen_record::span(0);
    return type;
}

struct Case {
    ir::RecordType type;
    std::size_t real_size;
    std::vector<std::string> declarations; // member lines the header must contain
};

std::vector<Case> cases() {
    std::vector<Case> out;
    out.push_back({record("Scalars", {{"on", "bool", false},
                                      {"count", "int", false},
                                      {"ratio", "float", false},
                                      {"width", "length", false}}),
                   sizeof(Scalars),
                   {"bool on = {};", "int count = {};", "double ratio = {};",
                    "double width = {};"}});
    out.push_back({record("Texts", {{"label", "string", false},
                                    {"tint", "color", false},
                                    {"flag", "bool", false}}),
                   sizeof(Texts),
                   {"std::string label = {};", "std::string tint = {};", "bool flag = {};"}});
    out.push_back({record("Lists", {{"flag", "bool", false},
                                    {"ids", "list<int>", false},
                                    {"names", "list<string>", false}}),
                   sizeof(Lists),
                   {"bool flag = {};", "std::vector<int> ids = {};",
                    "std::vector<std::string> names = {};"}});
    out.push_back({record("Optionals", {{"flag", "bool", false},
                                        {"a", "int", true},
                                        {"b", "float", true},
                                        {"c", "string", true}}),
                   sizeof(Optionals),
                   {"bool flag = {};", "std::optional<int> a = {};",
                    "std::optional<double> b = {};", "std::optional<std::string> c = {};"}});
    out.push_back({record("Inner", {{"x", "int", false}, {"y", "bool", false}}), sizeof(Inner),
                   {"int x = {};", "bool y = {};"}});
    out.push_back({record("Nested", {{"head", "bool", false},
                                     {"inner", "Inner", false},
                                     {"tail", "string", false}}),
                   sizeof(Nested),
                   {"bool head = {};", "Inner inner = {};", "std::string tail = {};"}});
    return out;
}

bool contains(const std::string& text, const std::string& part) {
    return text.find(part) != std::string::npos;
}

} // namespace

int main() {
    const std::vector<Case> all = cases();

    ir::IrModule module = tessera::test::codegen_record::make_record_module();
    std::vector<ir::RecordType> table;
    for (const Case& item : all) {
        module.types.push_back(item.type);
        table.push_back(item.type);
    }
    const auto generated = codegen::generate(module, {}, std::nullopt);
    check(generated.has_value(), "the module with the cost records generates");
    std::string types;
    if (generated) {
        for (const codegen::GeneratedFile& file : *generated) {
            if (file.path.ends_with("_types.hpp")) {
                types = file.text;
            }
        }
    }
    check(!types.empty(), "the types header is emitted");

    for (const Case& item : all) {
        const std::string& name = item.type.name;
        check(contains(types, "struct " + name + " {"), name + " is emitted as an aggregate");
        for (const std::string& line : item.declarations) {
            check(contains(types, line), name + " declares \"" + line + "\"");
        }
#if defined(__GLIBCXX__) && defined(__x86_64__)
        const auto cost = lowering::internal::estimate_record_cost(item.type, table);
        if (cost.bytes != item.real_size) {
            std::cerr << "  " << name << ": estimate " << cost.bytes << " bytes, sizeof "
                      << item.real_size << "\n";
        }
        check(cost.bytes == item.real_size, name + ": the estimate equals sizeof");
#endif
    }

    if (failures != 0) {
        std::cerr << failures << " check(s) failed\n";
        return 1;
    }
    std::cout << "codegen record sizeof tests passed\n";
    return 0;
}
