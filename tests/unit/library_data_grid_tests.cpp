// SPDX-License-Identifier: MIT

// `DataGrid`, `DataGridHeader`, `DataGridHeadCell`, `DataGridRow` and `DataGridCell`
// (packages/tessera-ui, docs/specs/components/DataGrid.md) lower as one project, get identity,
// validate and generate C++. They compose `Pagination` (which keeps no state of its own beyond
// props) and take the ordinary codegen path. This is the compile-time half of their verification;
// the behavior half is `gallery_datagrid_runtime`.

#include "lowering_module_test_util.hpp"
#include "tessera/compiler/codegen/codegen.hpp"
#include "tessera/compiler/ids/assign_identity.hpp"
#include "tessera/compiler/ir/validate.hpp"

#include <fstream>
#include <iterator>
#include <string>
#include <utility>

#ifndef TESSERA_LIBRARY_DIR
#error "TESSERA_LIBRARY_DIR must be defined by the build"
#endif

namespace {

using namespace lowering_module_test;
namespace codegen = tessera::compiler::codegen;
namespace ids = tessera::compiler::ids;

std::string read(const std::string& path) {
    std::ifstream in(path, std::ios::binary);
    return std::string((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
}

void add_library(Project& project, const std::string& relative) {
    std::string text = read(std::string(TESSERA_LIBRARY_DIR) + "/" + relative);
    check(!text.empty(), relative + " is readable");
    project.add(parse_file("packages/tessera-ui/" + relative, std::move(text)));
}

bool has_prop(const ir::Component& component, const std::string& name, const std::string& type) {
    for (const ir::Prop& prop : component.props) {
        if (prop.name == name && prop.type == type) {
            return true;
        }
    }
    return false;
}

} // namespace

int main() {
    Project project;
    for (const char* file :
         {"PaginationPage.tsx", "Pagination.tsx", "DataGridCell.tsx", "DataGridRow.tsx",
          "DataGridHeadCell.tsx", "DataGridHeader.tsx", "DataGrid.tsx", "DataGridNavRow.tsx",
          "DataGridScroll.tsx", "DataGridNavCell.tsx", "Icon.tsx", "icons/IconGlyph.tsx"}) {
        add_library(project, file);
    }
    auto result = project.lower("data_grid");
    check(result.has_value(), "the components lower: " + first_message(result));
    if (!result) {
        return jsx_test::finish("library data grid");
    }
    for (const char* name :
         {"PaginationPage", "Pagination", "DataGridCell", "DataGridRow", "DataGridHeadCell",
          "DataGridHeader", "DataGrid", "DataGridNavRow", "DataGridNavCell"}) {
        check(find_component(*result, name) != nullptr,
              std::string("component ") + name + " exists");
    }
    if (const ir::Component* grid = find_component(*result, "DataGrid")) {
        check(has_prop(*grid, "total", "int"), "DataGrid total is an int");
        check(has_prop(*grid, "loading", "bool"), "DataGrid loading is a bool");
        check(has_prop(*grid, "density", "string"), "DataGrid density is a string");
        check(has_prop(*grid, "scroll", "bool"), "DataGrid scroll is a bool");
    }
    if (const ir::Component* row = find_component(*result, "DataGridRow")) {
        check(has_prop(*row, "rowId", "int"), "DataGridRow rowId is an int key");
        check(has_prop(*row, "selected", "bool"), "DataGridRow selected is a bool");
    }
    if (const ir::Component* nav = find_component(*result, "DataGridNavCell")) {
        check(has_prop(*nav, "label", "string"), "DataGridNavCell label is a string");
    }
    if (const ir::Component* head = find_component(*result, "DataGridHeadCell")) {
        check(has_prop(*head, "width", "int"), "DataGridHeadCell width is an int");
        check(has_prop(*head, "sortable", "bool"), "DataGridHeadCell sortable is a bool");
        check(has_prop(*head, "pin", "string"), "DataGridHeadCell pin is a string");
        check(has_prop(*head, "reorderable", "bool"), "DataGridHeadCell reorderable is a bool");
    }

    ir::IrModule module;
    module.name = result->name;
    module.components = std::move(result->components);
    module.bindings = std::move(result->bindings);
    module.stylesheets = std::move(result->stylesheets);
    module.types = std::move(result->types);
    check(ids::assign_identity(module, "tessera-ui-test").has_value(), "identity assigns");
    const auto diagnostics = ir::validate(module);
    check(diagnostics.empty(), "the module validates: " +
                                   (diagnostics.empty() ? std::string() : diagnostics[0].message));
    const codegen::CodegenResult generated = codegen::generate(module, {}, std::nullopt);
    check(generated.has_value(),
          "the module generates C++: " + (generated ? std::string() : generated.error().front()));
    return jsx_test::finish("library data grid");
}