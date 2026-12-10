// SPDX-License-Identifier: MIT

// `packages/tessera-ui/{ChartSwatch,ChartErrorBar,ChartCandlestick}.tsx` (ADR-064 tier 1,
// docs/specs/components/{ChartSwatch,ChartErrorBar,ChartCandlestick}.md) lower, get identity and
// validate; the props carry their defaults and chart-marks.css styles every part the components
// name.

#include "lowering_module_test_util.hpp"
#include "tessera/compiler/ids/assign_identity.hpp"
#include "tessera/compiler/ir/validate.hpp"

#include <fstream>
#include <iterator>
#include <string>
#include <utility>

#ifndef TESSERA_UI_DIR
#error "TESSERA_UI_DIR must be defined by the build"
#endif

namespace {

using namespace lowering_module_test;
namespace ids = tessera::compiler::ids;

std::string read(const std::string& name) {
    std::ifstream in(std::string(TESSERA_UI_DIR) + "/" + name, std::ios::binary);
    return std::string((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
}

std::string props_of(const ir::Component& component) {
    std::string props;
    for (const ir::Prop& prop : component.props) {
        props += prop.name + ":" + prop.type + (prop.default_value ? "=" : "") + " ";
    }
    return props;
}

// Lowers one component file, assigns identity, validates, and returns its prop summary.
std::string lower_and_validate(const std::string& name) {
    const std::string text = read(name + ".tsx");
    check(!text.empty(), name + ".tsx is readable");
    auto fixture = parse_file("ui/" + name + ".tsx", text);
    auto result = lowering::lower_module(fixture->module_source(), name);
    check(result.has_value(), name + " lowers: " + first_message(result));
    if (!result) {
        return {};
    }
    const ir::Component* component = find_component(*result, name);
    check(component != nullptr, "the " + name + " component exists");
    const std::string props = component != nullptr ? props_of(*component) : std::string();
    ir::IrModule module;
    module.name = result->name;
    module.components = std::move(result->components);
    module.bindings = std::move(result->bindings);
    check(ids::assign_identity(module, "tessera-ui-test").has_value(), name + " identity assigns");
    const auto diagnostics = ir::validate(module);
    check(diagnostics.empty(),
          name + " validates: " + (diagnostics.empty() ? std::string() : diagnostics[0].message));
    return props;
}

bool has(const std::string& text, const char* needle) {
    return text.find(needle) != std::string::npos;
}

} // namespace

int main() {
    const std::string swatch = lower_and_validate("ChartSwatch");
    check(has(swatch, "series:int="), "ChartSwatch series defaults: " + swatch);

    const std::string err = lower_and_validate("ChartErrorBar");
    for (const char* prop : {"label:string", "value:int=", "lower:int=", "upper:int=", "min:int=",
                             "max:int=", "series:int="}) {
        check(has(err, prop), std::string("ChartErrorBar prop ") + prop + ": " + err);
    }

    const std::string candle = lower_and_validate("ChartCandlestick");
    for (const char* prop : {"label:string", "open:int=", "high:int=", "low:int=", "close:int=",
                             "min:int=", "max:int="}) {
        check(has(candle, prop), std::string("ChartCandlestick prop ") + prop + ": " + candle);
    }

    const std::string css = read("chart-marks.css");
    for (const char* part : {".tcerr-column", ".tcerr-gap", ".tcerr-cap", ".tcerr-stem",
                             ".tcerr-label", ".tcandle-column", ".tcandle-gap", ".tcandle-wick",
                             ".tcandle-body", ".tcandle-up", ".tcandle-down", ".tcandle-label"}) {
        check(has(css, part), std::string("chart-marks.css styles ") + part);
    }
    check(!has(css, "#") && !has(css, "rgb"), "chart-marks.css has no color literals");
    check(has(read("chart.css"), ".tchart-swatch"), "chart.css styles the swatch ChartSwatch uses");
    return jsx_test::finish("library dataviz marks");
}
