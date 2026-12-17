// SPDX-License-Identifier: MIT
//
// `packages/tessera-ui/{LineChart,AreaChart,ChartAxisY,ChartGrid}.tsx` (issue #1706) together
// with a demo page, under TestApp goldens: the demo puts one `<LineChart>` on a sub-integer float
// domain (0.25..0.75), one on the integer domain 0..1000, and compares the int-compat labels
// against a `<BarChart>` axis. The runtime test reads the tick labels back off the scene.
// `--write` regenerates the committed goldens (the ScrollSpy pattern).

#include "lowering_module_test_util.hpp"
#include "tessera/compiler/codegen/codegen.hpp"
#include "tessera/compiler/ids/assign_identity.hpp"
#include "tessera/compiler/ir/validate.hpp"

#include <filesystem>
#include <fstream>
#include <iterator>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

#ifndef TESSERA_CODEGEN_GOLDEN_DIR
#error "TESSERA_CODEGEN_GOLDEN_DIR must be defined by the build"
#endif
#ifndef TESSERA_LINE_CHART_TSX
#error "TESSERA_LINE_CHART_TSX must be defined by the build"
#endif
#ifndef TESSERA_AREA_CHART_TSX
#error "TESSERA_AREA_CHART_TSX must be defined by the build"
#endif
#ifndef TESSERA_CHART_AXIS_Y_TSX
#error "TESSERA_CHART_AXIS_Y_TSX must be defined by the build"
#endif
#ifndef TESSERA_CHART_GRID_TSX
#error "TESSERA_CHART_GRID_TSX must be defined by the build"
#endif
#ifndef TESSERA_BAR_CHART_TSX
#error "TESSERA_BAR_CHART_TSX must be defined by the build"
#endif

namespace {

using namespace lowering_module_test;
namespace codegen = tessera::compiler::codegen;
namespace ids = tessera::compiler::ids;

bool write_goldens = false;

const ir::Component* find_component(const std::vector<ir::Component>& components,
                                    std::string_view name) {
    for (const ir::Component& component : components) {
        if (component.name == name) {
            return &component;
        }
    }
    return nullptr;
}

// The demo is the runtime fixture: a float-domain line chart (an ML fitness score), an
// integer-domain line chart with int literals, and a BarChart whose int axis must be unchanged.
constexpr const char* kDemo =
    "import { LineChart } from \"./LineChart\";\n"
    "import { AreaChart } from \"./AreaChart\";\n"
    "import { BarChart, Bar } from \"./BarChart\";\n"
    "export function LineChartDemo() {\n"
    "  return (\n"
    "    <View>\n"
    "      <LineChart label=\"Fitness\" id=\"fitness-chart\" min={0.25} max={0.75} />\n"
    "      <LineChart label=\"Requests\" id=\"requests-chart\" min={0} max={1000} />\n"
    "      <AreaChart label=\"Memory\" id=\"mem-chart\" min={0} max={100} />\n"
    "      <BarChart label=\"Regions\" max={80}>\n"
    "        <Bar label=\"EU\" value={64} max={80} series={1} />\n"
    "      </BarChart>\n"
    "    </View>\n"
    "  );\n"
    "}\n";

void check_goldens(const std::vector<codegen::GeneratedFile>& files) {
    for (const codegen::GeneratedFile& file : files) {
        const std::filesystem::path path =
            std::filesystem::path(TESSERA_CODEGEN_GOLDEN_DIR) / "linechart" / file.path;
        if (write_goldens) {
            std::filesystem::create_directories(path.parent_path());
            std::ofstream out(path, std::ios::binary);
            out << file.text;
            continue;
        }
        std::ifstream golden(path, std::ios::binary);
        std::ostringstream text;
        text << golden.rdbuf();
        check(text.str() == file.text, "the golden " + file.path + " is current");
    }
}

std::string read_file(const char* path) {
    std::ifstream in(path, std::ios::binary);
    return std::string((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
}

} // namespace

int main(int argc, char** argv) {
    write_goldens = argc > 1 && std::string_view(argv[1]) == "--write";
    const std::string line = read_file(TESSERA_LINE_CHART_TSX);
    const std::string area = read_file(TESSERA_AREA_CHART_TSX);
    const std::string axis = read_file(TESSERA_CHART_AXIS_Y_TSX);
    const std::string grid = read_file(TESSERA_CHART_GRID_TSX);
    const std::string bar = read_file(TESSERA_BAR_CHART_TSX);
    check(!line.empty(), "LineChart.tsx is readable");
    check(!area.empty(), "AreaChart.tsx is readable");
    check(!axis.empty(), "ChartAxisY.tsx is readable");
    check(!grid.empty(), "ChartGrid.tsx is readable");
    check(!bar.empty(), "BarChart.tsx is readable");
    Project project;
    project.add(parse_file("ui/LineChart.tsx", line));
    project.add(parse_file("ui/AreaChart.tsx", area));
    project.add(parse_file("ui/ChartAxisY.tsx", axis));
    project.add(parse_file("ui/ChartGrid.tsx", grid));
    project.add(parse_file("ui/BarChart.tsx", bar));
    project.add(parse_file("ui/LineChartDemo.tsx", kDemo));
    auto result = project.lower("line_chart_demo");
    check(result.has_value(), "the demo project lowers: " + first_message(result));
    if (!result) {
        return jsx_test::finish("library line chart lowering");
    }
    const ir::Component* chart = find_component(result->components, "LineChart");
    check(chart != nullptr, "the LineChart component exists");
    const ir::Component* axis_y = find_component(result->components, "ChartAxisY");
    check(axis_y != nullptr, "the ChartAxisY component exists");
    const ir::Component* demo = find_component(result->components, "LineChartDemo");
    check(demo != nullptr, "the demo component exists");
    const auto prop_type = [](const ir::Component* component, std::string_view name) {
        if (component == nullptr) {
            return std::string();
        }
        for (const ir::Prop& prop : component->props) {
            if (prop.name == name) {
                return prop.type;
            }
        }
        return std::string();
    };
    // The axis bounds are floats end to end: the shared axis and both surface charts.
    check(prop_type(axis_y, "min") == "double" && prop_type(axis_y, "max") == "double",
          "ChartAxisY min/max are double");
    check(prop_type(chart, "min") == "double" && prop_type(chart, "max") == "double",
          "LineChart min/max are double");
    const ir::Component* bar_chart = find_component(result->components, "BarChart");
    check(prop_type(bar_chart, "max") == "int", "BarChart max stays int");
    ir::IrModule module;
    module.name = result->name;
    module.components = std::move(result->components);
    module.bindings = std::move(result->bindings);
    check(ids::assign_identity(module, "line-chart-demo").has_value(), "identity assigns");
    const auto diagnostics = ir::validate(module);
    check(diagnostics.empty(), "the demo module validates: " +
                                   (diagnostics.empty() ? std::string() : diagnostics[0].message));
    const auto generated = codegen::generate(module, {}, std::nullopt);
    check(generated.has_value(), "the demo generates C++");
    if (generated) {
        check_goldens(*generated);
    }
    return jsx_test::finish("library line chart lowering");
}
