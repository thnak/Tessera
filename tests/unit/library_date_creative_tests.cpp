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
         {"CalendarDay.tsx", "CalendarRow.tsx", "BannerSlide.tsx", "BannerCalendar.tsx",
          "AgendaDot.tsx", "AgendaDay.tsx", "AgendaRow.tsx", "AgendaItem.tsx", "AgendaCalendar.tsx",
          "Countdown.tsx"}) {
        add_library(project, file);
    }
    auto result = project.lower("date_creative");
    check(result.has_value(), "the components lower: " + first_message(result));
    if (!result) {
        return jsx_test::finish("library date creative");
    }
    for (const char* name : {"BannerSlide", "BannerCalendar", "AgendaDot", "AgendaDay", "AgendaRow",
                             "AgendaItem", "AgendaCalendar", "Countdown"}) {
        check(find_component(*result, name) != nullptr,
              std::string("component ") + name + " exists");
    }
    if (const ir::Component* banner = find_component(*result, "BannerCalendar")) {
        check(has_prop(*banner, "bannerCaptions", "list<string>"),
              "BannerCalendar bannerCaptions is a string list");
        check(has_prop(*banner, "viewDate", "int"), "BannerCalendar viewDate is an int key");
    }
    if (const ir::Component* agenda = find_component(*result, "AgendaCalendar")) {
        check(has_prop(*agenda, "eventDays", "list<int>"),
              "AgendaCalendar eventDays is an int list");
        check(has_prop(*agenda, "eventKinds", "list<int>"),
              "AgendaCalendar eventKinds is an int list");
        check(has_prop(*agenda, "agendaLabels", "list<string>"),
              "AgendaCalendar agendaLabels is a string list");
        check(has_prop(*agenda, "agendaDays", "list<int>"),
              "AgendaCalendar agendaDays is an int list");
    }
    if (const ir::Component* countdown = find_component(*result, "Countdown")) {
        check(has_prop(*countdown, "target", "int"), "Countdown target is an int key");
        check(has_prop(*countdown, "now", "int"), "Countdown now is an int key");
        check(has_prop(*countdown, "units", "list<string>"), "Countdown units is a string list");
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
    return jsx_test::finish("library date creative");
}
