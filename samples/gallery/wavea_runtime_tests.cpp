// SPDX-License-Identifier: MIT

// Headless accessibility-contract test of the wave A library components, through the generated
// `WaveAPage`: roles, names and states of the navigation, data-display and input components. No
// GPU, no clock.

#include "WaveAPage.hpp"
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
    // SidebarItem's optional parts (docs/specs/components/Sidebar.md FR4 to FR6): an item without
    // an icon draws none, a count (0 too) is text plus the description, a level is a class; an item
    // that uses none of them has the icon and the label only.
    const auto sidebar_item = [&nodes](std::string_view label) -> const ui::Node* {
        for (const ui::Node* node : nodes) {
            if (has_class(*node, "tsbi") && aria(*node, "aria-label") == label) {
                return node;
            }
        }
        return nullptr;
    };
    const auto parts = [](const ui::Node* item) {
        std::vector<const ui::Node*> out;
        const auto visit = [&out](const auto& self, const ui::Node& node) -> void {
            out.push_back(&node);
            for (const auto& child : node.children()) {
                self(self, *child);
            }
        };
        if (item != nullptr) {
            visit(visit, *item);
        }
        return out;
    };
    const auto texts = [&parts](const ui::Node* item) {
        std::string out;
        for (const ui::Node* node : parts(item)) {
            if (node->paint_data().has_value() && !node->paint_data()->text.empty()) {
                out += (out.empty() ? "" : "|") + node->paint_data()->text;
            }
        }
        return out;
    };
    const auto draws_icon = [&parts](const ui::Node* item) {
        const std::vector<const ui::Node*> all = parts(item);
        return std::any_of(all.begin(), all.end(), [](const ui::Node* node) {
            return node->class_name().find("ticon") != std::string_view::npos;
        });
    };
    // The text `aria-describedby` names inside the item, what a screen reader reads after the name.
    const auto description = [&parts](const ui::Node* item) {
        const std::string id = aria(*item, "aria-describedby");
        for (const ui::Node* node : parts(item)) {
            if (!id.empty() && node->element_id() == id && node->paint_data().has_value()) {
                return node->paint_data()->text;
            }
        }
        return std::string();
    };
    const ui::Node* home = sidebar_item("Home");
    const ui::Node* inbox = sidebar_item("Inbox");
    const ui::Node* work = sidebar_item("Work");
    const ui::Node* plans = sidebar_item("Plans");
    check(home != nullptr && inbox != nullptr && work != nullptr && plans != nullptr,
          "the sidebar items are named by their labels");
    if (home != nullptr && inbox != nullptr && work != nullptr && plans != nullptr) {
        check(draws_icon(home) && texts(home) == "Home" && has_class(*home, "tsbi-level-0") &&
                  !has_class(*home, "tsbi-bare") && description(home).empty(),
              "an item without the optional props is its icon and label: " + texts(home));
        check(!draws_icon(inbox) && has_class(*inbox, "tsbi-bare") && texts(inbox) == "Inbox|12" &&
                  description(inbox) == "12",
              "an item without an icon shows its label and count: " + texts(inbox));
        check(texts(work) == "Work|0" && description(work) == "0" &&
                  has_class(*work, "tsbi-level-1"),
              "a zero count is shown and the level is a class: " + texts(work));
        check(draws_icon(plans) && texts(plans) == "Plans" && has_class(*plans, "tsbi-level-2"),
              "an indented item keeps its icon and has no count: " + texts(plans));
    }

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
