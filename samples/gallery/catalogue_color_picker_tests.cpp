// SPDX-License-Identifier: MIT
//
// Catalogue runtime tests of `ColorPicker` through the generated `PickersPage`: the area, hue,
// alpha, hex field and swatches by pointer and keyboard, the controlled value and the disabled
// state.

#include "catalogue_tests.hpp"

namespace catalogue {

namespace {

namespace key = tessera::ui::key;

using wavec::has_class;
using Page = wavec::PageFixture<gallery::PickersPage>;

// The area of the picker labelled `label`: its name carries the two percentages.
ui::Node* area(Page& f, const std::string& label) {
    const std::string prefix = label + " saturation";
    return f.find([&](const ui::Node& node) {
        return node.role() == "slider" && aria(node, "aria-label").starts_with(prefix);
    });
}

// A TextInput has no role of its own, so the field is found by its name.
ui::Node* hex_field(Page& f, const std::string& label) {
    return f.find([&](const ui::Node& node) {
        return has_class(node, "tcp-hex") && aria(node, "aria-label") == label + " hex";
    });
}

std::string hex_of(Page& f, const std::string& label) {
    return text_of(hex_field(f, label));
}

bool shows(Page& f, std::string_view text) {
    return f.find([&](const ui::Node& node) { return text_of(&node) == text; }) != nullptr;
}

void enter_hex(Page& f, const std::string& label, std::string_view text) {
    f.focus(*hex_field(f, label));
    f.key(ui::KeyCode{'A'}, ui::Modifier::Control);
    f.edit_text(text);
}

void test_keyboard(Page& f) {
    ui::Node* box = area(f, "Fill");
    check(box != nullptr && aria(*box, "aria-label") == "Fill saturation 75%, brightness 80%",
          "area: the name carries both percentages of the default");
    check(hex_of(f, "Fill") == "#3366cc80", "hex: shows the default: " + hex_of(f, "Fill"));
    f.focus(*box);
    f.key(key::kArrowRight);
    check(aria(*box, "aria-valuenow") == "76", "area: Right adds saturation");
    f.key(key::kArrowLeft, ui::Modifier::Shift);
    check(aria(*box, "aria-valuenow") == "66", "area: Shift steps by ten");
    f.key(key::kArrowUp);
    f.key(key::kPageDown);
    check(aria(*box, "aria-label") == "Fill saturation 66%, brightness 71%",
          "area: Up and PageDown move brightness: " + aria(*box, "aria-label"));
    f.key(key::kEnd);
    check(aria(*box, "aria-valuenow") == "100", "area: End is full saturation");
    f.key(key::kHome);
    check(aria(*box, "aria-valuenow") == "0", "area: Home is no saturation");

    ui::Node* hue = f.by_role("slider", "Fill hue");
    check(hue != nullptr && aria(*hue, "aria-valuenow") == "220", "hue: kept at no saturation");
    f.focus(*hue);
    f.key(key::kArrowRight);
    check(aria(*hue, "aria-valuenow") == "221", "hue: the Slider keys step it");
    ui::Node* alpha = f.by_role("slider", "Fill alpha");
    f.focus(*alpha);
    f.key(key::kEnd);
    check(aria(*alpha, "aria-valuenow") == "100" && hex_of(f, "Fill").size() == 7,
          "alpha: full opacity drops the alpha byte: " + hex_of(f, "Fill"));
}

void test_pointer(Page& f) {
    ui::Node* box = area(f, "Fill");
    const auto bounds = box->world_bounds();
    f.click(*box);
    check(aria(*box, "aria-label") == "Fill saturation 50%, brightness 50%",
          "area: a press maps both axes: " + aria(*box, "aria-label"));
    f.drag(bounds.x + 10.0f, bounds.y + 10.0f, bounds.x - 40.0f, bounds.y + bounds.height + 40.0f);
    check(aria(*box, "aria-label") == "Fill saturation 0%, brightness 0%",
          "area: a drag past the corner clamps: " + aria(*box, "aria-label"));
    check(hex_of(f, "Fill") == "#000000", "hex: follows the drag: " + hex_of(f, "Fill"));
    check(aria(*f.by_role("slider", "Fill hue"), "aria-valuenow") == "221", "hue: survives black");

    ui::Node* hue = f.by_role("slider", "Fill hue");
    const auto track = hue->world_bounds();
    f.click(*hue);
    check(aria(*hue, "aria-valuenow") == "180",
          "hue: a press maps the track: " + aria(*hue, "aria-valuenow"));
    f.drag(track.x + 2.0f, track.y + 2.0f, track.x + track.width + 30.0f, track.y + 2.0f);
    check(aria(*hue, "aria-valuenow") == "359", "hue: a drag past the end clamps");
}

void test_hex_and_swatches(Page& f) {
    enter_hex(f, "Fill", "ff0000");
    f.key(key::kEnter);
    check(hex_of(f, "Fill") == "#ff0000", "hex: Enter commits: " + hex_of(f, "Fill"));
    check(aria(*f.by_role("slider", "Fill hue"), "aria-valuenow") == "0", "hue: follows the hex");
    check(shows(f, "#e8590c #ff0000"), "hex: the change is reported");

    enter_hex(f, "Fill", "nope");
    ui::Node* field = hex_field(f, "Fill");
    check(aria(*field, "aria-invalid") == "true", "hex: a bad draft is invalid");
    f.focus(*f.by_role("slider", "Fill hue"));
    check(hex_of(f, "Fill") == "#ff0000" && aria(*field, "aria-invalid") != "true",
          "hex: blur drops a bad draft");
    enter_hex(f, "Fill", "#0f0");
    f.focus(*f.by_role("slider", "Fill hue"));
    check(hex_of(f, "Fill") == "#00ff00", "hex: blur commits a shorthand");

    ui::Node* green = f.by_role("radio", "#2f9e44");
    check(green != nullptr && aria(*green, "aria-checked") == "false", "swatch: not chosen");
    f.click(*green);
    check(aria(*green, "aria-checked") == "true" && hex_of(f, "Fill") == "#2f9e44",
          "swatch: a press chooses it: " + hex_of(f, "Fill"));
    f.focus(*green);
    f.key(key::kArrowRight);
    f.key(key::kEnter);
    check(hex_of(f, "Fill") == "#1971c2", "swatch: arrows rove and Enter chooses");
}

void test_controlled_and_disabled(Page& f) {
    f.focus(*area(f, "Accent"));
    f.key(key::kHome);
    check(f.page().accent() == hex_of(f, "Accent") && f.page().accent() != "#e8590c",
          "controlled: the page takes the change: " + f.page().accent());
    ui::Node* hue = f.by_role("slider", "Accent hue");
    check(aria(*hue, "aria-valuenow") == "21", "controlled: the hue is kept at a grey");
    enter_hex(f, "Accent", "#123456");
    f.key(key::kEnter);
    check(f.page().accent() == "#123456" && aria(*hue, "aria-valuenow") == "210",
          "controlled: a typed colour reaches the page: " + f.page().accent());

    ui::Node* locked = area(f, "Locked");
    const std::string before = aria(*locked, "aria-label");
    f.click(*locked);
    f.focus(*locked);
    f.key(key::kArrowRight);
    check(aria(*locked, "aria-disabled") == "true" && aria(*locked, "aria-label") == before,
          "disabled: the area does not move");
}

} // namespace

void test_color_picker() {
    Page f(900.0f);
    if (!f.ok() || area(f, "Fill") == nullptr) {
        check(false, "pickers: the page builds");
        return;
    }
    // What a window does for a generated component: the Sliders measure their tracks.
    f.page().attach_layout_observers(f.app_host().layout_observers());
    f.advance(0.1);
    test_keyboard(f);
    test_pointer(f);
    test_hex_and_swatches(f);
    test_controlled_and_disabled(f);
    f.page().detach_layout_observers(f.app_host().layout_observers());
}

} // namespace catalogue
