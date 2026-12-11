// SPDX-License-Identifier: MIT

// Headless accessibility-contract test of the wave A library components, through the generated
// `WaveAPage`: roles, names and states of the navigation, data-display and input components. No
// GPU, no clock.

#include "WaveAPage.hpp"
#include "tessera/ui/scene/node.hpp"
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

std::size_t count_role(const std::vector<ui::Node*>& nodes, std::string_view role) {
    return static_cast<std::size_t>(std::count_if(
        nodes.begin(), nodes.end(), [&](const ui::Node* node) { return node->role() == role; }));
}

std::string dump_roles(const std::vector<ui::Node*>& nodes) {
    std::string out;
    for (const ui::Node* node : nodes) {
        out += std::string(node->role()) + ",";
    }
    return out;
}

} // namespace

int main() {
    ui::Node root{1000};
    ui::UpdateScheduler scheduler;
    gallery::WaveAPage page;
    page.build(root);
    page.attach_scheduler(scheduler);
    page.apply_props();
    scheduler.flush();
    std::vector<ui::Node*> nodes;
    walk(root, nodes);

    check(count_role(nodes, "table") == 1, "one table");
    check(count_role(nodes, "row") == 3,
          "three table rows: " + std::to_string(count_role(nodes, "row")));
    check(count_role(nodes, "columnheader") == 2, "two column headers");
    check(count_role(nodes, "cell") == 4, "four table cells");
    check(count_role(nodes, "toolbar") == 1, "one toolbar");
    check(count_role(nodes, "alert") >= 1, "the validation summary is an alert");
    check(count_role(nodes, "slider") >= 3, "a rating and two range thumbs are sliders: " +
                                                std::to_string(count_role(nodes, "slider")));
    check(count_class(nodes, "tstep") == 3, "three steps");
    check(count_class(nodes, "ttl-item") == 2, "two timeline items");
    check(count_class(nodes, "tbc-current") == 1, "one current breadcrumb item");
    check(count_class(nodes, "tacc-item") == 2, "two accordion items");
    check(count_class(nodes, "tsb") >= 1 && count_class(nodes, "tbnav") >= 1,
          "the sidebar and the bottom navigation exist");
    bool current_step = false;
    bool current_page = false;
    for (const ui::Node* node : nodes) {
        if (has_class(*node, "tstep") && aria(*node, "aria-current") == "step") {
            current_step = true;
        }
        if (node->role() == "button" && aria(*node, "aria-current") == "page") {
            current_page = true;
        }
    }
    check(current_step, "the current step reports aria-current=step");
    check(current_page, "the current page button reports aria-current=page");

    // Gauge: a `meter` named by its readout, with the value in range and the warn zone class
    // (62 sits between low 50 and high 80; its optimum 20 is below low, a neighbouring region).
    bool gauge_ok = false;
    for (const ui::Node* node : nodes) {
        if (node->role() == "meter") {
            gauge_ok = aria(*node, "aria-label") == "CPU: 62%" &&
                       aria(*node, "aria-valuenow") == "62" &&
                       aria(*node, "aria-valuemin") == "0" &&
                       aria(*node, "aria-valuemax") == "100" && !node->focusable();
        }
    }
    check(gauge_ok, "the Gauge is a meter named CPU: 62% with its value in range");
    check(count_class(nodes, "tgau-warn") == 1, "the Gauge fill carries the warn zone class");

    if (failures != 0) {
        std::cerr << failures << " check(s) failed\n" << dump_roles(nodes) << "\n";
        return 1;
    }
    std::cout << "wavea_runtime: ok\n";
    return 0;
}
