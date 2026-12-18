// SPDX-License-Identifier: MIT

// Issue #1884: `/pattern/.test(text)` end to end. The IR validates and the generated header calls
// `tessera::ui::regex_test`, including the list-ops header that defines the bounded matcher.

#include "lowering_module_test_util.hpp"
#include "tessera/compiler/codegen/codegen.hpp"
#include "tessera/compiler/ids/assign_identity.hpp"
#include "tessera/compiler/ir/validate.hpp"

#include <optional>
#include <string>
#include <string_view>

namespace {

using namespace lowering_module_test;
namespace codegen = tessera::compiler::codegen;
namespace ids = tessera::compiler::ids;

bool contains(const std::string& text, std::string_view needle) {
    return text.find(needle) != std::string::npos;
}

std::optional<ir::IrModule> lowered_module() {
    Project project;
    project.add(parse_file("ui/Page.tsx", "export function Page({ name }: { name: string }) {\n"
                                          "  return <Text>{/^[a-z]+$/.test(name)}</Text>;\n"
                                          "}\n"));
    auto result = project.lower("regex_test");
    check(result.has_value(), "the fixture lowers: " + first_message(result));
    if (!result) {
        return std::nullopt;
    }
    ir::IrModule module;
    module.name = result->name;
    module.types = result->types;
    module.components = std::move(result->components);
    module.bindings = std::move(result->bindings);
    check(ids::assign_identity(module, "regex-test").has_value(), "identity assigns");
    const auto diagnostics = ir::validate(module);
    check(diagnostics.empty(), "the fixture is a valid IR module: " +
                                   (diagnostics.empty() ? std::string() : diagnostics[0].message));
    return module;
}

} // namespace

int main() {
    const std::optional<ir::IrModule> module = lowered_module();
    if (!module) {
        return jsx_test::finish("codegen regex tests");
    }
    const auto generated = codegen::generate(*module, {}, std::nullopt);
    check(generated.has_value(),
          "the fixture generates: " +
              (generated.has_value() ? std::string() : generated.error().front()));
    if (!generated) {
        return jsx_test::finish("codegen regex tests");
    }
    std::string page;
    for (const codegen::GeneratedFile& file : *generated) {
        if (file.path == "Page.g.hpp") {
            page = file.text;
        }
    }
    check(contains(page, "#include \"tessera/ui/scene/list_ops.hpp\""),
          "the list helper header (which includes regex_ops.hpp) is included");
    check(contains(page, "tessera::ui::regex_test(\"^[a-z]+$\""),
          "the call emits regex_test with the pattern literal");
    return jsx_test::finish("codegen regex tests");
}
