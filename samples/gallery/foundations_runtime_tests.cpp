// SPDX-License-Identifier: MIT

// Headless contract test of the library foundations components (issue #240, ADR-047 item 10),
// through the generated `FoundationsPage`: a Heading is a `heading` carrying its level as
// `aria-level`, VisuallyHidden stays in the accessibility
// tree (no role, not hidden), Spacer is a presentation filler in a Stack row (issue #1083), and
// nothing on the page is focusable. Class parts are checked too, since the stylesheet keys on
// them. No GPU, no clock.

#include "FoundationsPage.hpp"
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

} // namespace

int main() {
    ui::Node root{1000};
    ui::UpdateScheduler scheduler;
    gallery::FoundationsPage page;
    page.build(root);
    page.attach_scheduler(scheduler);
    page.apply_props();
    scheduler.flush();
    std::vector<ui::Node*> nodes;
    walk(root, nodes);

    for (const ui::Node* node : nodes) {
        check(!node->focusable(), "no foundations component is focusable");
    }

    std::size_t headings = 0;
    std::size_t spacers = 0;
    std::string levels;
    for (const ui::Node* node : nodes) {
        if (has_class(*node, "tspc")) {
            ++spacers;
            check(node->role() == "presentation", "a Spacer is presentation");
        }
        if (has_class(*node, "thd")) {
            ++headings;
            check(node->role() == "heading", "a Heading is a heading");
            levels += aria(*node, "aria-level");
        }
        if (has_class(*node, "tvh")) {
            check(node->role() != "presentation" && aria(*node, "aria-hidden") == "<absent>",
                  "VisuallyHidden stays in the accessibility tree");
            check(!node->children().empty(), "VisuallyHidden carries its text");
        }
    }
    check(headings == 3, "three Headings: " + std::to_string(headings));
    check(levels == "123", "levels are the outline, in order: " + levels);
    check(count_class(nodes, "thd-1") == 1 && count_class(nodes, "thd-3") == 1,
          "the level is a class");
    check(count_class(nodes, "tvh") == 1, "one VisuallyHidden");
    check(spacers == 1 && count_class(nodes, "tspc") == 1, "one Spacer");
    check(count_class(nodes, "tstk") == 4 && count_class(nodes, "tstk-row") == 3 &&
              count_class(nodes, "tstk-column") == 1,
          "Stack directions are classes");
    check(count_class(nodes, "tstk-gap-sm") == 1 && count_class(nodes, "tstk-gap-md") == 2 &&
              count_class(nodes, "tstk-gap-lg") == 1,
          "Stack gaps are classes");
    check(count_class(nodes, "tstk-align-center") == 3 &&
              count_class(nodes, "tstk-align-start") == 1,
          "Stack alignments are classes");

    if (failures != 0) {
        std::cerr << failures << " check(s) failed\n";
        return 1;
    }
    std::cout << "foundations_runtime: ok\n";
    return 0;
}