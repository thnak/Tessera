// SPDX-License-Identifier: MIT

// `Toast`, `ToastRegion`, `ToastRegionBottom`, `ToastCard`, `Calendar`, `CalendarDay` and
// `DatePicker` (packages/tessera-ui, docs/specs/components/{Toast,Calendar,DatePicker}.md) lower as
// one project, get identity, validate and generate C++. They compose `Button` (which keeps state)
// and use the declarative `<Overlay>` of ADR-081, so they take the ordinary codegen path, not the
// presentational
// `--emit-library-cpp` writer. This is the compile-time half of their verification; the behavior
// half is the gallery headless test listed in each _registration note.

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
         {"ToastCard.tsx", "Toast.tsx", "ToastRegion.tsx", "ToastRegionBottom.tsx",
          "CalendarDay.tsx", "CalendarRow.tsx", "CalendarMonth.tsx", "MonthGrid.tsx",
          "YearGrid.tsx", "Calendar.tsx", "CalendarPresetItem.tsx", "CalendarPresets.tsx",
          "DatePicker.tsx", "Button.tsx", "Spinner.tsx", "Icon.tsx", "icons/IconGlyph.tsx"}) {
        add_library(project, file);
    }
    auto result = project.lower("calendar_toast");
    check(result.has_value(), "the components lower: " + first_message(result));
    if (!result) {
        return jsx_test::finish("library calendar toast");
    }
    for (const char* name : {"ToastCard", "Toast", "ToastRegion", "ToastRegionBottom",
                             "CalendarDay", "CalendarRow", "Calendar", "DatePicker"}) {
        check(find_component(*result, name) != nullptr,
              std::string("component ") + name + " exists");
    }
    if (const ir::Component* calendar = find_component(*result, "Calendar")) {
        check(has_prop(*calendar, "value", "int"), "Calendar value is an int key");
        check(has_prop(*calendar, "firstDay", "int"), "Calendar firstDay is an int");
        check(has_prop(*calendar, "weekdays", "list<string>"),
              "Calendar weekdays is a string list");
    }
    if (const ir::Component* toast = find_component(*result, "Toast")) {
        check(has_prop(*toast, "open", "bool"), "Toast open is a bool");
        check(has_prop(*toast, "duration", "double"), "Toast duration is seconds as a double");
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
    return jsx_test::finish("library calendar toast");
}
