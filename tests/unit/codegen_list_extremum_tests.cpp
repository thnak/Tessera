// SPDX-License-Identifier: MIT

// Issue #1884: `Math.max(...list)` / `Math.min(...list)` end to end. The lowered IR validates and
// the generated header emits the `tessera::ui::max_of_list` / `min_of_list` helpers, including
// when the result is interpolated into text (the element type is inferred from the list state).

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
    project.add(parse_file("ui/Chart.tsx",
                           "export function Chart() {\n"
                           "  const [values, setValues] = useState<double[]>([1.0, 2.5, 4.0]);\n"
                           "  return <View><Text>{Math.max(...values)}</Text>"
                           "<Text>{Math.min(...values)}</Text></View>;\n"
                           "}\n"));
    auto result = project.lower("list_extremum");
    check(result.has_value(), "the fixture lowers: " + first_message(result));
    if (!result) {
        return std::nullopt;
    }
    ir::IrModule module;
    module.name = result->name;
    module.types = result->types;
    module.components = std::move(result->components);
    module.bindings = std::move(result->bindings);
    check(ids::assign_identity(module, "list-extremum").has_value(), "identity assigns");
    const auto diagnostics = ir::validate(module);
    check(diagnostics.empty(), "the fixture is a valid IR module: " +
                                   (diagnostics.empty() ? std::string() : diagnostics[0].message));
    return module;
}

} // namespace

int main() {
    const std::optional<ir::IrModule> module = lowered_module();
    if (!module) {
        return jsx_test::finish("codegen list extremum tests");
    }
    const auto generated = codegen::generate(*module, {}, std::nullopt);
    check(generated.has_value(),
          "the fixture generates: " +
              (generated.has_value() ? std::string() : generated.error().front()));
    if (!generated) {
        return jsx_test::finish("codegen list extremum tests");
    }
    std::string chart;
    for (const codegen::GeneratedFile& file : *generated) {
        if (file.path == "Chart.g.hpp") {
            chart = file.text;
        }
    }
    check(contains(chart, "#include \"tessera/ui/scene/list_ops.hpp\""),
          "the list helper header is included");
    check(contains(chart, "tessera::ui::max_of_list(state_values_)"),
          "Math.max(...values) emits max_of_list");
    check(contains(chart, "tessera::ui::min_of_list(state_values_)"),
          "Math.min(...values) emits min_of_list");
    return jsx_test::finish("codegen list extremum tests");
}
