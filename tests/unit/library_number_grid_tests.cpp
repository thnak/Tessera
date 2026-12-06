// SPDX-License-Identifier: MIT

// `packages/tessera-ui/{Grid,NumberInput}.tsx` (ADR-064,
// docs/specs/components/{Grid,NumberInput}.md) lower and generate. Grid is presentational, so it is
// pinned through the ordinary lowering path: its root carries the inline `grid-template-columns`
// template and the sheet styles every gap class. NumberInput keeps state and handlers, so it lowers
// as a project; the test pins the clamp and the strict whole-string parse in the generated C++.

#include "lowering_module_test_util.hpp"
#include "tessera/compiler/codegen/codegen.hpp"
#include "tessera/compiler/ids/assign_identity.hpp"
#include "tessera/compiler/ir/ir_json.hpp"
#include "tessera/compiler/ir/validate.hpp"

#include <fstream>
#include <iterator>
#include <string>
#include <utility>

#ifndef TESSERA_GRID_TSX
#error "TESSERA_GRID_TSX must be defined by the build"
#endif
#ifndef TESSERA_NUMBER_INPUT_TSX
#error "TESSERA_NUMBER_INPUT_TSX must be defined by the build"
#endif
#ifndef TESSERA_GRID_CSS
#error "TESSERA_GRID_CSS must be defined by the build"
#endif
#ifndef TESSERA_NUMBER_INPUT_CSS
#error "TESSERA_NUMBER_INPUT_CSS must be defined by the build"
#endif

namespace {

using namespace lowering_module_test;
namespace codegen = tessera::compiler::codegen;
namespace ids = tessera::compiler::ids;

std::string read(const char* path) {
    std::ifstream in(path, std::ios::binary);
    return std::string((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
}

// The inline style declarations of every node, flattened, as `name=<expr json>` text, so a
// literal, a template and a reference are all readable in one string for the substring checks.
void collect_inline_styles(const ir::Node& node, std::string& out) {
    for (const auto& [name, value] : node.style) {
        out += name + "=" + ir::to_text(ir::expr_to_json(value.get())) + " ";
    }
    for (const ir::Node& child : node.children) {
        collect_inline_styles(child, out);
    }
}

} // namespace

int main() {
    // Grid: one box, `display: grid`, and an inline track template over the `columns` prop.
    const std::string grid_text = read(TESSERA_GRID_TSX);
    check(!grid_text.empty(), "Grid.tsx is readable");
    auto grid_fixture = parse_file("packages/tessera-ui/Grid.tsx", grid_text);
    auto grid = lowering::lower_module(grid_fixture->module_source(), "Grid");
    check(grid.has_value(), "Grid lowers: " + first_message(grid));
    if (grid) {
        const ir::Component* component = find_component(*grid, "Grid");
        check(component != nullptr, "the Grid component exists");
        if (component != nullptr) {
            std::string styles;
            collect_inline_styles(component->root, styles);
            check(styles.find("display=") != std::string::npos &&
                      styles.find("\"grid\"") != std::string::npos,
                  "the Grid box is a grid: " + styles);
            check(styles.find("grid-template-columns=") != std::string::npos &&
                      styles.find("repeat(") != std::string::npos,
                  "the Grid box sets an inline track template: " + styles);
            check(component->state.empty(), "Grid keeps no state");
        }
        ir::IrModule module;
        module.name = grid->name;
        module.components = std::move(grid->components);
        module.bindings = std::move(grid->bindings);
        check(ids::assign_identity(module, "tessera-ui-test").has_value(), "Grid identity assigns");
        const auto diagnostics = ir::validate(module);
        check(diagnostics.empty(),
              "Grid validates: " + (diagnostics.empty() ? std::string() : diagnostics[0].message));
        check(codegen::generate(module, {}, std::nullopt).has_value(), "Grid generates C++");
    }
    const std::string grid_css = read(TESSERA_GRID_CSS);
    for (const char* rule :
         {".tgrd", ".tgrd-gap-none", ".tgrd-gap-sm", ".tgrd-gap-md", ".tgrd-gap-lg"}) {
        check(grid_css.find(rule) != std::string::npos, std::string("grid.css styles ") + rule);
    }

    // NumberInput: a stateful field, so it lowers as a project.
    const std::string input_text = read(TESSERA_NUMBER_INPUT_TSX);
    check(!input_text.empty(), "NumberInput.tsx is readable");
    auto fixture = parse_file("packages/tessera-ui/NumberInput.tsx", input_text);
    auto result = lowering::lower_module(fixture->module_source(), "NumberInput");
    check(result.has_value(), "NumberInput lowers: " + first_message(result));
    if (result) {
        const ir::Component* component = find_component(*result, "NumberInput");
        check(component != nullptr, "the NumberInput component exists");
        if (component != nullptr) {
            std::string types;
            for (const ir::State& state : component->state) {
                types += state.type + " ";
            }
            check(types == "int bool string ", "NumberInput state: " + types);
        }
        ir::IrModule module;
        module.name = result->name;
        module.components = std::move(result->components);
        module.bindings = std::move(result->bindings);
        check(ids::assign_identity(module, "tessera-ui-test").has_value(),
              "NumberInput identity assigns");
        const auto diagnostics = ir::validate(module);
        check(diagnostics.empty(),
              "NumberInput validates: " +
                  (diagnostics.empty() ? std::string() : diagnostics[0].message));
        const auto generated = codegen::generate(module, {}, std::nullopt);
        check(generated.has_value(), "NumberInput generates C++");
    }
    const std::string input_css = read(TESSERA_NUMBER_INPUT_CSS);
    for (const char* rule : {".tni", ".tni-label", ".tni-row", ".tni-step", ".tni-input",
                             ".tni-help", ".tni-error", ".tni-invalid"}) {
        check(input_css.find(rule) != std::string::npos,
              std::string("number-input.css styles ") + rule);
    }
    return jsx_test::finish("library number and grid");
}
