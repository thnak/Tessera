// SPDX-License-Identifier: MIT
//
// The typed ARIA vocabulary of ADR-086 slice 86d: `AriaKey` names and lookup, `AriaRole` parsing
// (its order against the accessibility `Role`), and the boolean/enumerated state a node derives at
// set time and exposes as bits/enums.

#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/accessibility/a11y_tree.hpp"
#include "tessera/ui/scene/node.hpp"

#include <cstdint>
#include <string>
#include <string_view>

namespace {

namespace ui = tessera::ui;

int failures = 0;

void check(bool condition, std::string_view message) {
    if (!condition) {
        tessera::testing::err() << "FAIL: " << message << "\n";
        ++failures;
    }
}

void check_eq(std::string_view actual, std::string_view expected, std::string_view message) {
    if (actual != expected) {
        tessera::testing::err() << "FAIL: " << message << "\n  expected: " << expected
                                << "\n  actual:   " << actual << "\n";
        ++failures;
    }
}

void test_key_names_round_trip() {
    for (std::uint8_t index = 1; index < static_cast<std::uint8_t>(ui::AriaKey::kCount); ++index) {
        const auto key = static_cast<ui::AriaKey>(index);
        const std::string_view name = ui::aria_key_name(key);
        check(name.starts_with("aria-"), "every known key is an aria-* spelling");
        check(ui::aria_key_from_name(name) == key, "a key name parses back to its key");
    }
    check(ui::aria_key_name(ui::AriaKey::Unknown).empty(), "the unknown key has no spelling");
    check(ui::aria_key_from_name("aria-label") == ui::AriaKey::Label, "aria-label is Label");
    check(ui::aria_key_from_name("aria-href") == ui::AriaKey::Href, "aria-href is Href");
    check(ui::aria_key_from_name("aria-modal") == ui::AriaKey::Modal, "aria-modal is Modal");
    check(ui::aria_key_from_name("aria-live") == ui::AriaKey::Live, "aria-live is Live");
    check(ui::aria_key_from_name("aria-p1") == ui::AriaKey::Unknown,
          "a custom aria name is Unknown");
    check(ui::aria_key_from_name("aria-label ") == ui::AriaKey::Unknown,
          "the key lookup is the exact spelling");
}

void test_role_parsing() {
    check(ui::aria_role_from_name("button") == ui::AriaRole::Button, "button parses");
    check(ui::aria_role_from_name("  HEADING ") == ui::AriaRole::Heading,
          "role parsing trims and ignores case");
    check(ui::aria_role_from_name("progressbar") == ui::AriaRole::Progress,
          "the progressbar alias maps to Progress");
    check(ui::aria_role_from_name("image") == ui::AriaRole::Image, "image alias");
    check(ui::aria_role_from_name("text field") == ui::AriaRole::TextField, "text field alias");
    check(ui::aria_role_from_name("list item") == ui::AriaRole::ListItem, "list item alias");
    check(ui::aria_role_from_name("none") == ui::AriaRole::Presentation, "none alias");
    check(ui::aria_role_from_name("radiogroup") == ui::AriaRole::Group, "radiogroup alias");
    check(ui::aria_role_from_name("grid") == ui::AriaRole::Table, "grid alias");
    check(ui::aria_role_from_name("widget") == ui::AriaRole::Generic, "an unknown role is Generic");
    check(ui::aria_role_from_name("") == ui::AriaRole::Generic, "an empty role is Generic");
    check_eq(ui::aria_role_name(ui::AriaRole::RowGroup), "rowgroup", "canonical spelling");
    check_eq(ui::aria_role_name(ui::AriaRole::MenuBar), "menubar", "canonical spelling");
    check_eq(ui::aria_role_name(ui::AriaRole::ScrollView), "scroll view",
             "the scroll view canonical spelling");

    // The scene role enum and the accessibility Role must share one order: the accessibility layer
    // maps them by value, and every canonical spelling must round-trip to the same position.
    using ui::a11y::Role;
    check(static_cast<std::uint8_t>(ui::AriaRole::kCount) ==
              static_cast<std::uint8_t>(Role::kCount),
          "AriaRole and a11y::Role have the same count");
    for (std::uint8_t index = 0; index < static_cast<std::uint8_t>(Role::kCount); ++index) {
        const auto role = static_cast<Role>(index);
        const std::string_view text = ui::a11y::to_string(role);
        check(static_cast<std::uint8_t>(ui::aria_role_from_name(text)) == index,
              "to_string(role) parses to the same role position");
        check(ui::a11y::role_from_string(text) == role, "role_from_string round-trips");
    }
}

void test_role_kind_follows_set_role() {
    ui::Node node(1);
    check(node.role().empty(), "a fresh node has no role");
    check(node.role_kind() == ui::AriaRole::Generic, "absent role is Generic");

    node.set_role("button");
    check_eq(node.role(), "button", "the authored role text is kept");
    check(node.role_kind() == ui::AriaRole::Button, "button parses to Button");

    node.set_role("progressbar");
    check_eq(node.role(), "progressbar", "an alias keeps its authored spelling");
    check(node.role_kind() == ui::AriaRole::Progress, "progressbar parses to Progress");

    node.set_role("widget");
    check_eq(node.role(), "widget", "an unknown role stays readable");
    check(node.role_kind() == ui::AriaRole::Generic, "an unknown role is Generic");

    node.clear_role();
    check(node.role().empty(), "clear_role clears the text");
    check(node.role_kind() == ui::AriaRole::Generic, "clear_role resets the parsed role");

    node.set_role("listitem");
    node.set_role("listitem");
    check(node.role_kind() == ui::AriaRole::ListItem, "rewriting the same role keeps its kind");
}

void test_boolean_aria_state() {
    ui::Node node(1);
    check(!node.aria_hidden() && !node.aria_disabled() && !node.aria_selected() &&
              !node.aria_checked() && !node.aria_expanded() && !node.aria_current() &&
              !node.aria_has_popup() && !node.aria_invalid(),
          "a fresh node has no aria state");
    check(node.aria_live() == ui::AriaLive::Implicit, "a fresh node has no explicit aria-live");

    node.set_aria("aria-hidden", "true");
    node.set_aria("aria-disabled", " TRUE ");
    node.set_aria("aria-selected", "true");
    node.set_aria("aria-expanded", "true");
    node.set_aria("aria-current", "page");
    node.set_aria("aria-haspopup", "menu");
    node.set_aria("aria-invalid", "grammar");
    check(node.aria_hidden() && node.aria_disabled() && node.aria_selected() &&
              node.aria_expanded() && node.aria_current() && node.aria_has_popup() &&
              node.aria_invalid(),
          "boolean and enumerated aria states parse to bits at set time");

    node.set_aria("aria-hidden", "false");
    node.set_aria("aria-disabled", "false");
    node.set_aria("aria-selected", "false");
    node.set_aria("aria-expanded", "false");
    node.set_aria("aria-current", "false");
    node.set_aria("aria-haspopup", "false");
    node.set_aria("aria-invalid", "false");
    check(!node.aria_hidden() && !node.aria_disabled() && !node.aria_selected() &&
              !node.aria_expanded() && !node.aria_current() && !node.aria_has_popup() &&
              !node.aria_invalid(),
          "replacing an aria value re-derives its state");

    node.set_aria("aria-current", "true");
    node.set_aria("aria-haspopup", "true");
    node.set_aria("aria-invalid", "spelling");
    check(node.aria_current() && node.aria_has_popup() && node.aria_invalid(),
          "true and spelling are active states");
    node.set_aria("aria-current", "false");
    node.set_aria("aria-haspopup", "");
    node.set_aria("aria-invalid", "true");
    check(!node.aria_current() && !node.aria_has_popup() && node.aria_invalid(),
          "empty haspopup and explicit false current are inactive");

    node.set_aria("aria-checked", "true");
    check(node.aria_checked(), "aria-checked=true is checked");
    node.set_aria("aria-checked", "mixed");
    check(node.aria_checked(), "aria-checked=mixed is checked");
    node.set_aria("aria-checked", "false");
    check(!node.aria_checked(), "aria-checked=false is not checked");

    node.set_aria("aria-hidden", "true");
    check(node.remove_aria("aria-hidden"), "removing the pair succeeds");
    check(!node.aria_hidden(), "removing the pair clears its bit");

    node.set_aria("aria-hidden", "true");
    node.set_aria("aria-expanded", "true");
    node.clear_aria();
    check(!node.aria_hidden() && !node.aria_expanded(), "clear_aria clears every parsed bit");
}

void test_live_state() {
    ui::Node node(1);
    node.set_aria("aria-live", "polite");
    check(node.aria_live() == ui::AriaLive::Polite, "polite parses");
    node.set_aria("aria-live", "assertive");
    check(node.aria_live() == ui::AriaLive::Assertive, "assertive parses");
    node.set_aria("aria-live", "off");
    check(node.aria_live() == ui::AriaLive::Off, "off is explicit");
    node.set_aria("aria-live", " Polite ");
    check(node.aria_live() == ui::AriaLive::Implicit,
          "an unrecognized live value falls back to Implicit");
    node.set_aria("aria-live", "assertive");
    check(node.remove_aria("aria-live"), "removing aria-live succeeds");
    check(node.aria_live() == ui::AriaLive::Implicit, "removing aria-live returns to Implicit");
    node.set_aria("aria-live", "polite");
    node.clear_aria();
    check(node.aria_live() == ui::AriaLive::Implicit, "clear_aria resets the live enum");
}

} // namespace

int main() {
    test_key_names_round_trip();
    test_role_parsing();
    test_role_kind_follows_set_role();
    test_boolean_aria_state();
    test_live_state();
    if (failures != 0) {
        tessera::testing::err() << failures << " check(s) failed\n";
        return 1;
    }
    tessera::testing::out() << "aria_state: ok\n";
    return 0;
}
