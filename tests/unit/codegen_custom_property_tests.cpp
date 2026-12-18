// SPDX-License-Identifier: MIT

// Dynamic custom properties in an inline `style` (ADR-113, issue #1534): two custom properties on
// one node whose names differ only by `-` versus `_` used to fold to one generated member (a
// duplicate declaration in the output). The names are now encoded injectively, and a dynamic
// custom property reaches `set_inline_style` under its own name. The `Dynamic` fixture is shared
// from `codegen_dynamic_module.hpp`.

#include "codegen_dynamic_module.hpp"
#include "tessera/compiler/codegen/codegen.hpp"
#include "tessera/testing/err_stream.hpp"

#include <string>
#include <string_view>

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

void test_distinct_members() {
    ir::IrModule module = make_dynamic_module();
    ir::Node& root = module.components[0].root;
    root.style.emplace("--pad-x", ir::make_ref("state::count"));
    root.style.emplace("--pad_x", ir::make_ref("state::count"));
    const auto result = codegen::generate(module, {}, std::nullopt);
    check(result.has_value(), "dynamic custom properties generate");
    if (!result) {
        for (const std::string& error : result.error()) {
            tessera::testing::err() << "  error: " << error << "\n";
        }
        return;
    }
    std::string text;
    for (const codegen::GeneratedFile& file : *result) {
        text += file.text;
    }
    check(text.find("style__d_dpad_dx") != std::string::npos,
          "`--pad-x` has its own generated member");
    check(text.find("style__d_dpad_ux") != std::string::npos,
          "`--pad_x` has its own generated member");
    check(text.find("set_inline_style_text(\"--pad-x\"") != std::string::npos,
          "the dynamic custom property is applied under its own name");
    check(text.find("set_inline_style_text(\"--pad_x\"") != std::string::npos,
          "the underscore spelling is applied under its own name");
}

} // namespace

int main() {
    test_distinct_members();
    if (failures != 0) {
        tessera::testing::err() << failures << " codegen_custom_property checks failed\n";
        return 1;
    }
    tessera::testing::out() << "codegen custom property tests passed\n";
    return 0;
}
