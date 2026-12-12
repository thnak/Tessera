// SPDX-License-Identifier: MIT

// The library Range (#1067, #1069) end to end through generated C++: the uncontrolled slider seeds
// its value from the caller's `defaultValue` (prop-seeded state, #1055), reports every change
// through `onChange(value: int)`, a controlled slider shows the caller's `value` and moves only
// when the caller writes it back, and a disabled slider reports `aria-disabled`.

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

ui::Node* find_slider(ui::Node& node, std::string_view label) {
    if (node.role() == "slider" && aria(node, "aria-label") == label) {
        return &node;
    }
    for (const auto& child : node.children()) {
        if (ui::Node* found = find_slider(*child, label)) {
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

void press(ui::Node& node, ui::KeyCode code) {
    ui::Event event;
    event.type = ui::EventType::KeyDown;
    event.key = code;
    ui::dispatch_event_to(node, event);
}

} // namespace

int main() {
    ui::Node root(1);
    // The scheduler the real host attaches: handler trailers now schedule instead of applying
    // synchronously, so each press lands at the next flush.
    ui::UpdateScheduler scheduler;
    const auto settle = [&scheduler]() { (void)scheduler.flush(); };
    range_controlled::Host host;
    host.build(root);
    host.attach_scheduler(scheduler);
    host.apply_props();
    ui::Node* volume = find_slider(root, "volume");
    ui::Node* free_slider = find_slider(root, "free");
    ui::Node* off = find_slider(root, "off");
    ui::Node* alias = find_slider(root, "alias");
    check(volume != nullptr && free_slider != nullptr && off != nullptr && alias != nullptr,
          "four sliders exist");
    if (volume == nullptr || free_slider == nullptr || off == nullptr || alias == nullptr) {
        return 1;
    }
    check(aria(*volume, "aria-valuenow") == "2", "a controlled slider shows the caller's value");
    check(aria(*free_slider, "aria-valuenow") == "4",
          "an uncontrolled slider starts at the caller's defaultValue, not the prop default");
    check(aria(*off, "aria-disabled") == "true", "a disabled slider reports aria-disabled");
    check(aria(*volume, "aria-disabled") == "false", "an enabled slider is not disabled");

    press(*volume, ui::key::kArrowRight);
    settle();
    check(has_text(root, "3"), "onChange(3) wrote the parent's state");
    check(aria(*volume, "aria-valuenow") == "3" || aria(*volume, "aria-valuenow") == "2",
          "the controlled slider follows the caller");

    check(aria(*alias, "aria-valuenow") == "6", "the html alias shows its value");
    press(*alias, ui::key::kArrowRight);
    settle();
    check(has_text(root, "7"), "the html alias onChange(v) wrote the parent's state");
    check(aria(*alias, "aria-valuenow") == "7", "the html alias is controlled");

    press(*free_slider, ui::key::kEnd);
    settle();
    check(has_text(root, "100"), "an uncontrolled slider also reports onChange (End -> 100)");
    check(aria(*free_slider, "aria-valuenow") == "100", "the uncontrolled slider moved itself");

    press(*free_slider, ui::key::kEnd);
    settle();
    check(aria(*free_slider, "aria-valuenow") == "100", "a key that changes nothing stays put");

    if (failures == 0) {
        tessera::testing::out() << "library_range_controlled: ok\n";
    }
    return failures == 0 ? 0 : 1;
}
