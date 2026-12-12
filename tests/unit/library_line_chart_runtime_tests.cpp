// SPDX-License-Identifier: MIT
//
// Headless label test of the library LineChart/AreaChart axis (issue #1706): the generated
// `LineChartDemo` carries a float-domain chart (0.25..0.75), an integer-domain chart (0..1000)
// and a BarChart. The five tick labels of each value axis are read off the scene and compared
// with the deterministic formatting rule of ChartAxisY: the smallest decimal count (0..6) that
// makes a quarter step whole (the C++ `chart_tick_decimals` rule) picks one uniform precision
// per axis and `toFixed` prints each tick, so integers stay clean ("1000", never "1e+03" or
// "1000.000000") and sub-integer domains stay readable (0.750 .. 0.250). No GPU, no clock.

#include "LineChartDemo.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/scene/paint_data.hpp"
#include "tessera/ui/scene/update_scheduler.hpp"

#include <string>
#include <string_view>
#include <vector>

namespace {

namespace ui = tessera::ui;

int failures = 0;

void check(bool condition, const std::string& message) {
    if (!condition) {
        tessera::testing::err() << "FAIL: " << message << "\n";
        ++failures;
    }
}

bool has_class(const ui::Node& node, const std::string& name) {
    const std::string classes = " " + std::string(node.class_name()) + " ";
    return classes.find(" " + name + " ") != std::string::npos;
}

void collect(ui::Node& node, std::vector<ui::Node*>& axes,
             std::vector<std::vector<std::string>>& ticks) {
    if (has_class(node, "tchart-axis-y")) {
        axes.push_back(&node);
        std::vector<std::string> labels;
        for (const auto& child : node.children()) {
            if (child->paint_data()) {
                labels.push_back(child->paint_data()->text);
            }
        }
        ticks.push_back(std::move(labels));
    }
    for (const auto& child : node.children()) {
        collect(*child, axes, ticks);
    }
}

std::string join(const std::vector<std::string>& values) {
    std::string out;
    for (const std::string& value : values) {
        out += (out.empty() ? "" : ", ") + value;
    }
    return out;
}

} // namespace

int main() {
    ui::Node root{1000};
    ui::UpdateScheduler scheduler;
    line_chart_demo::LineChartDemo demo;
    demo.build(root);
    demo.attach_scheduler(scheduler);
    demo.apply_props();
    scheduler.flush();
    std::vector<ui::Node*> axes;
    std::vector<std::vector<std::string>> ticks;
    collect(root, axes, ticks);
    check(axes.size() == 4, "four value axes: " + std::to_string(axes.size()));
    // Document order: the float LineChart, the int LineChart, the AreaChart, the BarChart.
    const std::vector<std::vector<std::string>> expected{
        {"0.750", "0.625", "0.500", "0.375", "0.250"},
        {"1000", "750", "500", "250", "0"},
        {"100", "75", "50", "25", "0"},
        {"80", "60", "40", "20", "0"},
    };
    for (std::size_t axis = 0; axis < ticks.size() && axis < expected.size(); ++axis) {
        check(ticks[axis] == expected[axis], "axis " + std::to_string(axis) + " labels are " +
                                                 join(expected[axis]) + " (got " +
                                                 join(ticks[axis]) + ")");
    }
    if (failures != 0) {
        tessera::testing::err() << failures << " check(s) failed\n";
        return 1;
    }
    return 0;
}
