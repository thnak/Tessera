// SPDX-License-Identifier: MIT

// The wave C date core (packages/tessera-ui, docs/specs/components/{Calendar,DatePicker}.md):
// `Calendar` with its parts `CalendarMonth`, `CalendarRow`, `CalendarDay`, `MonthGrid`, `YearGrid`,
// the presets `CalendarPresets` and `CalendarPresetItem`, and `DatePicker` lower as one project,
// get identity, validate and generate C++. They use the declarative `<Overlay>` (ADR-081), so they
// take the ordinary codegen path. This is the compile-time half of their verification; the behavior
// half is the gallery headless test listed in _registration/DateCore.txt.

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
    for (const char* file : {"CalendarDay.tsx", "CalendarRow.tsx", "CalendarMonth.tsx",
                             "MonthGrid.tsx", "YearGrid.tsx", "Calendar.tsx",
                             "CalendarPresetItem.tsx", "CalendarPresets.tsx", "DatePicker.tsx"}) {
        add_library(project, file);
    }
    auto result = project.lower("date_core");
    check(result.has_value(), "the components lower: " + first_message(result));
    if (!result) {
        return jsx_test::finish("library date core");
    }
    for (const char* name : {"CalendarDay", "CalendarRow", "CalendarMonth", "MonthGrid", "YearGrid",
                             "Calendar", "CalendarPresetItem", "CalendarPresets", "DatePicker"}) {
        check(find_component(*result, name) != nullptr,
              std::string("component ") + name + " exists");
    }
    if (const ir::Component* calendar = find_component(*result, "Calendar")) {
        check(has_prop(*calendar, "months", "int"), "Calendar months is an int");
        check(has_prop(*calendar, "showWeekNumbers", "bool"), "Calendar showWeekNumbers is a bool");
        check(has_prop(*calendar, "markedDays", "list<int>"), "Calendar markedDays is an int list");
        check(has_prop(*calendar, "disabledDays", "list<int>"),
              "Calendar disabledDays is an int list");
        for (const char* range_prop : {"rangeStart", "rangeEnd", "hoverDay"}) {
            check(has_prop(*calendar, range_prop, "int"),
                  std::string("Calendar ") + range_prop + " is an int (the range contract)");
        }
    }
    if (const ir::Component* picker = find_component(*result, "DatePicker")) {
        check(has_prop(*picker, "typeable", "bool"), "DatePicker typeable is a bool");
        check(has_prop(*picker, "clearable", "bool"), "DatePicker clearable is a bool");
        check(has_prop(*picker, "dayFirst", "bool"), "DatePicker dayFirst is a bool");
        check(has_prop(*picker, "hideLabel", "bool"), "DatePicker hideLabel is a bool");
        check(has_prop(*picker, "presetLabels", "list<string>"),
              "DatePicker presetLabels is a string list");
        check(has_prop(*picker, "presetDays", "list<int>"), "DatePicker presetDays is an int list");
        check(has_prop(*picker, "presetsPlacement", "string"),
              "DatePicker presetsPlacement is a string");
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
    return jsx_test::finish("library date core");
}
