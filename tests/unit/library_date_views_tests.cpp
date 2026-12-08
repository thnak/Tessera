// SPDX-License-Identifier: MIT

// `MonthPicker`, `YearPicker`, `WeekStrip` and `HeatmapCalendar` (packages/tessera-ui,
// docs/specs/components/{MonthPicker,YearPicker,WeekStrip,HeatmapCalendar}.md) lower as one
// project, get identity, validate and generate C++, with their row, cell and column components.
// This is the compile-time half of their verification; the behavior half is the gallery headless
// test listed in packages/tessera-ui/_registration/DateViews.txt.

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
         {"MonthPickerCell.tsx", "MonthPickerRow.tsx", "MonthPicker.tsx", "YearPickerCell.tsx",
          "YearPickerRow.tsx", "YearPicker.tsx", "WeekStripDay.tsx", "WeekStrip.tsx",
          "HeatmapCell.tsx", "HeatmapColumn.tsx", "HeatmapCalendar.tsx"}) {
        add_library(project, file);
    }
    auto result = project.lower("date_views");
    check(result.has_value(), "the components lower: " + first_message(result));
    if (!result) {
        return jsx_test::finish("library date views");
    }
    for (const char* name : {"MonthPickerCell", "MonthPickerRow", "MonthPicker", "YearPickerCell",
                             "YearPickerRow", "YearPicker", "WeekStripDay", "WeekStrip",
                             "HeatmapCell", "HeatmapColumn", "HeatmapCalendar"}) {
        check(find_component(*result, name) != nullptr,
              std::string("component ") + name + " exists");
    }
    if (const ir::Component* month = find_component(*result, "MonthPicker")) {
        check(has_prop(*month, "value", "int"), "MonthPicker value is an int key yyyymm");
        check(has_prop(*month, "monthNames", "list<string>"),
              "MonthPicker monthNames is a string list");
    }
    if (const ir::Component* year = find_component(*result, "YearPicker")) {
        check(has_prop(*year, "value", "int"), "YearPicker value is an int year");
    }
    if (const ir::Component* strip = find_component(*result, "WeekStrip")) {
        check(has_prop(*strip, "value", "int"), "WeekStrip value is an int key yyyymmdd");
        check(has_prop(*strip, "days", "int"), "WeekStrip days is an int");
    }
    if (const ir::Component* heat = find_component(*result, "HeatmapCalendar")) {
        check(has_prop(*heat, "start", "int"), "HeatmapCalendar start is an int key yyyymmdd");
        check(has_prop(*heat, "levels", "list<int>"), "HeatmapCalendar levels is an int list");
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
    return jsx_test::finish("library date views");
}
