// SPDX-License-Identifier: MIT

// `RangeCalendar` (with `RangeMonth`, `RangeRow`, `RangeDay`), `DateRangePicker`, `TimePicker`
// (with `TimePanel`, `TimeColumn`, `TimeCell`) and `DateTimePicker` (packages/tessera-ui,
// docs/specs/components/{RangeCalendar,DateRangePicker,TimePicker,DateTimePicker}.md) lower as one
// project (with the existing `Calendar` they reuse), get identity, validate and generate C++. They
// use the declarative `<Overlay>` of ADR-081, so they take the ordinary codegen path. This is the
// compile-time half of their verification; the behavior half is the headless expectations in
// _registration/DateRange.txt.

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
    for (const char* file : {"CalendarDay.tsx",
                             "CalendarRow.tsx",
                             "CalendarMonth.tsx",
                             "MonthGrid.tsx",
                             "YearGrid.tsx",
                             "CalendarPresets.tsx",
                             "CalendarPresetItem.tsx",
                             "Calendar.tsx",
                             "RangeDay.tsx",
                             "RangeRow.tsx",
                             "RangeMonth.tsx",
                             "RangeCalendar.tsx",
                             "DateRangePicker.tsx",
                             "TimeCell.tsx",
                             "TimeColumn.tsx",
                             "TimePanel.tsx",
                             "TimePicker.tsx",
                             "DateTimePicker.tsx",
                             "Button.tsx",
                             "Spinner.tsx",
                             "Icon.tsx",
                             "icons/IconGlyph.tsx"}) {
        add_library(project, file);
    }
    auto result = project.lower("daterange_time");
    check(result.has_value(), "the components lower: " + first_message(result));
    if (!result) {
        return jsx_test::finish("library daterange time");
    }
    for (const char* name :
         {"RangeDay", "RangeRow", "RangeMonth", "RangeCalendar", "DateRangePicker", "TimeCell",
          "TimeColumn", "TimePanel", "TimePicker", "DateTimePicker"}) {
        check(find_component(*result, name) != nullptr,
              std::string("component ") + name + " exists");
    }
    if (const ir::Component* range = find_component(*result, "RangeCalendar")) {
        check(has_prop(*range, "start", "int"), "RangeCalendar start is an int key");
        check(has_prop(*range, "minDays", "int"), "RangeCalendar minDays is an int");
        check(has_prop(*range, "months", "int"), "RangeCalendar months is an int");
        check(has_prop(*range, "weekdays", "list<string>"),
              "RangeCalendar weekdays is a string list");
    }
    if (const ir::Component* time = find_component(*result, "TimePicker")) {
        check(has_prop(*time, "value", "int"), "TimePicker value is an int hhmm");
        check(has_prop(*time, "twelveHour", "bool"), "TimePicker twelveHour is a bool");
        check(has_prop(*time, "step", "int"), "TimePicker step is an int");
    }
    if (const ir::Component* stamp = find_component(*result, "DateTimePicker")) {
        check(has_prop(*stamp, "date", "int"), "DateTimePicker date is an int key");
        check(has_prop(*stamp, "zone", "string"), "DateTimePicker zone is a label string");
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
    return jsx_test::finish("library daterange time");
}
