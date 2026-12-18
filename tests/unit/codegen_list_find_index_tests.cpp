// SPDX-License-Identifier: MIT

// Issue #1884: `.findIndex` end to end. The lowered IR validates and the generated header emits
// the `tessera::ui::find_index_list` / `find_index_list_indexed` helpers for the one- and
// two-parameter predicate forms.

#include "lowering_module_test_util.hpp"
#include "tessera/compiler/codegen/codegen.hpp"
#include "tessera/compiler/ids/assign_identity.hpp"
#include "tessera/compiler/ir/validate.hpp"

#include <map>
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
    project.add(parse_file("ui/Board.tsx",
                           "export function Board() {\n"
                           "  const [rows, setRows] = useState<string[]>([\"a\", \"b\", \"c\"]);\n"
                           "  const [found, setFound] = useState<int>(-1);\n"
                           "  const act = () => {\n"
                           "    setFound(rows.findIndex(r => r === \"b\"));\n"
                           "    setFound(rows.findIndex((r, i) => i === 2));\n"
                           "  };\n"
                           "  return <View onClick={act}><Text>{found}</Text></View>;\n"
                           "}\n"));
    auto result = project.lower("list_find_index");
    check(result.has_value(), "the fixture lowers: " + first_message(result));
    if (!result) {
        return std::nullopt;
    }
    ir::IrModule module;
    module.name = result->name;
    module.types = result->types;
    module.components = std::move(result->components);
    module.bindings = std::move(result->bindings);
    check(ids::assign_identity(module, "list-find-index").has_value(), "identity assigns");
    const auto diagnostics = ir::validate(module);
    check(diagnostics.empty(), "the fixture is a valid IR module: " +
                                   (diagnostics.empty() ? std::string() : diagnostics[0].message));
    return module;
}

} // namespace

int main() {
    const std::optional<ir::IrModule> module = lowered_module();
    if (!module) {
        return jsx_test::finish("codegen list findIndex tests");
    }
    const auto generated = codegen::generate(*module, {}, std::nullopt);
    check(generated.has_value(),
          "the fixture generates: " +
              (generated.has_value() ? std::string() : generated.error().front()));
    if (!generated) {
        return jsx_test::finish("codegen list findIndex tests");
    }
    std::string board;
    for (const codegen::GeneratedFile& file : *generated) {
        if (file.path == "Board.g.hpp") {
            board = file.text;
        }
    }
    check(contains(board, "tessera::ui::find_index_list(state_rows_, [&](const auto& r)"),
          "the one-parameter form emits find_index_list");
    check(contains(board, "tessera::ui::find_index_list_indexed(state_rows_, [&](const auto& r, "
                          "std::int32_t i)"),
          "the two-parameter form emits find_index_list_indexed");
    return jsx_test::finish("codegen list findIndex tests");
}
