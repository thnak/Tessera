// SPDX-License-Identifier: MIT

// The dash props of a compiled `Path` (split from `codegen_vector_tint_tests`): literal
// `strokeDashoffset` and `pathLength` are written in build(), an expression is applied by
// apply_state() as a `-attr-*` declaration, and the literals the run time cannot honor are errors.

#include "codegen_vector_module.hpp"
#include "tessera/testing/err_stream.hpp"

#include <string>
#include <string_view>
#include <vector>

namespace {

namespace codegen = tessera::compiler::codegen;
namespace ir = tessera::compiler::ir;
using tessera::test::codegen_vector::make_vector_module;

int failures = 0;

void check(bool condition, std::string_view message) {
    if (!condition) {
        tessera::testing::err() << "FAIL: " << message << "\n";
        ++failures;
    }
}

std::string sources(const std::vector<codegen::GeneratedFile>& files) {
    std::string all;
    for (const codegen::GeneratedFile& file : files) {
        all += file.text;
    }
    return all;
}

template<typename Result> std::string first_error(const Result& result) {
    return result.has_value() || result.error().empty() ? std::string() : result.error().front();
}

ir::Node& explicit_node(ir::IrModule& module) {
    return module.components[0].root.children[0];
}

bool has(const std::string& text, std::string_view needle) {
    return text.find(needle) != std::string::npos;
}

void literal_props() {
    ir::IrModule module = make_vector_module();
    explicit_node(module).props["strokeDashoffset"] = ir::make_literal(std::int64_t{-3});
    explicit_node(module).props["pathLength"] = ir::make_literal(std::int64_t{1});
    const auto out = codegen::generate(module, {}, std::nullopt);
    check(out.has_value(), "literal dash props generate");
    if (!out) {
        tessera::testing::err() << first_error(out) << "\n";
        return;
    }
    const std::string text = sources(*out);
    check(has(text, "set_inline_style_text(\"-attr-stroke-dashoffset\", \"-3\");"),
          "a literal offset is a presentation attribute");
    check(has(text, "tessera::ui::set_path_length(*node_2, \"M4 4 L20 4 L20 20 Z\", "),
          "pathLength is written with the literal d");
}

void rejected(std::string_view prop, ir::ExprPtr value, std::string_view d,
              std::string_view message) {
    ir::IrModule module = make_vector_module();
    explicit_node(module).props[std::string(prop)] = std::move(value);
    if (!d.empty()) {
        explicit_node(module).props["d"] = ir::make_literal(std::string(d));
    }
    const auto out = codegen::generate(module, {}, std::nullopt);
    check(!out.has_value() && has(first_error(out), "TESSERA_CODEGEN_UNSUPPORTED") &&
              has(first_error(out), prop),
          message);
}

} // namespace

int main() {
    literal_props();
    rejected("strokeDashoffset", ir::make_literal(std::string("10%")), "", "a percent offset");
    rejected("pathLength", ir::make_literal(std::int64_t{0}), "", "a zero pathLength");
    rejected("pathLength", ir::make_literal(std::int64_t{1}), "M0 0 A4 4 0 0 1 8 8",
             "pathLength on an arc");
    if (failures != 0) {
        tessera::testing::err() << failures << " check(s) failed\n";
        return 1;
    }
    tessera::testing::out() << "codegen vector dash tests passed\n";
    return 0;
}
