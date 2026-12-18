// SPDX-License-Identifier: MIT

// Headless interaction test of the library Tabs, IconButton, Link, Chip and Banner (issue #240,
// ADR-047 item 10; vertical Tabs and assertive Banners, #1077), through the generated
// `WidgetsPage` and the real `InputRouter`: keyboard and pointer reach the caller's callbacks, a
// disabled control never does, arrows rove and select tabs of either axis (skipping the disabled
// one), and the accessibility contract (role, `aria-orientation`, `aria-selected`, `aria-checked`,
// `aria-disabled`, live roles) follows the caller's state. No GPU, no clock.

#include "WidgetsPage.hpp"
#include "tessera/ui/key_code.hpp"
#include "tessera/ui/scene/input_dispatch.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/scene/update_scheduler.hpp"

#include <algorithm>
#include <iostream>
#include <string>
#include <string_view>
#include <vector>

namespace {

namespace ui = tessera::ui;
namespace key = tessera::ui::key;
namespace rhi = tessera::rendering::rhi;

int failures = 0;

void check(bool condition, const std::string& message) {
    if (!condition) {
        std::cerr << "FAIL: " << message << "\n";
        ++failures;
    }
}

bool is_control(const ui::Node& node) {
    const std::string_view role = node.role();
    return node.focusable() &&
           (role == "tab" || role == "button" || role == "link" || role == "checkbox");
}

std::size_t count_role(const ui::Node& node, std::string_view role) {
    std::size_t count = node.role() == role ? 1 : 0;
    for (const auto& child : node.children()) {
        count += count_role(*child, role);
    }
    return count;
}

void collect_controls(ui::Node& node, std::vector<ui::Node*>& out) {
    if (is_control(node)) {
        out.push_back(&node);
    }
    for (const auto& child : node.children()) {
        collect_controls(*child, out);
    }
}

void cover(ui::Node& node, rhi::Rect bounds) {
    node.set_bounds(bounds);
    for (const auto& child : node.children()) {
        cover(*child, rhi::Rect{0, 0, bounds.width, bounds.height});
    }
}

// Shrinks every container to the union of its children (they all sit at the origin of their
// parent), so no sibling container covers another's controls: the hit test returns the topmost
// node under the point, and a later full-window row would otherwise win over an earlier one.
// Nodes that hold no control collapse to nothing.
bool fit(ui::Node& node) {
    if (is_control(node)) {
        return true;
    }
    // A Component host wrapping a control keeps the bounds the fixture gave it.
    for (const auto& child : node.children()) {
        if (is_control(*child)) {
            return true;
        }
    }
    std::vector<ui::Node*> kept;
    for (const auto& child : node.children()) {
        if (fit(*child)) {
            kept.push_back(child.get());
        }
    }
    if (kept.empty()) {
        node.set_bounds(rhi::Rect{0, 0, 0, 0});
        return false;
    }
    float left = 1e9f;
    float top = 1e9f;
    float right = 0;
    float bottom = 0;
    for (const ui::Node* child : kept) {
        const rhi::Rect& box = child->bounds();
        left = std::min(left, box.x);
        top = std::min(top, box.y);
        right = std::max(right, box.x + box.width);
        bottom = std::max(bottom, box.y + box.height);
    }
    // Children are positioned in this node's frame, so moving the node's origin to the union's
    // corner rebases them by the same amount.
    for (ui::Node* child : kept) {
        const rhi::Rect box = child->bounds();
        child->set_bounds(rhi::Rect{box.x - left, box.y - top, box.width, box.height});
    }
    node.set_bounds(rhi::Rect{left, top, right - left, bottom - top});
    return true;
}

std::string aria(const ui::Node& node, std::string_view name) {
    for (const ui::AriaAttribute& attribute : node.aria_attributes()) {
        if (attribute.name == name) {
            return std::string(attribute.value);
        }
    }
    return "<absent>";
}

const ui::Node* find_role_label(const ui::Node& node, std::string_view role,
                                std::string_view label) {
    if (node.role() == role && aria(node, "aria-label") == label) {
        return &node;
    }
    for (const auto& child : node.children()) {
        if (const ui::Node* found = find_role_label(*child, role, label)) {
            return found;
        }
    }
    return nullptr;
}

ui::InputEvent keyboard(ui::InputEventType type, ui::KeyCode code) {
    ui::InputEvent event;
    event.type = type;
    event.key = code;
    return event;
}

ui::InputEvent pointer(ui::InputEventType type, float x, float y) {
    ui::InputEvent event;
    event.type = type;
    event.x = x;
    event.y = y;
    event.pointer_id = 1;
    event.pointer_kind = ui::PointerKind::Mouse;
    event.button = ui::PointerButton::Left;
    event.is_primary = true;
    return event;
}

// Controls in page order: horizontal tabs 0-2 (General, Network, disabled Archived), vertical tabs
// 3-4 (First, Second), icon buttons 5-8 (Delete, Search, Confirm, disabled Home), links 9-10 (Read
// the docs, disabled Archived notes), chips 11-13 (Bug, Idea, disabled Locked), the removable Tag
// chip 14 and its Remove button 15, the warning Banner's Dismiss button 16 and the EmptyState's
// button 17. The danger and success Banners are not dismissible, so they add no control.
enum Index {
    kGeneral,
    kNetwork,
    kArchived,
    kVFirst,
    kVSecond,
    kDelete,
    kSearch,
    kConfirm,
    kHome,
    kDocs,
    kNotes,
    kBug,
    kIdea,
    kLocked,
    kTag,
    kTagRemove,
    kDismiss,
    kClear
};

struct Fixture {
    Fixture() {
        page.build(root);
        page.attach_scheduler(scheduler);
        page.apply_props();
        scheduler.flush();
        collect_controls(root, controls);
        cover(root, rhi::Rect{0, 0, 400, 700});
        float y = 10.0f;
        float host_y = 0.0f;
        ui::Node* last_host = nullptr;
        for (ui::Node* control : controls) {
            // The Component host wraps each control's root; both cover exactly the control.
            // Two controls can share one parent (a removable Chip's checkbox and remove button):
            // the first positions it, the next sits at its own row inside it.
            float offset = 0.0f;
            if (ui::Node* host = control->parent()) {
                if (host == last_host) {
                    offset = y - host_y;
                } else {
                    host->set_bounds({10, y, 160, 32});
                    last_host = host;
                    host_y = y;
                }
            }
            cover(*control, rhi::Rect{0, offset, 160, 32});
            y += 40.0f;
        }
        fit(root);
        router.focus_manager().set_root(root);
    }

    void refresh() {
        scheduler.flush();
    }

    void press(ui::KeyCode code) {
        router.dispatch(root, keyboard(ui::InputEventType::KeyDown, code));
        router.dispatch(root, keyboard(ui::InputEventType::KeyUp, code));
        refresh();
    }

    void click(std::size_t index) {
        const float y = 10.0f + 40.0f * static_cast<float>(index) + 16.0f;
        router.dispatch(root, pointer(ui::InputEventType::PointerDown, 20, y));
        router.dispatch(root, pointer(ui::InputEventType::PointerUp, 20, y));
        refresh();
    }

    void focus(std::size_t index) {
        router.focus_manager().request_focus(controls[index]);
    }

    bool focused(std::size_t index) {
        return router.focus_manager().focused() == controls[index];
    }

    ui::Node& at(std::size_t index) {
        return *controls[index];
    }

    ui::Node root{1000};
    ui::UpdateScheduler scheduler;
    gallery::WidgetsPage page;
    std::vector<ui::Node*> controls;
    ui::InputRouter router;
};

} // namespace

int main() {
    Fixture f;
    check(f.controls.size() == 18, "eighteen controls: " + std::to_string(f.controls.size()));
    if (f.controls.size() != 18) {
        return 1;
    }
    for (std::size_t i = 0; i < f.controls.size(); ++i) {
        const std::string_view want = i < 5    ? "tab"
                                      : i < 9  ? "button"
                                      : i < 11 ? "link"
                                      : i < 15 ? "checkbox"
                                               : "button";
        check(f.at(i).role() == want,
              "control " + std::to_string(i) + " is a " + std::string(want));
        check(aria(f.at(i), "aria-label") != "<absent>" && !aria(f.at(i), "aria-label").empty(),
              "control " + std::to_string(i) + " has an accessible name");
    }
    check(aria(f.at(kDelete), "aria-label") == "Delete",
          "an IconButton is named by its label, not its glyph");

    // Structure: the two tablists and panels, the assertive Banners and the polite regions.
    check(count_role(f.root, "tablist") == 2 && count_role(f.root, "tabpanel") == 2,
          "two tablists and two tabpanels");
    check(
        count_role(f.root, "alert") == 2 && count_role(f.root, "status") == 2,
        "the warning and danger Banners are alerts; the success Banner and EmptyState are status");

    // Initial state mirrors the caller's.
    check(aria(f.at(kGeneral), "aria-selected") == "true", "General starts selected");
    check(aria(f.at(kNetwork), "aria-selected") != "true", "Network starts unselected");
    check(aria(f.at(kVFirst), "aria-selected") == "true", "the first vertical tab starts selected");
    check(aria(f.at(kVSecond), "aria-selected") != "true",
          "the second vertical tab starts unselected");
    {
        const ui::Node* horizontal = find_role_label(f.root, "tablist", "Sections");
        const ui::Node* vertical = find_role_label(f.root, "tablist", "Vertical sections");
        check(horizontal != nullptr && vertical != nullptr,
              "both tablists are labelled and addressable");
        if (horizontal != nullptr) {
            check(aria(*horizontal, "aria-orientation") == "horizontal",
                  "the default tablist reports its horizontal orientation");
            check(horizontal->focus_group() == ui::Node::FocusGroup::Horizontal,
                  "the default tablist roves horizontally");
        }
        if (vertical != nullptr) {
            check(aria(*vertical, "aria-orientation") == "vertical",
                  "a vertical tablist reports its orientation");
            check(vertical->focus_group() == ui::Node::FocusGroup::Vertical,
                  "a vertical tablist roves vertically");
        }
    }
    check(aria(f.at(kArchived), "aria-disabled") == "true", "a disabled Tab reports it");
    check(aria(f.at(kHome), "aria-disabled") == "true", "a disabled IconButton reports it");
    check(aria(f.at(kBug), "aria-checked") == "true", "Bug starts selected");
    check(aria(f.at(kIdea), "aria-checked") == "false", "Idea starts unselected");

    // Tabs: a click selects, arrows rove and select (skipping the disabled tab), Home only moves.
    f.click(kNetwork);
    check(f.page.tab() == 1 && aria(f.at(kNetwork), "aria-selected") == "true" &&
              aria(f.at(kGeneral), "aria-selected") != "true",
          "a click selects Network and deselects General");
    f.focus(kNetwork);
    f.press(key::kArrowRight);
    check(f.page.tab() == 0 && f.focused(kGeneral),
          "ArrowRight skips the disabled tab, wraps to General and selects it");
    f.press(key::kArrowRight);
    check(f.page.tab() == 1 && f.focused(kNetwork), "ArrowRight selects the next tab");
    f.press(key::kArrowLeft);
    check(f.page.tab() == 0 && f.focused(kGeneral), "ArrowLeft selects the previous tab");
    f.focus(kNetwork);
    f.press(key::kHome);
    check(f.focused(kGeneral) && f.page.tab() == 0, "Home moves focus to the first tab");
    f.focus(kNetwork);
    f.press(key::kSpace);
    check(f.page.tab() == 1, "Space selects the focused tab");
    f.focus(kGeneral);
    f.press(key::kEnter);
    check(f.page.tab() == 0, "Enter selects the focused tab");
    f.focus(kArchived);
    f.press(key::kSpace);
    f.press(key::kEnter);
    f.click(kArchived);
    check(f.page.tab() == 0 && aria(f.at(kArchived), "aria-selected") != "true",
          "a disabled Tab never calls onSelect");

    // Vertical Tabs: Up and Down rove and select, Left and Right do nothing, Home only moves.
    f.click(kVSecond);
    check(f.page.vtab() == 1 && aria(f.at(kVSecond), "aria-selected") == "true" &&
              aria(f.at(kVFirst), "aria-selected") != "true",
          "a click selects the second vertical tab");
    f.focus(kVSecond);
    f.press(key::kArrowDown);
    check(f.page.vtab() == 0 && f.focused(kVFirst),
          "ArrowDown wraps to the first vertical tab and selects it");
    f.press(key::kArrowUp);
    check(f.page.vtab() == 1 && f.focused(kVSecond), "ArrowUp selects the previous vertical tab");
    f.focus(kVFirst);
    f.press(key::kArrowRight);
    check(f.page.vtab() == 1 && f.focused(kVFirst),
          "ArrowRight does not move in a vertical tablist");
    f.click(kVSecond);
    f.focus(kVFirst);
    f.press(key::kEnd);
    check(f.page.vtab() == 1 && f.focused(kVSecond),
          "End moves focus to the last vertical tab without selecting it");
    f.press(key::kHome);
    check(f.page.vtab() == 1 && f.focused(kVFirst),
          "Home moves focus to the first vertical tab without selecting it");

    // IconButton: click, Enter and Space press it; a disabled one never does.
    f.click(kDelete);
    check(f.page.presses() == 1, "a click presses the IconButton");
    f.focus(kSearch);
    f.press(key::kEnter);
    f.press(key::kSpace);
    check(f.page.presses() == 3, "Enter and Space press the IconButton");
    f.focus(kHome);
    f.press(key::kEnter);
    f.press(key::kSpace);
    f.click(kHome);
    check(f.page.presses() == 3, "a disabled IconButton never calls onPress");

    // Link: a click and Enter follow it, Space does not; a disabled Link never does.
    f.click(kDocs);
    check(f.page.follows() == 1, "a click follows the Link");
    f.focus(kDocs);
    f.press(key::kEnter);
    check(f.page.follows() == 2, "Enter follows the Link");
    f.press(key::kSpace);
    check(f.page.follows() == 2, "Space does not follow a Link");
    f.focus(kNotes);
    f.press(key::kEnter);
    f.click(kNotes);
    check(f.page.follows() == 2, "a disabled Link never calls onFollow");

    // Chip: Space and a click toggle, Enter does not; a disabled Chip never toggles.
    f.focus(kIdea);
    f.press(key::kEnter);
    check(!f.page.idea(), "Enter does not toggle a Chip");
    f.press(key::kSpace);
    check(f.page.idea() && aria(f.at(kIdea), "aria-checked") == "true", "Space selects the Chip");
    f.click(kBug);
    check(!f.page.bug() && aria(f.at(kBug), "aria-checked") == "false", "a click deselects it");
    f.click(kLocked);
    check(f.page.idea() && aria(f.at(kLocked), "aria-checked") == "true",
          "a disabled Chip never calls onToggle");

    // Removable Chip: the remove button is its own named control beside the checkbox; a click
    // calls onRemove and the Chip leaves the tree, a toggle never removes it.
    check(aria(f.at(kTagRemove), "aria-label") == "Remove Tag", "the remove button is named");
    check(aria(f.at(kTag), "aria-label") == "Tag", "the checkbox keeps the Chip's name");
    f.click(kTag);
    check(f.page.tag() && !f.page.idea(),
          "toggling the Chip calls onToggle and does not remove it");
    f.focus(kTagRemove);
    f.press(key::kEnter);
    check(!f.page.tag(), "Enter on the remove button calls onRemove");
    check(count_role(f.root, "checkbox") == 3, "the removed Chip leaves the tree");

    // Banner: warning and danger are assertive alerts, success polite status.
    {
        std::size_t assertive = 0;
        std::size_t polite = 0;
        const auto walk = [&](const auto& self, const ui::Node& node) -> void {
            const std::string live = aria(node, "aria-live");
            assertive += live == "assertive" ? 1 : 0;
            polite += live == "polite" ? 1 : 0;
            for (const auto& child : node.children()) {
                self(self, *child);
            }
        };
        walk(walk, f.root);
        check(assertive == 2 && polite == 1,
              "warning and danger Banners are assertive; success is polite");
        const ui::Node* warning = find_role_label(f.root, "alert", "Update");
        const ui::Node* danger = find_role_label(f.root, "alert", "Error");
        const ui::Node* success = find_role_label(f.root, "status", "Saved");
        check(warning != nullptr && danger != nullptr && success != nullptr,
              "the Banners carry the role their variant chooses");
    }

    // Banner: Dismiss removes the warning Banner (the caller owns whether it renders).
    check(f.page.open(), "the Banner starts shown");
    f.click(kDismiss);
    check(!f.page.open(), "Dismiss calls onDismiss");
    check(count_role(f.root, "alert") == 1 && count_role(f.root, "status") == 2,
          "the dismissed warning Banner leaves the tree; the danger alert remains");

    if (failures != 0) {
        std::cerr << failures << " check(s) failed\n";
        return 1;
    }
    std::cout << "widgets_runtime: ok\n";
    return 0;
}
