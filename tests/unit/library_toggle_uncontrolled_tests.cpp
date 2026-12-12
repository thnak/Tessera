// SPDX-License-Identifier: MIT

// The library Switch and Checkbox (#1048) end to end through generated C++: an uncontrolled control
// starts at `defaultChecked` (prop-seeded state, #1055), flips itself on activation and reports
// `onChange(checked: bool)` and the payload-free `onToggle`; a controlled control shows the
// caller's `checked` and moves only when the caller writes it back; a disabled control reports
// `aria-disabled` and never fires a callback or flips.

#include "Host.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/key_code.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/scene/paint_data.hpp"
#include "tessera/ui/scene/update_scheduler.hpp"

#include <string>
#include <string_view>

namespace {

namespace ui = tessera::ui;

int failures = 0;

void check(bool condition, const std::string& message) {
    if (!condition) {
        tessera::testing::err() << "FAIL: " << message << "\n";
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

ui::Node* find_control(ui::Node& node, std::string_view role, std::string_view label) {
    if (node.role() == role && aria(node, "aria-label") == label) {
        return &node;
    }
    for (const auto& child : node.children()) {
        if (ui::Node* found = find_control(*child, role, label)) {
            return found;
        }
    }
    return nullptr;
}

bool has_text(const ui::Node& node, std::string_view text) {
    const std::optional<ui::PaintData>& paint = node.paint_data();
    if (paint && paint->text == text) {
        return true;
    }
    for (const auto& child : node.children()) {
        if (has_text(*child, text)) {
            return true;
        }
    }
    return false;
}

void click(ui::Node& node) {
    ui::Event event;
    event.type = ui::EventType::Click;
    ui::dispatch_event_to(node, event);
}

} // namespace

int main() {
    ui::Node root(1);
    // The scheduler the real host attaches: handler trailers now schedule instead of applying
    // synchronously, so each activation lands at the next flush.
    ui::UpdateScheduler scheduler;
    const auto settle = [&scheduler]() { (void)scheduler.flush(); };
    toggle_uncontrolled::Host host;
    host.build(root);
    host.attach_scheduler(scheduler);
    host.apply_props();
    ui::Node* wifi = find_control(root, "switch", "wifi");
    ui::Node* free_switch = find_control(root, "switch", "free");
    ui::Node* off = find_control(root, "switch", "off");
    ui::Node* terms = find_control(root, "checkbox", "terms");
    ui::Node* free_box = find_control(root, "checkbox", "free box");
    check(wifi && free_switch && off && terms && free_box, "all five controls exist");
    if (!wifi || !free_switch || !off || !terms || !free_box) {
        return 1;
    }
    check(aria(*wifi, "aria-checked") == "false", "a controlled switch shows the caller's value");
    check(aria(*free_switch, "aria-checked") == "true",
          "an uncontrolled switch starts at defaultChecked");
    check(aria(*free_box, "aria-checked") == "false", "an uncontrolled checkbox starts unchecked");
    check(aria(*terms, "aria-checked") == "true", "a controlled checkbox shows the caller's value");
    check(aria(*off, "aria-disabled") == "true", "a disabled switch reports aria-disabled");

    click(*wifi);
    settle();
    check(has_text(root, "wifi on"), "onChange(true) wrote the parent's state");
    check(aria(*wifi, "aria-checked") == "true", "the controlled switch follows the caller");

    click(*free_switch);
    settle();
    check(aria(*free_switch, "aria-checked") == "false", "the uncontrolled switch flipped itself");
    check(has_text(root, "1"), "the uncontrolled switch still calls onToggle");
    click(*free_switch);
    settle();
    check(aria(*free_switch, "aria-checked") == "true", "and flips back");

    click(*off);
    settle();
    check(aria(*off, "aria-checked") == "true", "a disabled switch never flips");
    check(!has_text(root, "12"), "a disabled switch never calls onToggle");

    click(*free_box);
    settle();
    check(aria(*free_box, "aria-checked") == "true", "the uncontrolled checkbox flipped itself");
    click(*terms);
    settle();
    check(has_text(root, "terms off"), "the controlled checkbox reported onChange(false)");
    check(aria(*terms, "aria-checked") == "false", "the controlled checkbox follows the caller");

    if (failures == 0) {
        tessera::testing::out() << "library_toggle_uncontrolled: ok\n";
    }
    return failures == 0 ? 0 : 1;
}
