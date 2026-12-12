// SPDX-License-Identifier: MIT

// Headless accessibility-contract test of the library chart parts (issue #1076), through the
// generated `ChartsPage`: the BarChart is a `group` named by its label, every Bar is an `img` named
// "<label>: <value>", the Legend is a `group` named "Legend", and the axes, grid and legend
// swatches are hidden `presentation` boxes. Nothing on the page is focusable. Class parts are
// checked too, since the stylesheet keys on them. No GPU, no clock.

#include "ChartsPage.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/scene/paint_data.hpp"
#include "tessera/ui/scene/update_scheduler.hpp"

#include <algorithm>
#include <iostream>
#include <string>
#include <string_view>
#include <vector>

namespace {

namespace ui = tessera::ui;

int failures = 0;

void check(bool condition, const std::string& message) {
    if (!condition) {
        std::cerr << "FAIL: " << message << "\n";
        ++failures;
    }
}

std::string aria(const ui::Node& node, std::string_view name) {
    for (const ui::AriaAttribute& attribute : node.aria_attributes()) {
        if (attribute.name == name) {
            return std::string(attribute.value);
        }
    }
    return "<absent>";
}

// Whether `name` is one of the space-separated classes of the node.
bool has_class(const ui::Node& node, std::string_view name) {
    std::string_view rest = node.class_name();
    while (!rest.empty()) {
        const std::size_t end = rest.find(' ');
        const std::string_view token = rest.substr(0, end);
        if (token == name) {
            return true;
        }
        rest = end == std::string_view::npos ? std::string_view{} : rest.substr(end + 1);
    }
    return false;
}

void walk(ui::Node& node, std::vector<ui::Node*>& out) {
    out.push_back(&node);
    for (const auto& child : node.children()) {
        walk(*child, out);
    }
}

std::size_t count_class(const std::vector<ui::Node*>& nodes, std::string_view name) {
    return static_cast<std::size_t>(std::count_if(
        nodes.begin(), nodes.end(), [&](const ui::Node* node) { return has_class(*node, name); }));
}

} // namespace

int main() {
    ui::Node root{1000};
    ui::UpdateScheduler scheduler;
    gallery::ChartsPage page;
    page.build(root);
    page.attach_scheduler(scheduler);
    page.apply_props();
    scheduler.flush();
    std::vector<ui::Node*> nodes;
    walk(root, nodes);

    for (const ui::Node* node : nodes) {
        check(!node->focusable(), "no chart part is focusable");
    }

    const char* const expected_bars[] = {"EU: 64", "US: 80", "APAC: 36", "LATAM: 12", "MEA: 0"};
    std::size_t bars = 0;
    std::size_t groups = 0;
    for (const ui::Node* node : nodes) {
        if (has_class(*node, "tbarchart")) {
            check(node->role() == "group", "a BarChart is a group");
            check(aria(*node, "aria-label") == "Requests per region", "the chart is named");
        }
        if (has_class(*node, "tchart-legend")) {
            ++groups;
            check(node->role() == "group" && aria(*node, "aria-label") == "Legend",
                  "the legend is a group named Legend");
        }
        if (has_class(*node, "tbar")) {
            check(node->role() == "img", "a Bar is an img");
            if (bars < 5) {
                check(aria(*node, "aria-label") == expected_bars[bars],
                      "a Bar is named by its label and value: " + aria(*node, "aria-label"));
            }
            ++bars;
        }
        if (has_class(*node, "tchart-axis-y") || has_class(*node, "tchart-axis-x") ||
            has_class(*node, "tchart-grid") || has_class(*node, "tchart-swatch")) {
            check(node->role() == "presentation" && aria(*node, "aria-hidden") == "true",
                  "an axis, the grid and a swatch are hidden from the accessibility tree");
        }
    }
    check(bars == 5, "five Bars: " + std::to_string(bars));
    check(groups == 1, "one legend");
    check(count_class(nodes, "tchart-gridline") == 15, "three grids of five lines");
    check(count_class(nodes, "tchart-tick") == 15, "three value axes of five ticks");
    // Issue #1706 int compat: the page spells int domains (BarChart max 80, LineChart/AreaChart
    // 0..100) and the float axis must label them exactly as the int axis did.
    {
        std::vector<std::vector<std::string>> axes;
        for (const ui::Node* node : nodes) {
            if (has_class(*node, "tchart-axis-y")) {
                std::vector<std::string> labels;
                for (const auto& child : node->children()) {
                    if (child->paint_data()) {
                        labels.push_back(child->paint_data()->text);
                    }
                }
                axes.push_back(std::move(labels));
            }
        }
        const std::vector<std::vector<std::string>> expected{
            {"80", "60", "40", "20", "0"},
            {"100", "75", "50", "25", "0"},
            {"100", "75", "50", "25", "0"},
        };
        check(axes == expected, "the three axes keep their integer labels");
    }
    check(count_class(nodes, "tlinechart") == 1 && count_class(nodes, "tareachart") == 1 &&
              count_class(nodes, "tchart-surface") == 2 && count_class(nodes, "tspark") == 1,
          "a LineChart and an AreaChart surface box and a Sparkline box");
    check(count_class(nodes, "tpiechart") == 1 && count_class(nodes, "tdonutchart") == 1 &&
              count_class(nodes, "tpie-surface") == 2,
          "a PieChart and a DonutChart surface box");
    for (const ui::Node* node : nodes) {
        if (has_class(*node, "tchart-surface") || has_class(*node, "tspark") ||
            has_class(*node, "tpie-surface")) {
            check(node->role() == "img" && !aria(*node, "aria-label").empty(),
                  "a surface box is a named img");
            check(node->element_id() == "cpu-chart" || node->element_id() == "mem-chart" ||
                      node->element_id() == "requests-spark" || node->element_id() == "share-pie" ||
                      node->element_id() == "share-donut",
                  "the surface box carries the id the host attaches by");
        }
    }
    check(count_class(nodes, "tchart-xlabel") == 3, "the category axis has three labels");
    check(count_class(nodes, "tbar-fill") == 5 && count_class(nodes, "tbar-rest") == 5,
          "each Bar is a rest and a fill");
    check(count_class(nodes, "tchart-s1") == 3 && count_class(nodes, "tchart-s4") == 2,
          "the series color is a class shared by Bars and legend swatches");
    check(count_class(nodes, "tchart-legend-item") == 4, "four legend items");

    if (failures != 0) {
        std::cerr << failures << " check(s) failed\n";
        return 1;
    }
    std::cout << "charts_runtime: ok\n";
    return 0;
}
